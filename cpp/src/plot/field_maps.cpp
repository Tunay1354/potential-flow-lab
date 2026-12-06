#include "plot/field_maps.h"

#include <algorithm>
#include <cmath>

namespace flowy::plot {

Rgb parseHex(const std::string &hex) {
    auto byte = [&](size_t i) { return int(std::stoul(hex.substr(i, 2), nullptr, 16)); };
    if (hex.size() < 7 || hex[0] != '#')
        return {255, 0, 255};
    return {byte(1), byte(3), byte(5)};
}

double niceStep(double span, int count) {
    if (!std::isfinite(span) || span <= 0)
        return 1.0;
    const double raw = span / std::max(count, 1);
    const double k = std::pow(10.0, std::floor(std::log10(raw)));
    for (double m : {1.0, 2.0, 2.5, 5.0, 10.0})
        if (raw <= m * k * 1.0001)
            return m * k;
    return 10.0 * k;
}

double percentile(std::vector<double> v, double q) {
    if (v.empty())
        return NAN;
    std::sort(v.begin(), v.end());
    // NumPy's virtual index (method "linear", alpha = beta = 1): n q + (1 − q) − 1, q as a fraction
    const double qf = q / 100.0;
    const double pos = std::clamp(double(v.size()) * qf + (1.0 - qf) - 1.0, 0.0, double(v.size()) - 1.0);
    const size_t lo = size_t(std::floor(pos));
    const size_t hi = std::min(lo + 1, v.size() - 1);
    const double t = pos - double(lo);
    // NumPy's linear method: lerp written as numpy does it (a + (b − a) t, or b − (b − a)(1 − t) for t >= 0.5)
    const double a = v[lo], b = v[hi], d = b - a;
    return t >= 0.5 ? b - d * (1.0 - t) : a + d * t;
}

double median(std::vector<double> v) {
    if (v.empty())
        return NAN;
    std::sort(v.begin(), v.end());
    const size_t n = v.size();
    return n % 2 == 1 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2.0;   // (numpy.median: the mean of the middle two)
}

Rgb mix(const Rgb &a, const Rgb &b, double t) {
    t = std::clamp(t, 0.0, 1.0);
    Rgb out{};
    for (int i = 0; i < 3; ++i)
        out[size_t(i)] = int(std::nearbyint(a[size_t(i)] + (b[size_t(i)] - a[size_t(i)]) * t));   // (Python round)
    return out;
}

Rgb ramp(const std::vector<Rgb> &stops, double t) {
    t = std::clamp(t, 0.0, 1.0) * double(stops.size() - 1);
    const size_t i = std::min(size_t(t), stops.size() - 2);
    return mix(stops[i], stops[i + 1], t - double(i));
}

namespace {

std::vector<double> finite(const std::vector<double> &v) {
    std::vector<double> out;
    for (double x : v)
        if (std::isfinite(x))
            out.push_back(x);
    return out;
}

// numpy.arange(start, stop, step): ceil((stop − start) / step) values; NumPy writes start, start + step and then
// start + i · δ with δ = (start + step) − start (its "fill"), which can differ from i · step in the last digit
std::vector<double> arange(double start, double stop, double step) {
    const double n = std::ceil((stop - start) / step);
    std::vector<double> out;
    const double second = start + step, delta = second - start;
    for (long i = 0; i < long(n); ++i)
        out.push_back(i == 0 ? start : i == 1 ? second : start + double(i) * delta);
    return out;
}

}  // namespace

Bands speedBands(const std::vector<double> &speed, const std::vector<Rgb> &stops) {
    const std::vector<double> vals = finite(speed);
    if (vals.empty())
        return {};
    double hi = std::min(percentile(vals, 98), CROWD_SPEED * median(vals));
    if (!(hi > 0)) {
        hi = *std::max_element(vals.begin(), vals.end());
        if (hi == 0)
            hi = 1.0;
    }
    const double step = niceStep(hi, MAP_BANDS);
    const double top = std::max(step, std::ceil(hi / step) * step);
    Bands b;
    b.edges = arange(0.0, top + 0.5 * step, step);
    const size_t n = b.edges.size() - 1;
    for (size_t k = 0; k < n; ++k)
        b.colours.push_back(ramp(stops, (double(k) + 0.5) / double(n)));
    return b;
}

Bands cpBands(const std::vector<double> &cp, const std::array<Rgb, 3> &colours) {
    const std::vector<double> vals = finite(cp);
    if (vals.empty())
        return {};
    std::vector<double> one(vals.size());
    for (size_t i = 0; i < vals.size(); ++i)
        one[i] = 1.0 - vals[i];
    const double floorCp = 1.0 - CROWD_SPEED * CROWD_SPEED * std::max(median(one), 0.0);
    const double lo = std::min(std::max(percentile(vals, 2), floorCp), -0.25);
    const double step = niceStep(1.0 - lo, MAP_BANDS);
    const double bottom = std::floor(lo / step) * step;
    Bands b;
    for (double e : arange(bottom, 1.0 + 0.5 * step, step))
        if (e < 1.0 - 0.25 * step)
            b.edges.push_back(e);
    b.edges.push_back(1.0);                              // Cp ≤ 1 everywhere (1 = stagnation)
    const Rgb &neg = colours[0], &mid = colours[1], &pos = colours[2];
    for (size_t k = 0; k + 1 < b.edges.size(); ++k) {
        const double c = 0.5 * (b.edges[k] + b.edges[k + 1]);
        b.colours.push_back(c < 0 ? mix(mid, neg, c / bottom) : mix(mid, pos, c / std::max(b.edges.back(), 1e-9)));
    }
    return b;
}

MapBands mapBands(MapKind kind, const physics::Scene &elements, const physics::ImageSystem &system, const View &view,
                  const std::vector<Rgb> &speedStops, const std::array<Rgb, 3> &cpColours,
                  std::optional<double> vRef) {
    MapBands out;
    out.kind = kind;
    if (kind == MapKind::None || system.flows.empty())
        return out;
    if (kind == MapKind::Cp) {
        const auto ref = vRef ? vRef : physics::referenceSpeed(elements);
        if (!ref || !(*ref > 0)) {
            out.noReference = true;
            return out;
        }
        out.vRef = *ref;
    }
    // the visible fluid on a grid, away from the singular points (1.x: keep_off = max(3 grid steps, 4 % of the view))
    const Rect r = view.shown();
    const int nx = MAP_SAMPLES;
    const int ny = std::max(20, int(std::lround(nx * r.height() / r.width())));
    const double hx = r.width() / (nx - 1), hy = r.height() / (ny - 1);
    const double keepOff = std::max(3.0 * std::max(hx, hy), 0.04 * r.width());
    const std::vector<physics::cplx> singular = physics::singularPoints(elements);
    std::vector<double> away, all;
    for (int j = 0; j < ny; ++j)
        for (int i = 0; i < nx; ++i) {
            const physics::cplx z(r.x0 + i * hx, r.y0 + j * hy);
            if (!physics::inFluid(elements, z))
                continue;
            const double sp = std::abs(physics::complexVelocity(system, z));
            if (!std::isfinite(sp))
                continue;
            const double value = kind == MapKind::Speed ? sp : 1.0 - (sp / out.vRef) * (sp / out.vRef);
            all.push_back(value);
            bool near = false;
            for (const physics::cplx &s : singular)
                if (std::abs(z - s) < keepOff) {
                    near = true;
                    break;
                }
            if (!near)
                away.push_back(value);
        }
    const std::vector<double> &sample = away.empty() ? all : away;
    out.bands = kind == MapKind::Speed ? speedBands(sample, speedStops) : cpBands(sample, cpColours);
    if (out.bands.colours.size() > size_t(MAP_MAX_BANDS))   // (never with ~12 bands; the shader's arrays)
        out.bands = {};
    return out;
}

}  // namespace flowy::plot
