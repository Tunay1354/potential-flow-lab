#include "plot/view.h"

#include "theme/theme.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace flowy::plot {

using physics::cplx;

Rect initialRange() {
    return {layoutValue("plot_initial_range.x.0"), layoutValue("plot_initial_range.x.1"),
            layoutValue("plot_initial_range.y.0"), layoutValue("plot_initial_range.y.1")};
}

Rect fitRange(const physics::Scene &elements) {
    std::vector<cplx> pts;
    for (const auto &e : elements) {
        if (!e.enabled)
            continue;
        for (const cplx &p : physics::markerPoints(e))
            if (std::isfinite(p.real()) && std::isfinite(p.imag()))
                pts.push_back(p);
    }
    if (pts.empty())
        return initialRange();
    double xmin = pts[0].real(), xmax = xmin, ymin = pts[0].imag(), ymax = ymin;
    for (const cplx &p : pts) {
        xmin = std::min(xmin, p.real());
        xmax = std::max(xmax, p.real());
        ymin = std::min(ymin, p.imag());
        ymax = std::max(ymax, p.imag());
    }
    const double span = std::max(xmax - xmin, ymax - ymin);
    const double pad = std::max(2.5, 0.6 * span);
    return {xmin - pad, xmax + pad, ymin - pad, ymax + pad};
}

std::pair<double, double> sceneZoomLimits(const physics::Scene &elements) {
    const Rect f = fitRange(elements);
    const double size = std::max(f.width(), f.height());
    return {size / ZOOM_RANGE, size * ZOOM_RANGE};
}

// ------------------------------------------------------------------------------------------------ View
void View::setPixelSize(double width, double height) {
    w_ = std::max(1.0, width);
    h_ = std::max(1.0, height);
}

void View::setTarget(const Rect &r) {
    if (std::isfinite(r.x0) && std::isfinite(r.x1) && std::isfinite(r.y0) && std::isfinite(r.y1) && r.x1 > r.x0
        && r.y1 > r.y0)
        target_ = r;
}

double View::unitsPerPixel() const {
    return std::max(target_.width() / w_, target_.height() / h_);
}

Rect View::shown() const {
    const double s = unitsPerPixel();
    const double hw = 0.5 * s * w_, hh = 0.5 * s * h_;
    return {target_.cx() - hw, target_.cx() + hw, target_.cy() - hh, target_.cy() + hh};
}

double View::toPx(double x) const {
    const double s = unitsPerPixel();
    return (x - target_.cx()) / s + 0.5 * w_;
}

double View::toPy(double y) const {
    const double s = unitsPerPixel();
    return 0.5 * h_ - (y - target_.cy()) / s;
}

double View::fromPx(double px) const {
    return target_.cx() + (px - 0.5 * w_) * unitsPerPixel();
}

double View::fromPy(double py) const {
    return target_.cy() - (py - 0.5 * h_) * unitsPerPixel();
}

void View::setLimits(double lo, double hi) {
    lo_ = lo;
    hi_ = hi;
}

void View::panPixels(double dx, double dy) {
    const double s = unitsPerPixel();
    const double ddx = -dx * s, ddy = dy * s;
    if (!std::isfinite(ddx) || !std::isfinite(ddy))
        return;
    target_.x0 += ddx;
    target_.x1 += ddx;
    target_.y0 += ddy;
    target_.y1 += ddy;
}

double clampZoomFactor(double k, double width, double height, double lo, double hi) {
    if (!std::isfinite(k) || k <= 0)
        return 1.0;
    double kMin = 0.0, kMax = std::numeric_limits<double>::infinity();
    bool any = false;
    for (double w : {width, height}) {
        if (!(std::isfinite(w) && w > 0))
            continue;
        kMin = any ? std::max(kMin, lo / w) : lo / w;
        kMax = any ? std::min(kMax, hi / w) : hi / w;
        any = true;
    }
    if (any) {
        kMin *= 1.0 + 1e-9;                        // (a hair inside the limits)
        kMax *= 1.0 - 1e-9;
        if (kMin <= kMax) {
            k = std::min(std::max(k, kMin), kMax);
            if (std::abs(k - 1.0) < 1e-6)
                return 1.0;                        // at the limit: nothing to do
        }
    }
    return k;
}

bool View::zoomBy(double k, double cx, double cy) {
    const Rect s = shown();
    k = clampZoomFactor(k, s.width(), s.height(), lo_, hi_);
    if (k == 1.0)
        return false;
    Rect t = target_;
    t.x0 = cx + (t.x0 - cx) * k;
    t.x1 = cx + (t.x1 - cx) * k;
    t.y0 = cy + (t.y0 - cy) * k;
    t.y1 = cy + (t.y1 - cy) * k;
    const Rect before = target_;
    setTarget(t);
    return !(target_ == before);
}

ZoomLimit zoomLimitSide(const Rect &shown, std::pair<double, double> sceneLimits) {
    const double small = std::min(shown.width(), shown.height()), big = std::max(shown.width(), shown.height());
    if (small <= sceneLimits.first * ZOOM_LIMIT_TOL)
        return ZoomLimit::In;
    if (big >= sceneLimits.second / ZOOM_LIMIT_TOL)
        return ZoomLimit::Out;
    return ZoomLimit::None;
}

std::pair<double, double> widenedLimits(std::pair<double, double> limits, const Rect &shown, const Rect *include) {
    auto [lo, hi] = limits;
    auto widen = [&](const Rect &r, double room) {
        for (double w : {std::abs(r.width()), std::abs(r.height())})
            if (std::isfinite(w) && w > 0) {
                lo = std::min(lo, w / room);
                hi = std::max(hi, w * room);
            }
    };
    widen(shown, 1.0);
    if (include)
        widen(*include, INCLUDE_ROOM);
    return {lo, hi};
}

}  // namespace flowy::plot
