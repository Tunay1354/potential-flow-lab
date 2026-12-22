// tour.h — the beaver's guided tour (1.x app/beaver/tour.py): first start, or Help → Beaver → Show me around. A game-like
// tutorial that shows each part of the window and lets the user DO the main things — add a uniform flow and a doublet,
// edit an element, move one, change a setting, start the animation — then leaves an empty plot.
//
// Every step has a text, the part of the window it is about (highlighted; the beaver goes next to it, his bubble never
// covers it) and either nothing to wait for (a reading step) or an action the user has to do (the window tells the
// tour: added / edited / mouse_mode / moved / setting / view_mode; then it goes on by itself).
//
// While the tour runs the window is locked: a click, double-click, wheel or right-click only reaches what the step
// allows (Step::allow, checked by allows()); the mouse still hovers everywhere. Keys: Enter / Space / → = next (an
// action step: skip it), ← = the step before (what was done there and after is taken back), Esc = end the tour; every
// other key is swallowed except the ones a step asks for (M in the Move step). The bubble has the same as buttons (End
// tour, Back, Next / Skip); a click on the bubble or the beaver = next in a reading step. A slider step goes on when the
// slider is let go, not while it is dragged.
//
// Sub-steps: while an element is dragged from the palette the plot is highlighted ("drag"); while an element dialog is
// open the beaver stands beside it and explains it ("dialog"; Apply goes on, Cancel back); a doublet dialog showing the
// "doublet axis not along the flow" warning gets a hint (the angle that fixes it).
#pragma once

#include <QPointF>
#include <QPointer>
#include <QRectF>
#include <QString>
#include <QVariant>

#include <map>
#include <optional>
#include <set>
#include <vector>

class QEvent;
class QObject;
class QWidget;
class QToolButton;

namespace flowy {
class MainWindow;
class ElementDialog;
}

namespace flowy::beaver {

class Beaver;
class Spotlight;

struct Step {
    QString text;
    QString target;            // what to highlight (Tour::rectOf); empty: nothing
    QString waitEvent;         // the action the user has to do (empty: just read) …
    QString waitValue;         // … and its value (empty: any)
    QString where = QStringLiteral("auto");   // where the beaver stands: right / left / below / inside / perch
    QString enter;             // something the tour does first ("clear")
    QString allow;             // what the mouse may use (Tour::allows); empty: nothing
    std::vector<int> keys;     // keys that keep their normal meaning in this step (M = Move mode)
};

const std::vector<Step> &tourSteps();

inline const QString END_BUTTON = QStringLiteral("End tour");          // Esc does the same
inline const QString NEXT_BUTTON = QStringLiteral("Next \u203a");      // Enter / Space / a click on the bubble
inline const QString SKIP_BUTTON = QStringLiteral("Skip");             // an action step: Enter / Space do the same
inline const QString BACK_BUTTON = QStringLiteral("\u2039 Back");       // ← does the same
inline constexpr double TAIL_ROOM = 16;                                // px: the bubble's tail and margin
inline constexpr double HINT_EVERY_S = 0.25;   // how often an open doublet dialog is checked for the warning

QString tourDeg(double x);     // an angle as a person writes it: 0, 30, 12.5, −45 (round-off is 0)

class Tour {
public:
    Tour(Beaver *beaver, MainWindow *window, Spotlight *spotlight);

    bool active() const { return active_; }
    int index() const { return i_; }
    const Step *step() const;
    QString sub() const { return sub_; }
    QString hint() const { return hint_; }
    bool waitingAfterDone() const { return doneWait_.has_value(); }

    void start();
    void next();                 // Enter / Space / → / Next: finish the typing, or go on (an action step: skip it)
    void back();                 // ← / Back: the step before; what was done since it began is taken back
    void click();                // a click on the bubble or on the beaver: next in a reading step
    void button(int k);          // the bubble's buttons (by their text): End tour, Back, Next / Skip
    void notify(const QString &event, const QVariant &value, ElementDialog *dialog = nullptr);
    void advance(double dt);
    void end(bool completed);
    bool isDone(std::optional<int> i = std::nullopt) const;
    QString tag() const;         // "tour 3/19", or "your turn · 4/19" in an action step not done yet

    // the lock
    bool allows(QObject *obj, QEvent *event) const;
    bool allowsKey(int key) const;
    bool mayAdd(const QString &key) const;
    bool mayEdit(const QString &kind) const;

    // geometry (window coordinates)
    std::optional<QRectF> targetRect() const;
    std::optional<QRectF> avoidRect() const;     // what the bubble must not cover
    std::optional<QRectF> rectOf(const QString &target) const;
    QToolButton *paletteButton(const QString &key) const;

private:
    void show();
    void resetStep();
    bool prepare(const Step &s);
    void takeBack(int j);
    void completed();
    std::optional<long> modelMark() const;
    QString dialogText() const;
    QString alignmentHint() const;
    void updateHint();
    std::optional<QPointF> feetNow(std::optional<QRectF> rect) const;
    std::optional<QPointF> feetBesideDialog(std::optional<QRectF> r) const;
    std::optional<QPointF> feet(std::optional<QRectF> rect, const QString &where) const;
    QRectF mapRect(const QWidget *w) const;
    bool onElementRow(QObject *obj, QEvent *event, const QString &kind) const;

    Beaver *beaver_;
    MainWindow *win_;
    Spotlight *spot_;
    int i_ = -1;
    std::optional<double> doneWait_;     // seconds until "next" after the user did the action
    bool active_ = false;
    QString sub_;                        // "", "drag" (palette → plot), "drag_end", "dialog"
    double subT_ = 0.0;
    QPointer<ElementDialog> dialog_;     // the open element dialog (sub "dialog")
    QString dialogKind_ = QStringLiteral("add");
    std::map<QString, int> restore_;     // slider positions the tour changed: put back at the end
    std::set<int> done_;                 // steps whose action the user did
    std::map<int, std::pair<std::optional<long>, std::optional<int>>> marks_;   // step → (undo top, slider) at start
    QString released_;                   // a slider step: changed, waiting for the slider to be let go
    QString hint_;                       // the alignment hint shown beside a doublet dialog
    double hintT_ = 0.0;
    bool warned_ = false;                // the alignment warning was explained once …
    bool longHint_ = true;               // … so this dialog explains it (true) or only reminds (false)
};

}  // namespace flowy::beaver
