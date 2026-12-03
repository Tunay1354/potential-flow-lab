#include "plot/grid.h"

#include <algorithm>
#include <cmath>

namespace flowy::plot {

GridSpec gridSpec(const View &view, double widgetW, double widgetH) {
    GridSpec out{};
    const Rect r = view.shown();
    const double upp = view.unitsPerPixel();
    const double ul[2] = {r.x0, r.y0}, br[2] = {r.x1, r.y1}, dim[2] = {widgetW, widgetH};
    for (int i = 1; i >= 0; --i) {
        for (int ax = 0; ax < 2; ++ax) {
            const double dist = br[ax] - ul[ax];
            const double d = std::pow(10.0, std::floor(std::log10(std::abs(dist / std::pow(10.0, i))) + 0.5));
            const double ul1 = std::floor(ul[ax] / d) * d, br1 = std::ceil(br[ax] / d) * d;
            const double nl = (br1 - ul1) / d + 0.5;
            const double ppl = dim[ax] / nl;
            GridAxis g;
            g.spacing = d;
            g.alpha = std::clamp(5.0 * (ppl - 3.0), 0.0, 50.0) / 255.0;
            g.stepPx = d / upp;
            // pixel position of the line at ul1 (x: from the left; y: from the top, y up in data)
            const double p = ax == 0 ? (ul1 - r.x0) / upp : (r.y1 - ul1) / upp;
            g.firstPx = (g.stepPx > 0 && std::isfinite(p)) ? p - std::floor(p / g.stepPx) * g.stepPx : 0.0;
            if (!std::isfinite(g.stepPx) || g.stepPx <= 0)
                g.alpha = 0.0;
            out[size_t(i)][size_t(ax)] = g;
        }
    }
    return out;
}

}  // namespace flowy::plot
