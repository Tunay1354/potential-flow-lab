// plot_warmup.cpp — PlotWidget's warm-up (V2-20): before the loading screen goes, the plot draws a few frames of
// every kind of drawing with a small scene of its own, in its own OpenGL context, so the graphics driver's first-use
// work (compiling the shaders for the states they are used in, making buffers and pictures of the window's size),
// the background threads and the fonts are ready before anybody pans. What these frames show is covered by the empty
// plot (coverWarmUp); the plot's own scene, layers and animation come back exactly.
#include "plot/plot_widget.h"

#include "app/errors.h"
#include "theme/theme.h"

#include <QElapsedTimer>
#include <QPainter>
#include <QTimer>

namespace flowy::plot {

namespace {

physics::Element make(physics::ElementType t, std::initializer_list<std::pair<const char *, double>> values) {
    physics::Element e = physics::Element::make(t);
    for (const auto &[k, v] : values)
        e.set(k, v);
    return e;
}

// a scene with every kind of term the shader has: a free stream, a doublet with a vortex (a lifting cylinder), a
// source and a wall below them (its images)
physics::Scene warmScene(const Rect &v) {
    using T = physics::ElementType;
    const double cx = v.cx(), cy = v.cy(), s = 0.12 * std::min(v.width(), v.height());
    return {make(T::Uniform, {{"V", 1.0}, {"alpha", 0.0}}),
            make(T::Doublet, {{"mu", s * s}, {"x0", cx}, {"y0", cy}, {"delta", 0.0}}),
            make(T::Vortex, {{"Gamma", -2.0 * s}, {"x0", cx}, {"y0", cy}}),
            make(T::Source, {{"m", s}, {"x0", cx - 2.5 * s}, {"y0", cy + 1.5 * s}}),
            make(T::Wall, {{"xw", cx}, {"yw", cy - 2.2 * s}, {"theta_w", 0.0}, {"side", 1}})};
}

constexpr int FRAMES_PER_STEP = 4;
constexpr double PULSE_WAIT_MS = 2500;      // the pulses' lines are worked out in the background (at most this)
constexpr double MAX_MS = 6000;
constexpr double MIN_MS = 1500;             // frames for at least this long (a laptop card speeds up under load)             // never longer than this (a very slow computer: it goes on anyway)

}  // namespace


void PlotWidget::warmUp() {
    if (warm_)
        return;
    warm_ = std::make_unique<WarmUp>();
    WarmUp &w = *warm_;
    w.clock.start();
    w.elements = elements_;
    w.streamlines = showStreamlines_;
    w.phi = showPhi_;
    w.stagnation = showStagnation_;
    w.map = map_;
    w.settings = streamSettings_;
    w.mode = animMode_;
    w.continuous = continuous_;
    continuous_ = true;                          // (frames one after another, as when the plot moves)
    update();
}

void PlotWidget::warmStep() {
    // called at the start of every frame while warming up: what this frame draws
    WarmUp &w = *warm_;
    const double t = double(w.clock.elapsed());
    auto next = [&] {
        ++w.step;
        w.frames = 0;
        w.stepStart = t;
    };
    if (t > MAX_MS && w.step < 5)
        w.step = 5;                              // (too slow: stop here)
    switch (w.step) {
    case 0: {                                    // streamlines, arrows, φ lines, |V| bands, stagnation points
        if (w.frames == 0) {
            setElements(warmScene(view_.shown()));
            showStreamlines_ = true;
            showPhi_ = true;
            showStagnation_ = true;
            StreamSettings st = streamSettings_;
            st.arrows = true;
            streamSettings_ = st;
            map_ = MapKind::Speed;
            refreshBands();
        }
        if (++w.frames > FRAMES_PER_STEP)
            next();
        break;
    }
    case 1:                                      // the Cp bands
        if (w.frames == 0) {
            map_ = MapKind::Cp;
            refreshBands();
        }
        if (++w.frames > FRAMES_PER_STEP)
            next();
        break;
    case 2:                                      // Particles (their steps on every core)
        if (w.frames == 0) {
            showPhi_ = false;
            map_ = MapKind::None;
            refreshBands();
            setAnimMode(AnimMode::Particles);
        }
        if (++w.frames > 2 * FRAMES_PER_STEP)
            next();
        break;
    case 3:                                      // Pulses (their lines in the background first)
        if (w.frames == 0 && animMode_ != AnimMode::Pulses)
            setAnimMode(AnimMode::Pulses);
        if (pulsesPending() && t - w.stepStart < PULSE_WAIT_MS)
            break;                               // (waiting: frames go on)
        if (++w.frames > 2 * FRAMES_PER_STEP && t >= MIN_MS)
            next();                              // (at least MIN_MS of frames: the card leaves its idle clocks)
        break;
    case 4:                                      // an export picture (its own pictures, read back) — outside
        if (!w.exportQueued) {                   // paintGL: it makes the context current itself
            w.exportQueued = true;
            QTimer::singleShot(0, this, [this] {
                if (!warm_)
                    return;
                (void)fieldPicture(1.0);
                warm_->exportDone = true;
                update();
            });
        }
        if (w.exportDone)
            next();
        break;
    default: {                                   // done: the plot's own state back
        const double ms = t;
        setAnimMode(w.mode);
        showStreamlines_ = w.streamlines;
        showPhi_ = w.phi;
        showStagnation_ = w.stagnation;
        streamSettings_ = w.settings;
        map_ = w.map;
        continuous_ = w.continuous;
        setElements(w.elements);
        refreshBands();
        warm_.reset();
        errors::info(QStringLiteral("warm-up: %1 ms").arg(ms, 0, 'f', 0));
        update();
        emit warmedUp(ms);
        break;
    }
    }
}

void PlotWidget::coverWarmUp(QPainter &p) {
    // what the warm-up draws is not the user's: the plot area shows the empty plot meanwhile
    p.save();
    p.fillRect(data_, theme_->color("plot_bg"));
    if (showGrid_)
        drawGridOnCpu(p);
    p.restore();
}

}  // namespace flowy::plot
