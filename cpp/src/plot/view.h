// view.h — which part of the plane the plot shows, and how a hand moves it (port of 1.x's view handling:
// app/canvas/canvas.py fit_range / zoom limits, app/canvas/interaction.py PlotViewBox.scaleBy, pyqtgraph's ViewBox
// with the aspect locked). No Qt here.
//
// The view is kept in double: its centre can lie anywhere, its width anywhere between the zoom limits. Everything
// drawn is placed relative to it (pixels from the plot's top left), so nothing shakes or breaks far from the origin
// or far zoomed in (the GPU only ever sees pixel offsets, never the big coordinates themselves).
#pragma once

#include "physics/field.h"

#include <utility>

namespace flowy::plot {

inline constexpr double ZOOM_RANGE = 1e4;        // the user's zoom: 10 000× closer / wider than Fit
inline constexpr double ZOOM_LIMIT_TOL = 1.03;   // within 3 % of a limit after a wheel / drag: "at the limit"
inline constexpr double INCLUDE_ROOM = 4.0;      // a view set by the program: limits widened this much round it
inline constexpr double WHEEL_STEP = 1.02;       // pyqtgraph: factor 1.02 per 1/8 degree of the wheel …
inline constexpr double WHEEL_SCALE = -1.0 / 8;  // … 120 per notch → 0.743× (in) / 1.346× (out)

struct Rect {
    double x0 = 0, x1 = 1, y0 = 0, y1 = 1;
    double width() const { return x1 - x0; }
    double height() const { return y1 - y0; }
    double cx() const { return 0.5 * (x0 + x1); }
    double cy() const { return 0.5 * (y0 + y1); }
    bool operator==(const Rect &) const = default;
};

Rect initialRange();                             // LAYOUT plot_initial_range: x (−4, 4), y (−2.6, 2.6)
// "Fit": every enabled element's marker points with a margin (max(2.5, 0.6 · span)); nothing → initialRange()
Rect fitRange(const physics::Scene &elements);
// (smallest, largest) view width for the user's zoom: ZOOM_RANGE times smaller / larger than the Fit view
std::pair<double, double> sceneZoomLimits(const physics::Scene &elements);

enum class ZoomLimit { None, In, Out };

class View {
public:
    // the plot's drawing area in logical pixels (widget resize)
    void setPixelSize(double width, double height);
    double pixelWidth() const { return w_; }
    double pixelHeight() const { return h_; }

    // the region asked for; what is shown is this region widened to the area's aspect (circles stay circles, the
    // whole region stays visible: pyqtgraph's setRange with the aspect locked, padding 0)
    void setTarget(const Rect &r);
    const Rect &target() const { return target_; }
    Rect shown() const;
    double unitsPerPixel() const;                // the same on both axes

    // data ↔ pixels (from the drawing area's top left corner, y down)
    double toPx(double x) const;
    double toPy(double y) const;
    double fromPx(double px) const;
    double fromPy(double py) const;

    // the user's zoom limits (view widths); the program widens them so the current view always fits
    void setLimits(double lo, double hi);
    std::pair<double, double> limits() const { return {lo_, hi_}; }

    // a hand on the plot: drag by (dx, dy) pixels (the content follows the mouse) …
    void panPixels(double dx, double dy);
    // … zoom by k (< 1: closer) about a point in data coordinates, clamped to the limits (1.x PlotViewBox.scaleBy:
    // the factor is cut so the view reaches the limit exactly; at the limit a further notch does nothing).
    // Returns false when nothing changed.
    bool zoomBy(double k, double cx, double cy);

private:
    double w_ = 800, h_ = 500;
    Rect target_{-4, 4, -2.6, 2.6};
    double lo_ = 0.0, hi_ = 1e300;
};

// the factor zoomBy really uses (1.x's rule): 1.0 = nothing to do
double clampZoomFactor(double k, double width, double height, double lo, double hi);

// the scene's zoom limits widened so the shown view (and `include`, a view the program is about to set, with
// INCLUDE_ROOM) always fit (1.x canvas.zoom_limits)
std::pair<double, double> widenedLimits(std::pair<double, double> sceneLimits, const Rect &shown,
                                        const Rect *include = nullptr);

// where a view stands after the user's zoom: at the inner / outer limit (within ZOOM_LIMIT_TOL) or neither
ZoomLimit zoomLimitSide(const Rect &shown, std::pair<double, double> sceneLimits);

}  // namespace flowy::plot
