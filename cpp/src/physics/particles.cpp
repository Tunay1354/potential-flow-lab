#include "physics/particles.h"

#include "physics/parallel.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace flowy::physics {

namespace {

std::vector<double> linspace(double a, double b, int n) {
    std::vector<double> out(size_t(std::max(n, 0)));
    if (n <= 0)
        return out;
    const double step = n > 1 ? (b - a) / (n - 1) : 0.0;
    for (int i = 0; i < n; ++i)
        out[size_t(i)] = double(i) * step + a;
    if (n > 1)
        out.back() = b;
    return out;
}

double interp(double t, const std::vector<double> &xp, const std::vector<double> &fp) {
    const size_t n = xp.size();
    if (t >= xp[n - 1])
        return fp[n - 1];
    if (t <= xp[0])
        return fp[0];
    const size_t j = size_t(std::upper_bound(xp.begin(), xp.end(), t) - xp.begin()) - 1;
    const double slope = (fp[j + 1] - fp[j]) / (xp[j + 1] - xp[j]);
    return slope * (t - xp[j]) + fp[j];
}

double minDist(cplx z, const std::vector<cplx> &pts) {
    double best = INFINITY;
    for (const cplx &p : pts)
        best = std::min(best, std::abs(z - p));
    return best;
}

bool finite(cplx z) { return std::isfinite(z.real()) && std::isfinite(z.imag()); }

}  // namespace

double typicalSpeed(const Scene &els, const ImageSystem &system, const Box &box) {
    if (system.flows.empty())
        return 0.0;
    const std::vector<cplx> sing = singularPoints(els);
    const std::vector<double> xs = linspace(box.x0, box.x1, 24), ys = linspace(box.y0, box.y1, 24);
    const double keep = 0.02 * std::max(box.x1 - box.x0, box.y1 - box.y0);
    std::vector<double> sp;
    for (double y : ys)
        for (double x : xs) {
            const cplx z(x, y);
            if (!inFluid(els, z) || (!sing.empty() && !(minDist(z, sing) > keep)))
                continue;
            const double v = std::abs(complexVelocity(system, z));
            if (std::isfinite(v))
                sp.push_back(v);
        }
    if (sp.empty())
        return 0.0;
    std::sort(sp.begin(), sp.end());
    const size_t n = sp.size();
    return n % 2 ? sp[n / 2] : 0.5 * (sp[n / 2 - 1] + sp[n / 2]);
}

double timeScale(const Box &box, double vTyp, double speed) {
    if (!(vTyp > 0))
        return 0.0;
    return speed * (box.x1 - box.x0) / (CROSSING_S * vTyp);
}

double niceTop(double value) {
    if (!(value > 0))
        return 1.0;
    const double k = std::pow(10.0, std::floor(std::log10(value)));
    for (double m : {1.0, 2.0, 2.5, 5.0, 10.0})
        if (value <= m * k * 1.0001)
            return m * k;
    return 10.0 * k;
}

TravelPieces travelTimes(const std::vector<std::vector<cplx>> &lines, const Scene &elements, double step,
                         double vFloor) {
    TravelPieces out;
    const Scene els = activeElements(elements);
    const ImageSystem sys = buildImageSystem(els);
    std::vector<size_t> sizes;
    for (const std::vector<cplx> &z : lines) {
        if (z.size() < 2)
            continue;
        std::vector<double> s(z.size(), 0.0), xs(z.size()), ys(z.size());
        for (size_t k = 0; k < z.size(); ++k) {
            if (k > 0)
                s[k] = s[k - 1] + std::abs(z[k] - z[k - 1]);
            xs[k] = z[k].real();
            ys[k] = z[k].imag();
        }
        if (!(s.back() > 0))
            continue;
        const int n = std::max(2, int(std::ceil(s.back() / step)) + 1);
        std::vector<cplx> zz;
        for (double t : linspace(0.0, s.back(), n))
            zz.push_back(cplx(interp(t, s, xs), interp(t, s, ys)));
        out.a.insert(out.a.end(), zz.begin(), zz.end() - 1);
        out.b.insert(out.b.end(), zz.begin() + 1, zz.end());
        sizes.push_back(zz.size() - 1);
    }
    const size_t N = out.a.size();
    std::vector<double> v(N), dt(N), total(N);
    double run = 0.0;
    for (size_t k = 0; k < N; ++k) {
        const cplx mid = 0.5 * (out.a[k] + out.b[k]);
        v[k] = sys.flows.empty() ? 0.0 : std::abs(complexVelocity(sys, mid));
        if (!std::isfinite(v[k]))
            v[k] = INFINITY;
        dt[k] = std::abs(out.b[k] - out.a[k]) / std::max(v[k], vFloor);
        run += dt[k];
        total[k] = run;                                  // (numpy cumsum: one running sum)
    }
    // the time from every line's start: the running sum restarted at each line's first piece
    out.tau.resize(N);
    out.speed.resize(N);
    size_t first = 0;
    for (size_t len : sizes) {
        const double base = total[first] - dt[first];
        for (size_t k = first; k < first + len; ++k) {
            out.tau[k] = total[k] - base - 0.5 * dt[k];
            out.speed[k] = std::isfinite(v[k]) ? v[k] : 0.0;
        }
        first += len;
    }
    return out;
}

ParticleWorld particleWorld(const Scene &elements) {
    ParticleWorld w;
    w.active = activeElements(elements);
    w.system = buildImageSystem(w.active);
    for (const Element &e : w.active)
        if (e.type == ElementType::Sector)
            w.wedges.push_back(e);
    w.sing = singularPoints(w.active);
    return w;
}

bool advectParticle(const ParticleWorld &w, cplx &z0, double &speed, double dt, double maxStep, int maxSub,
                    double guard, const Box &box) {
    auto vel = [&](cplx z) { return std::conj(complexVelocity(w.system, z)); };
    cplx z = z0;
    cplx v = vel(z);
    const double travel = std::abs(v) * dt;
    bool ok = std::isfinite(travel) && travel <= maxStep * maxSub;
    if (ok) {
        const int n = std::min(std::max(int(std::ceil(travel / maxStep)), 1), maxSub);
        const double h = dt / n;
        cplx k2 = v;
        for (int k = 0; k < n; ++k) {
            const cplx k1 = k == 0 ? v : vel(z);
            k2 = vel(z + 0.5 * h * k1);
            const cplx zNew = z + h * k2;
            bool crossed = false;
            for (const Element &e : w.wedges)
                if (std::abs(sectorLocalAngle(e, zNew) - sectorLocalAngle(e, z)) > std::numbers::pi)
                    crossed = true;
            if (crossed) {
                ok = false;
                break;
            }
            z = zNew;
        }
        v = k2;
    }
    if (ok)
        ok = finite(z) && box.x0 <= z.real() && z.real() <= box.x1 && box.y0 <= z.imag() && z.imag() <= box.y1
             && inFluid(w.active, z) && (w.sing.empty() || minDist(z, w.sing) >= guard);
    if (ok) {
        z0 = z;
        speed = std::abs(v);
    }
    return ok;
}

// ------------------------------------------------------------------------------------------------ Particles
Particles::Particles(int count, unsigned seed) : count_(count), rng_(seed) {}

void Particles::setScene(const Scene &elements) {
    world_ = particleWorld(elements);
    if (box_)
        vTyp = typicalSpeed(world_.active, world_.system, *box_);
}

void Particles::setView(const Box &box, bool restart) {
    box_ = box;
    vTyp = typicalSpeed(world_.active, world_.system, box);
    if (restart || int(pos.size()) != count_)
        scatter();
}

void Particles::setCount(int count) {
    count_ = count;
    if (box_)
        scatter();
}

void Particles::setExcluded(std::function<bool(cplx)> inside) {
    excluded_ = std::move(inside);
    if (excluded_ && box_)
        for (size_t i = 0; i < pos.size(); ++i)
            if (excluded_(pos[i])) {
                pos[i] = spawn();
                fresh[i] = true;
                speedOf[i] = std::abs(complexVelocity(world_.system, pos[i]));
            }
}

bool Particles::usable(cplx z) const {
    if (!inFluid(world_.active, z) || (excluded_ && excluded_(z)))
        return false;
    return world_.sing.empty() || minDist(z, world_.sing) >= (box_->x1 - box_->x0) / GUARD_ACROSS;
}

cplx Particles::spawn() {
    std::uniform_real_distribution<double> ux(box_->x0, box_->x1), uy(box_->y0, box_->y1);
    cplx z(ux(rng_), uy(rng_));
    for (int k = 0; k < 16 && !usable(z); ++k)              // a few tries for points in the solid
        z = cplx(ux(rng_), uy(rng_));
    return z;
}

void Particles::scatter() {
    const size_t n = size_t(count_);
    std::uniform_real_distribution<double> life(0.0, LIFETIME_S);
    pos.assign(n, {});
    age.resize(n);
    speedOf.assign(n, 0.0);
    fresh.assign(n, true);
    for (size_t i = 0; i < n; ++i) {
        age[i] = life(rng_);
        pos[i] = spawn();
        speedOf[i] = world_.system.flows.empty() ? 0.0 : std::abs(complexVelocity(world_.system, pos[i]));
    }
    prev = pos;
}

double Particles::timeScale(double speed) const { return box_ ? physics::timeScale(*box_, vTyp, speed) : 0.0; }

void Particles::step(double dtReal, double speed) {
    if (!box_ || world_.system.flows.empty() || pos.empty()) {
        prev = pos;                                      // no flow: no step to draw (the trails fade out)
        fresh.assign(pos.size(), true);
        return;
    }
    const double dt = dtReal * timeScale(speed);
    if (!(dt > 0))
        return;
    const double width = box_->x1 - box_->x0;
    prev = pos;
    // the steps on every core (each particle alone: the same result as one loop), the restarts after them in order
    // (they draw from one random sequence)
    std::vector<char> moved(pos.size());
    parallelFor(pos.size(), 64, [&](size_t b, size_t e) {
        for (size_t i = b; i < e; ++i)
            moved[i] = advectParticle(world_, pos[i], speedOf[i], dt, width / STEPS_ACROSS, MAX_SUBSTEPS,
                                      width / GUARD_ACROSS, *box_);
    });
    for (size_t i = 0; i < pos.size(); ++i) {
        bool ok = moved[i] != 0;
        age[i] += dtReal;
        ok = ok && age[i] <= LIFETIME_S;
        fresh[i] = !ok;
        if (!ok) {
            pos[i] = spawn();
            age[i] = 0.0;
            speedOf[i] = std::abs(complexVelocity(world_.system, pos[i]));
        } else if (excluded_ && excluded_(pos[i])) {
            // inside a body (crossed a dividing streamline by a step's error next to a stagnation point): elsewhere,
            // its age kept (1.x _respawn)
            pos[i] = spawn();
            fresh[i] = true;
            speedOf[i] = std::abs(complexVelocity(world_.system, pos[i]));
        }
    }
}

}  // namespace flowy::physics
