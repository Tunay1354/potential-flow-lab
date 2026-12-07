// plot_surface.cpp — the plot's Surface pressure layer (PlotWidget, V2-16; 1.x app/canvas/surface_layer.py): the
// surfaces of the solid bodies and the walls drawn as thick lines coloured by Cp, the legend top left, the ring the
// Surface pressure panel puts on a surface; and Cp's reference speed (Computation → Cp reference).
#include "plot/plot_widget.h"

#include "app/errors.h"
#include "plot/field_maps.h"
#include "theme/theme.h"

#include <QPainter>

#include <algorithm>
#include <cmath>

namespace flowy::plot {

using physics::cplx;
using physics::Surface;

namespace {
constexpr int BINS = 48;                         // colours along the lines (1.x)
constexpr double LINE_PX = 4.5;
constexpr int WALL_DELAY_MS = 120;
constexpr double SURFACE_LEGEND_W = 110, SURFACE_LEGEND_H = 214;

double colourT(double cp, double lo) {
    // position 0 … 1 on the ramp: lo … 0 on the lower half (suction), 0 … 1 on the upper (1.x cp_color_t)
    return cp < 0 ? 0.5 * std::clamp((cp - lo) / (0.0 - lo), 0.0, 1.0) : 0.5 + 0.5 * std::clamp(cp, 0.0, 1.0);
}

int colourBin(double cp, double lo) {
    const double t = std::isfinite(cp) ? colourT(cp, lo) : 0.0;
    return std::clamp(int(t * BINS), 0, BINS - 1);
}

double cpScale(const std::vector<double> &all) {
    // the lowest Cp of the scale: a round value at (about) the lowest Cp on the surfaces — robust: a few points next to
    // a singular point do not stretch it; at most −0.5 (1.x cp_scale)
    std::vector<double> v;
    for (double c : all)
        if (std::isfinite(c))
            v.push_back(c);
    if (v.empty())
        return -1.0;
    const double lo = percentile(v, 0.5);
    const double step = niceStep(1.0 - lo, 6);
    return std::min(-0.5, std::floor(lo / step) * step);
}

std::vector<Rgb> surfaceStops(const Theme &t) {
    std::vector<Rgb> out;
    for (int i = 0; t.has(QStringLiteral("surface_cp.%1").arg(i)); ++i) {
        const QColor c = t.color(QStringLiteral("surface_cp.%1").arg(i));
        out.push_back({c.red(), c.green(), c.blue()});
    }
    return out;
}

QColor qcolor(const Rgb &c) { return QColor(c[0], c[1], c[2]); }
}  // namespace

// ------------------------------------------------------------------------------------------------ Cp reference
std::optional<double> PlotWidget::cpReference() const {
    return cpRef_ ? cpRef_ : physics::referenceSpeed(elements_);
}

void PlotWidget::setCpReference(std::optional<double> vRef) {
    if (vRef && !(*vRef > 0))
        vRef.reset();
    cpRef_ = vRef;
    refreshBands();
    recolourSurfaces();
    update();
}

// ------------------------------------------------------------------------------------------------ the layer
void PlotWidget::setSurfaceShown(bool on) {
    showSurface_ = on;
    refreshSurfaces();
    update();
}

void PlotWidget::setSurfacesWanted(bool on) {
    surfacePanel_ = on;
    refreshSurfaces();
}

std::vector<Surface> PlotWidget::surfaces() const {
    std::vector<Surface> out = bodySurfaces_;
    out.insert(out.end(), wallSurfaces_.begin(), wallSurfaces_.end());
    return out;
}

void PlotWidget::surfacesSceneChanged() {
    // a new scene: the old surfaces are gone (worked out again if someone needs them)
    ++surfaceGeneration_;
    surfacesStale_ = true;
    bodySurfaces_.clear();
    wallSurfaces_.clear();
    surfaceMarker_.reset();
    if (surfacesWanted())
        refreshSurfaces();
    else
        recolourSurfaces();
}

void PlotWidget::refreshSurfaces() {
    // the layer was switched on or the panel opened: bring the surfaces up to date
    if (!surfacesWanted()) {
        update();
        return;
    }
    updateWalls(false);
    if (surfacesStale_)
        startSurfaces();
    else
        recolourSurfaces();
}

void PlotWidget::startSurfaces() {
    surfacesStale_ = false;
    surfacesComputing_ = true;
    const int generation = surfaceGeneration_;
    const physics::Scene scene = elements_;
    surfacePool_.start([this, generation, scene]() {
        std::vector<Surface> result;
        QString failed;
        try {
            result = physics::bodySurfaces(scene);
        } catch (const std::exception &e) {         // (reported in the log; the plot shows no body surfaces)
            failed = QString::fromUtf8(e.what());
        }
        QMetaObject::invokeMethod(this, [this, generation, result = std::move(result), failed]() mutable {
            const EventTimer et(this, EvSurfaces);
            if (generation != surfaceGeneration_)
                return;                            // (the scene changed meanwhile)
            surfacesComputing_ = false;
            if (!failed.isEmpty())
                errors::error(QStringLiteral("body surfaces not worked out: ") + failed);
            bodySurfaces_ = std::move(result);
            recolourSurfaces();
        });
    });
    recolourSurfaces();
}

void PlotWidget::updateWalls(bool notify) {
    if (!surfacesWanted())
        return;
    const Rect r = view_.shown();
    try {
        wallSurfaces_ = physics::wallSurfaces(elements_, physics::Box{r.x0, r.x1, r.y0, r.y1});
    } catch (const std::exception &) {          // (an invalid scene: no walls drawn)
        wallSurfaces_.clear();
    }
    if (notify)
        recolourSurfaces();
}

void PlotWidget::recolourSurfaces() {
    // the colour scale from the current surfaces and reference speed; the panel hears of it
    surfaceBins_.clear();
    if (theme_) {
        const std::vector<Rgb> stops = surfaceStops(*theme_);
        if (stops.size() >= 2)
            for (int k = 0; k < BINS; ++k)
                surfaceBins_.push_back(qcolor(ramp(stops, (k + 0.5) / BINS)));
    }
    surfaceLo_ = -1.0;
    if (const auto vRef = cpReference()) {
        std::vector<double> all;
        for (const Surface &s : surfaces()) {
            const std::vector<double> cp = s.cp(vRef);
            all.insert(all.end(), cp.begin(), cp.end());
        }
        if (!all.empty())
            surfaceLo_ = cpScale(all);
    }
    update();
    emit surfacesChanged();
}

QColor PlotWidget::surfaceColour(double cp) const {
    if (surfaceBins_.empty())
        return QColor(0, 0, 0);
    return surfaceBins_[size_t(colourBin(cp, surfaceLo_))];
}

void PlotWidget::showSurfaceMarker(std::optional<cplx> z) {
    if (z && !(std::isfinite(z->real()) && std::isfinite(z->imag())))
        z.reset();
    surfaceMarker_ = z;
    update();
}

// ------------------------------------------------------------------------------------------------ drawing
void PlotWidget::drawSurfaces(QPainter &p, bool walls) {
    // bodies under the element symbols, walls over the wall lines (1.x z 2.55 / 4.05); hidden while an element is
    // dragged (they belong to where it was) unless the picture is frozen
    if (!showSurface_ || surfaceBins_.empty() || (drag_ == Drag::Element && dragMode_ != DragMode::Freeze))
        return;
    const auto vRef = cpReference();
    if (!vRef)
        return;
    std::vector<std::vector<QLineF>> bins(BINS);
    for (const Surface &s : walls ? wallSurfaces_ : bodySurfaces_) {
        const std::vector<double> cp = s.cp(vRef);
        const size_t n = s.z.size();
        const size_t segments = s.closed ? n : (n ? n - 1 : 0);
        for (size_t i = 0; i < segments; ++i) {
            const size_t j = (i + 1) % n;
            const double mid = 0.5 * (cp[i] + cp[j]);
            if (!std::isfinite(mid))
                continue;
            bins[size_t(colourBin(mid, surfaceLo_))].emplace_back(toWidget(s.z[i]), toWidget(s.z[j]));
        }
    }
    p.save();
    p.setClipRect(data_);
    p.setRenderHint(QPainter::Antialiasing, true);
    for (int k = 0; k < BINS; ++k)
        if (!bins[size_t(k)].empty()) {
            p.setPen(QPen(surfaceBins_[size_t(k)], LINE_PX, Qt::SolidLine, Qt::RoundCap));
            p.drawLines(bins[size_t(k)].data(), int(bins[size_t(k)].size()));
        }
    p.restore();
}

void PlotWidget::drawSurfaceMarker(QPainter &p) {
    // the panel's hover: a ring on the surface (1.x size 11, ink 1.5, paper inside), also with the layer off
    if (!surfaceMarker_ || !theme_ || drag_ == Drag::Element)
        return;
    p.save();
    p.setClipRect(data_);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(theme_->color("ink"), 1.5));
    p.setBrush(theme_->color("panel_bg"));
    p.drawEllipse(toWidget(*surfaceMarker_), 5.5, 5.5);
    p.restore();
}

void PlotWidget::drawSurfaceLegend(QPainter &p) {
    if (!showSurface_ || !theme_ || (drag_ == Drag::Element && dragMode_ != DragMode::Freeze))
        return;
    const QPointF topLeft(data_.left() + 12, data_.top() + 12);
    const auto vRef = cpReference();
    if (!vRef) {
        bool any = false;                       // (an empty page: nothing is missing)
        for (const physics::Element &e : elements_)
            any = any || e.enabled;
        if (any)
            drawNoteCard(p, QRectF(topLeft, QSizeF(206, 96)), QStringLiteral("Cp surface"),
                         QStringLiteral("Cp = 1 − (V / V∞)² needs a reference speed. This scene has no uniform flow "
                                        "(V∞)."));
        return;
    }
    if (bodySurfaces_.empty() && wallSurfaces_.empty())
        return;
    // the bands: even steps down from 0 to lo, then 0.5 and 1 (1.x legend_bands)
    const double lo = surfaceLo_;
    const double step = niceStep(-lo, 5);
    std::vector<double> edges;
    for (double e = 0.0; e > lo - 1e-9; e -= step)
        edges.push_back(std::round(e * 1e9) / 1e9);
    edges.push_back(std::round(lo * 1e9) / 1e9);
    edges.push_back(0.5);
    edges.push_back(1.0);
    std::sort(edges.begin(), edges.end());
    edges.erase(std::unique(edges.begin(), edges.end()), edges.end());
    edges.erase(std::remove_if(edges.begin(), edges.end(), [lo](double e) { return e < lo - 1e-9; }), edges.end());
    const std::vector<Rgb> stops = surfaceStops(*theme_);
    std::vector<QColor> colours;
    for (size_t k = 0; k + 1 < edges.size(); ++k)
        colours.push_back(qcolor(ramp(stops, colourT(0.5 * (edges[k] + edges[k + 1]), lo))));
    drawBandCard(p, QRectF(topLeft, QSizeF(SURFACE_LEGEND_W, SURFACE_LEGEND_H)), QStringLiteral("Cp surface"), edges,
                 colours);
}

}  // namespace flowy::plot
