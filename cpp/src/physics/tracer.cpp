#include "physics/tracer.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <limits>
#include <numbers>
#include <thread>

namespace flowy::physics {

namespace {

double minDist(cplx z, const std::vector<cplx> &pts) {
    double best = std::numeric_limits<double>::infinity();
    for (const cplx &p : pts)
        best = std::min(best, std::abs(z - p));
    return best;
}

bool finite(cplx z) { return std::isfinite(z.real()) && std::isfinite(z.imag()); }

// numpy.linspace(a, b, n): a + i · step, the last exactly b
std::vector<double> linspace(double a, double b, int n) {
    std::vector<double> out(static_cast<size_t>(n));
    const double step = (b - a) / double(n - 1);
    for (int i = 0; i < n; ++i)
        out[size_t(i)] = a + double(i) * step;
    out.back() = b;
    return out;
}

double nanMedian(std::vector<double> v) {
    std::sort(v.begin(), v.end());
    const size_t n = v.size();
    return n % 2 == 1 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2.0;
}

}  // namespace

std::optional<double> stagnationSpeed(const Scene &elements, const ImageSystem &system, const Box &box) {
    const std::vector<double> xs = linspace(box.x0, box.x1, 17), ys = linspace(box.y0, box.y1, 17);
    std::vector<double> sp;
    for (double y : ys)
        for (double x : xs) {
            const cplx z(x, y);
            const double s = std::abs(complexVelocity(system, z));
            if (inFluid(elements, z) && std::isfinite(s))
                sp.push_back(s);
        }
    if (sp.empty())
        return std::nullopt;
    const double med = nanMedian(sp);
    if (med == 0)
        return std::nullopt;
    return 1e-4 * med;
}

Tracer::Tracer(const Scene &elements, const ImageSystem &system, double scale)
    : d(scale / 80.0), h(scale / 80.0 / 3.0), rSing(0.5 * scale / 80.0), els_(elements), sys_(system),
      sing_(singularPoints(elements)) {
    for (const Element &e : elements)
        if (e.enabled && e.type == ElementType::Sector)
            wedges_.push_back(e);
}

bool Tracer::direction(cplx z, cplx &dir, double &speed) const {
    const cplx vel = std::conj(complexVelocity(sys_, z));      // u + i v
    speed = std::abs(vel);
    if (speed == 0.0) {                                        // exactly on a stagnation point: no direction
        dir = cplx(NAN, NAN);
        return false;
    }
    dir = vel / speed;
    return finite(dir);
}

Trace Tracer::one(cplx seed, double sign, const Box &box, double vmin, long nMax) const {
    Trace t;
    t.pts.push_back(seed);
    cplx z = seed, k0;
    double sp0;
    direction(z, k0, sp0);
    if (!finite(k0))
        return t;
    double length = 0.0;
    const cplx target = seed;
    for (long step = 0; step < nMax; ++step) {
        const double hz = sing_.empty() ? h : std::min(std::max(0.2 * minDist(z, sing_), h / 8.0), h);
        cplx k1, k2, k3, k4, kNew;
        double s;
        direction(z, k1, s);
        k1 *= sign;
        direction(z + 0.5 * hz * k1, k2, s);
        k2 *= sign;
        direction(z + 0.5 * hz * k2, k3, s);
        k3 *= sign;
        direction(z + hz * k3, k4, s);
        k4 *= sign;
        const cplx zNew = z + hz * (k1 + 2.0 * k2 + 2.0 * k3 + k4) / 6.0;
        double speedNew;
        direction(zNew, kNew, speedNew);
        kNew *= sign;
        bool other = !(finite(zNew) && finite(kNew));
        if (!other)
            other = !inFluid(els_, zNew);
        if (!other && !sing_.empty())
            other = minDist(zNew, sing_) < rSing;
        if (!other) {
            bool crossed = false;
            for (const Element &w : wedges_)
                if (std::abs(sectorLocalAngle(w, zNew) - sectorLocalAngle(w, z)) > std::numbers::pi)
                    crossed = true;
            other = speedNew < vmin || (k1.real() * kNew.real() + k1.imag() * kNew.imag()) < MAX_TURN_COS
                    || std::abs(zNew - z) < 0.5 * hz || crossed;
        }
        if (other)
            break;
        t.pts.push_back(zNew);
        z = zNew;
        length += hz;
        if (zNew.real() < box.x0 || zNew.real() > box.x1 || zNew.imag() < box.y0 || zNew.imag() > box.y1) {
            t.left = true;
            break;
        }
        if (length > 3.0 * d && std::abs(zNew - target) < 0.75 * hz) {
            t.closed = true;
            break;
        }
    }
    if (t.closed)
        t.pts.push_back(target);                               // (1.x _finish: ends exactly at its seed)
    return t;
}

std::vector<Trace> Tracer::freeTrace(const std::vector<cplx> &seeds, double sign, const Box &box,
                                     std::optional<double> slowest) {
    if (!vMin)
        vMin = stagnationSpeed(els_, sys_, box).value_or(0.0);
    double vmin = *vMin;
    if (slowest && *slowest < vmin)
        vmin = *slowest;
    const long nMax = long(4.0 * (box.width() + box.height()) / h) + 1;
    // every seed alone (nothing shared but read-only data): on all cores, the same lines as one after another
    std::vector<Trace> out(seeds.size());
    const size_t threads = std::min<size_t>(seeds.size(), std::max(1u, std::thread::hardware_concurrency()));
    std::atomic<size_t> next{0};
    auto work = [&]() {
        for (size_t k; (k = next.fetch_add(1)) < seeds.size();)
            out[k] = one(seeds[k], sign, box, vmin, nMax);
    };
    std::vector<std::thread> pool;
    for (size_t t = 1; t < threads; ++t)
        pool.emplace_back(work);
    work();
    for (std::thread &t : pool)
        t.join();
    return out;
}

}  // namespace flowy::physics
