#include "physics/images.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>
#include <set>
#include <string>

namespace flowy::physics {

namespace {

constexpr double PI = std::numbers::pi;

std::string g4(double x) {                       // f"{x:.4g}"
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.4g", x);
    return buf;
}

// 1.x _key: the type and the parameters rounded to 9 decimals (angles normalised; −0.0 = 0.0)
std::string key(const Element &e) {
    std::string out = e.info().key;
    const auto &ps = e.info().params;
    for (size_t i = 0; i < ps.size(); ++i) {
        double v = e.v[i];
        if (ps[i].isAngle)
            v = normalizeAngle(v);
        char buf[64];
        std::snprintf(buf, sizeof buf, "%.9f", v);   // (correctly rounded, like Python's round(v, 9))
        std::string s = buf;
        if (s.find_first_not_of("-0.") == std::string::npos && s[0] == '-')
            s.erase(0, 1);
        out += '|' + s;
    }
    return out;
}

cplx doubletC(const Element &e) {
    return e.v[P::D_MU] * std::exp(cplx(0, radians(e.v[P::D_DELTA])));
}

// (two parallel walls with the fluid between them: their distance; else nullopt)
std::optional<double> facing(const Element &a, const Element &b) {
    const double gap = signedDistance(a, wallPoint(b));
    if ((wallNormal(a) * std::conj(wallNormal(b))).real() < 0 && gap > 0)
        return gap;
    return std::nullopt;
}

cplx turn(const Element &u, const Element &v) {
    return std::conj(wallDirection(u)) * wallDirection(v);
}

struct Layout {
    const Element *a, *b;
    std::vector<const Element *> across;
};

// a channel: two parallel walls a, b with 0, 1 or 2 walls across (perpendicular); a rectangle has two such pairs,
// the narrower one is the channel
std::optional<Layout> channelLayout(const std::vector<Element> &walls) {
    std::optional<Layout> best;
    double bestWidth = 0;
    for (size_t i = 0; i < walls.size(); ++i)
        for (size_t j = i + 1; j < walls.size(); ++j) {
            const Element &a = walls[i], &b = walls[j];
            if (std::abs(turn(a, b).imag()) >= PARALLEL_TOL)
                continue;
            std::vector<const Element *> across;
            for (size_t k = 0; k < walls.size(); ++k)
                if (k != i && k != j)
                    across.push_back(&walls[k]);
            bool ok = across.size() <= 2;
            for (const Element *w : across)
                ok = ok && std::abs(turn(a, *w).real()) < PARALLEL_TOL;
            if (!ok)
                continue;
            const double width = std::abs(signedDistance(a, wallPoint(b)));
            if (!best || width < bestWidth) {
                bestWidth = width;
                best = Layout{&a, &b, across};
            }
        }
    return best;
}

void channel(ImageSystem &system, const std::vector<Element> &originals, const Layout &L) {
    const auto width = facing(*L.a, *L.b);
    if (!width) {
        system.issues.push_back({Severity::Error, "Two parallel walls must face each other (fluid between them)."});
        return;
    }
    const cplx period = 2.0 * *width * wallNormal(*L.a);
    cplx shift = 0.0;
    int count = 0;
    if (L.across.size() == 2) {
        const auto length = facing(*L.across[0], *L.across[1]);
        if (!length) {
            system.issues.push_back({Severity::Error, "The two walls across the channel must face each other (fluid "
                                                      "between them)."});
            return;
        }
        shift = 2.0 * *length * wallNormal(*L.across[0]);
        count = std::max(0, int(std::ceil(std::log(1.0 / ROW_TOL) * *width / (2.0 * PI * *length))));
        double sum = 0, total = 0;
        for (const Element &e : originals)
            if (e.type == ElementType::Source) {
                sum += e.v[P::S_M];
                total += std::abs(e.v[P::S_M]);
            }
        if (std::abs(sum) > 1e-9 * total)
            system.issues.push_back({Severity::Error, "The walls close the fluid in: the sources and sinks inside must "
                                                      "add up to zero (now Σm = " + g4(sum)
                                                          + "), otherwise the fluid has nowhere to go."});
    }
    std::vector<Flow> flows;
    for (const Element &e : originals) {
        const auto m = mirrored(e, *L.a);
        if (!m) {                                  // a free stream (checked parallel above): not imaged
            flows.push_back({e});
            continue;
        }
        std::vector<Element> bases{e, *m};
        if (!L.across.empty()) {                   // a wall across mirrors the rows (their period lies along it)
            const size_t n = bases.size();
            for (size_t k = 0; k < n; ++k)
                bases.push_back(*mirrored(bases[k], *L.across[0]));
        }
        for (const Element &x : bases)
            flows.push_back({x, true, period, shift, count});
    }
    system.flows = flows;
    system.periodic = true;
    system.closed = true;
    system.nImages = -1;
}

}  // namespace

bool ImageSystem::exact() const {
    return closed && std::none_of(issues.begin(), issues.end(), [](const Issue &i) { return i.isError(); });
}

std::optional<Element> mirrored(const Element &e, const Element &wall) {
    Element m = e;
    switch (e.type) {
    case ElementType::Source:
    case ElementType::Vortex:
    case ElementType::Doublet: {
        const cplx z = reflect(wall, e.z0());
        m.v[1] = z.real();
        m.v[2] = z.imag();
        if (e.type == ElementType::Vortex)
            m.v[P::VX_GAMMA] = -e.v[P::VX_GAMMA];
        if (e.type == ElementType::Doublet)
            m.v[P::D_DELTA] = normalizeAngle(2.0 * wall.v[P::W_THETA] - e.v[P::D_DELTA]);
        return m;
    }
    default:
        return std::nullopt;
    }
}

cplx stableCot(cplx u) {
    const bool up = u.imag() > 0;
    const cplx q = std::exp(up ? cplx(0, 2) * u : cplx(0, -2) * u);   // |q| <= 1
    const cplx i(0, 1);
    return up ? i * (q + 1.0) / (q - 1.0) : i * (1.0 + q) / (1.0 - q);
}

cplx stableLogSin(cplx u) {
    const bool up = u.imag() > 0;
    const cplx q = std::exp(up ? cplx(0, 2) * u : cplx(0, -2) * u);
    const cplx i(0, 1);
    return up ? -i * u + std::log((q - 1.0) / cplx(0, 2)) : i * u + std::log((1.0 - q) / cplx(0, 2));
}

cplx periodicVelocity(const Element &e, cplx z, cplx period) {
    const cplx u = PI * (z - e.z0()) / period;
    switch (e.type) {
    case ElementType::Source:
        return e.v[P::S_M] / (2.0 * PI) * (PI / period) * stableCot(u);
    case ElementType::Vortex:
        return cplx(0, -1) * e.v[P::VX_GAMMA] / (2.0 * PI) * (PI / period) * stableCot(u);
    case ElementType::Doublet: {
        const cplx c = stableCot(u);
        return -doubletC(e) * ((PI / period) * (PI / period)) * (1.0 + c * c);
    }
    default:
        return 0.0;
    }
}

cplx periodicPotential(const Element &e, cplx z, cplx period) {
    const cplx u = PI * (z - e.z0()) / period;
    switch (e.type) {
    case ElementType::Source:
        return e.v[P::S_M] / (2.0 * PI) * stableLogSin(u);
    case ElementType::Vortex:
        return cplx(0, -1) * e.v[P::VX_GAMMA] / (2.0 * PI) * stableLogSin(u);
    case ElementType::Doublet:
        return doubletC(e) * (PI / period) * stableCot(u);
    default:
        return 0.0;
    }
}

cplx flowVelocity(const Flow &f, cplx z) {
    if (!f.periodic)
        return complexVelocity(f.e, z);
    cplx w = 0.0;
    for (int k = -f.count; k <= f.count; ++k)
        w += periodicVelocity(f.e, z - double(k) * f.shift, f.period);
    return w;
}

cplx flowPotential(const Flow &f, cplx z) {
    if (!f.periodic)
        return complexPotential(f.e, z);
    cplx F = 0.0;
    for (int k = -f.count; k <= f.count; ++k)
        F += periodicPotential(f.e, z - double(k) * f.shift, f.period);
    return F;
}

ImageSystem buildImageSystem(const std::vector<Element> &elements, int maxLevels, int maxImages) {
    ImageSystem system;
    std::vector<Element> walls, originals;
    for (const Element &e : elements) {
        if (!e.enabled)
            continue;
        (e.isBoundary() ? walls : originals).push_back(e);
    }
    for (const Element &e : originals)
        system.flows.push_back({e});
    system.walls = walls;

    // elements with walls of their own (a sector flow): its sides are walls for the others
    std::vector<const Element *> domains;
    for (const Element &e : originals)
        if (impliedWalls(e))
            domains.push_back(&e);
    if (!domains.empty()) {
        if (domains.size() > 1) {
            system.issues.push_back({Severity::Error, "Only one sector (wedge) flow can be used at a time: each one "
                                                      "defines its own fluid region."});
            return system;
        }
        if (!walls.empty()) {
            system.issues.push_back({Severity::Error, "A sector (wedge) flow already has its own walls; it cannot be "
                                                      "combined with symmetry walls."});
            return system;
        }
        const Element &dom = *domains[0];
        if (originals.size() == 1)
            return system;                          // the sector flow alone satisfies its walls
        walls = *impliedWalls(dom);
        if (walls.empty()) {                        // β > 180°: not an intersection of half-planes
            system.issues.push_back({Severity::Error, "Other elements cannot be added to a sector flow with β = "
                                                          + g4(sectorBetaDeg(dom))
                                                          + "° > 180°: its walls cannot be represented with images, "
                                                            "so V·n = 0 would not hold."});
            return system;
        }
        system.walls = walls;
    }
    if (walls.empty())
        return system;

    // uniform flows are not imaged: they must be parallel to every wall
    for (const Element &e : originals) {
        const auto fv = freestreamVelocity(e);
        if (!fv || std::abs(*fv) == 0)
            continue;
        for (const Element &w : walls) {
            const double cross = (std::conj(wallDirection(w)) * *fv).imag() / std::abs(*fv);
            if (std::abs(cross) > 1e-9)
                system.issues.push_back({Severity::Error, std::string(e.info().name) + " (α = "
                                                              + g4(std::atan2(fv->imag(), fv->real()) * 180.0 / PI)
                                                              + "°) is not parallel to the wall (θ_w = "
                                                              + g4(w.v[P::W_THETA])
                                                              + "°): V·n = 0 cannot hold far away."});
        }
    }

    if (const auto layout = channelLayout(walls)) {
        channel(system, originals, *layout);
        return system;
    }

    std::set<std::string> seen;
    for (const Element &e : originals)
        seen.insert(key(e));
    std::vector<Element> frontier = originals, images;
    system.closed = false;
    int levels = 0;
    for (levels = 1; levels <= maxLevels; ++levels) {
        std::vector<Element> fresh;
        for (const Element &e : frontier)
            for (const Element &w : walls) {
                const auto m = mirrored(e, w);
                if (!m)
                    continue;
                const std::string k = key(*m);
                if (!seen.insert(k).second)
                    continue;
                fresh.push_back(*m);
            }
        if (fresh.empty()) {
            system.closed = true;
            break;
        }
        const size_t room = size_t(maxImages) - images.size();
        images.insert(images.end(), fresh.begin(), fresh.begin() + long(std::min(room, fresh.size())));
        if (int(images.size()) >= maxImages)
            break;
        frontier = fresh;
    }
    if (levels > maxLevels)
        levels = maxLevels;                         // (Python's loop variable stays at the last value)
    for (const Element &m : images)
        system.flows.push_back({m});
    system.nImages = int(images.size());

    // an image inside the fluid region: the walls cannot be represented by images exactly (only meaningful if the
    // user's elements themselves are inside the fluid)
    auto fluid = [&walls](cplx z) {
        for (const Element &w : walls)
            if (!(signedDistance(w, z) > 1e-9 * (1.0 + std::abs(z))))
                return false;
        return true;
    };
    bool originalsOk = true;
    for (const Element &e : originals)
        for (cplx p : singularPoints(e))
            originalsOk = originalsOk && fluid(p);
    bool inside = false;
    for (const Element &m : images)
        for (cplx p : singularPoints(m))
            inside = inside || fluid(p);
    if (inside && originalsOk)
        system.issues.push_back({Severity::Error, "With this wall arrangement an image falls inside the fluid, so V·n = "
                                                  "0 cannot be satisfied exactly (two walls, or the sides of a sector "
                                                  "flow, must meet at an angle of 180°/k, e.g. 90°, 60°, 45°)."});
    else if (!system.closed && originalsOk)
        system.issues.push_back({Severity::Warning, "The image series does not close (e.g. parallel walls): truncated "
                                                    "after " + std::to_string(levels) + " reflections ("
                                                        + std::to_string(images.size())
                                                        + " images), so V·n on the walls is only approximately zero."});
    return system;
}

}  // namespace flowy::physics
