// drawn_lines.h — the streamlines exactly as the plot draws them, as points (V2-12: the verification report measures
// them against the theory, as 1.x measured its traced lines). No Qt.
//
// The plot never traces a line: every pixel evaluates ψ (the shader; its float32 twin streamProbe) and is on a line
// when ψ is close to a multiple of the spacing there. So the drawn lines are found the same way a picture of them is
// read: along every row and every column of a raster of the view, between two neighbouring pixel centres where ψ
// passes a line value, the crossing is located by bisection on the twin (float32 positions, as the GPU's pixels) — a
// point of the drawn line. Each point carries the line's ψ (the value it is drawn for), so the points are grouped
// into lines by that value. Lines the pixel does not draw are left out: odd lines faded out, slower than the floor
// (the lines fade out at a stagnation point), outside the fluid.
#pragma once

#include "plot/stream_field.h"
#include "plot/view.h"

#include <map>
#include <vector>

namespace flowy::plot {

struct DrawnPoint {
    physics::cplx z;
    double value = 0.0;          // ψ of the line it is on (absolute; as the twin computes it, branch cuts included)
    double spacing = 0.0;        // ψ between two neighbouring drawn lines there (the odd lines included)
};

struct DrawnLines {
    StreamFrame frame;
    std::vector<DrawnPoint> points;
    std::map<double, std::vector<physics::cplx>> lines;   // the points by their line's ψ
    int width = 0, height = 0;   // the raster (logical px)
    double upp = 0.0;            // data units per px
};

// the drawn lines of `region` (widened to the raster's aspect as the plot does) on a raster `widthPx` wide, rows and
// columns `every` px apart; points closer than `avoidPx` to a singular point are left out (ψ is not defined there)
DrawnLines drawnLines(const physics::Scene &elements, const Rect &region, const StreamSettings &settings = {},
                      int widthPx = 1200, int every = 2, double avoidPx = 4.0);

}  // namespace flowy::plot
