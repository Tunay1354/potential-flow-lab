// plot_anim.cpp — PlotWidget's animations (V2-17; 1.x app/canvas/animation_layer.py, particle_layer.py,
// pulse_layer.py): Particles (tracer particles with fading trails) and Pulses (dashes running along the drawn
// streamlines). The particles step on the processor (every core), the GPU draws the pictures (plot/anim_gl); without
// OpenGL 3.3 the processor draws them too (plot/anim_raster, the same steps).
#include "plot/plot_widget.h"

#include "app/errors.h"
#include "physics/images.h"
#include "plot/anim_gl.h"
#include "plot/pulse_lines.h"
#include "theme/theme.h"

#include <QPainter>
#include <QPointer>

#include <algorithm>
#include <cmath>

namespace flowy::plot {

using physics::cplx;

namespace {
constexpr double LINE_PX = 1.7;                  // a particle's trail line (logical px; 1.x)
constexpr double MAX_STEP_PX = 24.0;             // a longer step in one frame (next to a singular point) is not drawn
constexpr double MAX_DT = 0.1;                   // the longest step of the time (a slow frame, the window was hidden)
constexpr double PULSE_RECOMPUTE_ZOOM = 1.4;     // the lines again after a zoom by more than this …
constexpr double PULSE_RECOMPUTE_PAN = 0.25;     // … or when the view comes this close (× its size) to their region's edge

physics::Box box(const Rect &r) { return {r.x0, r.x1, r.y0, r.y1}; }
}  // namespace

double PlotWidget::speedFactor(int slider) { return std::pow(2.0, (slider - 5) / 2.0); }

double PlotWidget::trailSeconds(int slider) { return slider <= 0 ? 0.0 : 0.05 * std::pow(1.45, slider); }

// ------------------------------------------------------------------------------------------------ settings
void PlotWidget::setAnimMode(AnimMode m) {
    if (m == animMode_)
        return;
    animMode_ = m;
    animClear_ = true;
    animLast_ = -1.0;
    if (m == AnimMode::Particles) {
        particles_.setScene(elements_);
        particles_.setView(box(view_.shown()), true);
    } else if (m == AnimMode::Pulses) {
        pulseClock_ = 0.0;
        requestPulses();
    }
    if (m == AnimMode::Static && paused_) {
        paused_ = false;
        emit pausedChanged(false);
    }
    animViewChanged();
    update();
}

void PlotWidget::setPaused(bool on) {
    if (on == paused_)
        return;
    paused_ = on && animated();
    animLast_ = -1.0;
    emit pausedChanged(paused_);
    update();
}

void PlotWidget::setAnimSettings(const AnimSettings &s) {
    const bool count = s.particles != anim_.particles, spacing = s.pulseSpacing != anim_.pulseSpacing;
    anim_ = s;
    if (count)
        particles_.setCount(s.particles);
    if (spacing && pulseLines_ && pulseVTyp_ > 0)       // (the period follows the spacing; the lines stay)
        pulsePeriod_ = pulseSpacing(anim_.pulseSpacing) * pulseLines_->sep / pulseVTyp_;
    update();
}

// ------------------------------------------------------------------------------------------------ hooks
void PlotWidget::animSceneChanged() {
    // a new scene (also every frame of a drag): the particles flow round it, the pulses' lines are worked out again
    if (animMode_ == AnimMode::Particles) {
        particles_.setScene(elements_);
        bool any = false;
        for (const physics::Element &e : elements_)
            any = any || e.enabled;
        if (!any)
            animClear_ = true;                   // (New / nothing left: no old trails)
    }
    if (animMode_ == AnimMode::Pulses)
        requestPulses();
    animColours();
}

void PlotWidget::animViewChanged() {
    // (also when the window's layout changed the view's extent: stepAnimation compares every frame)
    animView_ = view_.shown();
    if (animMode_ == AnimMode::Particles)
        particles_.setView(box(view_.shown()));
    if (animMode_ == AnimMode::Pulses) {
        const physics::Scene active = physics::activeElements(elements_);
        pulseVTyp_ = physics::typicalSpeed(active, images_, box(view_.shown()));
        requestPulses();
    }
    animColours();
}

void PlotWidget::animColours() {
    // the speed scale (0 … a round value ≈ 2 × the view's typical speed) and its 8 colours (1.x _colors)
    const double vTyp = animMode_ == AnimMode::Pulses ? pulseVTyp_ : particles_.vTyp;
    const double top = vTyp > 0 ? physics::niceTop(2.0 * vTyp) : 1.0;
    if (top != animTop_)
        pulseUpload_ = true;
    animTop_ = top;
    animColours_.clear();
    if (!theme_)
        return;
    std::vector<Rgb> stops;
    for (int i = 0;; ++i) {
        const QString k = QStringLiteral("particles.%1").arg(i);
        if (!theme_->keys().contains(k))
            break;
        const QColor c = theme_->color(k);
        stops.push_back({c.red(), c.green(), c.blue()});
    }
    if (stops.size() < 2)
        return;
    for (int k = 0; k < ANIM_BINS; ++k) {
        const Rgb c = ramp(stops, (k + 0.5) / ANIM_BINS);
        animColours_.emplace_back(c[0], c[1], c[2]);
        animPalette_.rgba[size_t(k)] = {float(c[0] / 255.0), float(c[1] / 255.0), float(c[2] / 255.0),
                                        float(235.0 / 255.0)};
    }
}

bool PlotWidget::animFrozen() const { return drag_ == Drag::Element && dragMode_ == DragMode::Freeze; }

// ------------------------------------------------------------------------------------------------ the bodies
bool PlotWidget::BodyRaster::contains(cplx z) const {
    if (mask.isNull() || !(upp > 0))
        return false;
    const int i = int(std::floor((z.real() - box.x0) / upp)), j = int(std::floor((box.y1 - z.imag()) / upp));
    if (i < 0 || j < 0 || i >= mask.width() || j >= mask.height())
        return false;
    return mask.constScanLine(j)[i] != 0;
}

std::shared_ptr<PlotWidget::BodyRaster> PlotWidget::bodyRaster(const Rect &region, double upp) const {
    // the bodies as drawn (the view's level's fill, even-odd) on a raster of the region, a pixel per `upp`
    const BodyShapes *b = showBodies_ ? bodies() : nullptr;
    if (!b || b->count == 0 || !(upp > 0))
        return nullptr;
    auto r = std::make_shared<BodyRaster>();
    r->box = region;
    r->upp = upp;
    r->from = b;
    const int w = std::clamp(int(std::ceil(region.width() / upp)), 1, 6000);
    const int h = std::clamp(int(std::ceil(region.height() / upp)), 1, 6000);
    r->upp = std::max(region.width() / w, region.height() / h);
    r->mask = QImage(w, h, QImage::Format_Grayscale8);
    r->mask.fill(0);
    QPainter p(&r->mask);
    p.setRenderHint(QPainter::Antialiasing, false);
    QPainterPath path;
    path.setFillRule(Qt::OddEvenFill);
    for (const auto &loop : b->fill) {
        if (loop.size() < 3)
            continue;
        auto at = [&](cplx z) { return QPointF((z.real() - region.x0) / r->upp, (region.y1 - z.imag()) / r->upp); };
        path.moveTo(at(loop[0]));
        for (size_t k = 1; k < loop.size(); ++k)
            path.lineTo(at(loop[k]));
        path.closeSubpath();
    }
    p.fillPath(path, Qt::white);
    return r;
}

// ------------------------------------------------------------------------------------------------ Pulses: the lines
bool PlotWidget::pulsesWanted() const {
    // new lines needed: none yet, another scene, the view left their region or zoomed far, other line settings
    if (animMode_ != AnimMode::Pulses)
        return false;
    const PulseLines *l = pulseLines_.get();
    if (!l)
        return true;
    if (l->quick && drag_ != Drag::Element)
        return true;                             // (the drag's quick lines: the full ones once it is let go)
    if (pulseLinesGeneration_ != sceneGeneration_ || pulseLinesDensity_ != streamSettings_.density ||
        pulseLinesWidth_ != int(data_.width()))
        return true;
    const Rect v = view_.shown();
    const double mx = (PULSE_MARGIN - PULSE_RECOMPUTE_PAN) * v.width(), my = (PULSE_MARGIN - PULSE_RECOMPUTE_PAN) * v.height();
    if (!(v.x0 - mx >= l->box.x0 && v.x1 + mx <= l->box.x1 && v.y0 - my >= l->box.y0 && v.y1 + my <= l->box.y1))
        return true;
    const double k = view_.unitsPerPixel() / std::max(l->upp, 1e-300);
    return k > PULSE_RECOMPUTE_ZOOM || k < 1.0 / PULSE_RECOMPUTE_ZOOM;
}

void PlotWidget::requestPulses() {
    if (pulseJob_ || !pulsesWanted() || animFrozen())
        return;
    pulseJob_ = true;
    const physics::Scene scene = elements_;
    const Rect view = view_.shown();
    const int width = std::max(2, int(data_.width()));
    const StreamSettings settings = streamSettings_;
    const std::shared_ptr<const PulseLines> previous = pulseLines_;
    const double period = pulsePeriod_;
    const int generation = sceneGeneration_;
    const bool quick = drag_ == Drag::Element;
    QPointer<PlotWidget> self(this);
    pulsePool_.start([=] {
        std::shared_ptr<const PulseLines> lines;
        try {
            lines = plot::pulseLines(scene, view, width, settings, previous.get(), period, quick);
        } catch (const std::exception &e) {
            errors::error(QStringLiteral("pulse lines: %1").arg(QString::fromUtf8(e.what())));
        }
        QMetaObject::invokeMethod(self, [self, lines, generation, settings, width] {
            if (!self)
                return;
            const EventTimer et(self, EvPulses);
            self->pulseJob_ = false;
            if (lines) {
                self->pulseLines_ = lines;
                self->pulseLinesGeneration_ = generation;
                self->pulseLinesDensity_ = settings.density;
                self->pulseLinesWidth_ = width;
                const physics::Scene active = physics::activeElements(self->elements_);
                const double vTyp = physics::typicalSpeed(active, self->images_, box(lines->view));
                if (vTyp > 0 && lines->sep > 0)
                    self->pulsePeriod_ = pulseSpacing(self->anim_.pulseSpacing) * lines->sep / vTyp;
                self->pulseUpload_ = true;
                self->pulseBodies_.reset();
            }
            self->requestPulses();               // (the newest view / scene, if they moved meanwhile)
            self->update();
        }, Qt::QueuedConnection);
    });
}

long PlotWidget::pulseKeyNow() const {
    // what the pieces sent to the GPU depend on: the lines, the colour scale, the bodies, the period
    const BodyShapes *b = showBodies_ ? bodies() : nullptr;
    return long(std::hash<const void *>()(pulseLines_.get()) ^ (std::hash<double>()(animTop_) << 1) ^
                (std::hash<const void *>()(b) << 2) ^ (std::hash<double>()(pulsePeriod_) << 3));
}

void PlotWidget::preparePulses() {
    const PulseLines *l = pulseLines_.get();
    if (!l) {
        if (!pulsePieces_.empty())
            pulseUpload_ = true;
        pulsePieces_.clear();
        return;
    }
    const long key = pulseKeyNow();
    if (key == pulseKey_ && !pulsePieces_.empty())
        return;
    pulseKey_ = key;
    pulseUpload_ = true;
    if (showBodies_ && bodies() && (!pulseBodies_ || pulseBodies_->from != bodies()))
        pulseBodies_ = bodyRaster(l->box, l->upp);
    if (!showBodies_)
        pulseBodies_.reset();
    const size_t n = l->pieces();
    pulsePieces_.resize(n * ANIM_SEG_FLOATS);
    const double period = pulsePeriod_ > 0 ? pulsePeriod_ : 1.0;
    for (size_t k = 0; k < n; ++k) {
        float *o = &pulsePieces_[k * ANIM_SEG_FLOATS];
        o[0] = l->a[2 * k];
        o[1] = l->a[2 * k + 1];
        o[2] = l->b[2 * k];
        o[3] = l->b[2 * k + 1];
        int band = std::clamp(int(l->speed[k] / animTop_ * ANIM_BINS), 0, ANIM_BINS - 1);
        if (!std::isfinite(l->speed[k]))
            band = ANIM_BINS - 1;
        if (pulseBodies_) {
            const cplx m = l->ref + cplx(0.5 * (o[0] + o[2]), 0.5 * (o[1] + o[3]));
            if (pulseBodies_->contains(m))
                band = -1;                       // (inside a body: not drawn)
        }
        o[4] = float(band);
        o[5] = float(l->phase(k, period));
        o[6] = l->xLine.empty() ? -1.0f : l->xLine[size_t(l->line[k])];   // (which show: the levels drawn now)
        o[7] = l->speed[k];
    }
}

std::vector<double> PlotWidget::levelKey() const {
    const Rect r = view_.shown();
    return {r.x0, r.x1, r.y0, r.y1, data_.width(), data_.height(), double(sceneGeneration_), streamSettings_.density};
}

void PlotWidget::setLevelNow(const StreamFrame &f) {
    levelNow_.key = levelKey();
    levelNow_.valid = f.draw;
    LevelRule &r = levelNow_.rule;
    r.smin = f.sminPx;
    r.upp = f.upp;
    r.q = f.q;
    r.base = f.base;
    r.invN = float(1.0 / f.norm);
    r.floor = f.pulseFloor;
    r.shift0 = -(f.kN + int(f.base));
}

double PlotWidget::pulseSecondsPerPeriod() const {
    if (!(pulsePeriod_ > 0))
        return 0.0;
    const double ts = physics::timeScale(box(view_.shown()), pulseVTyp_, speedFactor(anim_.pulseSpeed));
    return ts > 0 ? pulsePeriod_ / ts : 0.0;
}

LevelRule PlotWidget::pulseRule() {
    if (!levelNow_.valid || levelNow_.key != levelKey())
        setLevelNow(prepareStream(elements_, images_, view_, shownStreamSettings()));
    LevelRule r = levelNow_.rule;
    r.on = levelNow_.valid && pulseLines_ && !pulseLines_->xLine.empty();
    if (pulseLines_)
        r.shift0 += pulseLines_->levelExp;
    return r;
}

// ------------------------------------------------------------------------------------------------ one frame
double PlotWidget::animDt() {
    if (!animClock_.isValid())
        animClock_.start();
    const double t = double(animClock_.nsecsElapsed()) * 1e-9;
    const double dt = animLast_ < 0 ? 0.0 : std::clamp(t - animLast_, 0.0, MAX_DT);
    animLast_ = t;
    return dt;
}

void PlotWidget::advanceAnimation(double dt) {
    stepAnimation(dt);
    int vx, vy, w, h;
    if (dataViewport(vx, vy, w, h))
        renderAnimationOnCpu(w, h);
}

void PlotWidget::stepAnimation(double dt) {
    // the time goes on (not while paused or frozen by a drag); Particles: the steps to draw this frame
    animSegs_.clear();
    animKeep_ = 1.0f;
    animEps_ = 0.0f;
    if (!animated())
        return;
    if (!(animView_ == view_.shown()))
        animViewChanged();
    if (paused_ || animFrozen() || exporting_)
        dt = 0.0;                                // (while exporting the export steps it: export/figure.cpp)
    if (animMode_ == AnimMode::Pulses) {
        const double ts = physics::timeScale(box(view_.shown()), pulseVTyp_, speedFactor(anim_.pulseSpeed));
        if (pulsePeriod_ > 0 && dt > 0)
            pulseClock_ = std::fmod(pulseClock_ + dt * ts / pulsePeriod_, 1e6);
        preparePulses();
        return;
    }
    // Particles: no particles in the bodies as drawn
    const Rect v = view_.shown();
    if (showBodies_ && bodies()) {
        const bool fits = particleBodies_ && particleBodies_->from == bodies() && particleBodies_->box.x0 <= v.x0 &&
                          particleBodies_->box.x1 >= v.x1 && particleBodies_->box.y0 <= v.y0 &&
                          particleBodies_->box.y1 >= v.y1 &&
                          std::abs(particleBodies_->upp / view_.unitsPerPixel() - 1.0) < 0.5;
        if (!fits) {
            const double W = v.width(), H = v.height();
            particleBodies_ = bodyRaster({v.x0 - W, v.x1 + W, v.y0 - H, v.y1 + H}, view_.unitsPerPixel());
            const std::shared_ptr<BodyRaster> r = particleBodies_;
            particles_.setExcluded(r ? std::function<bool(cplx)>([r](cplx z) { return r->contains(z); })
                                     : std::function<bool(cplx)>());
        }
    } else if (particleBodies_) {
        particleBodies_.reset();
        particles_.setExcluded({});
    }
    if (dt <= 0)
        return;
    particles_.step(dt, speedFactor(anim_.speed));
    const double tau = trailSeconds(anim_.trail);
    animKeep_ = tau > 0 ? trailKeep(dt, tau) : 0.0f;
    animEps_ = tau > 0 ? trailEps(dt) : 0.0f;
    int vx, vy, w, h;                            // (the picture: the data area's device pixels, as drawAnimation's)
    if (!dataViewport(vx, vy, w, h))
        return;
    particleSegments(animSegs_, w, h, devicePixelRatioF());
}

void PlotWidget::particleSegments(std::vector<float> &out, int w, int h, double pxScale) const {
    // each particle's step since the last frame as a short line (a dot without trails), in px of a w × h picture of
    // the view (pxScale: its px per logical px)
    const physics::Particles &p = particles_;
    const Rect v = view_.shown();
    const double sx = w / v.width(), sy = h / v.height();
    const bool trails = trailSeconds(anim_.trail) > 0;
    out.clear();
    out.reserve(p.pos.size() * ANIM_SEG_FLOATS);
    for (size_t i = 0; i < p.pos.size(); ++i) {
        const cplx a = trails ? p.prev[i] : p.pos[i], b = p.pos[i];
        const float ax = float((a.real() - v.x0) * sx), ay = float((a.imag() - v.y0) * sy);
        const float bx = float((b.real() - v.x0) * sx), by = float((b.imag() - v.y0) * sy);
        bool draw = !trails || !p.fresh[i];
        draw = draw && std::hypot(bx - ax, by - ay) <= MAX_STEP_PX * pxScale;
        const int band = draw ? std::clamp(int(p.speedOf[i] / animTop_ * ANIM_BINS), 0, ANIM_BINS - 1) : -1;
        out.insert(out.end(), {ax, ay, bx, by, float(band), 1.0f, -1.0f, 0.0f});
    }
}

void PlotWidget::drawAnimation() {
    // (in paintGL's native painting, after the streamlines: the picture over them, under the symbols)
    if (!animated() || !cardDraws())
        return;
    int vx, vy, vw, vh;
    if (!dataViewport(vx, vy, vw, vh))
        return;
    if (!animGl_) {
        animGl_ = std::make_unique<AnimRenderer>();
        QString error;
        if (!animGl_->init(error)) {
            errors::warning(QStringLiteral("animation on the graphics card not possible: ") + error.trimmed());
            animGl_.reset();
            return;
        }
    }
    const float dpr = float(devicePixelRatioF());
    if (animMode_ == AnimMode::Particles) {
        if (animClear_)
            animGl_->clearTrails();
        animClear_ = false;
        animGl_->trails(vw, vh, view_.shown(), animKeep_, animEps_);
        animGl_->particles(animSegs_, animPalette_, float(0.5 * LINE_PX) * dpr);
        animSegs_.clear();                       // (drawn once: a repaint without a step adds nothing)
        animKeep_ = 1.0f;
        animEps_ = 0.0f;
        animGl_->present(AnimRenderer::Kind::Trails, vx, vy, vw, vh, defaultFramebufferObject());
    } else {
        const PulseLines *l = pulseLines_.get();
        if (!l || pulsePieces_.empty())
            return;
        if (pulseUpload_)
            animGl_->setPieces(pulsePieces_);
        pulseUpload_ = false;
        const Rect v = view_.shown();
        PieceMap map;
        map.offX = float(v.x0 - l->ref.real());
        map.offY = float(v.y0 - l->ref.imag());
        map.scaleX = float(vw / v.width());
        map.scaleY = float(vh / v.height());
        animGl_->pulses(vw, vh, map, animPalette_, float(0.5 * PULSE_PX) * dpr, float(pulseClock_ - std::floor(pulseClock_)),
                        float(pulseLength(anim_.pulseLength)), pulseRule());
        animGl_->present(AnimRenderer::Kind::Pulses, vx, vy, vw, vh, defaultFramebufferObject(), maskTex_, maskPartX_,
                         maskPartY_);
    }
    glBindFramebuffer(GL_FRAMEBUFFER, defaultFramebufferObject());
}

void PlotWidget::renderAnimationOnCpu(int w, int h) {
    // the processor's picture of this frame: the same steps as drawAnimation (plot/anim_raster.h)
    if (!animated() || w < 2 || h < 2)
        return;
    const Rect v = view_.shown();
    const float dpr = float(double(w) / std::max(1.0, data_.width()));
    if (animMode_ == AnimMode::Particles) {
        std::swap(cpuAnim_, cpuAnimOld_);
        cpuAnim_.resize(w, h);
        float rx = 1, ry = 1, ox = 0, oy = 0;
        Rect shows = v;
        const bool same = !animClear_ && cpuAnimOld_.w == w && cpuAnimOld_.h == h && cpuAnimView_ == v;
        if (same) {
            cpuAnim_ = cpuAnimOld_;
            shows = cpuAnimView_;
            animFade(cpuAnim_, animKeep_, animEps_);
        } else if (!animClear_ && carryMap(cpuAnimView_, cpuAnimOld_.w, cpuAnimOld_.h, v, w, h, rx, ry, ox, oy, shows)) {
            animCarry(cpuAnim_, cpuAnimOld_, rx, ry, ox, oy);
            animFade(cpuAnim_, animKeep_, animEps_);
        } else {
            shows = v;
        }
        animClear_ = false;
        cpuAnimView_ = shows;
        animSegments(cpuAnim_, animSegs_, animPalette_, float(0.5 * LINE_PX) * dpr, PieceMap{}, false);
        animSegs_.clear();
        animKeep_ = 1.0f;
        animEps_ = 0.0f;
    } else {
        cpuAnim_.resize(w, h);
        const PulseLines *l = pulseLines_.get();
        if (!l || pulsePieces_.empty())
            return;
        PieceMap map;
        map.offX = float(v.x0 - l->ref.real());
        map.offY = float(v.y0 - l->ref.imag());
        map.scaleX = float(w / v.width());
        map.scaleY = float(h / v.height());
        animSegments(cpuAnim_, pulsePieces_, animPalette_, float(0.5 * PULSE_PX) * dpr, map, true,
                     float(pulseClock_ - std::floor(pulseClock_)), float(pulseLength(anim_.pulseLength)), pulseRule());
    }
}

void PlotWidget::drawAnimationOnCpu(QPainter &p, double dpr) {
    if (!animated())
        return;
    (void)dpr;
    int vx, vy, w, h;
    if (!dataViewport(vx, vy, w, h))
        return;
    renderAnimationOnCpu(w, h);
    if (!cpuAnim_.valid())
        return;
    QImage img(cpuAnim_.w, cpuAnim_.h, QImage::Format_RGBA8888_Premultiplied);
    for (int row = 0; row < cpuAnim_.h; ++row) {
        uchar *line = img.scanLine(cpuAnim_.h - 1 - row);
        const float *src = &cpuAnim_.px[size_t(row) * size_t(cpuAnim_.w) * 4];
        for (int x = 0; x < cpuAnim_.w * 4; ++x)
            line[x] = uchar(std::clamp(int(std::lround(src[x] * 255.0f)), 0, 255));
    }
    img.setDevicePixelRatio(dpr);
    p.drawImage(data_.topLeft(), img);
}

}  // namespace flowy::plot
