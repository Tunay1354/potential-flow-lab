// stagnation.h — stagnation points (V = 0) and the dividing streamlines through them (port of 1.x
// physics/stagnation.py, V2-08). No Qt here.
//
// Stagnation points are the zeros of w(z) in the fluid: Newton z ← z − w / w' from a grid of starts over the region,
// small rings round the singular points, and rings at the distance where each element's own points are (m / 2πU,
// √(μ / U), Γ / 2πU); repeats merged, zeros behind walls (images) and rounding-noise zeros dropped, a sector's vertex
// (n > 1) added. Kinds: in the flow, on a wall, a corner vertex, on a body's surface (origin.h: body fluid on one
// side); points with only body fluid round them are not physical and are left out.
// Dividing streamlines leave a point where the velocity is radial; traced outwards / inwards until they leave the
// region, reach a singular point or another stagnation point. Branches that run INTO a body are kept apart (inner).
#pragma once

#include "physics/origin.h"

#include <optional>
#include <string>
#include <vector>

namespace flowy::physics {

inline constexpr double NOISE_FLOOR = 1e-12;     // speeds below this × the region's highest regular speed: noise
inline constexpr double PROBE_REGION_SCENES = 20.0;

enum class StagnationKind { Flow, Wall, Vertex, Body };
const char *stagnationKindName(StagnationKind k);    // "flow", "wall", "vertex", "body" (1.x)
const char *stagnationWhere(StagnationKind k);       // "in the flow", "on the wall", "corner vertex", "on the body surface"

struct StagnationPoint {
    cplx z;
    StagnationKind kind = StagnationKind::Flow;
};

struct FlowFeatures {
    std::vector<StagnationPoint> points;
    std::vector<std::vector<cplx>> dividing;     // along the flow
    std::vector<int> owners;                     // index (in points) of each line's point
    Box region;
    std::vector<std::vector<cplx>> inner;        // branches INTO a body (not drawn; the Solid bodies' borders later)
    std::vector<int> innerOwners;
};

// zeros of w closer together than the rounding noise lets them be told apart — the speed between them never rises
// above vZero (a triple root in a walled corner, w ∝ z³: 1.x found a cloud of up to ~16 "points" there, up to ~1e-5
// apart, ~20 px at the deepest zoom) — merged into the one with the lowest speed ("wall" if any of them is).
// `extent`: each kept point's farthest merged neighbour (0: alone). V2-08, not in 1.x.
std::vector<StagnationPoint> mergeNoiseClusters(const ImageSystem &system, const std::vector<StagnationPoint> &points,
                                                double vZero, std::vector<double> *extent = nullptr);
// below this speed w counts as zero in a region at a scale (Newton's acceptance: 1e-8 × the typical speed)
double zeroSpeed(const Scene &elements, const Box &region);

// the stagnation points inside `region`; `scale` (0: the region's size) = the size of the detail of interest (the
// view's): the starts' spacing, the probes' radius and the tracing step
std::vector<StagnationPoint> findStagnationPoints(const Scene &elements, const Box &region, bool classify = true,
                                                  double scale = 0.0);
// the points and their dividing streamlines for a region
FlowFeatures flowFeatures(const Scene &elements, const Box &region, bool dividing = true, double scale = 0.0);
// flowFeatures of the region at the view's scale, plus the dividing streamlines of the points OUTSIDE it that the
// whole scene's features (`context`, searched once at a coarser scale) have: zoomed into part of a body, its surface
// still runs through the view
FlowFeatures featuresWithContext(const Scene &elements, const Box &region, double scale,
                                 const std::optional<FlowFeatures> &context);

// directions θ in which the velocity at z0 + r e^{iθ} is radial: (θ, +1 out / −1 in)
std::vector<std::pair<double, double>> separatrixDirections(const ImageSystem &system, cplx z0, double r,
                                                            int count = 360);

}  // namespace flowy::physics
