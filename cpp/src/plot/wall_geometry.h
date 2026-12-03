// wall_geometry.h — plane geometry for DRAWING walls and sector sides (port of 1.x app/geometry.py). No Qt here.
//
// The physics treats every wall as an infinite line. On screen a wall is drawn only where it borders the fluid: the
// part of a wall on the solid side of another wall has no fluid next to it, so two walls meeting at a corner look
// like an "L" (or a wedge of any angle). Points are complex numbers x + iy.
#pragma once

#include "physics/element.h"
#include "plot/view.h"

#include <functional>
#include <optional>
#include <utility>
#include <vector>

namespace flowy::plot {

using physics::cplx;
using Polygon = std::vector<cplx>;
using Segment = std::pair<cplx, cplx>;

// part of a convex polygon where value(z) >= 0 (Sutherland–Hodgman, one edge)
Polygon clipPolygon(const Polygon &poly, const std::function<double(cplx)> &value);
Polygon rectPolygon(const Rect &r);
// the fluid part of the rectangle (inside every wall's fluid half-plane); fewer than 3 points → empty
Polygon fluidPolygon(const std::vector<physics::Element> &walls, const Rect &r);
// the part of `wall` inside the rectangle AND on the fluid side of every other wall, or nullopt
std::optional<Segment> visibleWallSegment(const physics::Element &wall, const std::vector<physics::Element> &others,
                                          const Rect &r, double tol = 1e-12);
// visible part of the ray origin + t·direction (t >= 0), or nullopt
std::optional<Segment> rayInRect(cplx origin, cplx direction, const Rect &r);

enum class ShadeMode { Cut, Fill, None };    // shade the rect minus the polygon / the polygon / nothing
struct SectorShading {
    ShadeMode mode;
    Polygon polygon;
};
SectorShading sectorShading(const physics::Element &sector, const Rect &r);
// the sides of a sector flow inside the rectangle, each with its fluid normal (into the wedge); a plate
// (β = 360°) has one side with fluid on both sides
std::vector<std::pair<Segment, cplx>> sectorSides(const physics::Element &sector, const Rect &r);

double pointSegmentDistance(cplx p, cplx a, cplx b);

}  // namespace flowy::plot
