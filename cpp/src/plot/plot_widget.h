// plot_widget.h — Flowy 2.0's plot (V2-04: the engine without the flow yet).
//
// One OpenGL view that draws every frame from scratch, like a game: the paper and the data grid per pixel in a
// shader, then the elements (symbols, walls with hatches, shaded solid regions, sector sides) and the axes with
// QPainter on the same OpenGL surface. Nothing is cached or computed in the background, so a pan or zoom never shows
// an empty or stale part: what is on screen is always the current view, at the screen's frame rate.
//
// The view is held in double (plot/view.h); the GPU only gets pixel offsets relative to it. A hand on the plot:
// left / middle drag = pan, wheel = zoom about the mouse, right drag = zoom about the press point (1.x / pyqtgraph),
// zoom limited to 10 000× closer / wider than Fit (zoomLimitReached tells the window once per arrival).
#pragma once

#include "physics/field.h"
#include "physics/particles.h"
#include "physics/stagnation.h"
#include "physics/surface.h"
#include "plot/anim_raster.h"
#include "plot/body_shapes.h"
#include "plot/field_render.h"
#include "plot/frame_meter.h"
#include "plot/stream_field.h"
#include "plot/view.h"

#include <QElapsedTimer>
#include <QFont>
#include <QOpenGLExtraFunctions>
#include <QOpenGLWidget>
#include <QPainterPath>
#include <QPointF>
#include <QThreadPool>
#include <QTimer>

#include <functional>
#include <memory>
#include <optional>
#include <vector>

class QOpenGLShaderProgram;
class QOpenGLTimerQuery;
class QTimer;
class QOpenGLVertexArrayObject;
class QPainter;

namespace flowy {

class Theme;

struct GpuInfo {
    QString vendor, renderer, version;
    bool ok = false;               // false: no OpenGL 3.3 (the shader could not be built)
    QString error;
};

namespace plot {

class AnimRenderer;
class FrameHud;
class StreamRenderer;
struct PulseLines;

inline constexpr double RES_BUDGET_SHARE = 0.55;   // the streamlines may take this share of a frame at the screen's rate
inline constexpr double RES_MIN_SCALE = 0.35;      // never fewer pixels than this (per side)
inline constexpr int RES_STILL_MS = 150;            // standing still this long: one frame at full resolution

class PlotWidget : public QOpenGLWidget, protected QOpenGLExtraFunctions {
    Q_OBJECT
public:
    explicit PlotWidget(QWidget *parent = nullptr);
    ~PlotWidget() override;

    void applyTheme(const Theme &theme);
    const Theme *theme() const { return theme_; }
    // the scene's zoom limits follow. keepFeatures (V2-14: after a drag): the stagnation points, dividing lines and
    // bodies shown stay until the new ones are worked out (else they go at once, as in 1.x)
    void setElements(const physics::Scene &elements, bool keepFeatures = false);
    const physics::Scene &elements() const { return elements_; }

    // the view the program sets (a scene's saved view, Fit, the benchmark): the limits are widened round it
    void setView(const Rect &r);
    void fitView();
    Rect view() const { return view_.shown(); }
    const View &viewModel() const { return view_; }
    double zoomVsFit() const;                  // Fit's size / the view's size (2 = twice as close as Fit)

    // the user's hand (also used by the tests: pixels from the widget's top left)
    void panByPixels(double dx, double dy);
    bool zoomAt(double k, QPointF widgetPos);

    QRectF dataRect() const { return data_; } // where the plane is drawn (logical px, inside the axes)
    // the axes and the elements with any QPainter (the OpenGL frame uses it after the grid; the tests paint into an
    // image); prepareFrame() lays out the axes for the current view first
    void prepareFrame();
    void paintOverlay(QPainter &p);            // paintPlotContent + the axes
    void paintPlotContent(QPainter &p);        // the QPainter layers of the plot area (no axes)
    void paintLegends(QPainter &p) { drawLegend(p); }   // the legends' cards (top left / right; tests, pictures)
    QPointF widgetPoint(physics::cplx z) const { return toWidget(z); }
    physics::cplx dataAt(QPointF widgetPos) const;   // the data point at a widget position (its inverse)
    std::optional<QPointF> cursorData() const; // the mouse's position in data coordinates (over the data area)

    const GpuInfo &gpuInfo() const { return gpu_; }
    // who draws (V2-20): the graphics card (default) or the processor (the shader's C++ twin, in threads): the GPU box
    // unticked, or no OpenGL 3.3. Immediate, no restart.
    void setDrawOnCard(bool on);
    bool drawOnCard() const { return onCard_; }
    bool cardDraws() const { return gpu_.ok && onCard_; }
    // the warm-up (V2-20): a few frames of every kind of drawing (streamlines, arrows, φ, the maps, both animations,
    // an export picture) with a small scene of its own, in this window's own OpenGL context — the driver's first-use
    // work (compiling, buffers, …) is done before anybody pans. The picture shows the empty plot meanwhile; the
    // plot's own state comes back exactly. warmedUp(ms) when done (main.cpp keeps the loading screen up till then).
    void warmUp();
    bool warmingUp() const { return warm_ != nullptr; }
    // the frame log (V2-20a, the startup check): every frame's times and what arrived just before it — to find WHY a
    // frame was late on his computer (the GPU's work, the drawing on the processor, a background result handled in
    // the window's thread, a resize …)
    enum FrameEvent : quint32 {
        EvFeatures = 1, EvBodies = 2, EvDragFeatures = 4, EvPulses = 8, EvSurfaces = 16, EvBands = 32, EvScene = 64,
        EvResize = 128
    };
    struct FrameRecord {
        double t = 0;                 // when it started (s, now())
        double intervalMs = 0;        // since the previous frame started
        double paintMs = 0;           // paintGL on the processor
        double gpuMs = 0;             // the streamline pass on the card (the newest measured)
        double scale = 1;             // dynamic resolution
        double handlerMs = 0;         // background results handled in the window's thread since the previous frame
        quint32 events = 0;
    };
    void setFrameLog(bool on);
    const std::vector<FrameRecord> &frameLog() const { return frameLog_; }
    static QString eventNames(quint32 events);
    FrameMeter &meter() { return meter_; }
    double now() const;                        // seconds on the frame meter's clock
    void setHudVisible(bool on);
    bool hudVisible() const;
    void setContinuous(bool on);               // redraw every frame even when nothing moves (benchmark)
    void setBeforeFrame(std::function<void()> fn) { beforeFrame_ = std::move(fn); }   // (benchmark: move the view)

    // the streamlines (V2-05: multi-level ψ contours drawn per pixel, plot/stream_field.h)
    void setStreamSettings(const StreamSettings &s);
    const StreamSettings &streamSettings() const { return streamSettings_; }
    void setStreamlinesShown(bool on);
    bool streamlinesShown() const { return showStreamlines_; }
    // the field layers (V2-07): equipotential lines (φ, dashed) and a colour map (|V| or Cp bands, legend top right)
    void setEquipotentialsShown(bool on);
    bool equipotentialsShown() const { return showPhi_; }
    void setMap(MapKind kind);
    MapKind map() const { return map_; }
    const MapBands &mapBands() const { return bands_; }   // the map's bands of the settled view (the legend's)
    bool bandsPending() const;                    // the view has not settled: the bands come soon (headless export)
    // File → Export's per-pixel picture on the graphics card (default) or by the processor (the twin: test_gpu
    // compares the two; V2-20's "draw with the processor")
    void setExportOnCard(bool on) { exportOnCard_ = on; }
    FieldLayers fieldLayers() const { return {showStreamlines_, showPhi_, map_}; }
    // stagnation points (⊗) and the dividing streamlines through them (V2-08): worked out in the background for 3 × the
    // view (again when the view leaves it or zooms in 2.5 ×); a click on a point selects it (its coordinates, its
    // dividing streamlines), "all dividing streamlines" shows every point's. The results are kept (the whole scene's at
    // the Fit scale + the newest few): where the view's own one does not reach yet (a fast pan / zoom out), the others
    // are drawn meanwhile (V2-08a)
    void setStagnationShown(bool on);
    bool stagnationShown() const { return showStagnation_; }
    void setAllDividingShown(bool on);
    bool allDividingShown() const { return showAllDividing_; }
    const physics::FlowFeatures &features() const;    // the view's (empty: none yet)
    std::optional<int> selectedStagnation() const { return selected_; }
    void selectStagnation(std::optional<int> index);
    bool featuresPending() const { return computing_ || featuresStale() || bodiesMissing() >= 0; }
    // Solid bodies (V2-10; 1.x "Solid bodies (filled)", off by default): the bodies' inside filled and hatched, their
    // edge along the surfaces; worked out with the stagnation points for the same regions
    void setBodiesShown(bool on);
    bool bodiesShown() const { return showBodies_; }
    void setMarkersShown(bool on);             // V2-13: the elements' symbols
    bool markersShown() const { return showMarkers_; }
    void setWallsShown(bool on);               // V2-13: walls and the sector's sides (their lines and shading)
    bool wallsShown() const { return showWalls_; }
    void setGridShown(bool on);                // V2-13: the background grid
    bool gridShown() const { return showGrid_; }
    const BodyShapes *bodies() const;          // the view's level's (nullptr: not worked out)
    // Surface pressure (V2-16; 1.x app/canvas/surface_layer.py): the body surfaces and the walls drawn as thick lines
    // coloured by Cp (blue = suction, red = stagnation, Cp = 1), legend top left. The bodies belong to the whole scene
    // (worked out in the background when it changes), the walls to the view (sampled again 120 ms after it settles).
    // Only worked out while someone needs them: this layer, or the Surface pressure panel (setSurfacesWanted)
    void setSurfaceShown(bool on);
    bool surfaceShown() const { return showSurface_; }
    void setSurfacesWanted(bool on);
    std::vector<physics::Surface> surfaces() const;   // the bodies, then the walls over the view
    bool surfacesComputing() const { return surfacesComputing_; }
    bool surfacesPending() const { return surfacesComputing_ || wallTimer_->isActive(); }   // (tests)
    // the surfaces as on the plot are up to date (File → Export data uses them; else it works them out itself)
    bool surfacesReady() const { return surfacesWanted() && !surfacesStale_ && !surfacesPending(); }
    double surfaceCpLow() const { return surfaceLo_; }     // the lowest Cp of the colour scale
    QColor surfaceColour(double cp) const;     // a Cp value's colour on the plot (in its 48 steps)
    void showSurfaceMarker(std::optional<physics::cplx> z);   // a ring on a surface (the panel's hover)
    // Cp's reference speed (Computation → Cp reference): a custom V_ref, or none = V∞ of the uniform flow(s)
    void setCpReference(std::optional<double> vRef);
    std::optional<double> customCpReference() const { return cpRef_; }
    std::optional<double> cpReference() const;
    FieldStyle fieldStyle() const;             // the theme's colours of the per-pixel layers
    StreamSettings shownStreamSettings() const;   // the settings as drawn now (no arrows while animated)

    // ---- the animations (V2-17; 1.x app/canvas/animation_layer.py, particle_layer.py, pulse_layer.py)
    //   Static     the streamlines with their direction arrows
    //   Particles  tracer particles carried by the flow, with fading trails, coloured by speed
    //   Pulses     bright dashes running along the drawn streamlines at the local speed (puffs of dye released at the
    //              same moment, again and again)
    // Animated: the streamlines faint, no arrows, a speed legend top right (unless a colour map shows its own). Every
    // frame the time goes on by the real time since the last one (at most 0.1 s); paused (Space): nothing moves.
    enum class AnimMode { Static, Particles, Pulses };
    void setAnimMode(AnimMode m);
    AnimMode animMode() const { return animMode_; }
    bool animated() const { return animMode_ != AnimMode::Static; }
    void setPaused(bool on);
    bool paused() const { return paused_; }
    struct AnimSettings {                      // the Plot settings sliders (1.x SLIDERS)
        int particles = 1500;                  // Count
        int speed = 5;                         // Particles: Speed 1 … 10
        int trail = 4;                         // Particles: Trail length 0 … 10
        int pulseSpeed = 5;
        int pulseLength = 4;                   // 0 … 10
        int pulseSpacing = 4;                  // 1 … 10
    };
    void setAnimSettings(const AnimSettings &s);
    const AnimSettings &animSettings() const { return anim_; }
    // (tests, pictures) one frame of dt seconds without painting: the particles step, the pulses' time goes on; the
    // processor's picture of it (the GPU's twin)
    void advanceAnimation(double dt);
    const AnimPicture &animationPicture() const { return cpuAnim_; }
    const physics::Particles &particles() const { return particles_; }
    std::shared_ptr<const PulseLines> pulseLines() const { return pulseLines_; }
    bool pulsesPending() const { return pulseJob_ || pulsesWanted(); }   // (tests) lines being worked out
    double pulsePeriod() const { return pulsePeriod_; }
    double pulseClock() const { return pulseClock_; }            // the pulses' time, in periods
    double pulseSecondsPerPeriod() const;      // real seconds between two pulses at the speed slider (0: none)
    double animTop() const { return animTop_; }                  // the speed of the legend's top band
    static double speedFactor(int slider);     // 1 … 10 → × 0.25 … × 5.7 (5: × 1)
    static double trailSeconds(int slider);    // 0 … 10 → how long a trail takes to fade (0: dots only)

    // ---- V2-18 export (plot_export.cpp; export/figure.cpp writes the files)
    // A figure is the widget's picture without the program round it: the plot area with its axes; mirror: axes on
    // all four sides (the top / right bars as wide as the bottom / left ones; the plot area as on the screen).
    QSize figureSize(bool mirror) const;       // logical px
    QPointF figureOffset(bool mirror) const;   // where the widget's (0, 0) is in the figure
    // the per-pixel layers (streamlines, φ lines, colour map) of the data area at scale × (premultiplied, dpr = scale);
    // the GPU draws it when it draws the window, else the processor (the same picture: test_gpu)
    QImage fieldPicture(double scale);
    void paintFigureUnder(QPainter &p, double fieldScale);   // the grid and the per-pixel layers (widget coordinates)
    void paintFigureOver(QPainter &p, bool mirror, bool numbers, bool clipContent = true);   // symbols … legends, axes
    void paintFigureAxes(QPainter &p, bool mirror, bool numbers);
    void paintFigureContent(QPainter &p);      // symbols, lines, bodies, legends (in the plot area; no clip)
    // the animation at export: its own picture of w × h px (the data area at w / its width ×); while exporting the
    // window's animation stands still. Particles: dt > 0 steps them (1.x set_export_scale + advance); paused: the
    // screen's picture as it is. Pulses: the time goes on by dt.
    void beginExportAnimation(int w, int h);
    const AnimPicture &exportAnimationFrame(double dt);
    void endExportAnimation();
    bool exporting() const { return exporting_; }
    static QImage animImage(const AnimPicture &a, double dpr);   // premultiplied RGBA → QImage (top row first)

    // the GPU against the CPU (Help → Check the GPU against the CPU): the current view's streamlines drawn by the
    // graphics card in this window's own OpenGL context, pixel by pixel against the shader's C++ twin
    struct GpuCheck {
        bool ran = false;
        int pixels = 0, differ = 0;            // pixels compared / differing by more than a quarter of full ink
        double meanDiff = 0.0;
        QString note;                          // why it did not run
    };
    GpuCheck checkGpuAgainstCpu();
    // the plot as a picture drawn without the GPU, at `dpr` device px per logical px: the grid (QPainter), the per-pixel
    // layers from the shader's C++ twin, everything else as on screen (the verification report's figures, V2-12)
    QImage renderImage(double dpr);
    // Help → Save a GPU report (V2-06e): the next frame's streamlines are also drawn into pictures of their own, in the
    // window's own OpenGL state at that moment — the shader's values per pixel (ψ, w, cut crossings, the pixel's tile,
    // its level and the table value it reads), a copy drawn exactly like the window's (multisampled, at its origin) —
    // and compared pixel by pixel, tile by tile with the C++ twin. Into dir: report.txt, pictures, mismatches.csv and
    // frame.json (the frame's records, tiles and tables: the same frame can be rebuilt on another computer).
    struct GpuReport {
        bool ran = false;
        bool same = false;                     // the card computes what the twin computes, everywhere
        QString summary;                       // a few lines for the message box
        QString note;                          // why it did not run
    };
    GpuReport saveGpuReport(const QString &dir);
    // dynamic resolution: the share of the data area's pixels the streamlines were drawn at in the last frame (1 =
    // all), and the GPU time of the last measured streamline pass (ms; −1 = not measured)
    double resolutionScale() const { return lastScale_; }
    double streamPassMs() const { return lastPassMs_; }

    // ---- editing on the plot (V2-14; 1.x app/canvas/interaction.py)
    // Select: a click selects an element or a stagnation point; Move: dragging an element moves it (Shift snaps to a
    // grid, Esc cancels); Pan: dragging moves the view, nothing is selected. In every mode the wheel zooms and dragging
    // an empty place pans.
    enum class MouseMode { Select, Move, Pan };
    void setMouseMode(MouseMode m);
    MouseMode mouseMode() const { return mode_; }
    void setSelectedElement(int row);          // its symbol / line glows (−1: none)
    int selectedElement() const { return selectedElement_; }
    std::vector<int> pickElements(QPointF widgetPos) const;   // the shown elements under a point, nearest first
    // what follows a dragged element (Plot settings → Computation → While dragging; V2-14a):
    //   Live          the streamlines, φ and the maps every frame (GPU), the stagnation points, dividing streamlines
    //                 and bodies as fast as the processor works them out (the default)
    //   HideFeatures  the streamlines, φ and the maps every frame; the features hidden until it is let go (1.x)
    //   Freeze        nothing changes until it is let go (a faint symbol + its coordinates show where it goes)
    enum class DragMode { Live, HideFeatures, Freeze };
    void setDragMode(DragMode m);
    DragMode dragMode() const { return dragMode_; }
    int sceneGeneration() const { return sceneGeneration_; }   // (tests) +1 for every scene the plot is given
    bool dragging() const { return drag_ == Drag::Element; }
    std::optional<physics::Element> dragPreview() const;     // the dragged element where it is now
    bool cancelDrag();                         // Esc while dragging: it goes back (false: nothing was dragged)
    // (tests, without a mouse) the same steps as the mouse: press on an element in Move mode, move, release
    bool beginDragAt(QPointF widgetPos);
    void dragTo(QPointF widgetPos, bool snap = false);
    void endDrag();
    struct DragStats {                         // the last drag: how often the features kept up (the measurement)
        int moves = 0, featureUpdates = 0;
        double featureMsMean = 0.0, featureMsMax = 0.0;
    };
    const DragStats &dragStats() const { return dragStats_; }
    // the wheel: smooth (each notch flows in over ~0.1 s; the window's choice) or at once (1.x; the default)
    void setSmoothZoom(bool on) { smoothZoom_ = on; }
    // an element type dragged from the palette: mime data "application/x-flowy-element" = its key
    static constexpr const char *ELEMENT_MIME = "application/x-flowy-element";
    // the faint marker + coordinates where a dragged palette element would go (nullopt: none)
    void showDropGhost(const QString &key, std::optional<physics::cplx> at, bool snap = false);
    static double snapStep(double viewWidth);  // 0.1 for a view a few units wide, 1 for ~50 …
    static double snapped(double value, double step, bool snap);

signals:
    void elementClicked(int row);              // a click in Select mode: the element (−1: an empty place)
    void stagnationClicked(int index);         // … a stagnation point (it is selected already)
    void elementDoubleClicked(int row);
    void elementMoved(int row, const flowy::physics::Element &moved);   // a drag let go (one undo step)
    void elementDropped(const QString &key, bool hasPosition, double x, double y);   // from the palette
    void dragStarted();
    void dragFinished();
    void gpuReady(const flowy::GpuInfo &info);
    void warmedUp(double ms);
    void viewChanged();
    void cursorMoved();
    void zoomLimitReached(bool closer);        // the user's zoom arrived at the inner (true) / outer limit
    void surfacesChanged();                    // new surfaces or colours (the Surface pressure panel)
    void pausedChanged(bool paused);
    void cpReferenceRequested();               // a "needs a reference speed" card clicked: Set V_ref

protected:
    void initializeGL() override;
    void paintGL() override;
    void resizeEvent(QResizeEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;
    void leaveEvent(QEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void dragEnterEvent(QDragEnterEvent *e) override;
    void dragMoveEvent(QDragMoveEvent *e) override;
    void dragLeaveEvent(QDragLeaveEvent *e) override;
    void dropEvent(QDropEvent *e) override;

private:
    struct AxisText {
        QRectF rect;
        int flags;
        QString text;
    };
    struct AxisTick {
        QPointF a, b;
        int alpha;
    };
    struct AxisDraw {
        std::vector<AxisTick> ticks;
        std::vector<AxisText> texts;
        double textSize2 = 0;                  // the widest (left) / tallest (bottom) label drawn
    };

    void layoutAreas();                        // axis sizes → the data area → the view's pixel size
    AxisDraw axes_[2];                         // this frame's bottom and left axis
    AxisDraw axisDraw(bool vertical) const;
    bool dataViewport(int &vx, int &vy, int &vw, int &vh) const;   // the data area in GL device pixels
    void drawGrid();
    void drawStreamlines();
    void drawOnCpu(QPainter &p);               // no OpenGL 3.3: the same picture from the shader's C++ twin
    void drawFieldOnCpu(QPainter &p, double dpr);
    void drawGridOnCpu(QPainter &p);
    void drawLegend(QPainter &p);
    void drawDividing(QPainter &p);
    void drawStagnation(QPainter &p);
    void drawBodies(QPainter &p);
    struct FeatureLevel;
    // the levels drawn and where (drawOrder; each clipped to where none before it reaches); only those `use` takes
    std::vector<std::pair<int, QPainterPath>> levelClips(const std::function<bool(const FeatureLevel &)> &use) const;
    bool featuresStale() const;
    void requestFeatures();                    // (the background job; one at a time, the newest view wins)
    std::optional<int> pickStagnation(QPointF widgetPos) const;
    std::vector<int> drawOrder() const;       // the levels drawn: the view's, then the others where it does not reach
    static bool inRegion(const physics::Box &b, physics::cplx z);
    void refreshBands();                       // the map's bands for the current view (when it settles)
    void readStreamTimer();
    void drawElements(QPainter &p);
    void drawWalls(QPainter &p, const Rect &r);
    void drawMarkers(QPainter &p);
    void drawAxes(QPainter &p, const AxisDraw &bottom, const AxisDraw &left);
    QPointF toWidget(physics::cplx z) const;
    void updateLimits(const Rect *include = nullptr);
    void userZoomed();
    void changed();                            // the view moved: redraw, tell the window

    const Theme *theme_ = nullptr;
    physics::Scene elements_;
    physics::ImageSystem images_;               // the elements' wall images (worked out when the scene changes)
    std::pair<double, double> sceneLimits_{0.0, 1e300};
    ZoomLimit atLimit_ = ZoomLimit::None;
    View view_;
    QRectF data_;
    double textWidth_ = 30, textHeight_ = 18;   // the axes' label space (only grows: no jumping, see 1.x §7)
    QFont tickFont_, labelFont_;

    GpuInfo gpu_;
    bool onCard_ = true;
    // the processor's picture of the per-pixel layers, kept while what it is made of stays (V2-20)
    struct CpuFieldKey {
        double x0 = 0, x1 = 0, y0 = 0, y1 = 0, w = 0, h = 0, dpr = 0;
        quint64 scene = 0, bands = 0;
        StreamSettings st;
        FieldLayers layers;
        const Theme *theme = nullptr;
        float alpha = 1.0f;
        bool operator==(const CpuFieldKey &o) const;
    };
    CpuFieldKey cpuFieldKey_;
    QImage cpuField_;
    quint64 bandsGeneration_ = 0;
    bool logFrames_ = false;
    std::vector<FrameRecord> frameLog_;
    double lastFrameStart_ = 0;
    quint32 pendingEvents_ = 0;
    double pendingHandlerMs_ = 0;
    void noteEvent(quint32 ev, double ms = 0) {
        pendingEvents_ |= ev;
        pendingHandlerMs_ += ms;
    }
    struct EventTimer {                          // (a background result's handler: its time and kind)
        PlotWidget *w;
        quint32 ev;
        double t0;
        EventTimer(PlotWidget *pw, quint32 e) : w(pw), ev(e), t0(pw->now()) {}
        ~EventTimer() { w->noteEvent(ev, 1000.0 * (w->now() - t0)); }
    };
    struct WarmUp {                             // (plot_warmup.cpp)
        QElapsedTimer clock;
        int step = 0, frames = 0;
        double stepStart = 0;
        bool exportQueued = false, exportDone = false;
        // the plot's own state (put back at the end)
        physics::Scene elements;
        bool streamlines = true, phi = false, stagnation = true, continuous = false;
        MapKind map = MapKind::None;
        StreamSettings settings;
        AnimMode mode = AnimMode::Static;
    };
    std::unique_ptr<WarmUp> warm_;
    void warmStep();
    void coverWarmUp(QPainter &p);
    std::unique_ptr<QOpenGLShaderProgram> grid_;
    std::unique_ptr<StreamRenderer> streams_;
    std::unique_ptr<QOpenGLTimerQuery> timer_;
    // a GPU report's pictures, taken inside one frame (gpu_report.cpp)
    struct GpuCapture {
        bool done = false;
        QString note;
        StreamFrame f;
        int vx = 0, vy = 0, vw = 0, vh = 0, fullW = 0, fullH = 0, samples = 0;
        float areaW = 0, areaH = 0, dpr = 1;
        double scale = 1.0;
        std::vector<float> pass[4];            // RGBA32F, vw × vh, bottom row first: the shader with u_debug 0 … 3
        std::vector<unsigned char> msaa;       // RGBA8: white lines drawn like the window's (its samples, its origin)
        std::vector<unsigned char> window;     // RGBA8: the window's own grid + lines of this frame (before the axes)
        QStringList state;                     // the OpenGL state the window's streamlines were drawn in
        QStringList errors;                    // glGetError after each step
    };
    std::unique_ptr<GpuCapture> capture_;      // set: the next frame takes the pictures
    void captureState();
    void captureStreams();
    bool timerBusy_ = false;
    float timerScale_ = 1.0f;
    double resScale_ = 1.0, lastScale_ = 1.0, lastPassMs_ = -1.0;
    double forcedScale_ = 0.0;                 // > 0: always this scale (FLOWY_RES_SCALE, checks on the server)
    bool sharpFrame_ = false;
    QTimer *stillTimer_ = nullptr;
    StreamSettings streamSettings_;
    bool showStreamlines_ = true;
    bool showPhi_ = false;
    MapKind map_ = MapKind::None;
    MapBands bands_;
    QTimer *bandsTimer_ = nullptr;             // the view settled: the map's bands again (1.x: after 90 ms)
    std::unique_ptr<QOpenGLVertexArrayObject> vao_;
    FrameMeter meter_{1.0};
    QElapsedTimer clock_;
    FrameHud *hud_ = nullptr;
    bool hudOn_ = false;
    bool continuous_ = false;
    std::function<void()> beforeFrame_;

    enum class Drag { None, Pan, Zoom, Element };
    // stagnation points (V2-08)
    bool showStagnation_ = true, showAllDividing_ = false;
    struct FeatureLevel {
        physics::FlowFeatures f;               // of f.region at `scale`
        double scale = 0.0;
        std::vector<std::vector<physics::cplx>> tangents;   // per dividing line and point: the flow's direction (0: none)
        bool context = false;                  // the whole scene's at the Fit scale (kept for the whole scene)
        double upp = 0.0;                      // units per pixel of its view (the bodies' cells, V2-10)
        std::shared_ptr<const BodyShapes> bodies;   // the Solid bodies of its region (worked out when shown)
        long serial = 0;                       // (newer: larger)
    };
    std::vector<FeatureLevel> levels_;
    int current_ = -1;                         // the level of the view (its points are picked; features())
    long levelSerial_ = 0;
    bool computing_ = false, contextTried_ = false;
    bool showBodies_ = false;
    bool showMarkers_ = true, showWalls_ = true, showGrid_ = true;   // V2-13: Layers → Element markers, Walls, Background grid
    std::shared_ptr<const physics::BodyMap> hint_;   // the whole scene's coarse body map (1.x scene_map)
    int bodiesMissing() const;                 // a level whose bodies are wanted now (the view's, then the scene's)
    int sceneGeneration_ = 0;
    std::optional<int> selected_;              // in the current level's points
    std::optional<physics::cplx> selectedZ_;   // (the same point in the other levels)
    void chooseLevel(int otherwise);           // the current level for the view, else `otherwise` (the selection follows)
    void addLevel(FeatureLevel level);
    QThreadPool pool_;                         // (one job at a time; waits for it when the plot goes)
    Drag drag_ = Drag::None;
    // ---- V2-14 editing
    MouseMode mode_ = MouseMode::Select;
    int selectedElement_ = -1;
    DragMode dragMode_ = DragMode::Live;
    int dragRow_ = -1;
    physics::Element dragOriginal_;
    physics::Scene dragScene_;                 // the scene when the drag began
    physics::cplx dragOffset_;
    std::optional<physics::Element> dragPreview_;
    bool dragSnap_ = false;
    DragStats dragStats_;
    QElapsedTimer dragJobClock_;
    int shownDragGeneration_ = -1;
    bool staleLevels_ = false;                 // the levels shown belong to the scene before (kept until new ones)
    bool smoothZoom_ = false;
    double zoomLeft_ = 0.0;                    // log of the wheel's zoom still to flow in
    QPointF zoomAnchor_;
    QTimer *zoomTimer_ = nullptr;
    QElapsedTimer zoomClock_;
    struct Ghost {
        QString key;
        physics::cplx z;
        bool snap = false;
    };
    std::optional<Ghost> ghost_;
    void applyPreview(const physics::Element &moved);   // the dragged element at its new place (not in the model)
    void finishDrag();
    bool originalFeatures(bool moved) const;
    void requestDragFeatures();
    void zoomTick();
    std::optional<physics::cplx> dropPosition(const QString &key, QPointF widgetPos, bool snap) const;
    void drawSelection(QPainter &p, const Rect &r);
    QColor elementColour(const physics::Element &e) const;
    void drawGhost(QPainter &p);
    void drawFaintMarker(QPainter &p, const QString &key, QColor colour, physics::cplx z);
    void coordinateBox(QPainter &p, physics::cplx z, const QString &text);
    void setCursorForMode();
    QPointF last_, pressPos_;
    std::optional<QPointF> mouse_;
    // ---- V2-16 Surface pressure
    bool showSurface_ = false, surfacePanel_ = false;
    bool surfacesWanted() const { return showSurface_ || surfacePanel_; }
    std::vector<physics::Surface> bodySurfaces_, wallSurfaces_;
    bool surfacesComputing_ = false, surfacesStale_ = true;
    int surfaceGeneration_ = 0;
    QTimer *wallTimer_ = nullptr;
    double surfaceLo_ = -1.0;
    std::vector<QColor> surfaceBins_;          // the 48 colours of the ramp
    std::optional<physics::cplx> surfaceMarker_;
    std::optional<double> cpRef_;
    std::vector<QRectF> noteCards_;            // "needs a reference speed" cards drawn (a click: cpReferenceRequested)
    void surfacesSceneChanged();
    void refreshSurfaces();
    void startSurfaces();
    void updateWalls(bool notify = true);
    void recolourSurfaces();
    void drawSurfaces(QPainter &p, bool walls);
    void drawSurfaceLegend(QPainter &p);
    void drawSurfaceMarker(QPainter &p);
    void drawBandCard(QPainter &p, const QRectF &card, const QString &title, const std::vector<double> &edges,
                      const std::vector<QColor> &colours);
    void drawNoteCard(QPainter &p, const QRectF &card, const QString &title, const QString &text);
    // ---- V2-17 the animations (plot_anim.cpp)
    AnimMode animMode_ = AnimMode::Static;
    bool paused_ = false;
    AnimSettings anim_;
    physics::Particles particles_{1500};
    double animTop_ = 1.0;                     // the legend's top speed (1.x nice_top(2 × typical))
    Rect animView_;                            // the view the particles / pulses were last set up for
    std::vector<double> fieldKey_;             // what the kept per-pixel picture was made of (animating)
    std::unique_ptr<StreamRenderer> maskStreams_;   // the Pulses' mask (V2-17a): the lines drawn now, wide
    std::unique_ptr<StreamRenderer> exportStreams_; // the figure's per-pixel picture (V2-18)
    bool exportOnCard_ = true;
    bool exporting_ = false;
    AnimPicture exportAnim_;
    bool exportAnimFresh_ = true;
    void particleSegments(std::vector<float> &out, int w, int h, double pxScale) const;
    void drawMirroredAxes(QPainter &p, bool numbers);
    GLuint maskTex_ = 0;
    float maskPartX_ = 1.0f, maskPartY_ = 1.0f;
    // the streamlines' levels as drawn now (V2-17a: which traced pulse lines show, plot/anim_raster LevelRule)
    struct LevelNow {
        std::vector<double> key;
        LevelRule rule;                        // (shift0 = −(kN + base) of the frame; + the lines' exponent)
        bool valid = false;
    } levelNow_;
    std::vector<double> levelKey() const;
    void setLevelNow(const StreamFrame &f);
    LevelRule pulseRule();                     // (works the frame out when the picture was not drawn: the CPU path)
    AnimPalette animPalette_;
    std::vector<QColor> animColours_;          // (the legend's bands)
    QElapsedTimer animClock_;
    double animLast_ = -1.0;                   // the clock at the last step (−1: the next step is the first)
    std::vector<float> animSegs_;              // this frame's particle steps (device px of the picture)
    float animKeep_ = 0.0f, animEps_ = 0.0f;
    bool animClear_ = true;                    // the trails start again (a new mode, scene, …)
    AnimPicture cpuAnim_, cpuAnimOld_;         // the processor's picture (no OpenGL 3.3; tests)
    Rect cpuAnimView_;
    std::unique_ptr<AnimRenderer> animGl_;
    // Pulses: the lines (worked out in the background), the period, the time in periods
    std::shared_ptr<const PulseLines> pulseLines_;
    int pulseLinesGeneration_ = -1;            // the scene generation they were worked out for
    double pulseLinesDensity_ = 0.0;
    int pulseLinesWidth_ = 0;
    bool pulseJob_ = false;
    double pulsePeriod_ = 1.0, pulseClock_ = 0.0, pulseVTyp_ = 0.0;
    std::vector<float> pulsePieces_;           // the pieces as sent to the GPU (band, phase)
    bool pulseUpload_ = true;                  // (the GPU needs them again)
    long pulseKey_ = 0;                        // what the uploaded pieces were made from (lines, colours, bodies, T)
    long pulseKeyNow() const;
    QThreadPool pulsePool_;
    // the solid bodies as a raster (no particles / pulses inside them while that layer is on)
    struct BodyRaster {
        Rect box;
        double upp = 0.0;
        QImage mask;
        const void *from = nullptr;            // the BodyShapes it was made of
        bool contains(physics::cplx z) const;
    };
    std::shared_ptr<BodyRaster> particleBodies_, pulseBodies_;
    std::shared_ptr<BodyRaster> bodyRaster(const Rect &box, double upp) const;
    void animSceneChanged();
    void animViewChanged();
    void animColours();
    bool pulsesWanted() const;
    void requestPulses();
    void preparePulses();                      // the pieces for this frame (band, phase) when what they depend on changed
    void stepAnimation(double dt);
    double animDt();
    bool animFrozen() const;                   // a Freeze drag: nothing moves
    void drawAnimation();                      // (GL, in paintGL's native painting)
    void drawAnimationOnCpu(QPainter &p, double dpr);
    void renderAnimationOnCpu(int w, int h);
    QThreadPool surfacePool_;                  // (the body surfaces: one job at a time, apart from the features)
};

}  // namespace plot
}  // namespace flowy

Q_DECLARE_METATYPE(flowy::GpuInfo)
