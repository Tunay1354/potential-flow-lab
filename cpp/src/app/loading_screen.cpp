#include "app/loading_screen.h"

#include "app_info.h"
#include "app_settings.h"
#include "chrome/header.h"
#include "theme/theme.h"

#include <QApplication>
#include <QGuiApplication>
#include <QPainter>
#include <QScreen>
#include <QMouseEvent>
#include <QTimer>

#include <algorithm>

namespace flowy {

namespace {
constexpr int W = 580, H = 400, PLANK_H = 70, GRID = 24;
constexpr const char *PREPARED_KEY = "startup/prepared";
const char *FIRST_TITLE = "First start on this computer";
const char *FIRST_NOTE[] = {"Preparing the graphics card for this program (a few seconds).",
                            "Only this once: later starts are quicker."};
}  // namespace

LoadingScreen::LoadingScreen(const Theme &theme, bool firstStart, QWidget *parent)
    : QWidget(parent, parent ? Qt::Widget : Qt::SplashScreen | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint),
      t_(theme), first_(firstStart) {
    setAttribute(Qt::WA_DeleteOnClose, true);
    setFixedSize(W, H);
    clock_.start();
    if (QScreen *s = QGuiApplication::primaryScreen(); s && !parent) {
        const QRect g = s->availableGeometry();
        move(g.center().x() - W / 2, g.center().y() - H / 2);
    }
    timer_ = new QTimer(this);                   // (the dots and the creeping bar while a step runs)
    timer_->setInterval(30);
    connect(timer_, &QTimer::timeout, this, [this] {
        fraction_ += (target_ - fraction_) * 0.04;
        update();
    });
    timer_->start();
}

void LoadingScreen::copyFrom(const LoadingScreen &o) {
    step_ = o.step_;
    fraction_ = o.fraction_;
    target_ = o.target_;
    lines_ = o.lines_;
    first_ = o.first_;
    clockOffsetMs_ = o.clockOffsetMs_ + o.clock_.elapsed();
    clock_.restart();
    update();
}

QString LoadingScreen::signature(const QString &renderer, const QString &glVersion) {
    return QStringLiteral("%1|%2|%3|%4")
        .arg(QString::fromUtf8(app_info::APP_VERSION), QString::fromUtf8(app_info::STAGE), renderer, glVersion);
}

bool LoadingScreen::isFirstStart(const QString &sig) {
    return appSettings().value(QLatin1String(PREPARED_KEY)).toString() != sig;
}

void LoadingScreen::markPrepared(const QString &sig) { appSettings().setValue(QLatin1String(PREPARED_KEY), sig); }

void LoadingScreen::setStep(const QString &text, double fraction) {
    step_ = text;
    fraction_ = std::max(fraction_, std::min(1.0, fraction));
    target_ = fraction_;
    pump();
}

void LoadingScreen::creepTo(double fraction) { target_ = std::max(target_, std::min(1.0, fraction)); }

void LoadingScreen::addLine(const QString &text) {
    lines_ << text;
    pump();
}

void LoadingScreen::pump() {
    update();
    QApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
}

void LoadingScreen::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const QColor ink = t_.color("ink");
    // paper with the drafting grid
    p.fillRect(rect(), t_.color("window_bg"));
    p.setPen(QPen(t_.color("paper_grid"), 1));
    for (int x = 0; x < W; x += GRID)
        p.drawLine(x, PLANK_H, x, H);
    for (int y = PLANK_H; y < H; y += GRID)
        p.drawLine(0, y, W, y);
    // the wooden header: logo, name, subtitle, version
    p.fillRect(QRectF(0, 0, W, PLANK_H), t_.color("plank"));
    p.fillRect(QRectF(0, PLANK_H - 3, W, 3), t_.color("plank_edge"));
    drawLogo(p, QRectF(22, 15, 40, 40), t_);
    const QString name = QString::fromUtf8(app_info::APP_NAME);
    p.setPen(t_.color("plank_text"));
    p.setFont(makeFont("mono", 15, QFont::Normal, true, 112));
    p.drawText(QPointF(78, 42), name);
    const int nameW = p.fontMetrics().horizontalAdvance(name);
    p.setFont(makeFont("mono", 9));
    p.setPen(t_.color("plank_text_muted"));
    p.drawText(QPointF(78 + nameW + 32, 41), QString::fromUtf8(app_info::APP_SUBTITLE).toUpper());
    p.drawText(QRectF(0, 26, W - 22, 20), Qt::AlignRight | Qt::AlignVCenter,
               QStringLiteral("REV ") + QString::fromUtf8(app_info::APP_VERSION));
    // what is being done
    const qint64 elapsed = clock_.elapsed() + clockOffsetMs_;
    const int dots = 1 + int(elapsed / 400) % 3;
    QString step = step_;
    if (step.endsWith(QChar(0x2026)))
        step = step.left(step.size() - 1) + QString(dots, QLatin1Char('.'));
    p.setPen(ink);
    p.setFont(makeFont("heading", 13));
    p.drawText(QPointF(30, PLANK_H + 44), step);
    // what was found about the computer
    p.setFont(makeFont("mono", 8.5));
    p.setPen(t_.color("text_muted"));
    double y = PLANK_H + 74;
    const int from = std::max(0, int(lines_.size()) - (first_ ? 4 : 6));
    for (int k = from; k < lines_.size(); ++k) {
        p.drawText(QRectF(30, y - 13, W - 60, 18), Qt::AlignLeft | Qt::AlignVCenter,
                   p.fontMetrics().elidedText(lines_[k], Qt::ElideRight, W - 60));
        y += 19;
    }
    // a first start: a box right above the bar
    if (first_) {
        const QRectF box(30, H - 140, W - 60, 70);
        p.setRenderHint(QPainter::Antialiasing, false);
        p.fillRect(box, t_.color("accent_soft"));
        p.fillRect(QRectF(box.left(), box.top(), 5, box.height()), t_.color("accent_strong"));
        p.setPen(QPen(ink, 1));
        p.drawRect(box);
        p.setPen(ink);
        p.setFont(makeFont("heading", 10.5, QFont::Normal, true, 106));
        p.drawText(QRectF(box.left() + 16, box.top() + 6, box.width() - 90, 20), Qt::AlignLeft | Qt::AlignVCenter,
                   QString::fromUtf8(FIRST_TITLE));
        p.setFont(makeFont("mono", 8.5));
        p.drawText(QRectF(box.left(), box.top() + 6, box.width() - 12, 20), Qt::AlignRight | Qt::AlignVCenter,
                   QStringLiteral("%1 s").arg(elapsed / 1000));
        p.setPen(t_.color("text_muted"));
        for (int k = 0; k < 2; ++k)
            p.drawText(QRectF(box.left() + 16, box.top() + 27 + 18 * k, box.width() - 28, 18),
                       Qt::AlignLeft | Qt::AlignVCenter,
                       p.fontMetrics().elidedText(QString::fromUtf8(FIRST_NOTE[k]), Qt::ElideRight,
                                                  int(box.width() - 28)));
    }
    // the progress bar: an ink frame, filled with the wood colour
    const QRectF bar(30, H - 58, W - 60, 16);
    p.setRenderHint(QPainter::Antialiasing, false);
    p.fillRect(bar, t_.color("panel_bg"));
    p.fillRect(QRectF(bar.left(), bar.top(), bar.width() * std::clamp(fraction_, 0.0, 1.0), bar.height()),
               t_.color("accent_strong"));
    p.setPen(QPen(ink, 2));
    p.drawRect(bar);
    p.drawRect(QRectF(1, 1, W - 2, H - 2));        // the card's frame
}

// ------------------------------------------------------------------------------------------------ the curtain
LoadingCurtain::LoadingCurtain(QWidget *window, const Theme &theme, const LoadingScreen *from)
    : QWidget(window), t_(theme) {
    setObjectName(QStringLiteral("LoadingCurtain"));   // (the beaver waits behind it: beaver.cpp)
    // (no autoFillBackground, no WA_OpaquePaintEvent: Qt still paints — and the plot still draws — what is under it)
    card_ = new LoadingScreen(theme, from && from->firstStart(), this);
    if (from)
        card_->copyFrom(*from);
    window->installEventFilter(this);
    qApp->installEventFilter(this);              // (keys: no shortcut while the program is not ready)
    place();
    raise();
    show();
}

LoadingCurtain::~LoadingCurtain() {
    qApp->removeEventFilter(this);
}

void LoadingCurtain::place() {
    if (QWidget *w = parentWidget()) {
        setGeometry(w->rect());
        card_->move((width() - card_->width()) / 2, (height() - card_->height()) / 2);
        raise();
    }
}

bool LoadingCurtain::eventFilter(QObject *o, QEvent *e) {
    if (o == parentWidget() && (e->type() == QEvent::Resize || e->type() == QEvent::ChildAdded))
        QTimer::singleShot(0, this, [this] { place(); });
    switch (e->type()) {
    case QEvent::KeyPress:
    case QEvent::KeyRelease:
    case QEvent::ShortcutOverride:
    case QEvent::Shortcut:
    case QEvent::Wheel:
        return isVisible();
    default:
        return false;
    }
}

void LoadingCurtain::mousePressEvent(QMouseEvent *e) { e->accept(); }

void LoadingCurtain::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.fillRect(rect(), t_.color("window_bg"));
    p.setPen(QPen(t_.color("paper_grid"), 1));
    for (int x = 0; x < width(); x += GRID)
        p.drawLine(x, 0, x, height());
    for (int y = 0; y < height(); y += GRID)
        p.drawLine(0, y, width(), y);
}

}  // namespace flowy
