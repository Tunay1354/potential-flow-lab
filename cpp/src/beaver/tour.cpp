#include "beaver/tour.h"

#include "app_info.h"
#include "beaver/beaver.h"
#include "beaver/bubble.h"
#include "beaver/spotlight.h"
#include "chrome/header.h"
#include "chrome/palette.h"
#include "model/scene_model.h"
#include "physics/validation.h"
#include "plot/plot_widget.h"
#include "window/element_dialog.h"
#include "window/main_window.h"
#include "window/panels.h"
#include "window/plot_card.h"

#include <QAbstractScrollArea>
#include <QCheckBox>
#include <QDockWidget>
#include <QMenuBar>
#include <QMouseEvent>
#include <QScrollArea>
#include <QScrollBar>
#include <QSlider>
#include <QStyle>
#include <QStyleOptionViewItem>
#include <QToolButton>
#include <QTreeWidget>
#include <QWheelEvent>

#include <cmath>
#include <limits>

namespace flowy::beaver {

namespace {

QString steps(const char *s) { return QString::fromUtf8(s); }

// what the beaver says beside an open element dialog
const QString DIALOG_ADD = QStringLiteral(
    "This is where the numbers go. Change them if you like (Tab moves to the next box), then press APPLY. Cancel "
    "takes you back.");
const QString DIALOG_EDIT = QStringLiteral("Make the doublet stronger: type a bigger mu, for example 2, then press APPLY.");
const QString DRAG_TEXT = QStringLiteral("Now let go over the plot, where you want it.");
const QString DONE_TEXT = QStringLiteral("Done already: Next goes on, or do it again.");
const QString GPU_OFF_TEXT = QStringLiteral(" (Not on this computer: point at it to see why.)");
// a doublet dialog showing the alignment warning (physics::doubletMisalignment): the first time …
const QString ALIGN_TEXT = QStringLiteral(
    "See the warning? The doublet must point the same way as the flow. Your uniform flow goes at %1\u00b0 (its angle "
    "\u03b1), so set Orientation \u03b4 to %2\u00b0 too, and the warning goes away.");
const QString ALIGN_TEXT_REVERSED = QStringLiteral(
    "See the warning? Your uniform flow goes at %1\u00b0 (its angle \u03b1). With a negative strength the doublet "
    "points the other way round: set Orientation \u03b4 to %2\u00b0, and the warning goes away.");
const QString ALIGN_TEXT_OTHER = QStringLiteral(
    "See the warning? The other elements turn the flow at the doublet to %1\u00b0. Set Orientation \u03b4 to %2\u00b0, "
    "and the warning goes away.");
// … and again later (short: any angle is fine)
const QString ALIGN_AGAIN_TEXT =
    QStringLiteral("That warning again: pick any angle you like and go on. With \u03b4 = %1\u00b0 it goes away.");
const QString GONE_TEXT = QStringLiteral("That's it: the warning is gone.");

QScrollArea *scrollAreaOf(QWidget *w) {
    while (w && !qobject_cast<QScrollArea *>(w))
        w = w->parentWidget();
    return qobject_cast<QScrollArea *>(w);
}

}  // namespace

QString tourDeg(double x) {
    double v = std::nearbyint(x * 10.0) / 10.0;
    if (std::abs(v) < 0.05)
        v = 0.0;
    QString s = QString::number(v, 'g', 12);
    return s.replace(QLatin1Char('-'), QChar(0x2212));
}

const std::vector<Step> &tourSteps() {
    static const std::vector<Step> s = [] {
        std::vector<Step> v;
        auto add = [&v](QString text, QString target, QString wait = {}, QString value = {}, QString where = {},
                        QString allow = {}) {
            Step st;
            st.text = std::move(text);
            st.target = std::move(target);
            st.waitEvent = std::move(wait);
            st.waitValue = std::move(value);
            if (!where.isEmpty())
                st.where = std::move(where);
            st.allow = std::move(allow);
            v.push_back(st);
        };
        const QString app = QString::fromUtf8(app_info::APP_NAME);
        add(QStringLiteral("Welcome to %1! I'll show you around in two minutes. Let's start with an empty sheet.").arg(app),
            {}, {}, {}, QStringLiteral("inside"));
        v.back().enter = QStringLiteral("clear");
        add(steps("This is the plot. Everything you build shows up here: streamlines, stagnation points, colours and "
                  "animations. Try it: scroll to zoom, drag to pan."),
            QStringLiteral("plot"), {}, {}, QStringLiteral("inside"), QStringLiteral("plot"));
        add(steps("This is the ADD palette: the building blocks of potential flow. Uniform flow, source, vortex, doublet, "
                  "sector flow and walls. Point at one to see what it is."),
            QStringLiteral("palette"), {}, {}, QStringLiteral("right"));
        add(steps("Let's build something! Drag a UNIFORM flow from here onto the plot (a click works too)."),
            QStringLiteral("palette:uniform"), QStringLiteral("added"), QStringLiteral("uniform"), QStringLiteral("right"),
            QStringLiteral("palette:uniform"));
        add(steps("Streamlines! Each line follows the flow. A uniform flow is just parallel lines, so let's make it more "
                  "interesting."),
            QStringLiteral("plot"), {}, {}, QStringLiteral("inside"), QStringLiteral("plot"));
        add(steps("Now drag a DOUBLET to the middle of the plot (a click works too). Uniform flow + doublet = the flow "
                  "round a cylinder."),
            QStringLiteral("palette:doublet"), QStringLiteral("added"), QStringLiteral("doublet"), QStringLiteral("right"),
            QStringLiteral("palette:doublet"));
        add(steps("That's a cylinder! The crossed circles are stagnation points: the flow stops there, V = 0 and Cp = 1."),
            QStringLiteral("plot"), {}, {}, QStringLiteral("inside"), QStringLiteral("plot"));
        add(steps("Your elements are listed here. Double-click the DOUBLET row to edit it."), QStringLiteral("elements"),
            QStringLiteral("edited"), QStringLiteral("doublet"), QStringLiteral("left"), QStringLiteral("elements:doublet"));
        add(steps("Elements can also be moved with the mouse. Press MOVE (or the M key)."), QStringLiteral("move"),
            QStringLiteral("mouse_mode"), QStringLiteral("move"), QStringLiteral("below"), QStringLiteral("move"));
        v.back().keys = {Qt::Key_M};
        add(steps("Now grab the doublet's orange symbol on the plot and drag it to a new place."), QStringLiteral("plot"),
            QStringLiteral("moved"), {}, QStringLiteral("inside"), QStringLiteral("plot_move"));
        add(steps("Plot settings: line density, arrows, colour maps of Cp and speed, phi lines, solid bodies, surface "
                  "pressure with lift and drag."),
            QStringLiteral("settings"), {}, {}, QStringLiteral("left"));
        add(steps("Try one: drag the DENSITY slider and watch the streamlines."), QStringLiteral("slider:density"),
            QStringLiteral("setting"), QStringLiteral("density"), QStringLiteral("left"), QStringLiteral("slider:density"));
        add(steps("Time for some motion: click PARTICLES."), QStringLiteral("particles"), QStringLiteral("view_mode"),
            QStringLiteral("particles"), QStringLiteral("below"), QStringLiteral("particles"));
        add(steps("Particles ride the flow, colour = speed. PULSES shows pulses running along the streamlines, STATIC "
                  "brings back the arrows. Space pauses."),
            QStringLiteral("plot"), {}, {}, QStringLiteral("inside"), QStringLiteral("plot"));
        add(steps("EXPORT saves a figure (PNG, SVG, PDF), an animation (GIF, MP4) or the numbers (CSV) for your report."),
            QStringLiteral("export"), {}, {}, QStringLiteral("below"));
        add(steps("File: save and open your scenes. Presets: ready-made scenes, with the assignment's verification cases."),
            QStringLiteral("menu:File"), {}, {}, QStringLiteral("below"));
        add(steps("Help: Run verification checks the program against the theory, and this tour lives there too."),
            QStringLiteral("menu:Help"), {}, {}, QStringLiteral("below"));
        // (2.0: the box switches at once, no restart; the arrow opens the graphics card panel)
        add(steps("The GPU box: your graphics card draws the plot, smooth and fast. Untick it and the processor draws "
                  "the same picture. The arrow beside it: what the card is doing and the frame rate."),
            QStringLiteral("gpu"), {}, {}, QStringLiteral("below"));
        add(steps("And me! Drag me onto the plot for fun, and click me (or press P) whenever you need help. You'll find "
                  "me on my shelf. Have fun!"),
            QStringLiteral("perch"), {}, {}, QStringLiteral("perch"));
        return v;
    }();
    return s;
}

Tour::Tour(Beaver *beaver, MainWindow *window, Spotlight *spotlight) : beaver_(beaver), win_(window), spot_(spotlight) {}

const Step *Tour::step() const {
    const auto &s = tourSteps();
    return i_ >= 0 && i_ < int(s.size()) ? &s[size_t(i_)] : nullptr;
}

// ------------------------------------------------------------------------------------------------ control
void Tour::start() {
    active_ = true;
    i_ = -1;
    restore_.clear();
    done_.clear();
    marks_.clear();
    warned_ = false;
    doneWait_.reset();
    beaver_->bubble()->clear();                          // a remark still typing must not hold up step 1
    if (QWidget *fw = win_->focusWidget())
        fw->clearFocus();                                // (a text field must not keep Enter / Space)
    win_->setFocus();
    next();
}

void Tour::next() {
    SpeechBubble *b = beaver_->bubble();
    if (b->typing() && !doneWait_) {
        b->finishTyping();
        return;
    }
    ++i_;
    resetStep();
    if (i_ >= int(tourSteps().size())) {
        end(true);
        return;
    }
    const Step &s = *step();
    if (s.enter == QLatin1String("clear")) {
        win_->setViewMode(QStringLiteral("static"));
        win_->setMouseMode(QStringLiteral("select"));
        win_->sceneModel().markClean();                  // (the beaver asked before the tour: Beaver::startTour)
        win_->newScene();
    }
    if (s.waitEvent == QLatin1String("mouse_mode") && win_->mouseMode() == s.waitValue && !done_.count(i_)) {
        next();                                          // already in Move mode: straight to the drag
        return;
    }
    if (!prepare(s)) {                                   // (e.g. its panel section is hidden): skip it
        b->finishTyping();
        next();
        return;
    }
    std::optional<int> sliderValue;
    if (s.target.startsWith(QLatin1String("slider:"))) {
        const QString key = s.target.section(QLatin1Char(':'), 1);
        if (QSlider *sl = win_->settingsPanel()->slider(key)) {
            sliderValue = sl->value();
            restore_.emplace(key, sl->value());          // (the first position only)
        }
    }
    marks_[i_] = {modelMark(), sliderValue};             // how things were when this step began
    show();
}

std::optional<long> Tour::modelMark() const { return win_->sceneModel().topId(); }

void Tour::back() {
    if (i_ <= 0 || !sub_.isEmpty() || doneWait_)
        return;
    int j = i_ - 1;
    while (j > 0 && !prepare(tourSteps()[size_t(j)]))     // (a hidden section: that step is skipped back too)
        --j;
    i_ = j;
    resetStep();
    takeBack(j);
    prepare(*step());
    show();
}

// undo what happened since step j began (it is shown fresh again)
void Tour::takeBack(int j) {
    const Step &s = tourSteps()[size_t(j)];
    const auto it = marks_.find(j);
    const std::optional<long> mark = it != marks_.end() ? it->second.first : modelMark();
    constexpr int NONE = std::numeric_limits<int>::min();
    const int sliderValue = it != marks_.end() && it->second.second ? *it->second.second : NONE;
    model::SceneModel &model = win_->sceneModel();
    for (int k = 0; k < 100; ++k) {                      // (the tour's own few steps; never the user's earlier work)
        if (modelMark() == mark || !model.canUndo())
            break;
        model.undo();
    }
    if (s.waitEvent == QLatin1String("mouse_mode") && win_->mouseMode() == s.waitValue)
        win_->setMouseMode(QStringLiteral("select"));
    else if (s.waitEvent == QLatin1String("view_mode") && win_->viewMode() == s.waitValue)
        win_->setViewMode(QStringLiteral("static"));
    else if (s.waitEvent == QLatin1String("setting") && sliderValue != NONE)
        if (QSlider *sl = win_->settingsPanel()->slider(s.waitValue))
            sl->setValue(sliderValue);
    for (auto d = done_.begin(); d != done_.end();)
        d = *d >= j ? done_.erase(d) : std::next(d);
}

void Tour::resetStep() {
    doneWait_.reset();
    sub_.clear();
    dialog_ = nullptr;
    released_.clear();
    hint_.clear();
}

bool Tour::isDone(std::optional<int> iOpt) const {
    const int i = iOpt ? *iOpt : i_;
    const auto &all = tourSteps();
    if (i < 0 || i >= int(all.size()) || all[size_t(i)].waitEvent.isEmpty())
        return false;
    const Step &s = all[size_t(i)];
    if (s.waitEvent == QLatin1String("mouse_mode") && win_->mouseMode() == s.waitValue)
        return true;
    if (s.waitEvent == QLatin1String("view_mode") && win_->viewMode() == s.waitValue)
        return true;
    return done_.count(i) > 0;
}

// the step's part visible: its panel open, a slider scrolled into view (the lock stops the user from scrolling);
// false: it cannot be shown (a hidden section), the step is skipped
bool Tour::prepare(const Step &s) {
    const QString &t = s.target;
    if (t == QLatin1String("elements") && !win_->elementsDock()->isVisible())
        win_->elementsDock()->show();
    if (t == QLatin1String("settings") || t.startsWith(QLatin1String("slider:"))) {
        if (!win_->settingsDock()->isVisible())
            win_->settingsDock()->show();
        QSlider *density = win_->settingsPanel()->slider(QStringLiteral("density"));
        QScrollArea *area = scrollAreaOf(density ? static_cast<QWidget *>(density) : win_->settingsPanel());
        if (t == QLatin1String("settings") && area)
            area->verticalScrollBar()->setValue(0);
        if (t.startsWith(QLatin1String("slider:"))) {
            QSlider *sl = win_->settingsPanel()->slider(t.section(QLatin1Char(':'), 1));
            if (!sl || !sl->isVisibleTo(win_->settingsDock()))
                return false;
            if (area)
                area->ensureWidgetVisible(sl, 40, 60);
        }
    }
    return true;
}

void Tour::click() {
    const Step *s = step();
    if (!s || !sub_.isEmpty() || doneWait_)
        return;
    if (beaver_->bubble()->typing())
        beaver_->bubble()->finishTyping();
    else if (s->waitEvent.isEmpty())
        next();
}

void Tour::button(int k) {
    const QStringList &btns = beaver_->bubble()->buttons();
    const QString label = k >= 0 && k < btns.size() ? btns[k] : QString();
    if (label == END_BUTTON)
        end(false);
    else if (label == BACK_BUTTON)
        back();
    else if ((label == NEXT_BUTTON || label == SKIP_BUTTON) && sub_.isEmpty() && !doneWait_)
        next();
}

void Tour::show() {
    const Step *s = step();
    if (!s)
        return;
    const auto rect = targetRect();
    spot_->showOn(rect);
    spot_->raise();
    beaver_->tourGoto(feetNow(rect));
    SpeechBubble *bub = beaver_->bubble();
    SpeechBubble::Options o;
    o.sticky = true;
    o.title = name().toUpper();
    o.tag = tag();
    QStringList back;
    if (i_ > 0)
        back.append(BACK_BUTTON);
    QString text;
    if (sub_ == QLatin1String("dialog")) {
        text = dialogText();
    } else if (sub_ == QLatin1String("drag")) {
        text = DRAG_TEXT;
    } else if (!s->waitEvent.isEmpty() && isDone()) {
        text = s->text + QLatin1Char(' ') + DONE_TEXT;
        o.buttons = QStringList{END_BUTTON} + back + QStringList{NEXT_BUTTON};
        o.primary = 1 + int(back.size());
    } else if (!s->waitEvent.isEmpty()) {
        text = s->text;
        o.buttons = QStringList{END_BUTTON} + back + QStringList{SKIP_BUTTON};
    } else {
        text = s->text;
        if (s->target == QLatin1String("gpu") && !win_->header()->plank()->gpu()->isEnabled())
            text += GPU_OFF_TEXT;
        o.buttons = QStringList{END_BUTTON} + back + QStringList{NEXT_BUTTON};
        o.primary = 1 + int(back.size());
    }
    bub->say(text, o);
    beaver_->placeBubble();
}

QString Tour::dialogText() const {
    const QString base = dialogKind_ == QLatin1String("edit") ? DIALOG_EDIT : DIALOG_ADD;
    return hint_.isEmpty() ? base : base + QLatin1Char('\n') + hint_;
}

// the open dialog is a doublet's and shows the "axis not along the flow" warning: what fixes it (the first time with
// the uniform flow's angle; later short); "" when there is no such warning
QString Tour::alignmentHint() const {
    if (!dialog_)
        return QString();
    const physics::Element e = dialog_->element();
    if (e.type != physics::ElementType::Doublet)
        return QString();
    const QVariant rowV = dialog_->property("tour_row");
    const std::optional<int> row = rowV.isValid() && rowV.toInt() >= 0 ? std::optional<int>(rowV.toInt()) : std::nullopt;
    std::optional<physics::Misalignment> found;
    try {
        const auto [cand, issues] = model::previewChange(win_->sceneModel().elements(), e, row);
        const int idx = row ? *row : int(cand.size()) - 1;
        for (const auto &[i, m] : physics::doubletMisalignment(cand))
            if (i == idx)
                found = m;
    } catch (const std::exception &) {
        return QString();                                // (invalid numbers typed: no hint)
    }
    if (!found)
        return QString();
    if (!longHint_)                                      // explained in an earlier dialog already: short
        return ALIGN_AGAIN_TEXT.arg(tourDeg(found->want));
    double d = std::fmod(found->want - found->angle + 180.0, 360.0);
    if (d < 0)
        d += 360.0;
    const QString &text = !found->onlyUniform ? ALIGN_TEXT_OTHER
                          : std::abs(d - 180.0) < 1e-9 ? ALIGN_TEXT
                                                       : ALIGN_TEXT_REVERSED;
    return text.arg(tourDeg(found->angle), tourDeg(found->want));
}

// the doublet dialog's warning came or went (numbers typed). What he said stays (the explanation must not vanish when
// the angle is fixed); the warning gone: a short "that's it" is added; back again: the line without it. Only new text
// is typed on.
void Tour::updateHint() {
    QString hint = alignmentHint();
    if (hint.isEmpty() && !hint_.isEmpty()) {           // fixed: keep the explanation, add the good news
        const QString base = hint_.endsWith(GONE_TEXT) ? hint_.left(hint_.size() - GONE_TEXT.size() - 1) : hint_;
        hint = base + QLatin1Char(' ') + GONE_TEXT;
    }
    if (hint == hint_)
        return;
    SpeechBubble *bub = beaver_->bubble();
    const QString oldText = dialogText();
    const double oldShown = bub->shownCount();
    hint_ = hint;
    if (!hint.isEmpty() && longHint_ && !hint.endsWith(GONE_TEXT))
        warned_ = true;
    const QString newText = dialogText();
    int same = 0;                                        // (typed on from where the texts differ)
    while (same < std::min(oldText.size(), newText.size()) && oldText[same] == newText[same])
        ++same;
    SpeechBubble::Options o;
    o.sticky = true;
    o.title = name().toUpper();
    o.tag = tag();
    bub->say(newText, o);
    bub->setShownCount(std::min(oldShown, double(same)));
    beaver_->placeBubble();
}

QString Tour::tag() const {
    const Step *s = step();
    const QString n = QStringLiteral("%1/%2").arg(i_ + 1).arg(tourSteps().size());
    const bool turn = s && !s->waitEvent.isEmpty() && sub_.isEmpty() && !isDone();
    return turn ? QStringLiteral("your turn \u00b7 ") + n : QStringLiteral("tour ") + n;
}

void Tour::notify(const QString &event, const QVariant &value, ElementDialog *dialog) {
    const Step *s = step();
    if (!active_ || !s || doneWait_)
        return;
    if (event == QLatin1String("palette_drag")) {
        if (s->allow == QStringLiteral("palette:") + value.toString()) {
            sub_ = QStringLiteral("drag"), subT_ = 0.0;
            show();
            spot_->repaint();                            // (the drag runs its own event loop)
        }
        return;
    }
    if (event == QLatin1String("palette_drag_end")) {
        if (sub_ == QLatin1String("drag"))
            sub_ = QStringLiteral("drag_end"), subT_ = 0.0;   // a drop opens the dialog right after this
        return;
    }
    if (event == QLatin1String("dialog_open")) {         // value: "add" / "edit"
        sub_ = QStringLiteral("dialog");
        dialog_ = dialog;
        dialogKind_ = value.toString();
        hintT_ = 0.0;
        longHint_ = !warned_;                            // the first dialog with the warning explains it
        hint_ = alignmentHint();
        if (!hint_.isEmpty() && longHint_)
            warned_ = true;
        show();
        return;
    }
    if (event == QLatin1String("dialog_closed")) {       // value: [accepted, changed]
        const QVariantList v = value.toList();
        const bool accepted = v.value(0).toBool(), changed = v.value(1).toBool();
        if (sub_ == QLatin1String("dialog")) {
            sub_.clear();
            dialog_ = nullptr;
            hint_.clear();
            if (accepted && !changed && s->waitEvent == QLatin1String("edited")) {
                completed();                             // Apply without a change: he got the idea, go on
                return;
            }
            show();
        }
        return;
    }
    if (s->waitEvent.isEmpty())
        return;
    if (s->waitEvent == event && (s->waitValue.isEmpty() || s->waitValue == value.toString())) {
        if (event == QLatin1String("setting")) {
            if (QSlider *sl = win_->settingsPanel()->slider(value.toString()); sl && sl->isSliderDown()) {
                released_ = value.toString();            // dragged: goes on when the slider is let go
                return;
            }
        }
        completed();
    }
}

// the step's action is done: "Nice!", then the next step
void Tour::completed() {
    done_.insert(i_);
    doneWait_ = 1.0;
    released_.clear();
    sub_.clear();
    dialog_ = nullptr;
    hint_.clear();
    SpeechBubble::Options o;
    o.sticky = true;
    o.title = name().toUpper();
    o.tag = QStringLiteral("tour %1/%2").arg(i_ + 1).arg(tourSteps().size());
    beaver_->bubble()->say(beaver_->picker().pick(QStringLiteral("tour_nice")), o);
    beaver_->placeBubble();
}

bool Tour::mayAdd(const QString &key) const {
    const Step *s = step();
    return s && s->allow == QStringLiteral("palette:") + key && !doneWait_ &&
           (sub_.isEmpty() || sub_ == QLatin1String("drag") || sub_ == QLatin1String("drag_end"));
}

bool Tour::mayEdit(const QString &kind) const {
    const Step *s = step();
    return s && s->allow == QStringLiteral("elements:") + kind && !doneWait_ && sub_.isEmpty();
}

void Tour::advance(double dt) {
    spot_->advance(dt);
    if (doneWait_) {
        *doneWait_ -= dt;
        if (*doneWait_ <= 0) {
            doneWait_.reset();
            beaver_->bubble()->clear();
            next();
        }
        return;
    }
    if (!released_.isEmpty()) {
        QSlider *sl = win_->settingsPanel()->slider(released_);
        if (!sl || !sl->isSliderDown()) {
            completed();
            return;
        }
    }
    if (sub_ == QLatin1String("drag_end")) {
        subT_ += dt;
        if (subT_ > 0.3) {                               // let go somewhere else: back to the step
            sub_.clear();
            show();
        }
        return;
    }
    if (step()) {                                        // keep the highlight on its widget (resizes, docks)
        const auto rect = targetRect();
        spot_->showOn(rect);
        if (sub_ == QLatin1String("dialog")) {
            hintT_ += dt;
            if (hintT_ >= HINT_EVERY_S) {                // the doublet warning came / went (numbers typed)
                hintT_ = 0.0;
                updateHint();
            }
            beaver_->tourGoto(feetNow(rect));
            beaver_->placeBubble();
        }
    }
}

void Tour::end(bool completedTour) {
    active_ = false;
    spot_->hide();
    i_ = -1;
    resetStep();
    for (const auto &[key, pos] : restore_)              // settings the tour changed (the Density slider)
        if (QSlider *sl = win_->settingsPanel()->slider(key))
            sl->setValue(pos);
    restore_.clear();
    beaver_->tourEnded(completedTour);
    win_->setMouseMode(QStringLiteral("select"));
    if (completedTour) {                                 // an empty plot, as at the start
        win_->setViewMode(QStringLiteral("static"));
        win_->sceneModel().markClean();
        win_->newScene();
    }
}

// ------------------------------------------------------------------------------------------------ the lock
bool Tour::allows(QObject *obj, QEvent *event) const {
    const Step *s = step();
    if (!s || doneWait_ || !sub_.isEmpty() || s->allow.isEmpty())
        return false;
    const QEvent::Type t = event->type();
    if (t == QEvent::ContextMenu)
        return false;
    Qt::MouseButton button = Qt::NoButton;
    if (t == QEvent::MouseButtonPress || t == QEvent::MouseButtonDblClick)
        button = static_cast<QMouseEvent *>(event)->button();
    const bool left = t == QEvent::Wheel || button == Qt::LeftButton;
    const QString &a = s->allow;
    if (a == QLatin1String("plot") || a == QLatin1String("plot_move")) {   // zoom, pan (Move mode: drag an element)
        QWidget *plot = win_->plot();
        auto *w = qobject_cast<QWidget *>(obj);
        const bool inside = w && (w == plot || plot->isAncestorOf(w));
        return inside && t != QEvent::MouseButtonDblClick && (left || button == Qt::MiddleButton);
    }
    if (!left)
        return false;
    if (a.startsWith(QLatin1String("palette:")))
        return obj == paletteButton(a.section(QLatin1Char(':'), 1)) && t != QEvent::Wheel;
    if (a == QLatin1String("elements:doublet"))
        return onElementRow(obj, event, QStringLiteral("doublet"));
    if (a == QLatin1String("move"))
        return obj == win_->card()->bar()->modeButton(QStringLiteral("move")) && t != QEvent::Wheel;
    if (a == QLatin1String("particles"))
        return obj == win_->card()->bar()->viewButton(QStringLiteral("particles")) && t != QEvent::Wheel;
    if (a.startsWith(QLatin1String("slider:")))
        return obj == win_->settingsPanel()->slider(a.section(QLatin1Char(':'), 1));
    return false;
}

bool Tour::allowsKey(int key) const {
    const Step *s = step();
    return s && sub_.isEmpty() && !doneWait_ && std::find(s->keys.begin(), s->keys.end(), key) != s->keys.end();
}

// a press / double-click on the row of an element of type `kind`, not on its check box
bool Tour::onElementRow(QObject *obj, QEvent *event, const QString &kind) const {
    QTreeWidget *tree = win_->elementsPanel()->tree();
    if (obj != tree->viewport() || event->type() == QEvent::Wheel)
        return false;
    const QPoint pos = static_cast<QMouseEvent *>(event)->position().toPoint();
    QTreeWidgetItem *item = tree->itemAt(pos);
    if (!item)
        return false;
    const int row = tree->indexOfTopLevelItem(item);
    const auto &els = win_->sceneModel().elements();
    if (row < 0 || row >= int(els.size()) || QString::fromLatin1(els[size_t(row)].info().key) != kind)
        return false;
    QStyleOptionViewItem opt;
    opt.initFrom(tree);
    opt.rect = tree->visualItemRect(item);
    opt.features |= QStyleOptionViewItem::HasCheckIndicator;
    const QRect box = tree->style()->subElementRect(QStyle::SE_ItemViewItemCheckIndicator, &opt, tree);
    return !box.adjusted(-4, -6, 4, 6).contains(pos);    // (a little margin round the box)
}

// ------------------------------------------------------------------------------------------------ geometry
std::optional<QRectF> Tour::targetRect() const {
    if (sub_ == QLatin1String("drag") || sub_ == QLatin1String("drag_end"))
        return rectOf(QStringLiteral("plot"));
    if (sub_ == QLatin1String("dialog") && dialog_) {
        if (!dialog_->isVisible())
            return std::nullopt;                         // (tests: a dialog that is never shown)
        const QRect g = dialog_->frameGeometry();
        const QPoint p = win_->mapFromGlobal(g.topLeft());
        return QRectF(p.x(), p.y(), g.width(), g.height());
    }
    const Step *s = step();
    return s ? rectOf(s->target) : std::nullopt;
}

std::optional<QRectF> Tour::avoidRect() const {
    const Step *s = step();
    if (!s || (sub_.isEmpty() && (s->where == QLatin1String("inside") || s->where == QLatin1String("perch"))) ||
        sub_ == QLatin1String("drag") || sub_ == QLatin1String("drag_end"))
        return std::nullopt;
    const auto r = targetRect();
    if (!r)
        return std::nullopt;
    constexpr double m = SPOT_PAD + 4;
    return r->adjusted(-m, -m, m, m);
}

std::optional<QPointF> Tour::feetNow(std::optional<QRectF> rect) const {
    if (sub_ == QLatin1String("dialog"))
        return feetBesideDialog(rect);
    if (sub_ == QLatin1String("drag") || sub_ == QLatin1String("drag_end"))
        return beaver_->tourFeet();                      // he stays where he is
    const Step *s = step();
    if (rect && s->target.startsWith(QLatin1String("slider:"))) {
        const QRectF dock = mapRect(win_->settingsDock());   // outside the panel, level with the slider
        rect = QRectF(dock.left(), rect->top(), rect->right() - dock.left(), rect->height());
    }
    return feet(rect, s->where);
}

// next to the open dialog, on a side with room for him AND his bubble (left, right, below, above), so the bubble never
// covers the dialog (a separate window: it would hide the bubble)
std::optional<QPointF> Tour::feetBesideDialog(std::optional<QRectF> r) const {
    if (!r)
        return std::nullopt;
    const double W = win_->width(), H = win_->height();
    const double top = beaver_->rulerBottomY() + 10;
    const QRectF box = beaver_->bubble()->boxSize();
    const double bw = box.width() + 2 * TAIL_ROOM + 90;  // bubble + his body beside it
    const double bh = box.height() + 90;
    if (r->left() > bw)
        return QPointF(r->left() - 50, std::min(r->center().y() + 30, H - 40));
    if (W - r->right() > bw)
        return QPointF(r->right() + 50, std::min(r->center().y() + 30, H - 40));
    if (H - r->bottom() > bh)
        return QPointF(std::max(60.0, r->left() + 40), std::min(r->bottom() + 90, H - 30));
    if (r->top() - top > bh)
        return QPointF(std::max(60.0, r->left() + 40), r->top() - 20);
    return QPointF(60.0, H - 40);                        // (a tiny window: bottom left)
}

QRectF Tour::mapRect(const QWidget *w) const {
    const QPoint p = w->mapTo(win_, QPoint(0, 0));
    return QRectF(p.x(), p.y(), w->width(), w->height());
}

QToolButton *Tour::paletteButton(const QString &key) const {
    for (QToolButton *b : win_->palette()->findChildren<QToolButton *>())
        if (b->property("element_key").toString() == key)
            return b;
    return nullptr;
}

std::optional<QRectF> Tour::rectOf(const QString &target) const {
    if (target.isEmpty())
        return std::nullopt;
    if (target == QLatin1String("plot"))
        return beaver_->plotRect();
    if (target == QLatin1String("palette"))
        return mapRect(win_->palette());
    if (target.startsWith(QLatin1String("palette:"))) {
        QToolButton *b = paletteButton(target.section(QLatin1Char(':'), 1));
        return mapRect(b ? static_cast<QWidget *>(b) : win_->palette());
    }
    if (target == QLatin1String("elements"))
        return mapRect(win_->elementsDock());
    if (target == QLatin1String("settings"))
        return mapRect(win_->settingsDock());
    if (target.startsWith(QLatin1String("slider:"))) {
        QSlider *sl = win_->settingsPanel()->slider(target.section(QLatin1Char(':'), 1));
        return mapRect(sl ? static_cast<QWidget *>(sl) : win_->settingsDock());
    }
    if (target == QLatin1String("move"))
        return mapRect(win_->card()->bar()->modeButton(QStringLiteral("move")));
    if (target == QLatin1String("particles"))
        return mapRect(win_->card()->bar()->viewButton(QStringLiteral("particles")));
    if (target == QLatin1String("export"))
        return mapRect(win_->card()->bar()->exportButton());
    if (target == QLatin1String("gpu"))
        return mapRect(win_->header()->plank()->gpu());
    if (target.startsWith(QLatin1String("menu:"))) {
        const QString nm = target.section(QLatin1Char(':'), 1);
        QMenuBar *mb = win_->header()->menuBar();
        for (QAction *a : mb->actions())
            if (a->text().remove(QLatin1Char('&')) == nm) {
                const QRect g = mb->actionGeometry(a);
                const QPoint p = mb->mapTo(win_, g.topLeft());
                return QRectF(p.x(), p.y(), g.width(), g.height());
            }
        return std::nullopt;
    }
    if (target == QLatin1String("perch")) {
        const QPointF p = beaver_->perchFeet();
        return QRectF(p.x() - 40, p.y() - 60, 80, 64);
    }
    return std::nullopt;
}

// where the beaver stands (his feet) for this step; nullopt: on his shelf
std::optional<QPointF> Tour::feet(std::optional<QRectF> rect, const QString &where) const {
    const double S = artScale(win_->devicePixelRatioF()) / win_->devicePixelRatioF();
    const QRectF plot = beaver_->plotRect();
    if (where == QLatin1String("perch"))
        return std::nullopt;
    if (where == QLatin1String("inside") || !rect)
        return QPointF(plot.left() + 70, plot.top() + 110);
    const double W = win_->width(), H = win_->height();
    if (where == QLatin1String("right") && rect->right() + 90 < W)
        return QPointF(rect->right() + 50, std::min(rect->center().y() + 30, H - 40));
    if (where == QLatin1String("left") && rect->left() - 90 > 0) {
        const double y = rect->height() > 200 ? rect->top() + 140 : rect->center().y() + 30;   // a panel / a slider
        return QPointF(rect->left() - 50, std::min(y, H - 40));
    }
    return QPointF(std::min(std::max(rect->center().x(), 60.0), W - 60), std::min(rect->bottom() + 20 + 30 * S, H - 40));
}

}  // namespace flowy::beaver
