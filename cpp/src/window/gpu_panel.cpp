#include "window/gpu_panel.h"

#include "chrome/cards.h"
#include "plot/frame_meter.h"
#include "plot/plot_widget.h"
#include "theme/theme.h"

#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLayout>
#include <QPainter>
#include <QPainterPath>
#include <QScreen>
#include <QStyledItemDelegate>
#include <QSurfaceFormat>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace flowy {

namespace {
constexpr int WIDTH = 330, NOTCH = 9, SHADOW = 5, FRAME = 2, REFRESH_MS = 500;
}

GpuPanel::GpuPanel(plot::PlotWidget *plot, QWidget *parent) : QFrame(parent), plot_(plot) {
    setObjectName(QStringLiteral("GpuOverlay"));
    setAttribute(Qt::WA_StyledBackground, true);
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(18, 12 + NOTCH, 18 + SHADOW, 14 + SHADOW);
    lay->setSpacing(4);
    head_ = new QLabel(QStringLiteral("GRAPHICS CARD"), this);
    head_->setFont(makeFont("heading", 11, QFont::Bold, true, 118));
    lay->addWidget(head_);
    lay->addSpacing(10);                             // (the rule under the heading is painted)
    mode_ = new QLabel(this);
    mode_->setObjectName(QStringLiteral("GpuMode"));
    mode_->setFont(makeFont("mono", 9, QFont::DemiBold, true, 106));
    card_ = new QLabel(QStringLiteral("starting…"), this);
    card_->setWordWrap(true);
    card_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    detail_ = new QLabel(this);
    detail_->setObjectName(QStringLiteral("Muted"));
    detail_->setWordWrap(true);
    for (QLabel *w : {mode_, card_, detail_})
        lay->addWidget(w);
    lay->addSpacing(8);
    auto *row = new QHBoxLayout;
    row->setSpacing(10);
    fps_ = new QLabel(QStringLiteral("—"), this);
    fps_->setFont(makeFont("mono", 17, QFont::DemiBold));
    fpsNote_ = new QLabel(this);
    fpsNote_->setObjectName(QStringLiteral("Muted"));
    fpsNote_->setWordWrap(true);
    row->addWidget(fps_);
    row->addWidget(fpsNote_, 1);
    lay->addLayout(row);
    auto *form = new QFormLayout;
    form->setContentsMargins(0, 6, 0, 0);
    rate_ = new QComboBox(this);
    themedCombo(rate_);
    rate_->setToolTip(QStringLiteral("How often the plot draws a new frame while it moves (View → Frame rate)"));
    rate_->addItem(QStringLiteral("Match screen"), false);
    rate_->addItem(QStringLiteral("Unlimited"), true);
    rate_->setCurrentIndex(QSurfaceFormat::defaultFormat().swapInterval() == 0 ? 1 : 0);
    connect(rate_, &QComboBox::activated, this, [this](int i) { emit frameRateChosen(rate_->itemData(i).toBool()); });
    form->addRow(QStringLiteral("Frame rate"), rate_);
    lay->addLayout(form);
    lay->addSpacing(12);
    auto *sub = new QLabel(QStringLiteral("THIS BUILD (2.0, WHILE IT IS BUILT)"), this);
    sub->setFont(makeFont("heading", 9.5, QFont::Bold, true, 118));
    lay->addWidget(sub);
    facts_ = new QLabel(this);
    facts_->setObjectName(QStringLiteral("Muted"));
    facts_->setFont(makeFont("mono", 8));
    facts_->setWordWrap(true);
    facts_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    lay->addWidget(facts_);
    timer_ = new QTimer(this);
    timer_->setInterval(REFRESH_MS);
    connect(timer_, &QTimer::timeout, this, &GpuPanel::refresh);
    setFixedWidth(WIDTH);
    hide();
}

void GpuPanel::applyTheme(const Theme &theme) {
    theme_ = &theme;
    setStyleSheet(QStringLiteral("QFrame#GpuOverlay { background: transparent; border: none; }"
                                 "QFrame#GpuOverlay QLabel { background: transparent; }"
                                 "QLabel#GpuMode { color: %1; }")
                      .arg(theme.value("accent")));
    update();
}

void GpuPanel::setCard(const GpuInfo &info, bool onCard, const QString &note) {
    mode_->setText(onCard && info.ok ? QStringLiteral("The graphics card draws") : QStringLiteral("The processor draws"));
    card_->setText(info.renderer.isEmpty() ? QStringLiteral("unknown graphics card") : info.renderer);
    const QString version = info.version.section(QLatin1Char(' '), 0, 0);
    const int n = plot_->format().samples();
    QString detail = info.ok ? QStringLiteral("OpenGL %1 · %2").arg(version, n > 1 ? QStringLiteral("%1× smoothing").arg(n)
                                                                                   : QStringLiteral("no smoothing"))
                             : QStringLiteral("No OpenGL 3.3 here: %1").arg(info.error.left(160));
    if (!note.isEmpty())
        detail += QStringLiteral("\n") + note;
    detail_->setText(detail);
    fit();
}

void GpuPanel::setBuildFacts(const QString &text) {
    // "Program      …" rows → "Program: …" (the label wraps them)
    QStringList rows;
    for (const QString &row : text.split(QLatin1Char('\n'))) {
        const int gap = row.indexOf(QStringLiteral("  "));
        rows << (gap > 0 ? row.left(gap) + QStringLiteral(": ") + row.mid(gap).trimmed() : row);
    }
    facts_->setText(rows.join(QLatin1Char('\n')));
    fit();
}

void GpuPanel::fit() {
    // the height its wrapped texts need at its fixed width
    layout()->activate();
    const int h = layout()->hasHeightForWidth() ? layout()->totalHeightForWidth(WIDTH) : sizeHint().height();
    resize(WIDTH, h);
}

void GpuPanel::setNotchX(int x) {
    notchX_ = x;
    update();
}

void GpuPanel::refresh() {
    plot::FrameMeter &meter = plot_->meter();
    const double now = plot_->now();
    const double fps = meter.fps(now);
    const QScreen *s = screen();
    const double hz = s ? s->refreshRate() : 60.0;
    rate_->setItemText(0, QStringLiteral("Match screen (%1 Hz)").arg(qRound(hz)));
    if (fps < 1.5) {
        fps_->setText(QStringLiteral("still"));
        fpsNote_->setText(QStringLiteral("nothing moves: no new frames (move the plot to measure)"));
        return;
    }
    const plot::FrameSummary sum = meter.summary(now - 1.0, now, 0.5);
    fps_->setText(QStringLiteral("%1 fps").arg(fps, 0, 'f', 0));
    fpsNote_->setText(QStringLiteral("1 % low %1 · worst frame %2 ms")
                          .arg(sum.low1.value_or(0.0), 0, 'f', 0)
                          .arg(sum.worstMs.value_or(0.0), 0, 'f', 1));
}

void GpuPanel::showEvent(QShowEvent *e) {
    QFrame::showEvent(e);
    refresh();
    timer_->start();
}

void GpuPanel::hideEvent(QHideEvent *e) {
    timer_->stop();
    QFrame::hideEvent(e);
}

QRectF GpuPanel::cardRect() const {
    return QRectF(FRAME / 2.0, NOTCH + FRAME / 2.0, width() - SHADOW - FRAME, height() - NOTCH - SHADOW - FRAME);
}

void GpuPanel::paintEvent(QPaintEvent *) {
    if (!theme_)
        return;
    const QColor ink = theme_->color("ink"), paper = theme_->color("panel_bg");
    QColor shadow = ink;
    shadow.setAlpha(46);
    const QRectF r = cardRect();
    const double nx = std::clamp(double(notchX_), r.left() + 18, r.right() - 18);
    QPainter p(this);
    p.fillRect(r.translated(SHADOW, SHADOW), shadow);                    // the hard shadow
    QPainterPath path;                                                   // the card with its notch
    path.moveTo(r.topLeft());
    path.lineTo(QPointF(nx - NOTCH, r.top()));
    path.lineTo(QPointF(nx, r.top() - NOTCH + 1));
    path.lineTo(QPointF(nx + NOTCH, r.top()));
    path.lineTo(r.topRight());
    path.lineTo(r.bottomRight());
    path.lineTo(r.bottomLeft());
    path.closeSubpath();
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(ink, FRAME, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    p.setBrush(paper);
    p.drawPath(path);
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(QPen(ink, 1.5));                                            // the rule under the heading
    const double y = head_->geometry().bottom() + 5.5;
    p.drawLine(QPointF(18, y), QPointF(r.right() - 14, y));
}

}  // namespace flowy
