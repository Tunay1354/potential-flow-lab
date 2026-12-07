#include "plot/plot_widget.h"

#include "plot/anim_gl.h"
#include "plot/pulse_lines.h"
#include "plot/field_maps.h"
#include "plot/field_render.h"
#include "plot/frame_hud.h"
#include "plot/grid.h"
#include "plot/stream_field.h"
#include "plot/stream_gl.h"
#include "plot/ticks.h"
#include "plot/wall_geometry.h"
#include "theme/theme.h"

#include <QFile>
#include <QFontMetricsF>
#include <QOpenGLFramebufferObject>
#include <QMouseEvent>
#include <QOpenGLShaderProgram>
#include <QOpenGLTimerQuery>
#include <QOpenGLVertexArrayObject>
#include <QScreen>
#include <QTimer>
#include <QPainter>
#include <QPainterPath>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace flowy::plot {

using physics::cplx;
using physics::Element;
using physics::ElementType;

namespace {

bool buildProgram(QOpenGLShaderProgram &prog, const char *fragment, QString &error) {
    const bool ok = prog.addShaderFromSourceCode(QOpenGLShader::Vertex, shaderSource("fullscreen.vert"))
                    && prog.addShaderFromSourceCode(QOpenGLShader::Fragment, shaderSource(fragment)) && prog.link();
    if (!ok)
        error += QString::fromLatin1(fragment) + QStringLiteral(": ") + prog.log().trimmed() + QLatin1Char('\n');
    return ok;
}

constexpr int BANDS_SETTLE_MS = 120;      // the colour map's bands: worked out again this long after the view stops
constexpr double LEGEND_W = 92, LEGEND_H = 214, NOTE_W = 206, NOTE_H = 96;   // 1.x ColorLegend (the note: with its link)
constexpr double EDGE_ROOM_PX = 24.0;     // walls are cut this far outside the view (their ends never show)

// pyqtgraph's symbols (ScatterPlotItem.Symbols), unit size, centred
QPainterPath symbolPath(const QString &name) {
    QPainterPath p;
    if (name == QLatin1String("o")) {
        p.addEllipse(QRectF(-0.5, -0.5, 1, 1));
    } else if (name == QLatin1String("s")) {
        p.addRect(QRectF(-0.5, -0.5, 1, 1));
    } else if (name == QLatin1String("d")) {
        p.moveTo(0, -0.5);
        p.lineTo(-0.4, 0);
        p.lineTo(0, 0.5);
        p.lineTo(0.4, 0);
        p.closeSubpath();
    } else {                                                     // "+", and "x": the "+" turned by 45°
        const double c[][2] = {{-0.5, -0.1}, {-0.5, 0.1}, {-0.1, 0.1}, {-0.1, 0.5}, {0.1, 0.5}, {0.1, 0.1},
                               {0.5, 0.1},   {0.5, -0.1}, {0.1, -0.1}, {0.1, -0.5}, {-0.1, -0.5}, {-0.1, -0.1}};
        QPainterPath plus;
        plus.moveTo(c[0][0], c[0][1]);
        for (int k = 1; k < 12; ++k)
            plus.lineTo(c[k][0], c[k][1]);
        plus.closeSubpath();
        if (name == QLatin1String("+"))
            return plus;
        QTransform t;
        t.rotate(45);
        p = t.map(plus);
    }
    return p;
}

QString keyOf(ElementType t) {
    return QString::fromLatin1(physics::typeInfo(t).key);
}

}  // namespace

PlotWidget::PlotWidget(QWidget *parent) : QOpenGLWidget(parent) {
    qRegisterMetaType<flowy::GpuInfo>();
    QSurfaceFormat fmt = format();
    fmt.setSamples(4);                     // multisampling: smooth symbols, walls and text on the OpenGL surface
    setFormat(fmt);
    setMouseTracking(true);
    setFocusPolicy(Qt::StrongFocus);
    clock_.start();
    hud_ = new FrameHud(this);
    forcedScale_ = qEnvironmentVariableIsSet("FLOWY_RES_SCALE")
                       ? std::clamp(qEnvironmentVariable("FLOWY_RES_SCALE").toDouble(), 0.1, 1.0) : 0.0;
    stillTimer_ = new QTimer(this);                 // the plot stood still after lower-resolution frames: one sharp one
    stillTimer_->setSingleShot(true);
    stillTimer_->setInterval(RES_STILL_MS);
    connect(stillTimer_, &QTimer::timeout, this, [this] {
        sharpFrame_ = true;
        update();
    });
    pool_.setMaxThreadCount(1);                // (the stagnation points: one background job at a time)
    surfacePool_.setMaxThreadCount(1);         // (the body surfaces: one job at a time, V2-16)
    wallTimer_ = new QTimer(this);
    wallTimer_->setSingleShot(true);
    wallTimer_->setInterval(120);
    connect(wallTimer_, &QTimer::timeout, this, [this] { updateWalls(); });
    setAcceptDrops(true);                      // (an element type dragged from the palette)
    zoomTimer_ = new QTimer(this);             // (the smooth wheel)
    zoomTimer_->setTimerType(Qt::PreciseTimer);
    zoomTimer_->setInterval(4);
    connect(zoomTimer_, &QTimer::timeout, this, &PlotWidget::zoomTick);
    bandsTimer_ = new QTimer(this);
    bandsTimer_->setSingleShot(true);
    bandsTimer_->setInterval(BANDS_SETTLE_MS);
    connect(bandsTimer_, &QTimer::timeout, this, [this] {
        refreshBands();
        update();
    });
    pulsePool_.setMaxThreadCount(1);           // (the Pulses' lines: one job at a time, V2-17)
    connect(this, &QOpenGLWidget::frameSwapped, this, [this] {
        if (continuous_ || (animated() && !paused_ && !animFrozen()))
            update();                      // next frame as soon as this one is on screen
    });
}

PlotWidget::~PlotWidget() {
    makeCurrent();
    if (streams_)
        streams_->release();
    if (animGl_)
        animGl_->release();
    if (maskStreams_)
        maskStreams_->release();
    if (exportStreams_)
        exportStreams_->release();
    timer_.reset();
    vao_.reset();
    grid_.reset();
    doneCurrent();
}

double PlotWidget::now() const {
    return double(clock_.nsecsElapsed()) * 1e-9;
}

void PlotWidget::setHudVisible(bool on) {
    hudOn_ = on;
    hud_->setOn(on);
}

bool PlotWidget::hudVisible() const {
    return hudOn_;                             // (asked for; the card itself shows once the window does)
}

void PlotWidget::setContinuous(bool on) {
    continuous_ = on;
    if (on)
        update();
}

void PlotWidget::applyTheme(const Theme &theme) {
    theme_ = &theme;
    tickFont_ = makeFont("mono", fontSize("plot_label_size_pt") - 1);
    labelFont_ = makeFont("mono", fontSize("plot_label_size_pt"));
    hud_->applyTheme(theme);
    layoutAreas();
    refreshBands();                            // (the bands' colours)
    recolourSurfaces();
    animColours();
    pulseUpload_ = true;
    update();
}

// ------------------------------------------------------------------------------------------------ scene and view
void PlotWidget::setFrameLog(bool on) {
    logFrames_ = on;
    frameLog_.clear();
    pendingEvents_ = 0;
    pendingHandlerMs_ = 0;
}

QString PlotWidget::eventNames(quint32 e) {
    QStringList out;
    const std::pair<quint32, const char *> names[] = {{EvFeatures, "features"}, {EvBodies, "bodies"},
                                                      {EvDragFeatures, "drag features"}, {EvPulses, "pulse lines"},
                                                      {EvSurfaces, "surfaces"}, {EvBands, "bands"},
                                                      {EvScene, "scene"}, {EvResize, "resize"}};
    for (const auto &[bit, name] : names)
        if (e & bit)
            out << QLatin1String(name);
    return out.join(QStringLiteral(", "));
}

void PlotWidget::setElements(const physics::Scene &elements, bool keepFeatures) {
    noteEvent(EvScene);
    if (drag_ == Drag::Element) {              // (the scene changed under a drag, e.g. an undo: the drag ends)
        drag_ = Drag::None;
        dragPreview_.reset();
        emit dragFinished();
    }
    elements_ = elements;
    images_ = physics::buildImageSystem(elements_);   // (once per scene: the streamlines of every frame use it)
    sceneLimits_ = sceneZoomLimits(elements_);
    updateLimits();
    refreshBands();
    // the stagnation points belong to the old scene: gone until the new ones are worked out (keepFeatures: shown until
    // then — the scene after a drag is the last one dragged through)
    ++sceneGeneration_;
    staleLevels_ = keepFeatures && !levels_.empty();
    if (!staleLevels_) {
        levels_.clear();
        current_ = -1;
    }
    contextTried_ = false;
    hint_.reset();
    selected_.reset();
    selectedZ_.reset();
    requestFeatures();
    surfacesSceneChanged();
    animSceneChanged();
    update();
}

void PlotWidget::updateLimits(const Rect *include) {
    const auto [lo, hi] = widenedLimits(sceneLimits_, view_.shown(), include);
    view_.setLimits(lo, hi);
}

void PlotWidget::setView(const Rect &r) {
    updateLimits(&r);                      // (a view the program sets is never cut)
    view_.setTarget(r);
    atLimit_ = ZoomLimit::None;
    changed();
}

void PlotWidget::fitView() {
    setView(fitRange(elements_));
}

double PlotWidget::zoomVsFit() const {
    View fit = view_;
    fit.setTarget(fitRange(elements_));
    return fit.unitsPerPixel() / view_.unitsPerPixel();
}

void PlotWidget::changed() {
    update();
    requestFeatures();
    if (surfacesWanted())
        wallTimer_->start();                   // (the walls' wetted part over the view, when it settles)
    if (map_ != MapKind::None)
        bandsTimer_->start();
    emit viewChanged();
}

void PlotWidget::panByPixels(double dx, double dy) {
    view_.panPixels(dx, dy);
    changed();
}

bool PlotWidget::zoomAt(double k, QPointF widgetPos) {
    const double cx = view_.fromPx(widgetPos.x() - data_.left());
    const double cy = view_.fromPy(widgetPos.y() - data_.top());
    const bool moved = view_.zoomBy(k, cx, cy);
    userZoomed();
    if (moved)
        changed();
    return moved;
}

void PlotWidget::userZoomed() {
    const ZoomLimit side = zoomLimitSide(view_.shown(), sceneLimits_);
    if (side != ZoomLimit::None && side != atLimit_)        // (once per arrival, not at every wheel notch)
        emit zoomLimitReached(side == ZoomLimit::In);
    atLimit_ = side;
    updateLimits();
}

std::optional<QPointF> PlotWidget::cursorData() const {
    if (!mouse_ || !data_.contains(*mouse_))
        return std::nullopt;
    return QPointF(view_.fromPx(mouse_->x() - data_.left()), view_.fromPy(mouse_->y() - data_.top()));
}

cplx PlotWidget::dataAt(QPointF widgetPos) const {
    return {view_.fromPx(widgetPos.x() - data_.left()), view_.fromPy(widgetPos.y() - data_.top())};
}

QPointF PlotWidget::toWidget(cplx z) const {
    return {data_.left() + view_.toPx(z.real()), data_.top() + view_.toPy(z.imag())};
}

// ------------------------------------------------------------------------------------------------ layout
void PlotWidget::layoutAreas() {
    // pyqtgraph's PlotItem: left axis = label space + 5 + the "y" label, bottom axis = label space + 2 + "x" label
    // (a QGraphicsTextItem: the line plus a 4 px margin above and below, counted at 80 %); 1 px round the rest
    const double labelH = (std::ceil(QFontMetricsF(labelFont_).height()) + 8.0) * 0.8;
    const double left = std::round(1.0 + textWidth_ + 5.0 + labelH);
    const double bottom = std::round(textHeight_ + 2.0 + labelH + 1.0);
    data_ = QRectF(left, 1.0, std::max(10.0, width() - 1.0 - left), std::max(10.0, height() - bottom - 1.0));
    view_.setPixelSize(data_.width(), data_.height());
}

void PlotWidget::resizeEvent(QResizeEvent *e) {
    const EventTimer et(this, EvResize);   // (the frame log: the plot's pictures are made again for the new size)
    layoutAreas();
    QOpenGLWidget::resizeEvent(e);
    if (hud_->isVisible())
        hud_->refresh();
}

PlotWidget::AxisDraw PlotWidget::axisDraw(bool vertical) const {
    AxisDraw out;
    const Rect r = view_.shown();
    const double L = data_.left(), T = data_.top(), W = data_.width(), H = data_.height(), B = data_.bottom();
    const double length = (vertical ? H : W) + 2.0;          // (the axis line runs 1 px past both ends)
    const auto levels = vertical ? tickValues(r.y0, r.y1, length) : tickValues(r.x0, r.x1, length);
    const QFontMetricsF fm(tickFont_);
    std::vector<std::vector<std::optional<double>>> positions;
    for (size_t i = 0; i < levels.size(); ++i) {
        const double tickLength = 5.0 / (double(i) * 0.5 + 1.0);   // into the plot
        const int alpha = int(255.0 / double(i + 1));
        positions.emplace_back();
        for (double v : levels[i].values) {
            const double pos = vertical ? view_.toPy(v) : view_.toPx(v);
            if (!(pos >= 0.0 && pos <= (vertical ? H : W))) {
                positions.back().push_back(std::nullopt);
                continue;
            }
            positions.back().push_back(pos);
            if (vertical)
                out.ticks.push_back({QPointF(L, T + pos), QPointF(L + tickLength, T + pos), alpha});
            else
                out.ticks.push_back({QPointF(L + pos, B), QPointF(L + pos, B - tickLength), alpha});
        }
    }
    // the numbers: level by level while they are not too crowded (pyqtgraph's textFillLimits)
    const double leftW = L - 1.0, bottomH = height() - 1.0 - B;
    const QRectF bounds = vertical ? QRectF(L - leftW, T - 15.0, leftW + 5.0, H + 30.0)
                                   : QRectF(L, B - 5.0, W, bottomH + 5.0);
    std::vector<QRectF> textRects;
    double lastTextSize2 = 0.0;
    const std::pair<size_t, double> fillLimits[] = {{0, 0.8}, {2, 0.6}, {4, 0.4}, {6, 0.2}};
    for (size_t i = 0; i < levels.size() && i < 3; ++i) {
        const auto strings = tickStrings(levels[i].values, levels[i].spacing);
        if (strings.empty())
            continue;
        std::vector<std::optional<QRectF>> rects;
        for (size_t j = 0; j < strings.size(); ++j) {
            if (!positions[i][j]) {
                rects.push_back(std::nullopt);
                continue;
            }
            QRectF br = fm.boundingRect(QRectF(0, 0, 100, 100), Qt::AlignCenter, QString::fromStdString(strings[j]));
            br.setHeight(br.height() * 0.8);
            rects.push_back(br);
            textRects.push_back(br);
        }
        double textSize = 0.0, textSize2 = 0.0;
        for (const QRectF &tr : textRects) {
            textSize += vertical ? tr.height() : tr.width();
            textSize2 = std::max(textSize2, vertical ? tr.width() : tr.height());
        }
        if (i > 0) {
            const double ratio = textSize / length;
            bool finished = false;
            for (const auto &[nTexts, limit] : fillLimits)
                if (out.texts.size() >= nTexts && ratio >= limit) {
                    finished = true;
                    break;
                }
            if (finished)
                break;
        }
        lastTextSize2 = textSize2;
        for (size_t j = 0; j < strings.size(); ++j) {
            if (!rects[j])
                continue;
            const double x = *positions[i][j];
            const double w = rects[j]->width(), h = rects[j]->height();
            QRectF rect;
            int flags;
            if (vertical) {
                rect = QRectF(L - 5.0 - w, T + x - h / 2.0, w, h);
                flags = Qt::AlignRight | Qt::AlignVCenter;
            } else {
                rect = QRectF(L + x - w / 2.0, B + 2.0, w, h);
                flags = Qt::AlignHCenter | Qt::AlignTop;
            }
            if ((bounds & rect) != rect)
                continue;                                         // (would stick out of the axis)
            out.texts.push_back({rect, flags | Qt::TextDontClip, QString::fromStdString(strings[j])});
        }
    }
    out.textSize2 = lastTextSize2;
    return out;
}

// ------------------------------------------------------------------------------------------------ drawing
void PlotWidget::initializeGL() {
    initializeOpenGLFunctions();
    auto str = [this](GLenum e) {
        const GLubyte *s = glGetString(e);
        return s ? QString::fromLatin1(reinterpret_cast<const char *>(s)) : QString();
    };
    gpu_.vendor = str(GL_VENDOR);
    gpu_.renderer = str(GL_RENDERER);
    gpu_.version = str(GL_VERSION);
    grid_ = std::make_unique<QOpenGLShaderProgram>();
    gpu_.ok = buildProgram(*grid_, "grid.frag", gpu_.error);
    streams_ = std::make_unique<StreamRenderer>();
    gpu_.ok = streams_->init(gpu_.error) && gpu_.ok;
    timer_ = std::make_unique<QOpenGLTimerQuery>();           // (GPU time of the streamline pass)
    if (!timer_->create())
        timer_.reset();
    gpu_.error = gpu_.error.trimmed();
    vao_ = std::make_unique<QOpenGLVertexArrayObject>();
    vao_->create();
    emit gpuReady(gpu_);
}

void PlotWidget::paintGL() {
    const double t0 = now();
    if (beforeFrame_)
        beforeFrame_();
    if (!theme_)
        return;
    if (warm_)
        warmStep();                            // (V2-20: what the warm-up draws in this frame)
    prepareFrame();
    stepAnimation(animated() ? animDt() : 0.0);   // (V2-17: the particles move, the pulses' time goes on)
    {
        QPainter p(this);
        p.beginNativePainting();               // (raw OpenGL inside the painter: it restores its own state after)
        const qreal dpr = devicePixelRatioF();
        glViewport(0, 0, int(std::lround(width() * dpr)), int(std::lround(height() * dpr)));
        const QColor bg = theme_->color("plot_bg");
        glClearColor(float(bg.redF()), float(bg.greenF()), float(bg.blueF()), 1.0f);
        glClear(GL_COLOR_BUFFER_BIT);
        if (showGrid_)
            drawGrid();
        if (capture_ && !capture_->done)
            captureState();
        drawStreamlines();
        if (capture_ && !capture_->done)
            captureStreams();                  // (Help → Save a GPU report: gpu_report.cpp)
        drawAnimation();                       // (over the streamlines, under the symbols)
        p.endNativePainting();
        if (!cardDraws())
            drawOnCpu(p);                      // (the processor: the same layers, under the symbols)
        paintOverlay(p);
        drawLegend(p);
        if (warm_)
            coverWarmUp(p);                    // (V2-20: the warm-up's scene is never shown)
    }
    const double t1 = now();
    meter_.add(t0, t1);
    if (logFrames_) {
        FrameRecord r;
        r.t = t0;
        r.intervalMs = lastFrameStart_ > 0 ? 1000.0 * (t0 - lastFrameStart_) : 0.0;
        r.paintMs = 1000.0 * (t1 - t0);
        r.gpuMs = lastPassMs_;
        r.scale = lastScale_;
        r.handlerMs = pendingHandlerMs_;
        r.events = pendingEvents_;
        if (frameLog_.size() < 200000)
            frameLog_.push_back(r);
    }
    lastFrameStart_ = t0;
    pendingEvents_ = 0;
    pendingHandlerMs_ = 0;
}

void PlotWidget::prepareFrame() {
    // the axes first: a wider number than ever before widens the label space (only grows) → lay out again
    AxisDraw bottom = axisDraw(false), left = axisDraw(true);
    if (left.textSize2 > textWidth_ || bottom.textSize2 > textHeight_) {
        textWidth_ = std::max(textWidth_, std::ceil(left.textSize2));
        textHeight_ = std::max(textHeight_, std::ceil(bottom.textSize2));
        layoutAreas();
        bottom = axisDraw(false);
        left = axisDraw(true);
        if (hud_->isVisible())
            hud_->refresh();
    }
    axes_[0] = std::move(bottom);
    axes_[1] = std::move(left);
}

void PlotWidget::paintOverlay(QPainter &p) {
    if (!theme_)
        return;
    paintPlotContent(p);
    drawAxes(p, axes_[0], axes_[1]);
}

void PlotWidget::paintPlotContent(QPainter &p) {
    // everything on the plot area that QPainter draws (the symbols, lines, bodies, surfaces …), not the axes
    if (!theme_)
        return;
    if (axes_[0].ticks.empty() && axes_[1].ticks.empty())
        prepareFrame();
    const bool features = !(drag_ == Drag::Element && dragMode_ == DragMode::HideFeatures);   // (1.x)
    if (features) {
        drawDividing(p);
        drawBodies(p);                 // (1.x: over the streamlines and dividing lines, under the symbols)
    }
    drawSurfaces(p, false);            // (V2-16: the bodies' Cp under the symbols, the walls' over the wall lines)
    drawElements(p);
    drawSurfaces(p, true);
    drawSurfaceMarker(p);
    if (features)
        drawStagnation(p);
    drawGhost(p);
}

void PlotWidget::drawGrid() {
    if (!cardDraws())
        return;
    const qreal dpr = devicePixelRatioF();
    int vx, vy, vw, vh;
    if (!dataViewport(vx, vy, vw, vh))
        return;
    const GridSpec g = gridSpec(view_, width(), height());
    glViewport(vx, vy, vw, vh);
    glEnable(GL_BLEND);
    glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);                 // (premultiplied)
    grid_->bind();
    grid_->setUniformValue("u_origin", QVector2D(float(vx), float(vy)));
    grid_->setUniformValue("u_size", QVector2D(float(data_.width()), float(data_.height())));
    grid_->setUniformValue("u_dpr", float(dpr));
    const QColor c = theme_->color("plot_axis");
    grid_->setUniformValue("u_color", QVector3D(float(c.redF()), float(c.greenF()), float(c.blueF())));
    QVector2D first[2], step[2], alpha[2];
    for (int i = 0; i < 2; ++i) {
        first[i] = QVector2D(float(g[i][0].firstPx), float(g[i][1].firstPx));
        step[i] = QVector2D(float(g[i][0].stepPx), float(g[i][1].stepPx));
        alpha[i] = QVector2D(float(g[i][0].alpha), float(g[i][1].alpha));
    }
    grid_->setUniformValueArray("u_first", first, 2);
    grid_->setUniformValueArray("u_step", step, 2);
    grid_->setUniformValueArray("u_alpha", alpha, 2);
    {
        QOpenGLVertexArrayObject::Binder bind(vao_.get());
        glDrawArrays(GL_TRIANGLES, 0, 3);
    }
    grid_->release();
    glDisable(GL_BLEND);
}

bool PlotWidget::dataViewport(int &vx, int &vy, int &vw, int &vh) const {
    const qreal dpr = devicePixelRatioF();
    const int x0 = int(std::lround(data_.left() * dpr)), x1 = int(std::lround(data_.right() * dpr));
    const int yTop = int(std::lround(data_.top() * dpr)), yBottom = int(std::lround(data_.bottom() * dpr));
    const int hDev = int(std::lround(height() * dpr));
    vx = x0;
    vy = hDev - yBottom;                                       // (GL: y up from the bottom)
    vw = x1 - x0;
    vh = yBottom - yTop;
    return vw > 0 && vh > 0;
}

PlotWidget::GpuCheck PlotWidget::checkGpuAgainstCpu() {
    GpuCheck r;
    if (!gpu_.ok || !streams_) {
        r.note = QStringLiteral("no OpenGL 3.3 streamline renderer here");
        return r;
    }
    // the layers that are on (V2-07: φ lines and colour maps too), every pixel's colour against the CPU renderer
    const FieldFrame f = prepareField(elements_, images_, view_, shownStreamSettings(), fieldLayers(), bands_);
    const int W = view_.pixelWidth(), H = view_.pixelHeight();
    if (!f.any() || W <= 0 || H <= 0) {
        r.note = QStringLiteral("nothing drawn per pixel in this view");
        return r;
    }
    const FieldStyle style = fieldStyle();
    makeCurrent();                                 // (this window's context: whatever state Qt's drawing left in it)
    QOpenGLFramebufferObjectFormat ff;
    ff.setInternalTextureFormat(GL_RGBA32F);
    QOpenGLFramebufferObject fbo(W, H, ff);
    fbo.bind();
    glViewport(0, 0, W, H);
    glClearColor(0, 0, 0, 0);
    glClear(GL_COLOR_BUFFER_BIT);
    streams_->draw(f, style, 0, 0, float(W), float(H), 1.0f);
    std::vector<float> rgba(size_t(W) * H * 4);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_FLOAT, rgba.data());
    fbo.release();
    QOpenGLFramebufferObject::bindDefault();
    doneCurrent();
    const std::vector<float> cpu = renderField(f, style, W, H, float(W), float(H), 1.0f);
    double sum = 0.0;
    for (size_t k = 0; k < size_t(W) * H; ++k) {
        float d = 0;
        for (int c = 0; c < 4; ++c)
            d = std::max(d, std::abs(rgba[k * 4 + size_t(c)] - cpu[k * 4 + size_t(c)]));
        sum += d;
        r.differ += d > 0.25f ? 1 : 0;
    }
    r.ran = true;
    r.pixels = W * H;
    r.meanDiff = sum / r.pixels;
    update();
    return r;
}

StreamSettings PlotWidget::shownStreamSettings() const {
    StreamSettings st = streamSettings_;
    st.arrows = st.arrows && !animated();      // (animated: the particles / pulses show the direction, 1.x)
    return st;
}

FieldStyle PlotWidget::fieldStyle() const {
    FieldStyle s;
    if (!theme_)
        return s;
    auto rgb = [](const QColor &c) { return Rgbf{float(c.redF()), float(c.greenF()), float(c.blueF())}; };
    s.streamline = rgb(theme_->color("streamline"));
    s.equipotential = rgb(theme_->color("equipotential"));
    s.mapLine = rgb(theme_->color("plot_axis"));
    if (animated())                            // (the particles / pulses are the main thing then; 1.x ANIMATED_ALPHA)
        s.streamlineAlpha = animMode_ == AnimMode::Pulses ? 0.45f : 0.35f;
    return s;
}

namespace {
std::vector<Rgb> themeStops(const Theme &theme, const char *key) {   // "map_speed.0", "map_speed.1" …
    std::vector<Rgb> out;
    const QStringList keys = theme.keys();
    for (int i = 0;; ++i) {
        const QString k = QStringLiteral("%1.%2").arg(QLatin1String(key)).arg(i);
        if (!keys.contains(k))
            break;
        const QColor c = theme.color(k);
        out.push_back({c.red(), c.green(), c.blue()});
    }
    return out;
}
}  // namespace

void PlotWidget::refreshBands() {
    const EventTimer et(this, EvBands);
    bands_ = {};
    ++bandsGeneration_;
    if (map_ == MapKind::None || !theme_)
        return;
    const std::vector<Rgb> speed = themeStops(*theme_, "map_speed"), cp = themeStops(*theme_, "map_cp");
    if (speed.size() < 2 || cp.size() != 3)
        return;
    bands_ = plot::mapBands(map_, elements_, images_, view_, speed, {cp[0], cp[1], cp[2]}, cpRef_);
    ++bandsGeneration_;
}

void PlotWidget::setEquipotentialsShown(bool on) {
    showPhi_ = on;
    update();
}

void PlotWidget::setMap(MapKind kind) {
    map_ = kind;
    refreshBands();
    update();
}

void PlotWidget::drawStreamlines() {
    if (!cardDraws())
        return;
    int vx, vy, vw, vh;
    if (!dataViewport(vx, vy, vw, vh))
        return;
    // V2-17: while an animation runs, the per-pixel picture is kept and laid down again as long as nothing it is made
    // of changes (1.x cached its still items while animating): the frame time goes to the particles / pulses
    bool keep = false;
    if (animated() && !capture_) {
        const Rect r = view_.shown();
        const StreamSettings st = shownStreamSettings();
        std::vector<double> key{r.x0, r.x1, r.y0, r.y1, double(vw), double(vh), devicePixelRatioF(),
                                double(sceneGeneration_), st.density, st.lineWidth, double(st.arrows),
                                st.arrowDensity, double(showStreamlines_), double(showPhi_), double(int(map_)),
                                double(reinterpret_cast<quintptr>(theme_)), double(int(animMode_)),
                                cpRef_ ? *cpRef_ : -1.0};
        key.insert(key.end(), bands_.bands.edges.begin(), bands_.bands.edges.end());
        const float want = sharpFrame_ ? 1.0f : forcedScale_ > 0 ? float(forcedScale_) : float(resScale_);
        if (key == fieldKey_ && streams_->keptScale() >= want - 1e-6f &&
            streams_->drawKept(vx, vy, vw, vh, defaultFramebufferObject())) {
            sharpFrame_ = false;
            return;
        }
        fieldKey_ = std::move(key);
        keep = true;
    }
    const FieldFrame f = prepareField(elements_, images_, view_, shownStreamSettings(), fieldLayers(), bands_);
    setLevelNow(f.psi);
    maskTex_ = 0;
    if (!f.any()) {
        streams_->dropKept();
        return;
    }
    // dynamic resolution: the GPU time of the last measured streamline pass decides this frame's scale; a still
    // plot gets one sharp frame (stillTimer_)
    readStreamTimer();
    float scale = sharpFrame_ ? 1.0f : float(resScale_);
    if (forcedScale_ > 0)                                    // (FLOWY_RES_SCALE: a fixed scale, for checks)
        scale = float(forcedScale_);
    sharpFrame_ = false;
    lastScale_ = scale;
    if (scale < 1.0f)
        stillTimer_->start();
    const bool timing = timer_ && !timerBusy_;
    if (timing)
        timer_->begin();
    streams_->drawScaled(f, fieldStyle(), vx, vy, vw, vh, float(data_.width()), float(data_.height()),
                         float(devicePixelRatioF()), scale, defaultFramebufferObject(), keep);
    if (timing) {
        timer_->end();
        timerBusy_ = true;
        timerScale_ = scale;
    }
    if (animMode_ == AnimMode::Pulses && showStreamlines_ && f.psi.draw) {
        // V2-17a: the Pulses' mask — the lines drawn now, wider than a pulse (only where one is drawn may a pulse show)
        if (!maskStreams_) {
            maskStreams_ = std::make_unique<StreamRenderer>();
            QString error;
            if (!maskStreams_->init(error))
                maskStreams_.reset();
        }
        if (maskStreams_) {
            FieldFrame m = f;
            m.streamlines = true;
            m.phiLines = false;
            m.arrows = false;
            m.map = MapKind::None;
            m.psi.lineWidthPx = float(PULSE_MASK_PX);
            FieldStyle style;
            maskTex_ = maskStreams_->drawPicture(m, style, vw, vh, float(data_.width()), float(data_.height()),
                                                 float(devicePixelRatioF()), scale, maskPartX_, maskPartY_);
            glBindFramebuffer(GL_FRAMEBUFFER, defaultFramebufferObject());
        }
    }
}

void PlotWidget::readStreamTimer() {
    if (!timer_ || !timerBusy_ || !timer_->isResultAvailable())
        return;
    timerBusy_ = false;
    const double ms = double(timer_->waitForResult()) * 1e-6;
    lastPassMs_ = ms;
    // the budget: a share of one frame at the screen's rate (and never below 45 fps)
    const QScreen *s = screen();
    const double hz = std::max(45.0, s ? s->refreshRate() : 60.0);
    const double budget = RES_BUDGET_SHARE * 1000.0 / hz;
    const double full = ms / std::max(0.05, double(timerScale_) * timerScale_);   // (the cost goes with the pixels)
    double want = std::sqrt(budget / std::max(full, 1e-6));
    want = std::clamp(want, RES_MIN_SCALE, 1.0);
    // down at once, up slowly (no flicker between two sizes)
    resScale_ = want < resScale_ ? want : std::min(want, resScale_ * 1.08);
    resScale_ = std::round(resScale_ * 32.0) / 32.0;              // (steps of 1/32: a steady size between frames)
    if (resScale_ > 0.97)
        resScale_ = 1.0;
}

void PlotWidget::setStreamSettings(const StreamSettings &s) {
    streamSettings_ = s;
    requestPulses();                           // (other lines: other pulses)
    update();
}

void PlotWidget::setMarkersShown(bool on) {
    showMarkers_ = on;
    update();
}

void PlotWidget::setWallsShown(bool on) {
    showWalls_ = on;
    update();
}

void PlotWidget::setGridShown(bool on) {
    showGrid_ = on;
    update();
}

void PlotWidget::setStreamlinesShown(bool on) {
    showStreamlines_ = on;
    update();
}

void PlotWidget::drawElements(QPainter &p) {
    p.save();
    p.setClipRect(data_);
    p.setRenderHint(QPainter::Antialiasing, true);
    const double room = EDGE_ROOM_PX * view_.unitsPerPixel();
    Rect r = view_.shown();
    r.x0 -= room;
    r.x1 += room;
    r.y0 -= room;
    r.y1 += room;
    drawWalls(p, r);
    p.restore();
}

void PlotWidget::drawWalls(QPainter &p, const Rect &r) {
    std::vector<Element> walls, sectors;
    for (const Element &e : elements_) {
        if (!e.enabled)
            continue;
        if (e.type == ElementType::Wall)
            walls.push_back(e);
        else if (e.type == ElementType::Sector)
            sectors.push_back(e);
    }
    const bool light = !theme_->isDark();
    auto toPolygon = [this](const Polygon &poly) {
        QPolygonF out;
        for (const cplx &z : poly)
            out << toWidget(z);
        return out;
    };
    // 1) the solid region, shaded once
    auto shade = [&](ShadeMode mode, const Polygon &poly, const QColor &colour) {
        if (mode == ShadeMode::None)
            return;
        QPainterPath path;
        if (mode == ShadeMode::Cut) {                              // the region minus the fluid polygon
            path.setFillRule(Qt::OddEvenFill);
            path.addPolygon(toPolygon(rectPolygon(r)));
        }
        if (poly.size() >= 3)
            path.addPolygon(toPolygon(poly));
        else if (mode == ShadeMode::Fill)
            return;
        QColor fill = colour;
        fill.setAlpha(light ? 38 : 55);
        p.fillPath(path, fill);
    };
    if (!showWalls_) {
        walls.clear();
        sectors.clear();
    }
    if (!walls.empty())
        shade(ShadeMode::Cut, fluidPolygon(walls, r), theme_->color("el_wall"));
    for (const Element &s : sectors) {
        const SectorShading sh = sectorShading(s, r);
        shade(sh.mode, sh.polygon, theme_->color("el_sector"));
    }
    // 2) the selected element's glow, then the symbols (under the walls, as in 1.x)
    drawSelection(p, r);
    if (showMarkers_)
        drawMarkers(p);
    // 3) the lines: a wall where it borders the fluid, the sector sides; hatch marks on the solid side, a fixed
    //    number per view diagonal (1.x: 70), anchored on the wall itself so they move with it when panning
    const double spacing = std::hypot(view_.shown().width(), view_.shown().height()) / layoutValue("wall_hatch_count");
    auto line = [&](const Segment &seg, cplx fluidNormal, cplx anchor, const QColor &colour, bool hatch) {
        const auto [a, b] = seg;
        p.setPen(QPen(colour, layoutValue("wall_width")));
        p.drawLine(toWidget(a), toWidget(b));
        const double length = std::abs(b - a);
        if (!hatch || length <= 0 || !(spacing > 0))
            return;
        const cplx d = (b - a) / length;
        const double left = (std::conj(d) * fluidNormal).imag() > 0 ? 1.0 : -1.0;     // fluid on the left of d?
        const cplx tick = 0.6 * spacing * (-fluidNormal * std::exp(cplx(0, std::numbers::pi / 4 * left)));
        const double ta = ((a - anchor) * std::conj(d)).real(), tb = ((b - anchor) * std::conj(d)).real();
        const double k0 = std::ceil(std::min(ta, tb) / spacing - 0.5), k1 = std::floor(std::max(ta, tb) / spacing - 0.5);
        if (!(k1 >= k0) || k1 - k0 > 5000)
            return;
        QVector<QLineF> marks;
        for (double k = k0; k <= k1; k += 1.0) {
            const cplx base = anchor + (k + 0.5) * spacing * d;
            marks.push_back(QLineF(toWidget(base), toWidget(base + tick)));
        }
        p.setPen(QPen(colour, 1.2));
        p.drawLines(marks);
    };
    for (size_t i = 0; i < walls.size(); ++i) {
        std::vector<Element> others;
        for (size_t j = 0; j < walls.size(); ++j)
            if (j != i)
                others.push_back(walls[j]);
        if (auto seg = visibleWallSegment(walls[i], others, r))
            line(*seg, physics::wallNormal(walls[i]), physics::wallPoint(walls[i]), theme_->color("el_wall"), true);
    }
    for (const Element &s : sectors) {
        const bool plate = physics::sectorBetaDeg(s) >= 360.0 - 1e-9;
        for (const auto &[seg, normal] : sectorSides(s, r))
            line(seg, normal, s.z0(), theme_->color("el_sector"), !plate);
    }
}

void PlotWidget::drawMarkers(QPainter &p) {
    const QColor bg = theme_->color("plot_bg");
    for (const Element &e : elements_) {
        if (!e.enabled)
            continue;
        const auto pts = physics::markerPoints(e);
        if (pts.empty())
            continue;
        const QString key = keyOf(e.type);
        const MarkerStyle &style = markerStyle(key.toLatin1().constData());
        const bool sink = e.type == ElementType::Source && e.v[physics::P::S_M] < 0;
        const QString colourKey = sink ? QStringLiteral("el_sink") : QStringLiteral("el_") + key;
        const QColor colour = theme_->has(colourKey) ? theme_->color(colourKey) : theme_->color("plot_axis");
        const QPainterPath shape = symbolPath(QString::fromLatin1(style.symbol));
        if (style.filled) {
            p.setPen(QPen(bg, 1.5));
            p.setBrush(colour);
        } else {
            p.setPen(QPen(colour, 2.0));
            p.setBrush(Qt::NoBrush);
        }
        for (const cplx &z : pts) {
            const QPointF c = toWidget(z);
            if (!data_.adjusted(-style.size, -style.size, style.size, style.size).contains(c))
                continue;
            QTransform t;
            t.translate(c.x(), c.y());
            t.scale(style.size, style.size);
            p.drawPath(t.map(shape));
        }
    }
    p.setBrush(Qt::NoBrush);
}

void PlotWidget::drawAxes(QPainter &p, const AxisDraw &bottom, const AxisDraw &left) {
    const QColor ink = theme_->color("plot_axis");
    const double L = data_.left(), T = data_.top(), R = data_.right(), B = data_.bottom();
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    // (aliased 1 px lines are drawn on the pixel right of / below the coordinate: + 0.5 puts them on its centre)
    auto px = [](double v) { return v + 0.5; };
    p.setPen(QPen(ink, 1));
    p.drawLine(QPointF(px(L - 1), px(T - 1)), QPointF(px(L - 1), px(B + 1)));   // left axis line
    p.drawLine(QPointF(px(L - 1), px(B + 1)), QPointF(px(R + 1), px(B + 1)));   // bottom axis line
    for (const AxisDraw *axis : {&bottom, &left})
        for (const AxisTick &t : axis->ticks) {
            QColor c = ink;
            c.setAlpha(t.alpha);
            p.setPen(QPen(c, 1));
            p.drawLine(QPointF(px(std::floor(t.a.x())), px(std::floor(t.a.y()))),
                       QPointF(px(std::floor(t.b.x())), px(std::floor(t.b.y()))));
        }
    p.setPen(ink);
    p.setFont(tickFont_);
    for (const AxisDraw *axis : {&bottom, &left})
        for (const AxisText &t : axis->texts)
            p.drawText(t.rect, t.flags, t.text);
    // the axis names: "x" centred under the bottom axis, "y" turned by 90° at the left edge
    p.setFont(labelFont_);
    const QFontMetricsF lf(labelFont_);
    const double brH = std::ceil(lf.height()) + 8.0;
    const double bottomH = height() - 1.0 - B;
    const QString xs = QStringLiteral("x"), ys = QStringLiteral("y");
    const double brWx = lf.horizontalAdvance(xs) + 8.0, brWy = lf.horizontalAdvance(ys) + 8.0;
    const double lx = L + std::trunc(data_.width() / 2 - brWx / 2), ly = B + std::trunc(bottomH - brH + 5);
    p.drawText(QRectF(lx + 4, ly + 4, brWx - 8, brH - 8), Qt::AlignLeft | Qt::AlignTop | Qt::TextDontClip, xs);
    p.translate(1.0 - 5.0, T + std::trunc(data_.height() / 2 + brWy / 2));
    p.rotate(-90);
    p.drawText(QRectF(4, 4, brWy - 8, brH - 8), Qt::AlignLeft | Qt::AlignTop | Qt::TextDontClip, ys);
    p.restore();
}

// (the hand: mouse, wheel, drops — plot_editing.cpp)

void PlotWidget::leaveEvent(QEvent *e) {
    mouse_.reset();
    emit cursorMoved();
    QOpenGLWidget::leaveEvent(e);
}

void PlotWidget::drawOnCpu(QPainter &p) {
    // the processor draws (V2-20): the grid, the per-pixel layers (the shader's C++ twin, in threads; kept while
    // nothing they are made of changes) and the animation — what the graphics card draws, slower
    if (showGrid_)
        drawGridOnCpu(p);
    drawFieldOnCpu(p, devicePixelRatioF());
    drawAnimationOnCpu(p, devicePixelRatioF());
}

bool PlotWidget::CpuFieldKey::operator==(const CpuFieldKey &o) const {
    return x0 == o.x0 && x1 == o.x1 && y0 == o.y0 && y1 == o.y1 && w == o.w && h == o.h && dpr == o.dpr &&
           scene == o.scene && bands == o.bands && st.density == o.st.density && st.lineWidth == o.st.lineWidth &&
           st.arrows == o.st.arrows && st.arrowDensity == o.st.arrowDensity && layers.streamlines == o.layers.streamlines &&
           layers.equipotentials == o.layers.equipotentials && layers.map == o.layers.map && theme == o.theme &&
           alpha == o.alpha;
}

void PlotWidget::drawFieldOnCpu(QPainter &p, double dpr) {
    const int W = int(std::lround(data_.width() * dpr)), H = int(std::lround(data_.height() * dpr));
    if (W <= 0 || H <= 0)
        return;
    const FieldStyle style = fieldStyle();
    CpuFieldKey key;
    const Rect shown = view_.shown();
    key.x0 = shown.x0;
    key.x1 = shown.x1;
    key.y0 = shown.y0;
    key.y1 = shown.y1;
    key.w = data_.width();
    key.h = data_.height();
    key.dpr = dpr;
    key.scene = quint64(sceneGeneration_);
    key.bands = bandsGeneration_;
    key.st = shownStreamSettings();
    key.layers = fieldLayers();
    key.theme = theme_;
    key.alpha = style.streamlineAlpha;
    if (cpuField_.isNull() || !(key == cpuFieldKey_)) {
        cpuFieldKey_ = key;
        cpuField_ = QImage();
        const FieldFrame f = prepareField(elements_, images_, view_, key.st, key.layers, bands_);
        if (f.any()) {
            const std::vector<float> rgba = renderField(f, style, W, H, float(data_.width()), float(data_.height()),
                                                        float(dpr));
            QImage img(W, H, QImage::Format_RGBA8888_Premultiplied);
            for (int row = 0; row < H; ++row) {
                uchar *line = img.scanLine(H - 1 - row);
                const float *src = &rgba[size_t(row) * size_t(W) * 4];
                for (int x = 0; x < W * 4; ++x)
                    line[x] = uchar(std::clamp(int(std::lround(src[x] * 255.0f)), 0, 255));
            }
            img.setDevicePixelRatio(dpr);
            cpuField_ = img;
        } else {
            cpuField_ = QImage(1, 1, QImage::Format_RGBA8888_Premultiplied);   // (nothing to draw: remembered too)
            cpuField_.fill(Qt::transparent);
        }
    }
    if (cpuField_.width() > 1)
        p.drawImage(data_.topLeft(), cpuField_);
}

void PlotWidget::setDrawOnCard(bool on) {
    if (on == onCard_)
        return;
    onCard_ = on;
    cpuField_ = QImage();
    animClear_ = true;                           // (the trails start again in the other picture)
    update();
}

void PlotWidget::drawGridOnCpu(QPainter &p) {
    // (the grid shader's lines: 1 device px, the theme's axis colour, each level's opacity)
    const GridSpec g = gridSpec(view_, width(), height());
    const QColor c = theme_->color("plot_axis");
    p.save();
    p.setClipRect(data_);
    p.setRenderHint(QPainter::Antialiasing, true);    // (as the shader: a line between two pixels shares them)
    for (int level = 0; level < 2; ++level)
        for (int axis = 0; axis < 2; ++axis) {
            const GridAxis &a = g[size_t(level)][size_t(axis)];
            if (a.stepPx <= 0 || a.alpha <= 0)
                continue;
            QColor lc = c;
            lc.setAlphaF(float(a.alpha));
            p.setPen(QPen(lc, 0));
            const double extent = axis == 0 ? data_.width() : data_.height();
            for (double pos = a.firstPx; pos < extent; pos += a.stepPx) {
                if (axis == 0)
                    p.drawLine(QPointF(data_.left() + pos, data_.top()), QPointF(data_.left() + pos, data_.bottom()));
                else
                    p.drawLine(QPointF(data_.left(), data_.top() + pos), QPointF(data_.right(), data_.top() + pos));
            }
        }
    p.restore();
}

QImage PlotWidget::renderImage(double dpr) {
    if (!theme_)
        return {};
    prepareFrame();
    QImage img(int(std::lround(width() * dpr)), int(std::lround(height() * dpr)), QImage::Format_ARGB32_Premultiplied);
    img.setDevicePixelRatio(dpr);
    img.fill(theme_->color("plot_bg"));
    QPainter p(&img);
    if (showGrid_)
        drawGridOnCpu(p);
    drawFieldOnCpu(p, dpr);
    paintOverlay(p);
    drawLegend(p);
    return img;
}

namespace {
QString legendLabel(double v) {                // 1.x legend._label
    if (std::abs(v) < 1e-12)
        return QStringLiteral("0");
    QString s = std::abs(v) >= 1e-3 ? QString::asprintf("%.3g", v) : QString::asprintf("%.1e", v);
    return s.replace(QLatin1Char('-'), QChar(0x2212));
}
}  // namespace

void PlotWidget::drawLegend(QPainter &p) {
    noteCards_.clear();
    drawSurfaceLegend(p);                      // (top left; V2-16)
    if (map_ == MapKind::None && animated() && theme_ && int(animColours_.size()) == ANIM_BINS) {
        // the animation's speed colours (1.x: its own legend unless a colour map shows one there)
        std::vector<double> edges;
        for (int k = 0; k <= ANIM_BINS; ++k)
            edges.push_back(animTop_ * k / ANIM_BINS);
        drawBandCard(p, QRectF(data_.right() - 12 - LEGEND_W, data_.top() + 12, LEGEND_W, LEGEND_H),
                     QStringLiteral("|V|  [m/s]"), edges, animColours_);
        return;
    }
    if (map_ == MapKind::None || !theme_)
        return;
    if (bands_.noReference) {                  // Cp without V∞: a note instead of the bands (1.x set_note)
        drawNoteCard(p, QRectF(data_.right() - 12 - NOTE_W, data_.top() + 12, NOTE_W, NOTE_H), QStringLiteral("Cp"),
                     QStringLiteral("Cp = 1 − (V / V∞)² needs a reference speed. This scene has no uniform flow (V∞)."));
        return;
    }
    if (!bands_.valid())
        return;
    std::vector<QColor> colours;
    for (const Rgb &c : bands_.bands.colours)
        colours.emplace_back(c[0], c[1], c[2]);
    drawBandCard(p, QRectF(data_.right() - 12 - LEGEND_W, data_.top() + 12, LEGEND_W, LEGEND_H),
                 map_ == MapKind::Cp ? QStringLiteral("Cp") : QStringLiteral("|V|  [m/s]"), bands_.bands.edges, colours);
}

void PlotWidget::drawNoteCard(QPainter &p, const QRectF &card, const QString &title, const QString &text) {
    // 1.x ColorLegend.set_note: a card with a message and a clickable action (Set V_ref …)
    const QFont mono = makeFont("mono", fontSize("mono_size_pt") - 1.5);
    QFont body = makeFont("families", fontSize("size_pt") - 1.5);
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(QPen(theme_->color("accent"), 1));
    p.setBrush(theme_->color("panel_bg"));
    p.drawRect(card.adjusted(0.5, 0.5, -0.5, -0.5));
    p.setFont(mono);
    p.setPen(theme_->color("text"));
    p.drawText(QRectF(card.left() + 10, card.top() + 6, card.width() - 20, 16), Qt::AlignLeft | Qt::AlignVCenter,
               title);
    p.setFont(body);
    p.drawText(QRectF(card.left() + 10, card.top() + 24, card.width() - 20, card.height() - 46),
               Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap, text);
    body.setUnderline(true);
    body.setWeight(QFont::DemiBold);
    p.setFont(body);
    p.setPen(theme_->color("accent"));
    p.drawText(QRectF(card.left() + 10, card.bottom() - 22, card.width() - 20, 16), Qt::AlignLeft | Qt::AlignVCenter,
               QStringLiteral("Set V_ref in Computation  →"));
    p.restore();
    noteCards_.push_back(card);
}

void PlotWidget::drawBandCard(QPainter &p, const QRectF &card, const QString &title, const std::vector<double> &edges,
                              const std::vector<QColor> &colours) {
    // 1.x ColorLegend.set_bands: the bands (the highest value on top) with at most ~7 labels
    const QFont mono = makeFont("mono", fontSize("mono_size_pt") - 1.5);
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(QPen(theme_->color("border"), 1));
    p.setBrush(theme_->color("panel_bg"));
    p.drawRect(card.adjusted(0.5, 0.5, -0.5, -0.5));
    p.setFont(mono);
    p.setPen(theme_->color("text"));
    p.drawText(QRectF(card.left() + 8, card.top() + 5, card.width() - 12, 16), Qt::AlignLeft | Qt::AlignVCenter, title);
    const double top = card.top() + 26.0, bottom = card.bottom() - 10.0, x0 = card.left() + 10.0, bw = 14.0;
    const int n = int(colours.size());
    const double hb = (bottom - top) / std::max(n, 1);
    for (int k = 0; k < n; ++k) {
        const double y = bottom - (k + 1) * hb;
        p.fillRect(QRectF(x0, y, bw, hb + 0.5), colours[size_t(k)]);
    }
    p.setPen(QPen(theme_->color("border"), 1));
    p.setBrush(Qt::NoBrush);
    p.drawRect(QRectF(x0, top, bw, bottom - top));
    const int every = std::max(1, int(std::ceil((n + 1) / 7.0)));   // at most ~7 labels
    std::vector<int> shown;
    for (int k = 0; k < int(edges.size()); k += every)
        shown.push_back(k);
    if (!shown.empty() && shown.back() != int(edges.size()) - 1)
        shown.back() = int(edges.size()) - 1;  // always the top value, never two crowded
    p.setPen(theme_->color("text"));
    for (int k : shown) {
        const double y = bottom - k * hb;
        p.drawLine(QPointF(x0 + bw, y), QPointF(x0 + bw + 4, y));
        p.drawText(QRectF(x0 + bw + 7, y - 7, card.width() - 10 - bw - 9, 14), Qt::AlignLeft | Qt::AlignVCenter,
                   legendLabel(edges[size_t(k)]));
    }
    p.restore();
}

// ------------------------------------------------------------------------------------------------ stagnation points
// (V2-08; 1.x app/canvas/stagnation_layer.py + physics/streamlines/cache.py: the features of 3 × the view at the view's
// scale, searched again when the view leaves that region or is zoomed in 2.5 ×; the whole scene's once, as context)
namespace {
constexpr double FEATURES_ZOOM = 2.5;
constexpr int FEATURE_LEVELS = 8;               // kept besides the whole scene's (the newest)
constexpr double FALLBACK_SCALE = 64.0;         // a level drawn for a view down to 1/64 of its scale (Hermite curves)

physics::Box viewBox(const Rect &r) { return physics::Box{r.x0, r.x1, r.y0, r.y1}; }

QPainterPath stagnationSymbol() {               // a ring with a cross in it (⊗), unit size, centred
    QPainterPath path;
    path.addEllipse(QRectF(-0.5, -0.5, 1.0, 1.0));
    const double a = 0.5 / std::sqrt(2.0);
    path.moveTo(-a, -a);
    path.lineTo(a, a);
    path.moveTo(-a, a);
    path.lineTo(a, -a);
    return path;
}

QString fixed4(double x) {                      // 1.x f"{round(x, 4) + 0.0:.4f}" (no "−0.0000")
    const double r = std::round(x * 1e4) / 1e4 + 0.0;
    return QString::number(r == 0.0 ? 0.0 : r, 'f', 4);
}
}  // namespace

void PlotWidget::setStagnationShown(bool on) {
    showStagnation_ = on;
    if (!on) {
        selected_.reset();
        selectedZ_.reset();
    }
    update();
}

void PlotWidget::setAllDividingShown(bool on) {
    showAllDividing_ = on;
    update();
}

const physics::FlowFeatures &PlotWidget::features() const {
    static const physics::FlowFeatures none;
    return current_ >= 0 ? levels_[size_t(current_)].f : none;
}

void PlotWidget::selectStagnation(std::optional<int> index) {
    const physics::FlowFeatures &f = features();
    if (index && !(*index >= 0 && *index < int(f.points.size())))
        index.reset();
    selected_ = index;
    selectedZ_.reset();
    if (index)
        selectedZ_ = f.points[size_t(*index)].z;
    update();
}

namespace {
// the level fit for a view: its region holds the view and its scale is at most FEATURES_ZOOM × the view's (−1: none);
// of those, the one nearest the view's scale (then the newest)
template <class Levels>
int levelFor(const Levels &levels, const Rect &v) {
    const double size = std::max(v.width(), v.height());
    int best = -1;
    double bestK = INFINITY;
    for (size_t i = 0; i < levels.size(); ++i) {
        const auto &l = levels[i];
        if (!l.f.region.contains(viewBox(v)) || l.scale > FEATURES_ZOOM * size)
            continue;
        const double k = std::abs(std::log(l.scale / size));
        if (k < bestK - 1e-9 || (k <= bestK + 1e-9 && best >= 0 && l.serial > levels[size_t(best)].serial)) {
            bestK = k;
            best = int(i);
        }
    }
    return best;
}

bool samePoint(physics::cplx a, physics::cplx b) { return std::abs(a - b) <= 1e-9 * (1.0 + std::abs(b)); }
}  // namespace

bool PlotWidget::inRegion(const physics::Box &b, physics::cplx z) {
    return b.x0 <= z.real() && z.real() <= b.x1 && b.y0 <= z.imag() && z.imag() <= b.y1;
}

void PlotWidget::chooseLevel(int otherwise) {
    int now = levelFor(levels_, view_.shown());
    if (now < 0)                         // (none fits yet: the one before stays, as the newest result did in V2-08)
        now = otherwise;
    if (now == current_)
        return;
    current_ = now;
    // the selection stays on the same point (gone when this level does not have it)
    selected_.reset();
    if (selectedZ_ && current_ >= 0) {
        const auto &pts = levels_[size_t(current_)].f.points;
        for (size_t k = 0; k < pts.size(); ++k)
            if (samePoint(pts[k].z, *selectedZ_))
                selected_ = int(k);
    }
    if (!selected_ && current_ >= 0)
        selectedZ_.reset();
}

void PlotWidget::addLevel(FeatureLevel level) {
    level.serial = ++levelSerial_;
    levels_.push_back(std::move(level));
    // the oldest go first (never the whole scene's)
    while (true) {
        int plain = 0, oldest = -1;
        for (size_t i = 0; i < levels_.size(); ++i)
            if (!levels_[i].context) {
                ++plain;
                if (oldest < 0 || levels_[i].serial < levels_[size_t(oldest)].serial)
                    oldest = int(i);
            }
        if (plain <= FEATURE_LEVELS)
            break;
        levels_.erase(levels_.begin() + oldest);
    }
    current_ = -1;                       // (indices moved: chosen again; the selection follows its point)
    chooseLevel(int(levels_.size()) - 1);
}

bool PlotWidget::featuresStale() const {
    if (elements_.empty())
        return false;
    return !contextTried_ || levelFor(levels_, view_.shown()) < 0;
}

namespace {
// the flow's direction at every point of the lines: drawn as cubic curves through them (smooth at any zoom)
std::vector<std::vector<physics::cplx>> lineTangents(const physics::Scene &scene,
                                                     const std::vector<std::vector<physics::cplx>> &lines) {
    const physics::ImageSystem sys = physics::buildImageSystem(physics::activeElements(scene));
    std::vector<std::vector<physics::cplx>> out;
    for (const std::vector<physics::cplx> &ln : lines) {
        std::vector<physics::cplx> t(ln.size());
        for (size_t k = 0; k < ln.size(); ++k) {
            const physics::cplx u = std::conj(physics::complexVelocity(sys, ln[k]));
            const double a = std::abs(u);
            if (std::isfinite(a) && a > 0)
                t[k] = u / a;
        }
        out.push_back(std::move(t));
    }
    return out;
}

// the Solid bodies of a level's region: about one cell per pixel of its view (BODY_MAX_CELLS at most)
std::shared_ptr<const BodyShapes> bodiesOf(const physics::Scene &scene, const physics::FlowFeatures &f, double upp,
                                           const physics::BodyMap *hint) {
    const physics::Box &r = f.region;
    const double cols = r.width() / upp, rows = r.height() / upp;
    const double k = std::sqrt(std::max(1.0, cols * rows / double(BODY_MAX_CELLS)));
    const int C = std::max(8, int(std::lround(cols / k))), R = std::max(8, int(std::lround(rows / k)));
    return std::make_shared<const BodyShapes>(makeBodyShapes(scene, f, r, R, C, hint));
}
}  // namespace

int PlotWidget::bodiesMissing() const {
    if (!showBodies_ || elements_.empty())
        return -1;
    if (current_ >= 0 && !levels_[size_t(current_)].bodies)
        return current_;
    for (size_t i = 0; i < levels_.size(); ++i)
        if (levels_[i].context && !levels_[i].bodies)
            return int(i);
    return -1;
}

const BodyShapes *PlotWidget::bodies() const {
    return current_ >= 0 ? levels_[size_t(current_)].bodies.get() : nullptr;
}

void PlotWidget::setBodiesShown(bool on) {
    showBodies_ = on;
    requestFeatures();
    update();
}

void PlotWidget::requestFeatures() {
    if (drag_ == Drag::Element) {              // (while an element is dragged: the drag's own, quicker job)
        if (dragMode_ == DragMode::Live)
            requestDragFeatures();
        return;
    }
    if (!staleLevels_)
        chooseLevel(current_);
    if (computing_)
        return;
    const int generation = sceneGeneration_;
    const physics::Scene scene = elements_;
    // the whole scene's features: for the bodies' hint (1.x scene_map) when there is none yet
    std::optional<physics::FlowFeatures> hintSource;
    if (showBodies_ && !hint_)
        for (const FeatureLevel &l : levels_)
            if (l.context)
                hintSource = l.f;
    if (!featuresStale()) {
        // the bodies of a level that has none yet (the layer was switched on): the view's first
        const int idx = bodiesMissing();
        if (idx < 0)
            return;
        computing_ = true;
        const physics::FlowFeatures f = levels_[size_t(idx)].f;
        const double upp = levels_[size_t(idx)].upp;
        const long serial = levels_[size_t(idx)].serial;
        const bool isContext = levels_[size_t(idx)].context;
        std::shared_ptr<const physics::BodyMap> hint = hint_;
        pool_.start([this, scene, f, upp, serial, generation, hint, hintSource, isContext]() mutable {
            if (!hint) {
                const auto made = physics::sceneMap(scene, isContext ? f : hintSource.value_or(physics::FlowFeatures{}));
                if (made)
                    hint = std::make_shared<const physics::BodyMap>(*made);
            }
            auto shapes = bodiesOf(scene, f, upp, hint.get());
            QMetaObject::invokeMethod(
                this,
                [this, shapes, serial, generation, hint]() {
                    const EventTimer et(this, EvBodies);
                    computing_ = false;
                    if (generation == sceneGeneration_) {
                        if (!hint_)
                            hint_ = hint;
                        for (FeatureLevel &l : levels_)
                            if (l.serial == serial)
                                l.bodies = shapes;
                        update();
                    }
                    requestFeatures();
                },
                Qt::QueuedConnection);
        });
        return;
    }
    // the whole scene: 3 × the Fit view at its scale, and every body (they reach beyond any view) — worked out first,
    // once per scene; then the view's, which takes from it the dividing streamlines of the points outside its region
    View fit = view_;
    fit.setTarget(fitRange(elements_));
    const Rect fr = fit.shown();
    const physics::Box fitBox{fr.x0 - fr.width(), fr.x1 + fr.width(), fr.y0 - fr.height(), fr.y1 + fr.height()};
    const physics::Box ctxBox = physics::boxUnion(fitBox, physics::bodiesBox(physics::activeElements(elements_)));
    const bool makeContext = !contextTried_;
    physics::Box region = ctxBox;
    double scale = std::max({fr.width(), fr.height(), ctxBox.size() / 3.0});
    double upp = scale / std::max(fr.width(), fr.height()) * fit.unitsPerPixel();
    std::optional<physics::FlowFeatures> context;
    if (!makeContext) {
        const Rect v = view_.shown();
        const double W = v.width(), H = v.height();
        region = physics::Box{v.x0 - W, v.x1 + W, v.y0 - H, v.y1 + H};
        scale = std::max(W, H);
        upp = view_.unitsPerPixel();
        if (!region.contains(ctxBox))
            for (const FeatureLevel &l : levels_)
                if (l.context)
                    context = l.f;
    }
    computing_ = true;
    const bool bodies = showBodies_;
    std::shared_ptr<const physics::BodyMap> hint = hint_;
    pool_.start([this, scene, region, scale, upp, generation, context, makeContext, bodies, hint,
                 hintSource]() mutable {
        FeatureLevel level;
        level.f = makeContext ? physics::flowFeatures(scene, region, true, scale)
                              : physics::featuresWithContext(scene, region, scale, context);
        level.scale = scale;
        level.upp = upp;
        level.context = makeContext;
        level.tangents = lineTangents(scene, level.f.dividing);
        if (bodies) {
            if (!hint) {
                const auto made = physics::sceneMap(scene, makeContext ? level.f
                                                                       : hintSource.value_or(physics::FlowFeatures{}));
                if (made)
                    hint = std::make_shared<const physics::BodyMap>(*made);
            }
            level.bodies = bodiesOf(scene, level.f, upp, hint.get());
        }
        QMetaObject::invokeMethod(
            this,
            [this, level = std::move(level), generation, makeContext, hint]() mutable {
                const EventTimer et(this, EvFeatures);
                computing_ = false;
                if (generation != sceneGeneration_) {          // (the scene changed meanwhile: not this one's)
                    requestFeatures();
                    return;
                }
                if (makeContext)
                    contextTried_ = true;
                if (!hint_)
                    hint_ = hint;
                if (staleLevels_) {                            // the first of the new scene replaces the old ones
                    levels_.clear();
                    current_ = -1;
                    staleLevels_ = false;
                }
                addLevel(std::move(level));
                update();
                requestFeatures();                             // (the view may have moved on meanwhile)
            },
            Qt::QueuedConnection);
    });
}

void PlotWidget::requestDragFeatures() {
    // while an element is dragged (V2-14, "live"): only the view's region (3 × the view, no scene context) and the
    // bodies on half as many cells — every result shown at once, then the next scene the drag has reached
    if (computing_ || dragMode_ != DragMode::Live)
        return;
    computing_ = true;
    const int generation = sceneGeneration_;
    const physics::Scene scene = elements_;
    const Rect v = view_.shown();
    const double W = v.width(), H = v.height();
    const physics::Box region{v.x0 - W, v.x1 + W, v.y0 - H, v.y1 + H};
    const double scale = std::max(W, H), upp = 2.0 * view_.unitsPerPixel();
    const bool bodies = showBodies_;
    dragJobClock_.start();
    pool_.start([this, scene, region, scale, upp, generation, bodies]() {
        FeatureLevel level;
        level.f = physics::featuresWithContext(scene, region, scale, std::nullopt);
        level.scale = scale;
        level.upp = upp;
        level.tangents = lineTangents(scene, level.f.dividing);
        if (bodies)
            level.bodies = bodiesOf(scene, level.f, upp, nullptr);
        QMetaObject::invokeMethod(
            this,
            [this, level = std::move(level), generation]() mutable {
                const EventTimer et(this, EvDragFeatures);
                computing_ = false;
                const double ms = double(dragJobClock_.nsecsElapsed()) / 1e6;
                if (drag_ == Drag::Element && dragMode_ == DragMode::Live && generation > shownDragGeneration_) {
                    levels_.clear();                           // (the drag's newest: the only one shown)
                    current_ = -1;
                    addLevel(std::move(level));
                    shownDragGeneration_ = generation;
                    DragStats &st = dragStats_;
                    st.featureMsMean = (st.featureMsMean * st.featureUpdates + ms) / (st.featureUpdates + 1);
                    st.featureMsMax = std::max(st.featureMsMax, ms);
                    ++st.featureUpdates;
                    update();
                }
                if (drag_ == Drag::Element) {
                    if (generation != sceneGeneration_)
                        requestDragFeatures();                 // (the element has moved on meanwhile)
                } else {
                    requestFeatures();
                }
            },
            Qt::QueuedConnection);
    });
}

std::optional<int> PlotWidget::pickStagnation(QPointF pos) const {
    if (!showStagnation_)
        return std::nullopt;
    const double r = layoutValue("pick_radius_px");
    std::optional<int> best;
    double bestD = r;
    const physics::FlowFeatures &f = features();
    for (size_t k = 0; k < f.points.size(); ++k) {
        const physics::StagnationPoint &p = f.points[k];
        if (p.kind == physics::StagnationKind::Vertex)
            continue;
        const QPointF q = toWidget(p.z);
        const double d = std::hypot(q.x() - pos.x(), q.y() - pos.y());
        if (d <= bestD) {
            bestD = d;
            best = int(k);
        }
    }
    return best;
}

std::vector<int> PlotWidget::drawOrder() const {
    // the view's level first (at rest it holds the whole view: drawn alone, as always); then, where it does not reach
    // (a fast pan / zoom out: its new one is still being worked out), the others, the finest first
    const Rect v = view_.shown();
    const double size = std::max(v.width(), v.height());
    std::vector<int> rest;
    for (size_t i = 0; i < levels_.size(); ++i)
        if (int(i) != current_ && levels_[i].scale <= FALLBACK_SCALE * size)
            rest.push_back(int(i));
    std::sort(rest.begin(), rest.end(), [this](int a, int b) {
        const FeatureLevel &la = levels_[size_t(a)], &lb = levels_[size_t(b)];
        return la.scale != lb.scale ? la.scale < lb.scale : la.serial > lb.serial;
    });
    std::vector<int> order;
    if (current_ >= 0)
        order.push_back(current_);
    order.insert(order.end(), rest.begin(), rest.end());
    return order;
}

namespace {
// cubic pieces through the traced points with the flow's own direction at them (a line traced for a coarser view stays
// smooth when zoomed in); pieces whose box misses `near` are left out (no huge pixel coordinates)
template <class ToWidget>
void addCurve(QPainterPath &path, const std::vector<physics::cplx> &ln, const std::vector<physics::cplx> &tan,
              const physics::Box &near, ToWidget toW) {
    using physics::cplx;
    bool penDown = false;
    for (size_t k = 0; k + 1 < ln.size(); ++k) {
        const cplx a = ln[k], b = ln[k + 1], c = b - a;
        const double len = std::abs(c);
        if (!(len > 0))
            continue;
        auto along = [&](size_t j) {
            cplx t = j < tan.size() ? tan[j] : cplx(0, 0);
            double cosA = (t * std::conj(c)).real() / len;
            if (cosA < 0) {
                t = -t;
                cosA = -cosA;
            }
            return cosA > 0.5 ? t : c / len;                  // (no direction, or far from the chord's: straight)
        };
        const cplx c1 = a + along(k) * (len / 3.0), c2 = b - along(k + 1) * (len / 3.0);
        const double x0 = std::min({a.real(), b.real(), c1.real(), c2.real()});
        const double x1 = std::max({a.real(), b.real(), c1.real(), c2.real()});
        const double y0 = std::min({a.imag(), b.imag(), c1.imag(), c2.imag()});
        const double y1 = std::max({a.imag(), b.imag(), c1.imag(), c2.imag()});
        if (x1 < near.x0 || x0 > near.x1 || y1 < near.y0 || y0 > near.y1) {
            penDown = false;
            continue;
        }
        if (!penDown)
            path.moveTo(toW(a));
        path.cubicTo(toW(c1), toW(c2), toW(b));
        penDown = true;
    }
}
}  // namespace

std::vector<std::pair<int, QPainterPath>> PlotWidget::levelClips(
    const std::function<bool(const FeatureLevel &)> &use) const {
    const Rect v = view_.shown();
    const double mx = 0.05 * v.width(), my = 0.05 * v.height();
    const physics::Box near{v.x0 - mx, v.x1 + mx, v.y0 - my, v.y1 + my};
    std::vector<std::pair<int, QPainterPath>> out;
    QPainterPath covered, plotArea;
    plotArea.addRect(data_);
    for (int li : drawOrder()) {
        const FeatureLevel &l = levels_[size_t(li)];
        if (!use(l))
            continue;
        const physics::Box r{std::max(l.f.region.x0, near.x0), std::min(l.f.region.x1, near.x1),
                             std::max(l.f.region.y0, near.y0), std::min(l.f.region.y1, near.y1)};
        if (!(r.x0 < r.x1 && r.y0 < r.y1))
            continue;
        QPainterPath area;
        area.addRect(QRectF(toWidget({r.x0, r.y1}), toWidget({r.x1, r.y0})).normalized());
        QPainterPath clip = area.subtracted(covered).intersected(plotArea);
        covered = covered.united(area);
        if (!clip.isEmpty())
            out.push_back({li, std::move(clip)});
    }
    return out;
}

void PlotWidget::drawDividing(QPainter &p) {
    if (levels_.empty())
        return;
    const Rect v = view_.shown();
    const double mx = 0.05 * v.width(), my = 0.05 * v.height();
    const physics::Box near{v.x0 - mx, v.x1 + mx, v.y0 - my, v.y1 + my};
    auto toW = [this](physics::cplx z) { return toWidget(z); };
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(theme_->color("dividing_streamline"), layoutValue("dividing_streamline_width"), Qt::SolidLine,
                  Qt::RoundCap, Qt::RoundJoin));
    p.setBrush(Qt::NoBrush);
    for (const auto &[li, clip] : levelClips([](const FeatureLevel &) { return true; })) {
        const FeatureLevel &l = levels_[size_t(li)];
        QPainterPath path;
        for (size_t i = 0; i < l.f.dividing.size(); ++i) {
            const physics::StagnationPoint &owner = l.f.points[size_t(l.f.owners[i])];
            // the vertex of a sector flow is not marked: its dividing lines are the walls themselves (1.x)
            if (owner.kind == physics::StagnationKind::Vertex)
                continue;
            if (!showAllDividing_
                && !(showStagnation_ && selectedZ_
                     && std::abs(owner.z - *selectedZ_) <= std::max(1e-9 * (1.0 + std::abs(*selectedZ_)), 1e-4 * l.scale)))
                continue;
            addCurve(path, l.f.dividing[i], l.tangents[i], near, toW);
        }
        if (path.isEmpty())
            continue;
        p.setClipPath(clip);
        p.drawPath(path);
    }
    p.restore();
}

// V2-10: the Solid bodies (1.x body_layer): the inside filled and hatched, the edge along the surfaces; each level's
// shapes where it is drawn (the view's, then the others where it does not reach yet)
void PlotWidget::drawBodies(QPainter &p) {
    if (!showBodies_ || levels_.empty())
        return;
    const Rect v = view_.shown();
    const double mx = 0.05 * v.width(), my = 0.05 * v.height();
    const physics::Box near{v.x0 - mx, v.x1 + mx, v.y0 - my, v.y1 + my};
    auto toW = [this](physics::cplx z) { return toWidget(z); };
    const QColor body = theme_->color("body_fill"), edge = theme_->color("body_edge");
    auto mixed = [&](int a, int b) { return int(std::nearbyint(a + (b - a) * BODY_HATCH_ALPHA)); };
    const QColor hatch(mixed(body.red(), edge.red()), mixed(body.green(), edge.green()), mixed(body.blue(), edge.blue()));
    p.save();
    p.setRenderHint(QPainter::Antialiasing, true);
    for (const auto &[li, clip] : levelClips([](const FeatureLevel &l) { return bool(l.bodies); })) {
        const BodyShapes &b = *levels_[size_t(li)].bodies;
        if (b.count == 0)
            continue;
        p.setClipPath(clip);
        QPainterPath fill;
        fill.setFillRule(Qt::OddEvenFill);
        for (const std::vector<physics::cplx> &loop : b.fill) {
            fill.moveTo(toW(loop[0]));
            for (size_t k = 1; k < loop.size(); ++k)
                fill.lineTo(toW(loop[k]));
            fill.closeSubpath();
        }
        p.setPen(Qt::NoPen);
        p.setBrush(body);
        p.drawPath(fill);
        p.setBrush(QBrush(hatch, Qt::BDiagPattern));
        p.drawPath(fill);
        QPainterPath outline;
        for (size_t i = 0; i < b.edge.size(); ++i)
            addCurve(outline, b.edge[i], b.edgeTangents[i], near, toW);
        p.setPen(QPen(edge, BODY_EDGE_PX, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        p.setBrush(Qt::NoBrush);
        p.drawPath(outline);
    }
    p.restore();
}

void PlotWidget::drawStagnation(QPainter &p) {
    if (!showStagnation_ || levels_.empty())
        return;
    p.save();
    p.setClipRect(data_);
    p.setRenderHint(QPainter::Antialiasing, true);
    const MarkerStyle &style = markerStyle("stagnation");
    const double size = style.size;
    const QColor ink = theme_->color("stagnation");
    const physics::FlowFeatures &f = features();
    // the glow of the selected point: a few wide, semi-transparent dots under it (1.x glow_dots)
    if (selected_) {
        const QPointF c = toWidget(f.points[size_t(*selected_)].z);
        p.setPen(Qt::NoPen);
        for (int i = 0;; ++i) {
            const QString k0 = QStringLiteral("selection_glow.%1.0").arg(i);
            if (!hasLayoutValue(k0.toLatin1().constData()))
                break;
            const double extra = layoutValue(k0.toLatin1().constData());
            const double alpha = layoutValue(QStringLiteral("selection_glow.%1.1").arg(i).toLatin1().constData());
            QColor g = ink;
            g.setAlpha(int(alpha));
            p.setBrush(g);
            const double d = size + extra;
            p.drawEllipse(c, 0.5 * d, 0.5 * d);
        }
    }
    const QPainterPath shape = stagnationSymbol();
    p.setPen(QPen(ink, 2.0));
    p.setBrush(theme_->color("plot_bg"));
    // each level's points inside its region, where no level before it (drawOrder) reaches
    std::vector<physics::Box> before;
    for (int li : drawOrder()) {
        const FeatureLevel &l = levels_[size_t(li)];
        for (const physics::StagnationPoint &pt : l.f.points) {
            if (pt.kind == physics::StagnationKind::Vertex || !inRegion(l.f.region, pt.z))
                continue;
            if (std::any_of(before.begin(), before.end(), [&](const physics::Box &b) { return inRegion(b, pt.z); }))
                continue;
            const QPointF c = toWidget(pt.z);
            if (!data_.adjusted(-size, -size, size, size).contains(c))
                continue;
            QTransform t;
            t.translate(c.x(), c.y());
            t.scale(size, size);
            p.drawPath(t.map(shape));
        }
        before.push_back(l.f.region);
    }
    p.restore();
    // the selected point's box: "Stagnation point (where)", x, y — up-right of it, or up-left when the nearest element
    // symbol lies to its right (not over the body)
    if (!selected_)
        return;
    const physics::StagnationPoint &sp = f.points[size_t(*selected_)];
    const QPointF c = toWidget(sp.z);
    if (!data_.contains(c))
        return;
    bool left = false;
    double nearest = INFINITY;
    for (const Element &e : elements_)
        if (e.enabled)
            for (const cplx &m : physics::markerPoints(e))
                if (std::abs(m - sp.z) < nearest) {
                    nearest = std::abs(m - sp.z);
                    left = m.real() > sp.z.real();
                }
    const QFont mono = makeFont("mono", 9.0);
    QFont bold = mono;
    bold.setBold(true);
    const QFontMetricsF fm(mono), fb(bold);
    const QString title = QStringLiteral("Stagnation point"), where = QStringLiteral(" (%1)").arg(
                                                                  QLatin1String(physics::stagnationWhere(sp.kind)));
    const QString xs = QStringLiteral("x = ") + fixed4(sp.z.real()), ys = QStringLiteral("y = ") + fixed4(sp.z.imag());
    const double padX = 4, padY = 2, lineH = fm.lineSpacing();
    const double w = std::max({fb.horizontalAdvance(title) + fm.horizontalAdvance(where), fm.horizontalAdvance(xs),
                               fm.horizontalAdvance(ys)}) + 2 * padX + 2;
    const double h = 3 * lineH + 2 * padY + 2;
    const double off = layoutValue("stagnation_label_offset_px");
    QRectF box(left ? c.x() - off - w : c.x() + off, c.y() - off - h, w, h);
    p.save();
    p.setClipRect(data_);                         // (a box near the edge goes under the axes, never over their numbers)
    p.setPen(QPen(theme_->color("border"), 1));
    p.setBrush(theme_->color("panel_bg"));
    p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
    double y = box.top() + padY + 1 + fm.ascent();
    const double x = box.left() + padX + 1;
    p.setFont(bold);
    p.setPen(theme_->color("text"));
    p.drawText(QPointF(x, y), title);
    p.setFont(mono);
    p.setPen(theme_->color("text_muted"));
    p.drawText(QPointF(x + fb.horizontalAdvance(title), y), where);
    p.setPen(theme_->color("text"));
    y += lineH;
    p.drawText(QPointF(x, y), xs);
    y += lineH;
    p.drawText(QPointF(x, y), ys);
    p.restore();
}

// ------------------------------------------------------------------------------------------------ V2-14: selection, ghost
QColor PlotWidget::elementColour(const Element &e) const {
    const QString key = keyOf(e.type);
    const bool sink = e.type == ElementType::Source && e.v[physics::P::S_M] < 0;
    const QString colourKey = sink ? QStringLiteral("el_sink") : QStringLiteral("el_") + key;
    return theme_->has(colourKey) ? theme_->color(colourKey) : theme_->color("plot_axis");
}

void PlotWidget::drawSelection(QPainter &p, const Rect &r) {
    // 1.x: a few wide, semi-transparent dots under the selected symbol (glow_dots), wide semi-transparent lines under
    // a selected wall or sector side (width + 0.6 × extra), in the element's own colour
    if (selectedElement_ < 0 || selectedElement_ >= int(elements_.size()))
        return;
    const Element &e = elements_[size_t(selectedElement_)];
    if (!e.enabled)
        return;
    const QColor colour = elementColour(e);
    std::vector<std::pair<double, int>> glow;
    for (int i = 0;; ++i) {
        const QString k0 = QStringLiteral("selection_glow.%1.0").arg(i);
        if (!hasLayoutValue(k0.toLatin1().constData()))
            break;
        glow.emplace_back(layoutValue(k0.toLatin1().constData()),
                          int(layoutValue(QStringLiteral("selection_glow.%1.1").arg(i).toLatin1().constData())));
    }
    p.save();
    if (showMarkers_) {
        const MarkerStyle &style = markerStyle(keyOf(e.type).toLatin1().constData());
        p.setPen(Qt::NoPen);
        for (const cplx &z : physics::markerPoints(e)) {
            const QPointF c = toWidget(z);
            for (const auto &[extra, alpha] : glow) {
                QColor g = colour;
                g.setAlpha(alpha);
                p.setBrush(g);
                const double d = style.size + extra;
                p.drawEllipse(c, 0.5 * d, 0.5 * d);
            }
        }
    }
    if (showWalls_) {
        std::vector<Segment> segs;
        if (e.type == ElementType::Wall) {
            std::vector<Element> others;
            for (const Element &w : elements_)
                if (w.enabled && w.type == ElementType::Wall && !(w == e))
                    others.push_back(w);
            if (auto seg = visibleWallSegment(e, others, r))
                segs.push_back(*seg);
        } else if (e.type == ElementType::Sector) {
            for (const auto &[seg, normal] : sectorSides(e, r))
                segs.push_back(seg);
        }
        p.setBrush(Qt::NoBrush);
        for (const auto &[extra, alpha] : glow) {
            QColor g = colour;
            g.setAlpha(alpha);
            p.setPen(QPen(g, layoutValue("wall_width") + 0.6 * extra, Qt::SolidLine, Qt::FlatCap));
            for (const Segment &s : segs)
                p.drawLine(toWidget(s.first), toWidget(s.second));
        }
    }
    p.restore();
}

void PlotWidget::drawGhost(QPainter &p) {
    // a palette element on its way: a faint marker (a wall: "+") + its coordinates; a dragged element: its coordinates
    p.save();
    p.setClipRect(data_);
    p.setRenderHint(QPainter::Antialiasing, true);
    if (ghost_) {
        const QString colourKey = QStringLiteral("el_") + ghost_->key;
        drawFaintMarker(p, ghost_->key,
                        theme_->has(colourKey) ? theme_->color(colourKey) : theme_->color("plot_axis"), ghost_->z);
        coordinateBox(p, ghost_->z, QString());
    } else if (drag_ == Drag::Element && dragPreview_) {
        const physics::TypeInfo &info = dragPreview_->info();
        const cplx z(dragPreview_->v[size_t(info.posX)], dragPreview_->v[size_t(info.posY)]);
        if (dragMode_ == DragMode::Freeze)        // (the picture is frozen: where it will go)
            drawFaintMarker(p, keyOf(dragPreview_->type), elementColour(*dragPreview_), z);
        coordinateBox(p, z, QString());
    }
    p.restore();
}

void PlotWidget::drawFaintMarker(QPainter &p, const QString &key, QColor colour, cplx z) {
    // 1.x's ghost: the type's symbol 4 px larger, alpha 150 (a wall: "+")
    const MarkerStyle &style = markerStyle(key.toLatin1().constData());
    colour.setAlpha(150);
    QString symbol = key == QLatin1String("wall") ? QStringLiteral("+") : QString::fromLatin1(style.symbol);
    if (symbol == QLatin1String("stagnation"))
        symbol = QStringLiteral("o");
    const double size = style.size + 4;
    p.setPen(QPen(colour, 2.0));
    p.setBrush(style.filled ? QBrush(colour) : QBrush(Qt::NoBrush));
    const QPointF c = toWidget(z);
    QTransform t;
    t.translate(c.x(), c.y());
    t.scale(size, size);
    p.drawPath(t.map(symbolPath(symbol)));
}

void PlotWidget::coordinateBox(QPainter &p, cplx z, const QString &text) {
    // 1.x set_box_text(label, "x.xxx, y.yyy   (snap)", "1px 4px") at 12 px right of and above the point (its bottom
    // left corner there): panel colours, monospaced 9 pt
    const bool snap = ghost_ ? ghost_->snap : dragSnap_;
    const QString s = text.isEmpty() ? QStringLiteral("%1, %2").arg(z.real(), 0, 'f', 3).arg(z.imag(), 0, 'f', 3)
                                           + (snap ? QStringLiteral("   (snap)") : QString())
                                     : text;
    const QFont mono = makeFont("mono", 9.0);
    const QFontMetricsF fm(mono);
    const double w = fm.horizontalAdvance(s) + 8 + 2, h = fm.height() + 2 + 2;
    const QPointF c = toWidget(z);
    const QRectF box(c.x() + 12, c.y() - 12 - h, w, h);
    p.save();
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(QPen(theme_->color("border"), 1));
    p.setBrush(theme_->color("panel_bg"));
    p.drawRect(box.adjusted(0.5, 0.5, -0.5, -0.5));
    p.setFont(mono);
    p.setPen(theme_->color("text"));
    p.drawText(QPointF(box.left() + 5, box.top() + 2 + fm.ascent()), s);
    p.restore();
}

}  // namespace flowy::plot
