// beaver.h — the pixel-art beaver (1.x app/beaver/beaver.py; his name: app_info::MASCOT_NAME, a placeholder). He lives
// on the ruler next to Help and can be dragged onto the plot; what happens then depends on the view mode:
//
//   Static     there is glass in front of the plot: he sticks to it, taps on it, jokes, and goes home. He is fixed to
//              the SCREEN (the glass): zoom / pan move the plot behind him.
//   Particles  he is a tracer: carried by the flow from where he was dropped (the same time scale as the particles,
//              paused with them), until he leaves the view; then he walks back along the ruler from the right.
//              Physics on the way: a free vortex alone has closed streamlines (he goes round, gets dizzy, jumps out),
//              a sink swallows him (spinning and shrinking), a stagnation point stops him, he cannot be dropped into a
//              solid body or behind a wall.
//   Pulses     he stands on the nearest drawn streamline; every pulse that arrives knocks him over and pushes him
//              along the line; at its end (the edge of the view, a stagnation point) he bonks, complains, goes home.
//
// In Particles / Pulses he is fixed to the DATA (a point of the flow): zoom / pan move him with the plot; if the view
// leaves him outside, he complains and walks home. Switching the mode while he is on the plot changes what he does.
// He never appears in exported figures or animations (a widget over the window, not part of the plot), takes no clicks
// outside his own pixels, and passes the mouse wheel on to the plot. View → Beaver switches him off.
//
// A click on him on his shelf opens his menu (questions & answers, the tour, a fun fact); P does too. The first start
// asks whether to show the guided tour (tour.h: 19 steps; the window is locked to what each step asks for).
//
// States (time in the state t): Perch → Held → Glass / Flow / Pulse → Hop → Walk → Perch; Flow → Vanish / Gone → Walk;
// Tour (he stands beside what the tour shows) → Hop / Perch.
// advance(dt) is one step (the timer, or the tests).
#pragma once

#include "beaver/art.h"
#include "beaver/lines.h"
#include "physics/element.h"
#include "physics/field.h"
#include "physics/images.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointF>
#include <QRectF>
#include <QRegion>
#include <QVariant>
#include <QWidget>

#include <optional>
#include <vector>

class QTimer;
class QWheelEvent;

namespace flowy {
class MainWindow;
class Theme;
class ElementDialog;
}

namespace flowy::beaver {

class SpeechBubble;
class Spotlight;
class Tour;

inline constexpr int ACTIVE_MS = 33, IDLE_MS = 120;   // the timer: while something happens / sitting on the ruler
inline constexpr double WALK_PX_S = 270.0;            // walking speed on the ruler
inline constexpr double HOP_S = 0.6;
inline constexpr double ON_PLOT_MAX_S = 15.0;         // a safety net: out on the plot this long → a remark, home
inline constexpr int CROWDED = 8;                     // elements: "That's a crowded flow!"
inline constexpr double SESSION_REMINDER_S = 3600.0;  // an hour of work: "stretch!"
inline constexpr double SLEEP_AFTER_S = 180.0;
inline constexpr double HEAD_TOP = 15.0;              // art px from the canvas centre up to the top of the head
inline constexpr double STAG_FRACTION = 0.03;         // slower than this × the typical speed = at a stagnation point
inline constexpr double LAPS_DIZZY = 2.0;
inline constexpr double FLOW_BORED_S = 25.0;          // the longest ride before he has had enough
inline constexpr double SLOW_CROSS_S = 18.0;          // crossing the view would take longer than this: "slow"
inline constexpr double FAST_CROSS_S = 2.5;           // … shorter than this: "too fast"
inline constexpr double PULSE_SLOW_S = 2.0;           // pulses further apart (in time) than this are "slow": he runs …
inline constexpr double PULSE_DODGE_S = 0.6;          // … when the next one is still at least this far away
inline constexpr double RUN_FRACTION_S = 0.22;        // running: this part of the view width per second
inline constexpr double PAUSED_LEAVE_S = 8.0;
inline constexpr double DRAG_PX = 6;                  // a press that moves further than this is a drag, else a click

// "cylinder" (a uniform flow + one doublet along it), "lifting" (+ a vortex at the doublet's centre), else empty
QString sceneShape(const physics::Scene &elements);

// the beaver's picture: a small child widget of the main window, shaped like the sprite (clicks on its transparent
// pixels go to what is below)
class BeaverSprite : public QWidget {
    Q_OBJECT
public:
    explicit BeaverSprite(QWidget *parent);
    void setFrame(const QImage &image, const QString &key, QPointF center);
    const QImage &image() const { return image_; }

signals:
    void pressed(QPointF globalPos);
    void released(QPointF globalPos);
    void wheeled(QWheelEvent *e);

protected:
    void paintEvent(QPaintEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void mouseDoubleClickEvent(QMouseEvent *e) override;
    void wheelEvent(QWheelEvent *e) override;

private:
    QImage image_;
    QString key_;
};

// the opaque pixels of a sprite image as a region in logical pixels (rows of runs)
QRegion spriteMask(const QImage &image);

class Beaver : public QObject {
    Q_OBJECT
public:
    enum class State { Perch, Held, Glass, Flow, Bored, Pulse, Run, Hop, Walk, Vanish, Gone, Tour };
    Beaver(MainWindow *window, std::optional<unsigned> seed = std::nullopt);
    ~Beaver() override;

    void setEnabled(bool on);
    bool enabled() const { return enabled_; }
    void applyTheme(const Theme &theme);
    // a line of `key` unless one was said less than `cooldown` seconds ago. A line is never cut off before it can be
    // read: while he is still talking, an important line (priority 2) waits for its turn, anything else is skipped
    bool say(const QString &key, double cooldown = 0.0, int n = -1);
    bool talking() const;                     // something is being said or waits to be said
    // a remark on something the user did (its chance in the words' remark_chance): only now and then, only from his
    // shelf, never while he talks or a dialog is open, and at most one every remark_gap_s seconds
    bool remark(const QString &key);
    // the window tells what happened: element_added (type), deleted, cleared, undo, redo, preset, exported (figure /
    // animation / data), theme (light / dark), gpu (bool), zoom_limit (in / out); for the tour: added (type), edited
    // (type), moved, mouse_mode, view_mode, setting (key), palette_drag / palette_drag_end (key), dialog_open ("add" /
    // "edit", the dialog), dialog_closed ([accepted, changed]). During the tour everything goes to it (no remarks).
    void notify(const QString &event, const QVariant &value = {}, ElementDialog *dialog = nullptr);
    void notifyScene(const physics::Scene &elements);
    void onError();                           // the scene check found an error
    void onSaved();
    void onVerified(int ok, int n);
    // the program has started: a first-time user is offered the tour; later, now and then, a greeting
    void startSession(bool first);
    void modeChanged(const QString &mode);    // the view mode (static / particles / pulses) changed
    void shutdown();

    // his menu (a click on him on his shelf; P): questions & answers, the tour, a fun fact
    void toggleMenu();
    void openMenu();
    void openFaq();
    void answer(int i);
    void closeDialog();
    QString dialog() const { return dialog_; }   // "", "menu", "faq", "answer", "ask_tour", "tour_clear"
    void askTour();                           // first start: "show you around?" (Enter / 1 yes, Esc / 2 no)
    // Show me around: the tour starts on an empty sheet — with elements on the plot he asks first (save first / clear
    // / cancel); confirmed = asked already
    void startTour(bool confirmed = false);
    Tour *tour() const { return tour_; }
    Spotlight *spotlight() const { return spotlight_; }
    bool tourActive() const;
    bool tourAllowsAdd(const QString &key) const;    // the window asks before an Add dialog opens
    bool tourAllowsEdit(const QString &kind) const;
    // (the tour) where he stands (his feet, window point; nullopt: his shelf), when it ends
    void tourGoto(std::optional<QPointF> feet) { tourFeet_ = feet; }
    std::optional<QPointF> tourFeet() const { return tourFeet_; }
    void tourEnded(bool completed);
    void placeBubble();
    double rulerBottomY() const { return rulerBottom(); }
    QStringList menuChoices() const;
    void choose(int k);                       // a choice of the open dialog (tests, keys)

    // one step of dt seconds: state, picture, position, bubble (the timer; tests call it directly)
    void advance(double dt);
    // (tests, without a mouse) what a press + move + release does
    void grab();                              // picked up (as after a drag of more than DRAG_PX)
    void release(std::optional<QPointF> windowPos = std::nullopt);   // let go at the cursor (or here)
    void click();                             // a click on him
    void drop(QPointF center);                // let go over the plot with his centre here (window coordinates)

    State state() const { return state_; }
    static const char *stateName(State s);
    QPointF center() const { return center_; }
    physics::cplx dataPoint() const { return z_; }
    BeaverSprite *sprite() const { return sprite_; }
    SpeechBubble *bubble() const { return bubble_; }
    Picker &picker() { return lines_; }
    double clock() const { return clock_; }
    bool asleep() const { return asleep_; }
    Kind kind() const { return kind_; }
    const Pose &pose() const { return pose_; }
    double rotation() const { return rot_; }
    double shrink() const { return shrink_; }
    bool flipped() const { return flip_; }
    void setLastInputAgo(double s) { lastInput_ = clock_ - s; }   // (tests: sleep)

    // geometry (window coordinates)
    QPointF perchFeet() const;
    QRectF plotRect() const;
    QPointF toWindow(physics::cplx z) const;
    physics::cplx toData(QPointF p) const;
    // the flow where he is (u + i v; NaN at a singular point) and the speeds and times the animation uses
    physics::cplx velocity(physics::cplx z);
    double typicalSpeed();
    double animDt(double dt);                 // animation time for dt real seconds (the particles' time scale)
    double crossingTime(physics::cplx z);     // real seconds to cross the view at the speed at z
    double pulsePeriod() const;               // real seconds between two pulses (inf: none / paused)

protected:
    bool eventFilter(QObject *obj, QEvent *e) override;

private:
    struct Data {                             // per-state values (1.x: a dict)
        bool fresh = false;
        int step = 0;
        double at = 0;
        double laps = 0;
        std::optional<double> angle;
        double slow = 0, crawl = 0, paused = 0;
        bool fast = false, saidPaused = false, drain = false;
        QPointF start, atPoint;
        bool dizzy = false;
        double x = 0;
        bool left = true;
        double shrink0 = 1, rot0 = 0;
        std::vector<physics::cplx> pts;
        double s = 0, push = 0, knocked = 0;
        std::optional<double> phase;
        int hits = 0;
        std::optional<double> bonk;
        bool said = false;
        double hAngle = 0, hSpeed = 0, vx = 0;
        QPointF prev;
        double zzz = -1e9;
        int question = -1;
    };

    void tick();
    bool behindCurtain() const;
    void go(State s);
    void go(State s, Data d);
    void wake(bool sayIt = false);
    void safetyNet(double dt);
    void show(const QString &key, int n);
    void react(const QString &event, const QVariant &value);
    void sceneRemark(const physics::Scene &elements);
    double S() const;                         // one art pixel in logical pixels
    double dpr() const;
    QPointF origin() const;                   // the plot widget's top left in the window
    double rulerTop() const;
    double rulerBottom() const;
    QPointF feetToCenter(QPointF feet, Kind kind) const;
    bool inView(physics::cplx z, double margin = 0.0) const;
    QPointF cursor() const;
    int f() const;                            // the bandana's flutter frame
    void forwardWheel(QWheelEvent *e);
    void pressed(QPointF g);
    void releasedAt(QPointF g);
    bool keys(QObject *obj, QKeyEvent *e, bool act);
    void dialogBox(const QString &kind, const QString &text, const QStringList &choices, const QString &tag,
                   const QStringList &buttons, std::optional<int> primary = std::nullopt);
    void bubbleClicked(int k);
    void bubbleButton(int k);
    void askClear();
    bool tourBlocks(QObject *obj, QEvent *e) const;
    void draw();

    // the flow
    const physics::Scene &activeElements();
    const physics::ImageSystem &flows();
    QString blocked(physics::cplx z);
    const physics::Element *near(physics::cplx z, bool sink, double frac);
    std::optional<std::pair<std::vector<physics::cplx>, size_t>> nearestLine(physics::cplx z);
    std::optional<double> pulsePhase(physics::cplx z) const;
    double nextPulseIn(std::optional<double> ph) const;
    void startFlow(physics::cplx z, bool quiet = false);
    void startPulse(physics::cplx z);
    void swimPose(physics::cplx u, bool dizzy);

    // the states
    void sPerch(double dt);
    void sHeld(double dt);
    void sGlass(double dt);
    void sFlow(double dt);
    void sBored(double dt);
    void sPulse(double dt);
    void sRun(double dt);
    void sHop(double dt);
    void sWalk(double dt);
    void sVanish(double dt);
    void sGone(double dt);
    void sTour(double dt);

    MainWindow *win_;
    BeaverSprite *sprite_;
    SpeechBubble *bubble_;
    Spotlight *spotlight_;
    Tour *tour_;
    std::optional<QPointF> tourFeet_;
    Picker lines_;
    QTimer *timer_;
    bool enabled_ = true;
    State state_ = State::Perch;
    double t_ = 0, onPlotT_ = 0, lastRemark_ = -1e9, sessionT_ = 0, clock_ = 0, lastInput_ = 0;
    QString shape_;
    bool crowded_ = false;
    QPointF center_;                          // the sprite's centre, window coordinates
    physics::cplx z_ = 0.0;                   // a point of the flow (Flow, Pulse, Run)
    QPointF rel_;                             // Glass: his centre relative to the plot widget
    Kind kind_ = Kind::Perch;
    Pose pose_;
    double rot_ = 0, shrink_ = 1;
    bool flip_ = false;
    bool asleep_ = false;
    QHash<QString, double> said_;             // key → the clock when it was last said (cool-downs)
    Data d_;
    struct Waiting {
        int prio;
        QString key;
        int n;
    };
    std::optional<Waiting> waiting_;          // a line that waits for the current one
    QString dialog_;
    std::optional<QPointF> press_;            // global position of a press that is not (yet) a drag
    std::optional<QPointF> mouse_;            // the last mouse position (global)
    QElapsedTimer wall_;
    std::optional<double> lastTick_;
    // the flow's cache (per scene the plot shows)
    int flowsGeneration_ = -1;
    physics::Scene active_;
    physics::ImageSystem flows_;
    bool flowsOk_ = false;
    struct VTyp {
        double x0 = 0, x1 = 0, y0 = 0, y1 = 0;
        int generation = -2;
        double v = 0;
    } vtyp_;
};

}  // namespace flowy::beaver
