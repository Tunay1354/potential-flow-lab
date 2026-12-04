#include "physics/stagnation.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace flowy::physics {

namespace {

constexpr double PI = std::numbers::pi;

bool finite(cplx z) { return std::isfinite(z.real()) && std::isfinite(z.imag()); }

std::vector<double> linspace(double a, double b, int n) {      // numpy.linspace: a + i · step, the last exactly b
    std::vector<double> out(static_cast<size_t>(n));
    if (n == 1) {
        out[0] = a;
        return out;
    }
    const double step = (b - a) / double(n - 1);
    for (int i = 0; i < n; ++i)
        out[size_t(i)] = a + double(i) * step;
    out.back() = b;
    return out;
}

double median(std::vector<double> v) {                        // numpy.median
    std::sort(v.begin(), v.end());
    const size_t n = v.size();
    return n % 2 == 1 ? v[n / 2] : (v[n / 2 - 1] + v[n / 2]) / 2.0;
}

cplx ringPoint(cplx c, double r, double k, int n) { return c + r * std::exp(cplx(0, 2.0 * PI * k / n)); }

// z exactly on a source / vortex / doublet (an image row's too) or a sector corner with n < 1: w is infinite there
bool atSingularity(const ImageSystem &sys, cplx z) {
    for (const Flow &f : sys.flows) {
        const Element &e = f.e;
        if (e.type == ElementType::Source || e.type == ElementType::Vortex || e.type == ElementType::Doublet) {
            if (z == e.z0())
                return true;
        } else if (e.type == ElementType::Sector && sectorN(e) < 1.0 && z == e.z0()) {
            return true;
        }
    }
    return false;
}

// Newton's method for w(z) = 0 (1.x kernel.newton_zeros): w' from a central difference, steps limited to L / 10;
// NaN when a point leaves the box, lands on a singularity or w' = 0
void newton(const ImageSystem &sys, std::vector<cplx> &z, double L, const Box &box, int iterations = 80) {
    const double hc = 1e-7 * L;
    for (cplx &zi : z) {
        for (int it = 0; it < iterations; ++it) {
            if (atSingularity(sys, zi) || atSingularity(sys, zi + hc) || atSingularity(sys, zi - hc)) {
                zi = cplx(NAN, NAN);
                break;
            }
            const cplx w = complexVelocity(sys, zi);
            const cplx dw = (complexVelocity(sys, zi + hc) - complexVelocity(sys, zi - hc)) / (2.0 * hc);
            if (dw.real() == 0.0 && dw.imag() == 0.0) {
                zi = cplx(NAN, zi.imag());
                break;
            }
            cplx step = w / dw;
            const double a = std::abs(step);
            if (a > 0.1 * L)
                step *= 0.1 * L / a;
            if (!finite(step)) {
                zi = cplx(NAN, zi.imag());
                break;
            }
            zi = zi - step;
            if (zi.real() < box.x0 || zi.real() > box.x1 || zi.imag() < box.y0 || zi.imag() > box.y1) {
                zi = cplx(NAN, NAN);
                break;
            }
            if (!(std::abs(step) > 1e-13 * L))
                break;                                         // converged
        }
    }
}

// in the fluid, counting points up to `tol` outside a wall / sector side as inside
bool inFluidTol(const Scene &els, cplx z, double tol) {
    for (const Element &e : els) {
        if (e.isBoundary() || e.type == ElementType::Sector) {
            if (!(signedDistance(e, z) >= -tol))
                return false;
        } else if (auto region = fluidRegion(e, z); region && !*region) {
            return false;
        }
    }
    return true;
}

double boundaryDistance(const Scene &els, cplx z) {
    double d = INFINITY;
    for (const Element &e : els)
        if (e.isBoundary() || e.type == ElementType::Sector)
            d = std::min(d, std::abs(signedDistance(e, z)));
    return d;
}

std::pair<double, double> typicalSpeed(const Scene &els, const ImageSystem &sys, const Box &region,
                                       const std::vector<cplx> &sing) {
    const std::vector<double> xs = linspace(region.x0, region.x1, 17), ys = linspace(region.y0, region.y1, 17);
    std::vector<double> ok, regular;
    const double far = 0.02 * region.size();
    for (double y : ys)
        for (double x : xs) {
            const cplx z(x, y);
            const double sp = std::abs(complexVelocity(sys, z));
            if (!(inFluid(els, z) && std::isfinite(sp)))
                continue;
            ok.push_back(sp);
            double nearest = INFINITY;
            for (const cplx &s : sing)
                nearest = std::min(nearest, std::abs(z - s));
            if (sing.empty() || nearest > far)
                regular.push_back(sp);
        }
    if (ok.empty())
        return {0.0, 0.0};
    const std::vector<double> &peak = regular.empty() ? ok : regular;
    return {median(ok), *std::max_element(peak.begin(), peak.end())};
}

double sceneSpeed(const Scene &els, const ImageSystem &sys, const std::vector<cplx> &sing) {
    double best = 0.0;
    for (const Element &e : els)
        if (auto v = freestreamVelocity(e))
            best = std::max(best, std::abs(*v));
    for (const cplx &p : sing)
        best = std::max(best, speedAt(sys, sing, p));
    return best;
}

std::vector<std::pair<cplx, double>> ownScales(const Scene &els, const ImageSystem &sys, const std::vector<cplx> &sing,
                                               double L) {
    std::vector<std::pair<cplx, double>> out;
    for (const Element &e : els) {
        if (e.type != ElementType::Source && e.type != ElementType::Doublet && e.type != ElementType::Vortex)
            continue;
        for (const cplx &p : singularPoints(e)) {
            const double U = speedAt(sys, sing, p);
            if (!(U != 0))
                continue;
            double size;
            if (e.type == ElementType::Source)
                size = std::abs(e.v[P::S_M]) / (2.0 * PI * U);
            else if (e.type == ElementType::Vortex)
                size = std::abs(e.v[P::VX_GAMMA]) / (2.0 * PI * U);
            else
                size = std::sqrt(std::abs(e.v[P::D_MU]) / U);
            for (double k : {0.5, 1.0, 2.0})
                if (1e-4 * L < k * size && k * size < L)
                    out.push_back({p, k * size});
        }
    }
    return out;
}

bool aboveNoise(const ImageSystem &sys, cplx z, double vPeak, double L) {
    double best = 0.0;
    for (int k = 0; k < 4; ++k) {
        double s = std::abs(complexVelocity(sys, z + 1e-3 * L * std::exp(cplx(0, 0.5 * PI * k))));
        if (!std::isfinite(s))
            s = INFINITY;                                      // (next to a singular point: keep)
        best = std::max(best, s);
    }
    return !(best < NOISE_FLOOR * vPeak);
}

double probeRadius(cplx p, const std::vector<cplx> &others, const std::vector<cplx> &sing, double L) {
    double r = 0.01 * L, nearest = INFINITY;
    for (const cplx &q : others)
        if (q != p)
            nearest = std::min(nearest, std::abs(p - q));
    for (const cplx &s : sing)
        nearest = std::min(nearest, std::abs(p - s));
    if (std::isfinite(nearest) || !others.empty() || !sing.empty())
        if (std::isfinite(nearest))
            r = std::min(r, 0.3 * nearest);
    return r;
}

double probeScale(double r, double L) { return std::min(L, 20.0 * r); }

Box probeRegion(const Scene &els, const std::vector<cplx> &points, const Box &region) {
    std::vector<cplx> zs = singularPoints(els);
    zs.insert(zs.end(), points.begin(), points.end());
    if (zs.empty())
        return region;
    Box box{zs[0].real(), zs[0].real(), zs[0].imag(), zs[0].imag()};
    for (const cplx &z : zs) {
        box.x0 = std::min(box.x0, z.real());
        box.x1 = std::max(box.x1, z.real());
        box.y0 = std::min(box.y0, z.imag());
        box.y1 = std::max(box.y1, z.imag());
    }
    box = boxUnion(box, bodiesBox(els));
    const double size = box.size();
    if (!(size > 0) || region.size() <= PROBE_REGION_SCENES * size)
        return region;
    const double cx = 0.5 * (box.x0 + box.x1), cy = 0.5 * (box.y0 + box.y1), h = 0.5 * PROBE_REGION_SCENES * size;
    return Box{cx - h, cx + h, cy - h, cy + h};
}

std::vector<StagnationPoint> classifyBodies(const Scene &els, const ImageSystem &sys,
                                            const std::vector<StagnationPoint> &points, const Box &regionIn, double L) {
    const std::vector<cplx> sing = singularPoints(els);
    std::vector<cplx> zs;
    for (const StagnationPoint &p : points)
        zs.push_back(p.z);
    const Box region = probeRegion(els, zs, regionIn);
    std::vector<StagnationPoint> out;
    for (const StagnationPoint &p : points) {
        if (p.kind == StagnationKind::Vertex) {
            out.push_back(p);
            continue;
        }
        const double r = probeRadius(p.z, zs, sing, L);
        std::vector<cplx> ring;
        for (int k = 0; k < 12; ++k) {
            const cplx q = ringPoint(p.z, r, k + 0.25, 12);
            if (inFluid(els, q))
                ring.push_back(q);
        }
        if (ring.empty()) {
            out.push_back(p);
            continue;
        }
        const std::vector<Origin> origin = traceOrigin(els, sys, ring, region, probeScale(r, L));
        bool anyBody = false, anyKnown = false, allKnownBody = true;
        for (Origin o : origin) {
            anyBody |= o == BODY;
            if (o != STOPPED) {
                anyKnown = true;
                allKnownBody &= o == BODY;
            }
        }
        if (anyKnown && allKnownBody)
            continue;                                          // inside a body: not physical
        if (!anyBody || p.kind == StagnationKind::Wall)
            out.push_back(p);
        else
            out.push_back({p.z, StagnationKind::Body});
    }
    return out;
}

double psiAt(const ImageSystem &sys, cplx z) { return complexPotential(sys, z).imag(); }

cplx ontoSeparatrix(const ImageSystem &sys, cplx s, cplx u, double psi0, double r) {
    const cplx n = cplx(0, 1) * u;
    double t = 0.0;
    for (int it = 0; it < 4; ++it) {
        const double f0 = psiAt(sys, s + t * n) - psi0;
        const double h = 1e-4 * r;
        const double df = (psiAt(sys, s + (t + h) * n) - psiAt(sys, s + (t - h) * n)) / (2 * h);
        if (!(std::isfinite(f0) && std::isfinite(df)) || df == 0)
            return s;
        t -= f0 / df;
        if (std::abs(t) > 0.2 * r)
            return s;
    }
    return s + t * n;
}

int sgn(double v) { return v > 0 ? 1 : v < 0 ? -1 : 0; }

}  // namespace

std::vector<StagnationPoint> mergeNoiseClusters(const ImageSystem &system, const std::vector<StagnationPoint> &points,
                                                double vZero, std::vector<double> *extent) {
    const size_t n = points.size();
    std::vector<int> group(n);
    for (size_t i = 0; i < n; ++i)
        group[i] = int(i);
    auto root = [&](int i) {
        while (group[size_t(i)] != i)
            i = group[size_t(i)] = group[size_t(group[size_t(i)])];
        return i;
    };
    auto quiet = [&](cplx a, cplx b) {                         // the speed stays at the zero level between them
        for (double t : {0.25, 0.5, 0.75}) {
            const double s = std::abs(complexVelocity(system, a + t * (b - a)));
            if (!(s < vZero))
                return false;
        }
        return true;
    };
    for (size_t i = 0; i < n; ++i)
        for (size_t j = i + 1; j < n; ++j)
            if (points[i].kind != StagnationKind::Vertex && points[j].kind != StagnationKind::Vertex
                && root(int(i)) != root(int(j)) && quiet(points[i].z, points[j].z))
                group[size_t(root(int(j)))] = root(int(i));
    std::vector<StagnationPoint> out;
    std::vector<double> ext;
    std::vector<bool> done(n, false);
    for (size_t i = 0; i < n; ++i) {
        const int r = root(int(i));
        if (done[size_t(r)])
            continue;
        done[size_t(r)] = true;
        size_t best = i;
        double bestSpeed = INFINITY;
        bool wall = false;
        for (size_t j = 0; j < n; ++j)
            if (root(int(j)) == r) {
                const double s = std::abs(complexVelocity(system, points[j].z));
                if (s < bestSpeed) {
                    bestSpeed = s;
                    best = j;
                }
                wall |= points[j].kind == StagnationKind::Wall;
            }
        StagnationPoint p = points[best];
        if (wall)
            p.kind = StagnationKind::Wall;
        double e = 0.0;
        for (size_t j = 0; j < n; ++j)
            if (root(int(j)) == r)
                e = std::max(e, std::abs(points[j].z - p.z));
        out.push_back(p);
        ext.push_back(e);
    }
    if (extent)
        *extent = ext;
    return out;
}

double zeroSpeed(const Scene &elements, const Box &region) {
    const Scene els = activeElements(elements);
    const ImageSystem sys = buildImageSystem(els);
    const std::vector<cplx> sing = singularPoints(els);
    const double vView = typicalSpeed(els, sys, region, sing).first;
    return 1e-8 * std::max(vView, 1e-6 * sceneSpeed(els, sys, sing));
}

const char *stagnationKindName(StagnationKind k) {
    switch (k) {
    case StagnationKind::Flow: return "flow";
    case StagnationKind::Wall: return "wall";
    case StagnationKind::Vertex: return "vertex";
    case StagnationKind::Body: return "body";
    }
    return "flow";
}

const char *stagnationWhere(StagnationKind k) {
    switch (k) {
    case StagnationKind::Flow: return "in the flow";
    case StagnationKind::Wall: return "on the wall";
    case StagnationKind::Vertex: return "corner vertex";
    case StagnationKind::Body: return "on the body surface";
    }
    return "in the flow";
}

std::vector<StagnationPoint> findStagnationPoints(const Scene &elements, const Box &region, bool classify,
                                                  double scale) {
    const Scene els = activeElements(elements);
    const ImageSystem sys = buildImageSystem(els);
    if (sys.flows.empty() || region.x1 <= region.x0 || region.y1 <= region.y0)
        return {};
    const double L = scale > 0 ? scale : region.size();
    const std::vector<cplx> sing = singularPoints(els);
    auto [vView, vPeak] = typicalSpeed(els, sys, region, sing);
    const double vScene = sceneSpeed(els, sys, sing);
    const double vScale = std::max(vView, 1e-6 * vScene);
    vPeak = std::max(vPeak, vScene);
    if (!(vScale > 0))
        return {};

    // the starts: a grid over the region (~16 per view size), rings round the singular points, rings at each
    // element's own scale
    const double m = 0.05 * L;
    const int nx = int(std::clamp(16.0 * region.width() / L, 12.0, 80.0));
    const int ny = int(std::clamp(16.0 * region.height() / L, 10.0, 80.0));
    const std::vector<double> gx = linspace(region.x0 - m, region.x1 + m, nx);
    const std::vector<double> gy = linspace(region.y0 - m, region.y1 + m, ny);
    std::vector<cplx> z;
    for (double y : gy)
        for (double x : gx)
            if (inFluidTol(els, cplx(x, y), 2 * m))
                z.push_back(cplx(x, y));
    for (const cplx &s : sing)
        for (int k = 0; k < 12; ++k)
            z.push_back(ringPoint(s, 0.05 * L, k + 0.5, 12));
    for (const auto &[c, r] : ownScales(els, sys, sing, L))
        for (int k = 0; k < 12; ++k)
            z.push_back(ringPoint(c, r, k + 0.25, 12));
    newton(sys, z, L, Box{region.x0 - L, region.x1 + L, region.y0 - L, region.y1 + L});

    std::vector<cplx> found;
    for (const cplx &p : z) {
        if (!finite(p))
            continue;
        const double w = std::abs(complexVelocity(sys, p));
        if (!(std::isfinite(w) && w < 1e-8 * vScale))
            continue;
        if (p.real() < region.x0 || p.real() > region.x1 || p.imag() < region.y0 || p.imag() > region.y1)
            continue;
        double nearest = INFINITY;
        for (const cplx &s : sing)
            nearest = std::min(nearest, std::abs(p - s));
        if (!sing.empty() && !(nearest > 1e-6 * L))
            continue;
        if (!inFluidTol(els, p, 1e-7 * L))                     // zeros behind walls (images): out
            continue;
        bool repeat = false;
        for (const cplx &q : found)
            repeat |= !(std::abs(q - p) > 1e-6 * L);
        if (!repeat)
            found.push_back(p);
    }
    std::vector<cplx> kept;
    for (const cplx &p : found)
        if (aboveNoise(sys, p, vPeak, L))
            kept.push_back(p);
    std::vector<cplx> vertices;
    for (const Element &e : els)
        if (e.type == ElementType::Sector && sectorN(e) > 1.0 + 1e-12) {
            const cplx v = e.z0();
            if (region.x0 <= v.real() && v.real() <= region.x1 && region.y0 <= v.imag() && v.imag() <= region.y1)
                vertices.push_back(v);
        }
    std::vector<StagnationPoint> points;
    for (const cplx &v : vertices)
        points.push_back({v, StagnationKind::Vertex});
    for (const cplx &p : kept) {
        double dv = INFINITY;
        for (const cplx &v : vertices)
            dv = std::min(dv, std::abs(p - v));
        if (!vertices.empty() && !(dv > 1e-4 * L))
            continue;
        points.push_back({p, boundaryDistance(els, p) < 1e-6 * L ? StagnationKind::Wall : StagnationKind::Flow});
    }
    points = mergeNoiseClusters(sys, points, 1e-8 * vScale);
    if (classify && hasFreeStream(els))
        points = classifyBodies(els, sys, points, region, L);
    auto key = [](const StagnationPoint &p) {
        return std::pair{std::nearbyint(p.z.real() * 1e9), std::nearbyint(p.z.imag() * 1e9)};
    };
    std::stable_sort(points.begin(), points.end(),
                     [&](const StagnationPoint &a, const StagnationPoint &b) { return key(a) < key(b); });
    return points;
}

std::vector<std::pair<double, double>> separatrixDirections(const ImageSystem &system, cplx z0, double r, int count) {
    std::vector<double> th(static_cast<size_t>(count)), tang(static_cast<size_t>(count)), rad(static_cast<size_t>(count));
    for (int k = 0; k < count; ++k) {
        th[size_t(k)] = 2 * PI * (k + 0.5) / count;
        const cplx zs = z0 + r * std::exp(cplx(0, th[size_t(k)]));
        const cplx vel = std::conj(complexVelocity(system, zs)) * std::exp(cplx(0, -th[size_t(k)]));
        tang[size_t(k)] = vel.imag();
        rad[size_t(k)] = vel.real();
    }
    std::vector<std::pair<double, double>> out;
    for (int k = 0; k < count; ++k) {
        const size_t k1 = size_t((k + 1) % count);
        const double a = tang[size_t(k)], b = tang[k1];
        if (!(std::isfinite(a) && std::isfinite(b)) || a == b || sgn(a) == sgn(b))
            continue;
        const double t = a / (a - b);
        const double ang = th[size_t(k)] + t * (2 * PI / count);
        const double radial = rad[size_t(k)] + t * (rad[k1] - rad[size_t(k)]);
        if (std::abs(radial) > 2.0 * std::max(std::abs(a), std::abs(b)))     // really radial, not a swirl
            out.push_back({ang, radial > 0 ? 1.0 : -1.0});
    }
    return out;
}

FlowFeatures flowFeatures(const Scene &elements, const Box &region, bool dividing, double scale) {
    const Scene els = activeElements(elements);
    FlowFeatures feats;
    feats.region = region;
    feats.points = findStagnationPoints(els, region, true, scale);
    if (!dividing || feats.points.empty())
        return feats;
    const ImageSystem sys = buildImageSystem(els);
    const double L = scale > 0 ? scale : region.size();
    const std::vector<cplx> sing = singularPoints(els);
    std::vector<cplx> zs;
    for (const StagnationPoint &p : feats.points)
        zs.push_back(p.z);
    const bool hasStream = hasFreeStream(els);
    Tracer tracer(els, sys, L);
    const Box probe = probeRegion(els, zs, region);
    for (size_t k = 0; k < feats.points.size(); ++k) {
        const cplx pz = feats.points[k].z;
        const double r = probeRadius(pz, zs, sing, L);
        std::vector<cplx> starts;
        std::vector<double> signs;
        const double psi0 = psiAt(sys, pz);
        for (const auto &[ang, sg] : separatrixDirections(sys, pz, r)) {
            const cplx u = std::exp(cplx(0, ang));
            const cplx s = ontoSeparatrix(sys, pz + r * u, u, psi0, r);
            if (!inFluid(els, s) || boundaryDistance(els, s) < 0.3 * r)
                continue;                                      // into the solid or along a wall (drawn already)
            starts.push_back(s);
            signs.push_back(sg);
        }
        if (starts.empty())
            continue;
        std::vector<bool> keep(starts.size(), true);
        if (hasStream) {
            // leave out branches that run INTO a body: the start and both points beside it are body fluid
            std::vector<cplx> probes;
            for (int side = 0; side < 3; ++side)
                for (const cplx &s : starts) {
                    const cplx u = (s - pz) / r;
                    probes.push_back(side == 0 ? s : side == 1 ? s + 0.3 * r * cplx(0, 1) * u : s - 0.3 * r * cplx(0, 1) * u);
                }
            const std::vector<Origin> origin = traceOrigin(els, sys, probes, probe, probeScale(r, L));
            for (size_t j = 0; j < starts.size(); ++j) {
                bool any = false;
                for (int side = 0; side < 3; ++side) {
                    const Origin o = origin[size_t(side) * starts.size() + j];
                    any |= o == FAR || o == LOOP || o == OPEN;
                }
                keep[j] = any;
            }
        }
        for (double sg : {1.0, -1.0}) {
            std::vector<cplx> sel;
            std::vector<bool> shown;
            double slowest = INFINITY;
            for (size_t j = 0; j < starts.size(); ++j)
                if (signs[j] == sg) {
                    sel.push_back(starts[j]);
                    shown.push_back(keep[j]);
                    slowest = std::min(slowest, std::abs(complexVelocity(sys, starts[j])));
                }
            if (sel.empty())
                continue;
            slowest *= 0.01;
            // (a finer tracer when a singular point is so close that the view's would stop the lines at once)
            double dSing = INFINITY;
            for (const cplx &s : sing)
                dSing = std::min(dSing, std::abs(s - pz));
            std::optional<Tracer> fine;
            if (!sing.empty() && !(dSing >= 20.0 * tracer.rSing))
                fine.emplace(els, sys, std::max(20.0 * dSing, 1e-9));
            Tracer &use = fine ? *fine : tracer;
            const std::vector<Trace> lines = use.freeTrace(sel, sg, region, slowest);
            for (size_t j = 0; j < lines.size(); ++j) {
                std::vector<cplx> pts;
                if (sg > 0) {
                    pts.push_back(pz);
                    pts.insert(pts.end(), lines[j].pts.begin(), lines[j].pts.end());
                } else {
                    pts.assign(lines[j].pts.rbegin(), lines[j].pts.rend());
                    pts.push_back(pz);
                }
                if (pts.size() >= 3) {
                    (shown[j] ? feats.dividing : feats.inner).push_back(std::move(pts));
                    (shown[j] ? feats.owners : feats.innerOwners).push_back(int(k));
                }
            }
        }
    }
    return feats;
}

FlowFeatures featuresWithContext(const Scene &elements, const Box &region, double scale,
                                 const std::optional<FlowFeatures> &context) {
    FlowFeatures feats = flowFeatures(elements, region, true, scale);
    if (!context)
        return feats;
    const Scene els = activeElements(elements);
    const ImageSystem sys = buildImageSystem(els);
    std::optional<Tracer> tracer;
    for (size_t k = 0; k < context->points.size(); ++k) {
        const StagnationPoint &p = context->points[k];
        if (region.x0 <= p.z.real() && p.z.real() <= region.x1 && region.y0 <= p.z.imag() && p.z.imag() <= region.y1)
            continue;                                          // searched here at the finer scale
        std::vector<std::vector<cplx>> fresh, freshInner;
        auto take = [&](const std::vector<std::vector<cplx>> &lines, const std::vector<int> &owners, bool inner) {
            for (size_t i = 0; i < lines.size(); ++i) {
                if (owners[i] != int(k))
                    continue;
                const std::vector<cplx> &z = lines[i];
                // the runs of points strictly inside the region
                size_t a = 0;
                while (a < z.size()) {
                    auto in = [&](size_t j) {
                        return z[j].real() > region.x0 && z[j].real() < region.x1 && z[j].imag() > region.y0
                               && z[j].imag() < region.y1;
                    };
                    if (!in(a)) {
                        ++a;
                        continue;
                    }
                    size_t b = a;
                    while (b < z.size() && in(b))
                        ++b;
                    if (b - a >= 2) {
                        if (!tracer)
                            tracer.emplace(els, sys, scale);
                        const cplx seed = z[a + (b - a) / 2];
                        const std::vector<Trace> fwd = tracer->freeTrace({seed}, 1.0, region);
                        const std::vector<Trace> bwd = tracer->freeTrace({seed}, -1.0, region);
                        std::vector<cplx> pts(bwd[0].pts.rbegin(), bwd[0].pts.rend());
                        pts.push_back(seed);
                        pts.insert(pts.end(), fwd[0].pts.begin(), fwd[0].pts.end());
                        if (pts.size() >= 3)
                            (inner ? freshInner : fresh).push_back(std::move(pts));
                    }
                    a = b;
                }
            }
        };
        take(context->dividing, context->owners, false);
        take(context->inner, context->innerOwners, true);
        if (!fresh.empty() || !freshInner.empty()) {
            feats.points.push_back(p);
            const int owner = int(feats.points.size()) - 1;
            for (auto &ln : fresh) {
                feats.dividing.push_back(std::move(ln));
                feats.owners.push_back(owner);
            }
            for (auto &ln : freshInner) {
                feats.inner.push_back(std::move(ln));
                feats.innerOwners.push_back(owner);
            }
        }
    }
    return feats;
}

}  // namespace flowy::physics
