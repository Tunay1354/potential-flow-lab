#include "plot/wall_geometry.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace flowy::plot {

using physics::Element;
using physics::ElementType;

namespace {
constexpr double INF = std::numeric_limits<double>::infinity();

// slab test of the line p + t·d against the rectangle, narrowing [t0, t1]; false: misses it
bool slab(cplx p, cplx d, const Rect &r, double &t0, double &t1) {
    const double pcs[2] = {p.real(), p.imag()}, dcs[2] = {d.real(), d.imag()};
    const double los[2] = {r.x0, r.y0}, his[2] = {r.x1, r.y1};
    for (int k = 0; k < 2; ++k) {
        if (std::abs(dcs[k]) < 1e-15) {
            if (pcs[k] < los[k] || pcs[k] > his[k])
                return false;
            continue;
        }
        const double a = (los[k] - pcs[k]) / dcs[k], b = (his[k] - pcs[k]) / dcs[k];
        t0 = std::max(t0, std::min(a, b));
        t1 = std::min(t1, std::max(a, b));
    }
    return true;
}

Element wallAt(double x, double y, double thetaDeg, int side) {
    Element w = Element::make(ElementType::Wall);
    w.v[physics::P::W_X] = x;
    w.v[physics::P::W_Y] = y;
    w.v[physics::P::W_THETA] = thetaDeg;
    w.v[physics::P::W_SIDE] = side;
    return w;
}
}  // namespace

Polygon clipPolygon(const Polygon &poly, const std::function<double(cplx)> &value) {
    Polygon out;
    const size_t n = poly.size();
    for (size_t i = 0; i < n; ++i) {
        const cplx a = poly[i], b = poly[(i + 1) % n];
        const double va = value(a), vb = value(b);
        if (va >= 0)
            out.push_back(a);
        if ((va >= 0) != (vb >= 0))
            out.push_back(a + ((b - a) * va) / (va - vb));
    }
    return out;
}

Polygon rectPolygon(const Rect &r) {
    return {cplx(r.x0, r.y0), cplx(r.x1, r.y0), cplx(r.x1, r.y1), cplx(r.x0, r.y1)};
}

Polygon fluidPolygon(const std::vector<Element> &walls, const Rect &r) {
    Polygon poly = rectPolygon(r);
    for (const Element &w : walls) {
        poly = clipPolygon(poly, [&w](cplx z) { return physics::signedDistance(w, z); });
        if (poly.size() < 3)
            return {};
    }
    return poly;
}

std::optional<Segment> visibleWallSegment(const Element &wall, const std::vector<Element> &others, const Rect &r,
                                          double tol) {
    const cplx p = physics::wallPoint(wall), d = physics::wallDirection(wall);
    double t0 = -INF, t1 = INF;
    if (!slab(p, d, r, t0, t1))
        return std::nullopt;
    for (const Element &o : others) {                // on the fluid side of every other wall: s0 + t·ds >= 0
        const double s0 = physics::signedDistance(o, p);
        const double ds = physics::signedDistance(o, p + d) - s0;
        if (std::abs(ds) < 1e-15) {                  // parallel walls
            if (s0 < -tol)
                return std::nullopt;                 // entirely behind the other one
            continue;
        }
        const double tZero = -s0 / ds;
        if (ds > 0)
            t0 = std::max(t0, tZero);
        else
            t1 = std::min(t1, tZero);
    }
    if (t0 >= t1)
        return std::nullopt;
    return Segment{p + t0 * d, p + t1 * d};
}

std::optional<Segment> rayInRect(cplx origin, cplx direction, const Rect &r) {
    double t0 = 0.0, t1 = INF;
    if (!slab(origin, direction, r, t0, t1) || t0 >= t1)
        return std::nullopt;
    return Segment{origin + t0 * direction, origin + t1 * direction};
}

SectorShading sectorShading(const Element &sector, const Rect &r) {
    const double beta = physics::sectorBetaDeg(sector);
    if (beta >= 360.0 - 1e-9)
        return {ShadeMode::None, {}};
    if (beta <= 180.0 + 1e-9)
        return {ShadeMode::Cut, fluidPolygon(physics::impliedWalls(sector).value_or(std::vector<Element>{}), r)};
    // the solid region is the convex wedge from θ2 to θ1 + 360°: left of θ2 and right of θ1
    const double x0 = sector.v[1], y0 = sector.v[2];
    const std::vector<Element> solid{wallAt(x0, y0, sector.v[physics::P::SEC_T2], 0),
                                     wallAt(x0, y0, sector.v[physics::P::SEC_T1], 1)};
    return {ShadeMode::Fill, fluidPolygon(solid, r)};
}

std::vector<std::pair<Segment, cplx>> sectorSides(const Element &sector, const Rect &r) {
    std::vector<std::pair<Segment, cplx>> out;
    const double t1 = sector.v[physics::P::SEC_T1], beta = physics::sectorBetaDeg(sector);
    const std::pair<double, cplx> sides[2] = {{t1, cplx(0, 1)}, {t1 + beta, cplx(0, -1)}};
    for (const auto &[ang, turn] : sides) {
        const cplx d(std::cos(physics::radians(ang)), std::sin(physics::radians(ang)));
        if (auto seg = rayInRect(sector.z0(), d, r))
            out.emplace_back(*seg, turn * d);
        if (beta >= 360.0 - 1e-9)
            break;                                   // both sides of the plate are the same ray
    }
    return out;
}

double pointSegmentDistance(cplx p, cplx a, cplx b) {
    const cplx ab = b - a;
    if (std::abs(ab) == 0)
        return std::abs(p - a);
    const double t = std::max(0.0, std::min(1.0, ((p - a) * std::conj(ab)).real() / std::pow(std::abs(ab), 2)));
    return std::abs(p - (a + t * ab));
}

}  // namespace flowy::plot
