#include "beaver/beaver.h"

#include "beaver/bubble.h"
#include "beaver/spotlight.h"
#include "beaver/tour.h"
#include "chrome/header.h"
#include "model/scene_model.h"
#include "physics/origin.h"
#include "physics/particles.h"
#include "plot/plot_widget.h"
#include "plot/pulse_lines.h"
#include "theme/theme.h"
#include "window/main_window.h"

#include <QAbstractSpinBox>
#include <QApplication>
#include <QCursor>
#include <QDateTime>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMouseEvent>
#include <QTime>
#include <QPainter>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>

namespace flowy::beaver {

using physics::cplx;
using physics::ElementType;

namespace {
constexpr double INF = std::numeric_limits<double>::infinity();
constexpr double PI = std::numbers::pi;

bool finite(cplx z) { return std::isfinite(z.real()) && std::isfinite(z.imag()); }

// the menu's items (the words' menu: Questions & answers, Show me around (tour), Tell me a fun fact, Nothing, thanks)
constexpr bool TOUR_READY = true;
enum MenuItem { MenuFaq = 0, MenuTour = 1, MenuFact = 2, MenuBye = 3 };
const QString SAVE_FIRST = QStringLiteral("Save first");                  // before a tour on a full plot
const QString CLEAR_AND_START = QStringLiteral("Clear and start \u203a");
// the lock: these mouse events reach only what the tour's step allows
bool tourMouse(QEvent::Type t) {
    return t == QEvent::MouseButtonPress || t == QEvent::MouseButtonDblClick || t == QEvent::Wheel ||
           t == QEvent::ContextMenu;
}

std::vector<double> arcLength(const std::vector<cplx> &pts) {
    std::vector<double> a(pts.size(), 0.0);
    for (size_t i = 1; i < pts.size(); ++i)
        a[i] = a[i - 1] + std::abs(pts[i] - pts[i - 1]);
    return a;
}

// numpy.interp along a polyline: the point at arc length s
cplx along(const std::vector<cplx> &pts, const std::vector<double> &arc, double s) {
    if (pts.empty())
        return 0.0;
    if (s <= arc.front())
        return pts.front();
    if (s >= arc.back())
        return pts.back();
    const size_t k = size_t(std::upper_bound(arc.begin(), arc.end(), s) - arc.begin());
    const double a0 = arc[k - 1], a1 = arc[k];
    const double w = a1 > a0 ? (s - a0) / (a1 - a0) : 0.0;
    return pts[k - 1] + w * (pts[k] - pts[k - 1]);
}

// the segment that holds arc length s (numpy.searchsorted, clamped to 1 … n − 1)
size_t segmentAt(const std::vector<double> &arc, double s) {
    size_t k = size_t(std::lower_bound(arc.begin(), arc.end(), s) - arc.begin());
    return std::min(std::max<size_t>(k, 1), arc.size() - 1);
}

bool insideLoops(const std::vector<std::vector<cplx>> &loops, cplx z) {
    bool in = false;
    for (const auto &loop : loops) {
        const size_t n = loop.size();
        for (size_t i = 0, j = n - 1; i < n; j = i++) {
            const cplx a = loop[i], b = loop[j];
            if ((a.imag() > z.imag()) != (b.imag() > z.imag()) &&
                z.real() < (b.real() - a.real()) * (z.imag() - a.imag()) / (b.imag() - a.imag()) + a.real())
                in = !in;
        }
    }
    return in;
}
}  // namespace

QString sceneShape(const physics::Scene &elements) {
    physics::Scene act;
    for (const auto &e : elements)
        if (e.enabled)
            act.push_back(e);
    int doublets = 0;
    const physics::Element *d = nullptr;
    bool uniform = false;
    for (const auto &e : act) {
        if (e.type == ElementType::Uniform)
            uniform = true;
        else if (e.type == ElementType::Doublet)
            ++doublets, d = &e;
        else if (e.type != ElementType::Vortex)
            return QString();
    }
    if (!uniform || doublets != 1)
        return QString();
    try {                                                 // the doublet along the flow at it (the scene check's test)
        if (d->v[physics::P::D_MU] != 0) {
            const physics::ImageSystem sys = physics::buildImageSystem(act);
            const auto al = physics::doubletAlignment(act, *d, sys, physics::singularPoints(act));
            if (al && std::abs(al->second) > physics::ALIGN_TOL_DEG)
                return QString();
        }
    } catch (const std::exception &) {
        return QString();                                 // (an invalid scene: no remark)
    }
    std::vector<const physics::Element *> vortices;
    for (const auto &e : act)
        if (e.type == ElementType::Vortex)
            vortices.push_back(&e);
    if (vortices.empty())
        return QStringLiteral("cylinder");
    if (vortices.size() == 1 && std::abs(vortices[0]->z0() - d->z0()) < 1e-9)
        return QStringLiteral("lifting");
    return QString();
}

// ------------------------------------------------------------------------------------------------ the sprite
BeaverSprite::BeaverSprite(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_NoSystemBackground, true);
    setAttribute(Qt::WA_TranslucentBackground, true);
    setCursor(Qt::OpenHandCursor);
    setFocusPolicy(Qt::NoFocus);
    setObjectName(QStringLiteral("BeaverSprite"));
}

QRegion spriteMask(const QImage &image) {
    const double dpr = image.devicePixelRatio() > 0 ? image.devicePixelRatio() : 1.0;
    const int w = image.width(), h = image.height();
    QRegion region;
    const int step = std::max(1, int(std::nearbyint(dpr * 2)));   // one art pixel = whole device pixels
    for (int y = 0; y < h; y += step) {
        const uchar *row = image.constScanLine(y);
        int x = 0;
        while (x < w) {
            while (x < w && row[4 * x + 3] == 0)
                ++x;
            if (x >= w)
                break;
            const int x0 = x;
            while (x < w && row[4 * x + 3] != 0)
                ++x;
            region += QRect(int(x0 / dpr), int(y / dpr), std::max(1, int(std::ceil((x - x0) / dpr))),
                            std::max(1, int(std::ceil(step / dpr))));
        }
    }
    return region;
}

void BeaverSprite::setFrame(const QImage &image, const QString &key, QPointF center) {
    const double dpr = image.devicePixelRatio() > 0 ? image.devicePixelRatio() : 1.0;
    const double w = image.width() / dpr, h = image.height() / dpr;
    if (key != key_) {
        key_ = key;
        image_ = image;
        setMask(spriteMask(image));
        update();
    }
    setGeometry(int(std::nearbyint(center.x() - w / 2)), int(std::nearbyint(center.y() - h / 2)),
                int(std::nearbyint(w)), int(std::nearbyint(h)));
}

void BeaverSprite::paintEvent(QPaintEvent *) {
    if (image_.isNull())
        return;
    QPainter p(this);
    p.drawImage(0, 0, image_);
}

void BeaverSprite::mousePressEvent(QMouseEvent *e) {
    if (e->button() == Qt::LeftButton)
        emit pressed(e->globalPosition());
    e->accept();
}

void BeaverSprite::mouseReleaseEvent(QMouseEvent *e) {
    setCursor(Qt::OpenHandCursor);
    if (e->button() == Qt::LeftButton)
        emit released(e->globalPosition());
    e->accept();
}

void BeaverSprite::mouseDoubleClickEvent(QMouseEvent *e) {      // (a second click: the same as a click)
    if (e->button() == Qt::LeftButton)
        emit pressed(e->globalPosition());
    e->accept();
}

void BeaverSprite::wheelEvent(QWheelEvent *e) {
    emit wheeled(e);
    e->accept();
}

// ------------------------------------------------------------------------------------------------ the beaver
const char *Beaver::stateName(State s) {
    switch (s) {
    case State::Perch: return "perch";
    case State::Held: return "held";
    case State::Glass: return "glass";
    case State::Flow: return "flow";
    case State::Bored: return "bored";
    case State::Pulse: return "pulse";
    case State::Run: return "run";
    case State::Hop: return "hop";
    case State::Walk: return "walk";
    case State::Vanish: return "vanish";
    case State::Gone: return "gone";
    case State::Tour: return "tour";
    }
    return "";
}

Beaver::Beaver(MainWindow *window, std::optional<unsigned> seed)
    : QObject(window), win_(window), sprite_(new BeaverSprite(window)), bubble_(new SpeechBubble(window)),
      spotlight_(new Spotlight(window)), tour_(nullptr), lines_(seed), timer_(new QTimer(this)) {
    tour_ = new Tour(this, window, spotlight_);
    wall_.start();
    timer_->setInterval(IDLE_MS);
    connect(timer_, &QTimer::timeout, this, &Beaver::tick);
    connect(sprite_, &BeaverSprite::pressed, this, &Beaver::pressed);
    connect(sprite_, &BeaverSprite::released, this, &Beaver::releasedAt);
    connect(sprite_, &BeaverSprite::wheeled, this, &Beaver::forwardWheel);
    connect(bubble_, &SpeechBubble::clicked, this, &Beaver::bubbleClicked);
    connect(bubble_, &SpeechBubble::buttonClicked, this, &Beaver::bubbleButton);
    qApp->installEventFilter(this);
    applyTheme(window->theme());
    timer_->start();
}

Beaver::~Beaver() {
    shutdown();
    delete tour_;
}

bool Beaver::tourActive() const { return enabled_ && tour_->active(); }
bool Beaver::tourAllowsAdd(const QString &key) const { return !tourActive() || tour_->mayAdd(key); }
bool Beaver::tourAllowsEdit(const QString &kind) const { return !tourActive() || tour_->mayEdit(kind); }

void Beaver::shutdown() {
    timer_->stop();
    if (qApp)
        qApp->removeEventFilter(this);
}

void Beaver::setEnabled(bool on) {
    enabled_ = on;
    if (!on) {
        if (tour_->active())
            tour_->end(false);
        dialog_.clear();
        sprite_->hide();
        bubble_->clear();
        waiting_.reset();
        timer_->stop();
        go(State::Perch);
    } else {
        go(State::Perch);
        timer_->start();
        advance(0.0);
        sprite_->show();
        sprite_->raise();
    }
}

void Beaver::applyTheme(const Theme &theme) {
    bubble_->applyTheme(theme);
    spotlight_->applyTheme(theme);
}

bool Beaver::say(const QString &key, double cooldown, int n) {
    if (!enabled_)
        return false;
    const auto last = said_.constFind(key);
    if (cooldown > 0 && last != said_.constEnd() && clock_ - *last < cooldown)
        return false;
    const int prio = words().priority.value(key, 1);
    if (!dialog_.isEmpty() || tour_->active())
        return false;                                     // (a dialog / the tour has the bubble)
    if (bubble_->busy()) {
        if (prio >= 2 && (!waiting_ || waiting_->prio <= prio)) {
            waiting_ = Waiting{prio, key, n};
            said_[key] = clock_;
            return true;
        }
        return false;
    }
    said_[key] = clock_;
    show(key, n);
    return true;
}

void Beaver::show(const QString &key, int n) {
    bubble_->say(lines_.pick(key, n));
    placeBubble();
}

bool Beaver::talking() const { return bubble_->busy() || waiting_.has_value(); }

void Beaver::onError() {
    if (state_ == State::Perch || state_ == State::Walk)
        say(QStringLiteral("error"), 30.0);
}

void Beaver::onSaved() {
    if (state_ == State::Perch)
        say(QStringLiteral("saved"), 600.0);
}

void Beaver::onVerified(int ok, int n) {
    wake();
    say(ok == n ? QStringLiteral("verify_ok") : QStringLiteral("verify_fail"), 0.0, n);
}

bool Beaver::remark(const QString &key) {
    if (!enabled_ || tour_->active() || !dialog_.isEmpty() || (state_ != State::Perch && state_ != State::Walk))
        return false;
    if (talking() || clock_ - lastRemark_ < words().remarkGapS)
        return false;
    if (lines_.uniform() >= words().remarkChance.value(key, 1.0))
        return false;
    lastRemark_ = clock_;
    return say(key);
}

void Beaver::notify(const QString &event, const QVariant &value, ElementDialog *dialog) {
    if (tour_->active())
        tour_->notify(event, value, dialog);
    else
        react(event, value);
}

void Beaver::notifyScene(const physics::Scene &elements) { sceneRemark(elements); }

void Beaver::react(const QString &event, const QVariant &value) {
    static const QStringList kinds = {QStringLiteral("uniform"), QStringLiteral("source"), QStringLiteral("sink"),
                                      QStringLiteral("vortex"),  QStringLiteral("doublet"), QStringLiteral("sector"),
                                      QStringLiteral("wall")};
    const QString v = value.toString();
    if (event == QLatin1String("element_added") && kinds.contains(v))
        remark(QStringLiteral("add_") + v);
    else if (event == QLatin1String("deleted") || event == QLatin1String("cleared") || event == QLatin1String("undo") ||
             event == QLatin1String("redo") || event == QLatin1String("preset"))
        remark(event);
    else if (event == QLatin1String("exported"))
        remark(v == QLatin1String("animation") ? QStringLiteral("exported_animation")
               : v == QLatin1String("data")    ? QStringLiteral("exported_data")
                                               : QStringLiteral("exported"));
    else if (event == QLatin1String("theme"))
        remark(v == QLatin1String("dark") ? QStringLiteral("theme_dark") : QStringLiteral("theme_light"));
    else if (event == QLatin1String("gpu"))
        remark(value.toBool() ? QStringLiteral("gpu_on") : QStringLiteral("gpu_off"));
    else if (event == QLatin1String("zoom_limit"))
        remark(v == QLatin1String("in") ? QStringLiteral("zoom_limit_in") : QStringLiteral("zoom_limit_out"));
}

// a cylinder / a lifting cylinder / a crowded scene just appeared
void Beaver::sceneRemark(const physics::Scene &elements) {
    const QString shape = sceneShape(elements);
    int on = 0;
    for (const auto &e : elements)
        on += e.enabled ? 1 : 0;
    const bool crowded = on >= CROWDED;
    if (shape != shape_ && !shape.isEmpty())
        remark(shape);
    else if (crowded && !crowded_)
        remark(QStringLiteral("crowded"));
    shape_ = shape;
    crowded_ = crowded;
}

void Beaver::startSession(bool first) {
    if (!enabled_)
        return;
    if (first) {
        askTour();
        return;
    }
    if (lines_.uniform() < 0.35) {
        const int h = QTime::currentTime().hour();
        const QString daytime = (h < 5 || h >= 23) ? QStringLiteral("night")
                                : h < 12           ? QStringLiteral("morning")
                                : h < 18           ? QStringLiteral("afternoon")
                                                   : QStringLiteral("evening");
        say(lines_.uniform() < 0.5 ? daytime : QStringLiteral("welcome_back"));
    }
}

// ------------------------------------------------------------------------------------------------ time
// the loading screen is over the window (V2-20a): he waits behind it, never raised over it
bool Beaver::behindCurtain() const {
    const QWidget *c = win_->findChild<QWidget *>(QStringLiteral("LoadingCurtain"), Qt::FindDirectChildrenOnly);
    return c && c->isVisible();
}

void Beaver::tick() {
    if (!enabled_ || !win_->isVisible() || win_->isMinimized() || behindCurtain()) {
        lastTick_.reset();
        return;
    }
    const double now = wall_.nsecsElapsed() * 1e-9;
    const double dt = lastTick_ ? std::min(0.1, now - *lastTick_) : 0.0;
    lastTick_ = now;
    advance(dt);
}

void Beaver::advance(double dt) {
    if (!enabled_)
        return;
    clock_ += dt;
    t_ += dt;
    sessionT_ += dt;
    if (sessionT_ >= SESSION_REMINDER_S) {
        sessionT_ = 0.0;
        remark(QStringLiteral("long_session"));
    }
    safetyNet(dt);
    switch (state_) {
    case State::Perch: sPerch(dt); break;
    case State::Held: sHeld(dt); break;
    case State::Glass: sGlass(dt); break;
    case State::Flow: sFlow(dt); break;
    case State::Bored: sBored(dt); break;
    case State::Pulse: sPulse(dt); break;
    case State::Run: sRun(dt); break;
    case State::Hop: sHop(dt); break;
    case State::Walk: sWalk(dt); break;
    case State::Vanish: sVanish(dt); break;
    case State::Gone: sGone(dt); break;
    case State::Tour: sTour(dt); break;
    }
    if (tour_->active())
        tour_->advance(dt);
    if (!dialog_.isEmpty() && !bubble_->active())
        dialog_.clear();
    const bool busy = state_ != State::Perch || bubble_->active();
    timer_->setInterval(busy ? ACTIVE_MS : IDLE_MS);
    draw();
    bubble_->advance(dt);
    if (waiting_ && !bubble_->busy()) {
        const Waiting w = *waiting_;
        waiting_.reset();
        show(w.key, w.n);
    }
    placeBubble();
}

// whatever he does out on the plot: after ON_PLOT_MAX_S without coming home he says so and hops home (only a net in
// case something keeps him there by mistake; normally he comes back long before)
void Beaver::safetyNet(double dt) {
    static const State onPlot[] = {State::Glass, State::Flow, State::Bored, State::Pulse,
                                   State::Run,   State::Vanish, State::Gone};
    if (std::find(std::begin(onPlot), std::end(onPlot), state_) == std::end(onPlot)) {
        onPlotT_ = 0.0;
        return;
    }
    onPlotT_ += dt;
    if (onPlotT_ < ON_PLOT_MAX_S)
        return;
    onPlotT_ = 0.0;
    waiting_.reset();
    if (dialog_.isEmpty())
        bubble_->clear();                                // (says it now, not after the line he was saying)
    say(QStringLiteral("rescue"));
    Data d;
    d.start = center_.isNull() ? perchFeet() : center_;
    go(State::Hop, d);
}

void Beaver::go(State s) { go(s, Data()); }

void Beaver::go(State s, Data d) {
    state_ = s;
    t_ = 0.0;
    d_ = std::move(d);
    rot_ = 0.0;
    shrink_ = 1.0;
    if (s != State::Perch)
        wake();
}

void Beaver::wake(bool sayIt) {
    if (asleep_) {
        asleep_ = false;
        if (sayIt && state_ == State::Perch)
            say(QStringLiteral("wake"));
    }
}

// ------------------------------------------------------------------------------------------------ geometry
double Beaver::dpr() const { return win_->devicePixelRatioF() > 0 ? win_->devicePixelRatioF() : 1.0; }
double Beaver::S() const { return artScale(dpr()) / dpr(); }

QPointF Beaver::origin() const { return QPointF(win_->plot()->mapTo(win_, QPoint(0, 0))); }

QPointF Beaver::toWindow(cplx z) const { return win_->plot()->widgetPoint(z) + origin(); }

cplx Beaver::toData(QPointF p) const { return win_->plot()->dataAt(p - origin()); }

QRectF Beaver::plotRect() const { return win_->plot()->dataRect().translated(origin()); }

double Beaver::rulerTop() const { return double(win_->header()->ruler()->mapTo(win_, QPoint(0, 0)).y()); }

double Beaver::rulerBottom() const {
    const Ruler *r = win_->header()->ruler();
    return double(r->mapTo(win_, QPoint(0, r->height())).y());
}

QPointF Beaver::perchFeet() const {
    const QPoint p = win_->header()->ruler()->perch()->mapTo(win_, QPoint(0, 0));
    return QPointF(p.x() + 30, rulerTop() + 13);
}

QPointF Beaver::feetToCenter(QPointF feet, Kind kind) const { return feet - QPointF(0, beaver::feet(kind) * S()); }

bool Beaver::inView(cplx z, double margin) const {
    const plot::Rect v = win_->plot()->view();
    const double m = margin * (v.x1 - v.x0);
    return v.x0 - m <= z.real() && z.real() <= v.x1 + m && v.y0 - m <= z.imag() && z.imag() <= v.y1 + m;
}

QPointF Beaver::cursor() const {
    const QPoint g = mouse_ ? mouse_->toPoint() : QCursor::pos();
    return QPointF(win_->mapFromGlobal(g));
}

int Beaver::f() const { return int(clock_ / 0.22) % 3; }

// ------------------------------------------------------------------------------------------------ the flow
const physics::Scene &Beaver::activeElements() {
    flows();
    return active_;
}

const physics::ImageSystem &Beaver::flows() {
    const plot::PlotWidget *p = win_->plot();
    if (p->sceneGeneration() != flowsGeneration_) {
        flowsGeneration_ = p->sceneGeneration();
        active_.clear();
        for (const auto &e : p->elements())
            if (e.enabled)
                active_.push_back(e);
        try {
            flows_ = physics::buildImageSystem(active_);
            flowsOk_ = !active_.empty();
        } catch (const std::exception &) {
            flows_ = {};
            flowsOk_ = false;
        }
        vtyp_.generation = -2;
    }
    return flows_;
}

cplx Beaver::velocity(cplx z) {
    const physics::ImageSystem &sys = flows();
    if (!flowsOk_ || sys.flows.empty())
        return 0.0;
    const cplx w = physics::complexVelocity(sys, z);
    return finite(w) ? std::conj(w) : cplx(std::nan(""), std::nan(""));
}

double Beaver::typicalSpeed() {
    const physics::ImageSystem &sys = flows();
    const plot::Rect v = win_->plot()->view();
    if (vtyp_.generation != flowsGeneration_ || vtyp_.x0 != v.x0 || vtyp_.x1 != v.x1 || vtyp_.y0 != v.y0 ||
        vtyp_.y1 != v.y1) {
        vtyp_ = {v.x0, v.x1, v.y0, v.y1, flowsGeneration_, 0.0};
        if (flowsOk_ && !sys.flows.empty())
            vtyp_.v = physics::typicalSpeed(active_, sys, {v.x0, v.x1, v.y0, v.y1});
    }
    return vtyp_.v;
}

double Beaver::animDt(double dt) {
    const plot::PlotWidget *p = win_->plot();
    if (p->paused())
        return 0.0;
    const plot::Rect v = p->view();
    return dt * physics::timeScale({v.x0, v.x1, v.y0, v.y1}, typicalSpeed(),
                                   plot::PlotWidget::speedFactor(p->animSettings().speed));
}

QString Beaver::blocked(cplx z) {
    const physics::Scene &els = activeElements();
    if (!els.empty() && !physics::inFluid(els, z))
        return QStringLiteral("wall");
    const plot::PlotWidget *p = win_->plot();
    if (p->bodiesShown()) {
        if (const plot::BodyShapes *b = p->bodies(); b && b->count > 0 && insideLoops(b->fill, z))
            return QStringLiteral("solid");
    }
    return QString();
}

double Beaver::crossingTime(cplx z) {
    const plot::Rect view = win_->plot()->view();
    const cplx v = velocity(z);
    const double rate = animDt(1.0);
    if (!finite(v) || !(std::abs(v) * rate > 0))
        return INF;
    return (view.x1 - view.x0) / (std::abs(v) * rate);
}

const physics::Element *Beaver::near(cplx z, bool sink, double frac) {
    const plot::Rect v = win_->plot()->view();
    const double L = v.x1 - v.x0;
    for (const auto &e : activeElements()) {
        if (e.type != ElementType::Source)
            continue;
        const double m = e.v[physics::P::S_M];
        if ((sink ? m < 0 : m > 0) && std::abs(z - e.z0()) < frac * L)
            return &e;
    }
    return nullptr;
}

std::optional<std::pair<std::vector<cplx>, size_t>> Beaver::nearestLine(cplx z) {
    plot::PlotWidget *p = win_->plot();
    const plot::Rect view = p->view();
    std::vector<std::vector<cplx>> lines;
    try {
        lines = plot::drawnStreamlines(p->elements(), view, std::max(1, int(p->dataRect().width())),
                                       p->shownStreamSettings());
    } catch (const std::exception &) {
        return std::nullopt;
    }
    double best = INF;
    const std::vector<cplx> *bestLine = nullptr;
    size_t bestK = 0;
    for (const auto &ln : lines) {
        if (ln.size() < 2)
            continue;
        for (size_t k = 0; k < ln.size(); ++k) {
            const double d = std::abs(ln[k] - z);
            if (d < best)
                best = d, bestLine = &ln, bestK = k;
        }
    }
    if (!bestLine || best > 0.12 * (view.x1 - view.x0))
        return std::nullopt;
    return std::make_pair(*bestLine, bestK);
}

// frac(t − φ) of the pulses at z (the Pulses layer's own numbers: its clock in periods and the pieces' phases), or none
std::optional<double> Beaver::pulsePhase(cplx z) const {
    const plot::PlotWidget *p = win_->plot();
    const auto lines = p->pulseLines();
    const double period = p->pulsePeriod();
    if (!lines || !(period > 0) || lines->pieces() == 0)
        return std::nullopt;
    const cplx rel = z - lines->ref;
    double best = INF;
    size_t k = 0;
    for (size_t i = 0; i < lines->pieces(); ++i) {
        const double mx = 0.5 * (double(lines->a[2 * i]) + double(lines->b[2 * i])) - rel.real();
        const double my = 0.5 * (double(lines->a[2 * i + 1]) + double(lines->b[2 * i + 1])) - rel.imag();
        const double d = mx * mx + my * my;
        if (d < best)
            best = d, k = i;
    }
    const plot::Rect view = p->view();
    if (std::sqrt(best) > 0.05 * (view.x1 - view.x0))
        return std::nullopt;
    const double ph = p->pulseClock() - lines->phase(k, period);
    return ph - std::floor(ph);
}

double Beaver::pulsePeriod() const {
    const plot::PlotWidget *p = win_->plot();
    if (!(p->pulsePeriod() > 0) || p->paused())
        return INF;
    const double s = p->pulseSecondsPerPeriod();
    return s > 0 ? s : INF;
}

double Beaver::nextPulseIn(std::optional<double> ph) const { return ph ? (1.0 - *ph) * pulsePeriod() : INF; }

// ------------------------------------------------------------------------------------------------ input
bool Beaver::eventFilter(QObject *obj, QEvent *e) {
    const QEvent::Type t = e->type();
    if (t == QEvent::Resize && obj == win_ && enabled_) {
        QTimer::singleShot(0, this, [this] {             // stay on the ruler / the plot
            if (!behindCurtain())
                advance(0.0);
        });
        return false;
    }
    if (t == QEvent::ShortcutOverride && keys(obj, static_cast<QKeyEvent *>(e), false)) {
        e->accept();                                     // Esc, Enter, the digits are ours in his dialogs
        return true;
    }
    if (t == QEvent::KeyPress && keys(obj, static_cast<QKeyEvent *>(e), true))
        return true;
    if (tourMouse(t) && tourBlocks(obj, e))
        return true;                                     // the tour: only what the step asks for
    if (t == QEvent::MouseMove || t == QEvent::MouseButtonPress || t == QEvent::KeyPress || t == QEvent::Wheel) {
        lastInput_ = clock_;
        if (t == QEvent::MouseMove) {
            const QPointF g = static_cast<QMouseEvent *>(e)->globalPosition();
            mouse_ = g;
            if (press_ && (g - *press_).manhattanLength() > DRAG_PX) {
                press_.reset();                          // moved: it is a drag
                grab();
            }
        }
        if (asleep_)
            wake(true);
    } else if (t == QEvent::MouseButtonRelease && state_ == State::Held) {
        mouse_ = static_cast<QMouseEvent *>(e)->globalPosition();
        QTimer::singleShot(0, this, [this] { release(); });
    }
    return false;
}

// the tour is on: a mouse press / double-click / wheel / right-click in the window reaches only what the step allows
// (Tour::allows); he and his bubble always take it. Other windows (an element dialog) are not touched; hovering never
bool Beaver::tourBlocks(QObject *obj, QEvent *e) const {
    if (!tourActive())
        return false;
    auto *w = qobject_cast<QWidget *>(obj);
    if (!w || w->window() != win_ || QApplication::activeModalWidget())
        return false;
    for (const QWidget *own : {static_cast<const QWidget *>(sprite_), static_cast<const QWidget *>(bubble_)})
        if (w == own || own->isAncestorOf(w))
            return false;
    return !tour_->allows(obj, e);
}

// keys for the tour and his dialogs (not while another window or a text field has them); act = false: only whether it
// is ours. The tour takes Enter / Space / → (next, skip), ← (back) and Esc (end) wherever the focus is in the window
// and swallows every other key, except the ones its step asks for (Tour::allowsKey).
bool Beaver::keys(QObject *obj, QKeyEvent *e, bool act) {
    if (!enabled_ || (dialog_.isEmpty() && !tour_->active()))
        return false;
    if (QApplication::activeModalWidget())
        return false;
    auto *w = qobject_cast<QWidget *>(obj);
    if (!w || w->window() != win_)
        return false;
    const int k = e->key();
    if (tour_->active()) {
        if (k == Qt::Key_Return || k == Qt::Key_Enter || k == Qt::Key_Space || k == Qt::Key_Right) {
            if (act && !e->isAutoRepeat())
                tour_->next();
            return true;
        }
        if (k == Qt::Key_Left) {
            if (act && !e->isAutoRepeat())
                tour_->back();
            return true;
        }
        if (k == Qt::Key_Escape) {
            if (act)
                tour_->end(false);
            return true;
        }
        return !tour_->allowsKey(k);                     // true: swallowed (no shortcut, no typing)
    }
    if (qobject_cast<QLineEdit *>(QApplication::focusWidget()) ||
        qobject_cast<QAbstractSpinBox *>(QApplication::focusWidget()))
        return false;
    if (dialog_ == QLatin1String("tour_clear")) {        // buttons: Esc = Cancel, Enter = the main one
        const bool ours = k == Qt::Key_Escape || k == Qt::Key_Return || k == Qt::Key_Enter;
        if (!act || !ours)
            return ours;
        if (bubble_->typing() && k != Qt::Key_Escape)
            bubble_->finishTyping();
        else
            bubbleButton(k == Qt::Key_Escape ? 0 : bubble_->primary().value_or(0));
        return true;
    }
    if (dialog_ == QLatin1String("ask_tour")) {          // buttons, no list: Enter / 1 yes, Esc / 2 no
        const bool ours = k == Qt::Key_Escape || k == Qt::Key_Return || k == Qt::Key_Enter || k == Qt::Key_1 ||
                          k == Qt::Key_2;
        if (!act || !ours)
            return ours;
        if (bubble_->typing() && (k == Qt::Key_Return || k == Qt::Key_Enter))
            bubble_->finishTyping();
        else
            choose(k == Qt::Key_Escape || k == Qt::Key_2 ? 1 : 0);
        return true;
    }
    const bool hasChoices = !bubble_->choices().isEmpty();
    if (!act)
        return k == Qt::Key_Escape || k == Qt::Key_Return || k == Qt::Key_Enter || k == Qt::Key_Up ||
               k == Qt::Key_Down || (hasChoices && k >= Qt::Key_0 && k <= Qt::Key_9);
    if (k == Qt::Key_Escape) {
        closeDialog();
        return true;
    }
    if (hasChoices) {
        if (k >= Qt::Key_0 && k <= Qt::Key_9) {
            const int i = ((k - Qt::Key_0 - 1) % 10 + 10) % 10;
            if (i < bubble_->choices().size()) {
                bubble_->finishTyping();
                choose(i);
            }
            return true;
        }
        if (k == Qt::Key_Up || k == Qt::Key_Down) {
            bubble_->finishTyping();
            bubble_->moveSelection(k == Qt::Key_Up ? -1 : 1);
            return true;
        }
        if (k == Qt::Key_Return || k == Qt::Key_Enter) {
            if (bubble_->typing())
                bubble_->finishTyping();
            else
                choose(bubble_->selected());
            return true;
        }
    } else if (k == Qt::Key_Return || k == Qt::Key_Enter) {
        if (bubble_->typing())
            bubble_->finishTyping();
        else if (dialog_ == QLatin1String("answer"))
            openFaq();
        else
            closeDialog();
        return true;
    }
    return false;
}

void Beaver::pressed(QPointF g) {
    if (tour_->active()) {
        tour_->click();                                  // clicking him: next (a reading step)
        return;
    }
    press_ = g;
    mouse_ = g;
}

void Beaver::releasedAt(QPointF) {
    if (press_) {                                        // did not move: a click
        press_.reset();
        click();
    }
}

// a click on him: on his shelf the menu; elsewhere a remark
void Beaver::click() {
    if (tour_->active()) {
        tour_->click();
        return;
    }
    if (state_ == State::Perch || state_ == State::Walk || !dialog_.isEmpty()) {
        if (dialog_ == QLatin1String("menu"))
            closeDialog();
        else
            openMenu();
    } else {
        say(QStringLiteral("poked"), 1.0);
    }
}

void Beaver::forwardWheel(QWheelEvent *e) {                // the wheel zooms over him too (the plot gets it)
    plot::PlotWidget *p = win_->plot();
    const QPointF pos = QPointF(p->mapFromGlobal(e->globalPosition().toPoint()));
    if (!p->rect().contains(pos.toPoint()))
        return;
    QWheelEvent ev(pos, e->globalPosition(), e->pixelDelta(), e->angleDelta(), e->buttons(), e->modifiers(),
                   e->phase(), e->inverted());
    QApplication::sendEvent(p, &ev);
}

void Beaver::grab() {
    if (state_ == State::Vanish || state_ == State::Gone || state_ == State::Tour || tour_->active())
        return;
    closeDialog();
    if (!mouse_)
        mouse_ = QPointF(QCursor::pos());
    Data d;
    d.prev = cursor();
    go(State::Held, d);
    say(QStringLiteral("grabbed"), 1.5);
}

// let go at the cursor (or `windowPos`): onto the plot (what happens depends on the mode) or home
void Beaver::release(std::optional<QPointF> windowPos) {
    if (state_ != State::Held)
        return;
    const QPointF pos = windowPos ? *windowPos : cursor();
    const QPointF c = center_;
    if (plotRect().contains(pos)) {
        drop(c);
    } else if (pos.y() < rulerBottom() + 12) {
        Data d;
        d.x = c.x();
        go(State::Walk, d);
    } else {
        Data d;
        d.start = c;
        go(State::Hop, d);
    }
}

void Beaver::drop(QPointF center) {
    const QString mode = win_->viewMode();
    if (mode == QLatin1String("particles")) {
        startFlow(toData(center));
    } else if (mode == QLatin1String("pulses")) {
        startPulse(toData(center + QPointF(0, beaver::feet(Kind::Side) * S())));
    } else {
        rel_ = center - origin();
        Data d;
        d.fresh = true;
        go(State::Glass, d);
    }
}

// the view mode changed while he is on the plot: onto the glass, into the flow, onto a line
void Beaver::modeChanged(const QString &mode) {
    notify(QStringLiteral("view_mode"), mode);           // (the tour waits for Particles)
    if (state_ == State::Flow || state_ == State::Pulse) {
        if (mode == QLatin1String("static")) {
            rel_ = toWindow(z_) - origin();
            go(State::Glass);
        } else if (mode == QLatin1String("particles") && state_ == State::Pulse) {
            startFlow(z_, true);
        } else if (mode == QLatin1String("pulses") && state_ == State::Flow) {
            startPulse(z_);
        }
    } else if (state_ == State::Glass && (mode == QLatin1String("particles") || mode == QLatin1String("pulses"))) {
        const cplx z = toData(origin() + rel_);
        if (mode == QLatin1String("particles"))
            startFlow(z, true);
        else
            startPulse(z);
        say(QStringLiteral("splash"));
    }
}

// ------------------------------------------------------------------------------------------------ dialogs
QStringList Beaver::menuChoices() const {
    QStringList m = words().menu;
    if (!TOUR_READY && m.size() > MenuTour)
        m.removeAt(MenuTour);
    return m;
}

void Beaver::dialogBox(const QString &kind, const QString &text, const QStringList &choices, const QString &tag,
                       const QStringList &buttons, std::optional<int> primary) {
    if (state_ != State::Perch && state_ != State::Walk && state_ != State::Tour)
        go(State::Perch);
    waiting_.reset();
    dialog_ = kind;
    SpeechBubble::Options o;
    o.choices = choices;
    o.sticky = true;
    o.title = name().toUpper();
    o.tag = tag;
    o.buttons = buttons;
    o.primary = primary;
    bubble_->say(text, o);
    placeBubble();
}

void Beaver::openMenu() {
    dialogBox(QStringLiteral("menu"), lines_.pick(QStringLiteral("menu")), menuChoices(), QStringLiteral("menu"),
              {QStringLiteral("Close")});
}

void Beaver::toggleMenu() {
    if (!enabled_ || tour_->active())
        return;
    if (dialog_ == QLatin1String("menu"))
        closeDialog();
    else
        openMenu();
}

void Beaver::openFaq() {
    if (!enabled_)
        return;
    if (dialog_ == QLatin1String("faq")) {
        closeDialog();
        return;
    }
    if (tour_->active())
        return;
    QStringList qs;
    for (const auto &[q, a] : words().faq)
        qs.append(q);
    dialogBox(QStringLiteral("faq"), QStringLiteral("Ask me something:"), qs, QStringLiteral("questions"),
              {QStringLiteral("Close")});
}

void Beaver::answer(int i) {
    if (i < 0 || i >= int(words().faq.size()))
        return;
    dialogBox(QStringLiteral("answer"), words().faq[size_t(i)].second, {}, QStringLiteral("answer"),
              {QStringLiteral("Close"), QStringLiteral("More questions ›")}, 1);
    d_.question = i;
}

void Beaver::askTour() {
    dialogBox(QStringLiteral("ask_tour"), lines_.pick(QStringLiteral("ask_tour")), {}, QStringLiteral("welcome"),
              {QStringLiteral("No, thanks"), QStringLiteral("Yes, show me around \u203a")}, 1);
}

void Beaver::startTour(bool confirmed) {
    if (!enabled_)
        return;
    if (!confirmed && !win_->sceneModel().elements().empty() && !tour_->active()) {
        askClear();
        return;
    }
    closeDialog();
    waiting_.reset();
    press_.reset();
    go(State::Tour);
    tourFeet_.reset();
    tour_->start();
}

void Beaver::askClear() {
    if (win_->sceneModel().isModified())
        dialogBox(QStringLiteral("tour_clear"), lines_.pick(QStringLiteral("tour_clear_unsaved")), {},
                  QStringLiteral("tour"), {QStringLiteral("Cancel"), SAVE_FIRST, CLEAR_AND_START}, 1);
    else
        dialogBox(QStringLiteral("tour_clear"), lines_.pick(QStringLiteral("tour_clear_saved")), {},
                  QStringLiteral("tour"), {QStringLiteral("Cancel"), CLEAR_AND_START}, 1);
}

void Beaver::tourEnded(bool completed) {
    bubble_->clear();
    spotlight_->hide();
    if (state_ == State::Tour && tourFeet_) {
        Data d;
        d.start = center_;                               // from where the tour left him
        go(State::Hop, d);
    } else {
        go(State::Perch);
    }
    tourFeet_.reset();
    if (!completed)
        say(QStringLiteral("tour_skipped"));
}

void Beaver::closeDialog() {
    if (!dialog_.isEmpty()) {
        dialog_.clear();
        bubble_->clear();
    }
}

void Beaver::bubbleClicked(int k) {
    if (tour_->active())
        tour_->click();
    else if (dialog_ == QLatin1String("answer"))
        openFaq();
    else if (k >= 0)
        choose(k);
}

void Beaver::bubbleButton(int k) {
    if (tour_->active()) {
        tour_->button(k);
    } else if (dialog_ == QLatin1String("ask_tour")) {
        choose(k == 0 ? 1 : 0);                          // "No, thanks" / "Yes, show me around"
    } else if (dialog_ == QLatin1String("answer") && k == 1) {
        openFaq();                                       // "More questions"
    } else if (dialog_ == QLatin1String("tour_clear")) {
        const QStringList &b = bubble_->buttons();
        const QString label = k >= 0 && k < b.size() ? b[k] : QString();
        closeDialog();
        if (label == SAVE_FIRST) {
            if (win_->saveScene())                       // saved: the tour may clear the plot
                startTour(true);
            else
                askClear();                              // (the save was cancelled: ask again)
        } else if (label == CLEAR_AND_START) {
            startTour(true);
        } else {
            say(QStringLiteral("tour_later"));
        }
    } else if (!dialog_.isEmpty())
        closeDialog();                                   // "Close"
}

void Beaver::choose(int k) {
    const QString kind = dialog_;
    if (kind == QLatin1String("menu")) {
        closeDialog();
        int item = k;
        if (!TOUR_READY && item >= MenuTour)
            ++item;                                      // (the menu shown has no tour yet)
        switch (item) {
        case MenuFaq: openFaq(); break;
        case MenuTour: startTour(); break;
        case MenuFact: say(QStringLiteral("facts")); break;
        case MenuBye: say(QStringLiteral("menu_bye")); break;
        default: break;
        }
    } else if (kind == QLatin1String("faq")) {
        answer(k);
    } else if (kind == QLatin1String("ask_tour")) {
        closeDialog();
        if (k == 0)
            startTour();
        else
            say(QStringLiteral("tour_declined"));
    }
}

// ------------------------------------------------------------------------------------------------ the states
void Beaver::sPerch(double) {
    kind_ = Kind::Perch, flip_ = false;
    if (!asleep_ && clock_ - lastInput_ > SLEEP_AFTER_S) {
        asleep_ = true;
        d_.zzz = -1e9;
    }
    if (asleep_ && clock_ - d_.zzz > 25.0 && !bubble_->active()) {
        d_.zzz = clock_;
        SpeechBubble::Options o;
        o.typed = false;
        bubble_->say(lines_.pick(QStringLiteral("sleep")), o);
    }
    const bool blink = std::fmod(clock_, 5.3) < 0.14;
    pose_ = Pose{};
    pose_.mood = (asleep_ || blink) ? Mood::Closed : Mood::Open;
    pose_.f = f();
    center_ = feetToCenter(perchFeet(), Kind::Perch);
}

void Beaver::sHeld(double dt) {
    const QPointF cur = cursor();
    const double vx = dt > 0 ? (cur.x() - d_.prev.x()) / dt : 0.0;
    d_.prev = cur;
    // a pendulum hanging from the cursor, pushed by the mouse's acceleration
    const double acc = -60.0 * d_.hAngle - 7.0 * d_.hSpeed - 0.9 * (vx - d_.vx) / std::max(dt, 1e-3);
    d_.vx = vx;
    d_.hSpeed += acc * dt;
    d_.hAngle = std::clamp(d_.hAngle + d_.hSpeed * dt, -40.0, 40.0);
    kind_ = Kind::Front, flip_ = false, rot_ = d_.hAngle;
    pose_ = Pose{};
    pose_.mood = Mood::Worried, pose_.armUp = true, pose_.f = f();
    center_ = cur + QPointF(0, 8 + HEAD_TOP * S());
}

// bonk on the glass, a joke, *tap tap* with the second line, a goodbye — each line readable before the next — home
void Beaver::sGlass(double) {
    const double t = t_;
    kind_ = Kind::Front, flip_ = false, rot_ = 0.0;
    const QRectF rect = plotRect();
    const double dropPx = d_.fresh ? 10.0 * std::min(1.0, t / 0.25) : 0.0;
    const QPointF c = origin() + rel_ + QPointF(0, dropPx);
    const double half = 12 * S();
    center_ = QPointF(std::min(std::max(c.x(), rect.left() + half), rect.right() - half),
                      std::min(std::max(c.y(), rect.top() + half), rect.bottom() - half));
    const bool freeNow = !talking();
    const int step = d_.step;                            // (the picture: the step this frame started in)
    if (d_.step == 0 && t > 0.3) {
        say(d_.fresh ? QStringLiteral("glass_drop") : QStringLiteral("glass_again"));
        d_.step = 1, d_.at = t;
    } else if (d_.step == 1 && freeNow && t - d_.at > 0.4) {
        say(QStringLiteral("glass_tap"));
        d_.step = 2, d_.at = t;
    } else if (d_.step == 2 && freeNow && t - d_.at > 0.6) {
        say(QStringLiteral("glass_back"));
        d_.step = 3, d_.at = t;
    } else if (d_.step == 3 && !bubble_->typing() && t - d_.at > 1.2) {
        Data d;
        d.start = center_;
        go(State::Hop, d);
        return;
    }
    Mood mood = (d_.fresh && t < 0.3) ? Mood::Worried : (step == 3 ? Mood::Happy : Mood::Open);
    if (std::fmod(clock_, 4.1) < 0.14)
        mood = Mood::Closed;
    pose_ = Pose{};
    pose_.mood = mood;
    pose_.tap = step == 2 && int(t / 0.25) % 2 == 0;
    pose_.f = f();
}

void Beaver::startFlow(cplx z, bool quiet) {
    z_ = z;
    go(State::Flow);
    if (activeElements().empty()) {
        say(QStringLiteral("no_flow"));
        go(State::Bored);
        return;
    }
    const QString why = blocked(z);
    if (!why.isEmpty()) {
        say(why);
        Data d;
        d.start = toWindow(z);
        go(State::Hop, d);
        return;
    }
    const double cross = crossingTime(z);
    if (near(z, false, 0.06))
        say(QStringLiteral("source"));
    else if (cross > SLOW_CROSS_S && !win_->plot()->paused())
        say(QStringLiteral("flow_slow"));
    else if (cross < FAST_CROSS_S)
        say(QStringLiteral("flow_too_fast"));
    else if (!quiet)
        say(QStringLiteral("flow_start"));
}

void Beaver::sFlow(double dt) {
    const physics::Scene &els = activeElements();
    if (els.empty()) {
        say(QStringLiteral("flow_gone"));
        Data d;
        d.start = center_;
        go(State::Hop, d);
        return;
    }
    const plot::Rect view = win_->plot()->view();
    const double L = view.x1 - view.x0;
    const double T = animDt(dt);
    const double vTyp = typicalSpeed();
    cplx z = z_;
    // too slow a ride, or paused too long: he walks home
    if (win_->plot()->paused()) {
        d_.paused += dt;
        if (!d_.saidPaused && d_.paused > 0.8) {
            d_.saidPaused = true;
            say(QStringLiteral("paused"));
        }
        if (d_.paused > PAUSED_LEAVE_S) {
            say(QStringLiteral("paused_leave"));
            Data d;
            d.start = center_;
            go(State::Hop, d);
            return;
        }
    } else {
        d_.paused = 0.0;
        const bool slow = crossingTime(z) > SLOW_CROSS_S;
        d_.crawl = slow ? d_.crawl + dt : std::max(0.0, d_.crawl - 0.5 * dt);
        if (d_.crawl > 7.0 || t_ > FLOW_BORED_S) {
            say(QStringLiteral("flow_bored"));
            Data d;
            d.start = center_;
            go(State::Hop, d);
            return;
        }
    }
    if (T > 0) {
        const cplx v0 = velocity(z);
        const int n = finite(v0) ? int(std::min(24.0, std::max(1.0, std::ceil(std::abs(v0) * T / (0.006 * L))))) : 1;
        const double h = T / n;
        for (int i = 0; i < n; ++i) {
            const cplx k1 = velocity(z);
            const cplx k2 = velocity(z + 0.5 * h * k1);
            const cplx k3 = velocity(z + 0.5 * h * k2);
            const cplx k4 = velocity(z + h * k3);
            cplx step = h / 6.0 * (k1 + 2.0 * k2 + 2.0 * k3 + k4);
            if (!finite(step))
                break;
            if (std::abs(step) > 0.02 * L)               // next to a singular point: no jumps
                step *= 0.02 * L / std::abs(step);
            z += step;
        }
    }
    const cplx moved = z - z_;
    z_ = z;
    const cplx v = velocity(z);
    // what happens here
    if (near(z, true, 0.035)) {
        say(QStringLiteral("drain_gone"));
        Data d;
        d.atPoint = toWindow(z);
        d.shrink0 = shrink_, d.rot0 = rot_;
        go(State::Vanish, d);
        return;
    }
    if (!inView(z, 0.02)) {
        say(QStringLiteral("flow_exit"), 8.0);
        go(State::Gone);
        return;
    }
    const physics::Element *vort = nullptr;
    for (const auto &e : els)
        if (e.type == ElementType::Vortex && std::abs(z - e.z0()) < 0.45 * L &&
            (!vort || std::abs(z - e.z0()) < std::abs(z - vort->z0())))
            vort = &e;
    if (vort && T > 0) {
        const cplx r = z - vort->z0();
        const double a = std::atan2(r.imag(), r.real());
        if (d_.angle) {
            double da = std::fmod(a - *d_.angle + PI, 2 * PI);
            if (da < 0)
                da += 2 * PI;
            da -= PI;
            d_.laps += std::abs(da) / (2 * PI);
        }
        d_.angle = a;
        if (d_.laps > LAPS_DIZZY && !near(z, true, 0.6)) {
            say(QStringLiteral("vortex_dizzy"));
            Data d;
            d.start = toWindow(z);
            d.dizzy = true;
            go(State::Hop, d);
            return;
        }
    }
    const physics::Element *sinkNear = near(z, true, 0.25);
    if (sinkNear && !d_.drain) {
        d_.drain = true;
        say(QStringLiteral("drain"));
    }
    if (T > 0 && vTyp > 0) {
        const double speed = finite(v) ? std::abs(v) : 0.0;
        d_.slow = speed < STAG_FRACTION * vTyp ? d_.slow + dt : 0.0;
        if (d_.slow > 2.5) {
            say(QStringLiteral("stagnation"));
            Data d;
            d.start = toWindow(z);
            go(State::Hop, d);
            return;
        }
        if (speed > 1.6 * vTyp && !d_.fast && t_ > 1.0) {
            d_.fast = true;
            say(QStringLiteral("flow_fast"), 6.0);
        }
    }
    // the picture: facing the way he goes, tilted at most 30°; shrinking into a drain
    const cplx u = std::abs(moved) > 0 ? moved : (finite(v) ? v : cplx(1.0, 0.0));
    swimPose(u, d_.laps > 1.2);
    if (sinkNear) {
        const double r = std::abs(z - sinkNear->z0()) / L;
        shrink_ = std::max(0.3, std::min(1.0, r / 0.2));
        rot_ = std::fmod(rot_ + clock_ * 900.0 * (1.0 - shrink_), 360.0);   // spinning down the drain
        if (rot_ < 0)
            rot_ += 360.0;
    }
    center_ = toWindow(z);
}

void Beaver::swimPose(cplx u, bool dizzy) {
    double ang = std::atan2(u.imag(), u.real()) * 180.0 / PI;
    const bool flip = u.real() < 0;
    if (flip)
        ang = ang > 0 ? 180 - ang : -180 - ang;
    kind_ = Kind::Swim, flip_ = flip;
    const double tilt = std::clamp(ang, -30.0, 30.0);
    rot_ = flip ? -tilt : tilt;
    shrink_ = 1.0;
    pose_ = Pose{};
    pose_.mood = dizzy ? Mood::Dizzy : Mood::Happy;
    pose_.phase = int(clock_ / 0.22) % 2;
    pose_.f = f();
}

void Beaver::sBored(double) {
    kind_ = Kind::Front, flip_ = false, rot_ = 0.0;
    pose_ = Pose{};
    pose_.f = f();
    if (t_ > 2.2) {
        Data d;
        d.start = center_;
        go(State::Hop, d);
    }
}

// pulses
void Beaver::startPulse(cplx z) {
    const auto line = nearestLine(z);
    if (!line) {
        z_ = z;
        center_ = toWindow(z);
        say(QStringLiteral("no_pulses"));
        go(State::Bored);
        return;
    }
    const auto &[pts, i] = *line;
    z_ = pts[i];
    Data d;
    d.pts = pts;
    d.s = arcLength(pts)[i];
    go(State::Pulse, d);
    const QString why = blocked(z_);
    if (!why.isEmpty()) {
        say(why);
        Data h;
        h.start = toWindow(z_);
        go(State::Hop, h);
        return;
    }
    say(QStringLiteral("pulse_wait"), 20.0);
}

void Beaver::sPulse(double dt) {
    const std::vector<cplx> &pts = d_.pts;
    const std::vector<double> arc = arcLength(pts);
    const plot::Rect view = win_->plot()->view();
    const double L = view.x1 - view.x0;
    const bool paused = win_->plot()->paused();
    const std::optional<double> ph =
        win_->viewMode() == QLatin1String("pulses") ? pulsePhase(z_) : std::optional<double>();
    const bool hit = ph && d_.phase && *ph < *d_.phase - 0.5 && !paused;
    if (hit && d_.knocked <= 0 && !d_.bonk) {
        d_.push += 0.08 * L;                             // a pulse arrived: knocked over, pushed along
        d_.knocked = 1.1;
        d_.hits += 1;
        say(QStringLiteral("pulse_hit"), 2.5);
    }
    d_.phase = ph;
    if (d_.push > 0) {
        const double ds = std::min(d_.push, std::max(0.02 * L, 3.0 * d_.push) * dt * 3.0);
        d_.push -= ds;
        d_.s += ds;
    }
    d_.knocked = std::max(0.0, d_.knocked - dt);
    d_.s = std::min(d_.s, arc.back());
    const double s = d_.s;
    z_ = along(pts, arc, s);
    const bool end = d_.s >= arc.back() - 1e-9 || !inView(z_, -0.03);
    if (end && !d_.bonk) {
        d_.bonk = t_;
        d_.push = 0.0;
        say(QStringLiteral("pulse_bonk"));
    }
    if (!inView(z_, 0.05) && !d_.bonk) {
        say(QStringLiteral("zoomed_out"), 5.0);
        go(State::Gone);
        return;
    }
    const double wait = nextPulseIn(ph);
    if (paused) {
        d_.paused += dt;
        if (d_.paused > PAUSED_LEAVE_S && !d_.bonk) {
            say(QStringLiteral("paused_leave"));
            Data d;
            d.start = center_;
            go(State::Hop, d);
            return;
        }
    } else if (pulsePeriod() > PULSE_SLOW_S && wait > PULSE_DODGE_S && d_.knocked == 0 && !d_.bonk && t_ > 1.2 &&
               d_.push <= 0) {
        say(QStringLiteral("pulse_slow"));              // the next pulse is far: off he runs, away from it
        Data d;
        d.pts = pts;
        d.s = s;
        go(State::Run, d);
        return;
    }
    const size_t k = segmentAt(arc, s);
    const cplx tangent = pts[k] - pts[k - 1];
    kind_ = Kind::Side, flip_ = tangent.real() < 0;
    pose_ = Pose{};
    pose_.f = f();
    if (d_.knocked > 0) {
        const double prog = std::min({1.0, (1.1 - d_.knocked) / 0.25, d_.knocked / 0.2});   // falls, lies, gets up
        rot_ = (flip_ ? 1 : -1) * 100 * prog;
        pose_.mood = Mood::Dizzy;
    } else {
        rot_ = 0.0;
        pose_.mood = std::fmod(clock_, 4.7) < 0.14 ? Mood::Closed : Mood::Open;
    }
    const QPointF feetAt = toWindow(z_);
    center_ = d_.knocked == 0 ? feetToCenter(feetAt, Kind::Side) : feetAt - QPointF(0, 6 * S());
    if (d_.bonk && t_ - *d_.bonk > 2.2 && !bubble_->typing()) {
        Data d;
        d.start = center_;
        go(State::Hop, d);
    } else if (t_ > 16.0 && !d_.bonk && d_.knocked == 0) {
        say(QStringLiteral("pulse_leave"));
        Data d;
        d.start = center_;
        go(State::Hop, d);
    }
}

// running along his line, away from the slow pulses, until the end of the line / the view
void Beaver::sRun(double dt) {
    const std::vector<cplx> &pts = d_.pts;
    const std::vector<double> arc = arcLength(pts);
    const plot::Rect view = win_->plot()->view();
    d_.s = std::min(arc.back(), d_.s + RUN_FRACTION_S * (view.x1 - view.x0) * dt);
    const double s = d_.s;
    z_ = along(pts, arc, s);
    if (t_ > 0.7 && !d_.said) {
        d_.said = true;
        say(QStringLiteral("pulse_run"));
    }
    if (s >= arc.back() || !inView(z_, 0.0)) {
        go(State::Gone);
        return;
    }
    const size_t k = segmentAt(arc, s);
    kind_ = Kind::Side, flip_ = (pts[k] - pts[k - 1]).real() < 0, rot_ = 0.0;
    static const int steps[4] = {-1, 0, 1, 0};
    pose_ = Pose{};
    pose_.mood = Mood::Happy;
    pose_.step = steps[int(clock_ / 0.07) % 4];
    pose_.f = f();
    center_ = feetToCenter(toWindow(z_), Kind::Side);
}

// going home
void Beaver::sHop(double) {
    const QPointF start = d_.start;
    const QPointF perch = perchFeet();
    const double xEnd = std::min(std::max(start.x(), perch.x()), double(win_->width() - 40));
    const QPointF end = feetToCenter(QPointF(xEnd, rulerTop() + 1), Kind::Side);
    const double s = std::min(1.0, t_ / HOP_S);
    const double x = start.x() + (end.x() - start.x()) * s;
    const double y = start.y() + (end.y() - start.y()) * s - 90 * std::sin(PI * s);
    center_ = QPointF(x, y);
    kind_ = Kind::Side, flip_ = end.x() < start.x();
    rot_ = (-25 + 50 * s) * (flip_ ? -1 : 1);
    pose_ = Pose{};
    pose_.mood = d_.dizzy ? Mood::Dizzy : Mood::Happy;
    pose_.f = f();
    if (s >= 1.0) {
        Data d;
        d.x = xEnd;
        go(State::Walk, d);
    }
}

void Beaver::sWalk(double dt) {
    const double target = perchFeet().x();
    double x = d_.x;
    const double step = WALK_PX_S * dt;
    x = std::abs(target - x) <= step ? target : x + std::copysign(step, target - x);
    d_.x = x;
    kind_ = Kind::Side, flip_ = target < x || (target == x && d_.left), rot_ = 0.0;
    if (target != x)
        d_.left = target < x;
    static const int steps[4] = {-1, 0, 1, 0};
    pose_ = Pose{};
    pose_.step = steps[int(clock_ / 0.11) % 4];
    pose_.f = f();
    center_ = feetToCenter(QPointF(x, rulerTop() + 1), Kind::Side);
    if (x == target)
        go(State::Perch);
}

void Beaver::sVanish(double) {
    const double s = std::min(1.0, t_ / 0.9);
    kind_ = Kind::Swim, flip_ = false;
    rot_ = d_.rot0 + 720 * s;
    shrink_ = std::max(0.05, d_.shrink0 * (1 - s));
    pose_ = Pose{};
    pose_.mood = Mood::Dizzy;
    pose_.f = f();
    center_ = d_.atPoint;
    if (s >= 1.0)
        go(State::Gone);
}

// the tour moves him next to the part it explains (tourFeet_: his feet; nullopt: his shelf)
void Beaver::sTour(double dt) {
    QPointF target;
    if (!tourFeet_) {                                    // on his shelf
        kind_ = Kind::Perch, flip_ = false, rot_ = 0.0;
        target = feetToCenter(perchFeet(), Kind::Perch);
    } else {
        kind_ = Kind::Front, flip_ = false, rot_ = 0.0;
        target = feetToCenter(*tourFeet_, Kind::Front);
    }
    if (center_.isNull())
        center_ = target;
    const QPointF d = target - center_;
    const double k = std::min(1.0, dt * 7.0);
    center_ = d.manhattanLength() > 1 ? center_ + d * k : target;
    const bool hop = d.manhattanLength() > 20;
    const bool blink = std::fmod(clock_, 4.3) < 0.14;
    pose_ = Pose{};
    pose_.mood = blink ? Mood::Closed : (hop ? Mood::Happy : Mood::Open);
    pose_.f = f();
    if (kind_ == Kind::Front)
        pose_.armUp = hop;
}

void Beaver::sGone(double) {
    if (t_ > 1.0) {
        Data d;
        d.x = double(win_->width() + 30);
        go(State::Walk, d);
        center_ = feetToCenter(QPointF(d.x, rulerTop() + 1), Kind::Side);   // (not one frame where he left)
    }
}

// ------------------------------------------------------------------------------------------------ drawing
void Beaver::draw() {
    if (state_ == State::Gone) {
        sprite_->hide();
        return;
    }
    const int scale = artScale(dpr());
    QImage img = frame(kind_, scale, pose_, rot_, shrink_, flip_);
    img.setDevicePixelRatio(dpr());
    const QString key = QStringLiteral("%1|%2|%3|%4|%5|%6|%7|%8|%9|%10|%11|%12")
                            .arg(int(kind_))
                            .arg(scale)
                            .arg(roundRotation(rot_))
                            .arg(roundShrink(shrink_))
                            .arg(flip_)
                            .arg(int(pose_.mood))
                            .arg(pose_.f)
                            .arg(pose_.armUp)
                            .arg(pose_.tap)
                            .arg(pose_.step)
                            .arg(pose_.phase)
                            .arg(dpr());
    sprite_->setFrame(img, key, center_);
    if (!sprite_->isVisible())
        sprite_->show();
    sprite_->raise();
}

void Beaver::placeBubble() {
    if (!bubble_->active() || state_ == State::Gone)
        return;                                          // (gone: the last words stay where he left)
    const double s = S();
    const QRectF bounds(win_->rect());
    QPointF anchor;
    QString tail;
    if (state_ == State::Perch || (state_ == State::Tour && !tourFeet_)) {
        anchor = center_ + QPointF(13 * s, -3 * s), tail = QStringLiteral("left");
    } else if (state_ == State::Tour) {
        // beside him, but never over what the tour shows (the highlighted part)
        std::vector<std::pair<QPointF, QString>> sides = {{QPointF(12 * s, -6 * s), QStringLiteral("left")},
                                                          {QPointF(-12 * s, -6 * s), QStringLiteral("right")},
                                                          {QPointF(2 * s, 16 * s), QStringLiteral("up")},
                                                          {QPointF(2 * s, -HEAD_TOP * s), QStringLiteral("down")}};
        if (center_.x() + 12 * s + 360 > win_->width())
            std::swap(sides[0], sides[1]);
        anchor = center_ + sides[0].first, tail = sides[0].second;
        if (const auto avoid = tour_->avoidRect())
            for (const auto &[off, side] : sides)
                if (!bubble_->boxAt(center_ + off, side, bounds).intersects(*avoid)) {
                    anchor = center_ + off, tail = side;
                    break;
                }
    } else {
        anchor = center_ + QPointF(2 * s, -HEAD_TOP * s), tail = QStringLiteral("down");
        if (anchor.y() - 70 < rulerBottom())
            anchor = center_ + QPointF(2 * s, 16 * s), tail = QStringLiteral("up");
    }
    bubble_->place(anchor, tail, bounds);
}

}  // namespace flowy::beaver
