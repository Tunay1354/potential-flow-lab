// body_shapes.h — what the Solid bodies layer draws (V2-10; 1.x app/canvas/body_layer.py): the bodies' inside as
// filled shapes and their edge along the surfaces, worked out for a region (in the background, with the stagnation
// points: plot_widget). No Qt here.
#pragma once

#include "physics/bodies.h"

#include <vector>

namespace flowy::plot {

inline constexpr double BODY_EDGE_PX = 2.0;      // 1.x EDGE_PX
inline constexpr double BODY_HATCH_ALPHA = 0.18; // 1.x HATCH_ALPHA: the hatching's colour, body → edge
inline constexpr double BODY_JOIN_CELLS = 14.0;  // 1.x JOIN_PX: a surface piece ending this close to a stagnation
                                                 // point is drawn up to it (cells ≈ pixels)
inline constexpr long BODY_MAX_CELLS = 12000000; // a region's grid at most (≈ 1 cell per pixel of 3 × the view)

struct BodyShapes {
    int count = 0;                               // bodies in the region (0: none to draw)
    std::vector<std::vector<physics::cplx>> fill;    // closed loops (data coordinates; even-odd)
    std::vector<std::vector<physics::cplx>> edge;    // the surfaces as drawn (1.x _surface)
    std::vector<std::vector<physics::cplx>> edgeTangents;   // the flow's direction at their points (0: none)
};

// the loops round the body cells (marching squares through the cells' centres, as 1.x's contourpy fill of the mask
// with one cell more on every side: the fill reaches the region's edge)
std::vector<std::vector<physics::cplx>> maskLoops(const physics::BodyMap &map);

// the bodies of a region from its features (the dividing streamlines and the branches into the bodies), on a grid of
// rows × cols cells; `hint`: the whole scene's coarse map
BodyShapes makeBodyShapes(const physics::Scene &elements, const physics::FlowFeatures &features, const physics::Box &region,
                          int rows, int cols, const physics::BodyMap *hint);

}  // namespace flowy::plot
