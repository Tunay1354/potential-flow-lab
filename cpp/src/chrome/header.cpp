#include "chrome/header.h"

#include "app_info.h"
#include "theme/theme.h"

#include <QCheckBox>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenuBar>
#include <QPainter>
#include <QPainterPath>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <numbers>

namespace flowy {

void drawLogo(QPainter &p, const QRectF &rect, const Theme &t) {
    const double s = rect.width();
    const double x0 = rect.x(), y0 = rect.y();
    auto P = [&](double x, double y) { return QPointF(x0 + x * s / 40.0, y0 + y * s / 40.0); };
    const QColor ink = t.isDark() ? t.color("ink") : t.color("text");
    p.save();
    p.setRenderHint(QPainter::Antialiasing);
    p.setPen(QPen(ink, std::max(1.0, 1.5 * s / 40.0)));
    p.setBrush(t.color("panel_bg"));
    p.drawRect(QRectF(P(1.5, 1.5), P(38.5, 38.5)));
    QPainterPath path;
    for (int sgn : {-1, 1}) {                       // upper and lower streamline around the cylinder
        const double yFar = 20 + sgn * 6.5, yNear = 20 + sgn * 12.5;
        path.moveTo(P(5, yFar));
        path.cubicTo(P(12.5, yFar), P(14, yNear), P(20, yNear));
        path.cubicTo(P(26, yNear), P(27.5, yFar), P(35, yFar));
    }
    path.moveTo(P(5, 20));
    path.lineTo(P(12.5, 20));
    path.moveTo(P(27.5, 20));
    path.lineTo(P(35, 20));
    p.setPen(QPen(ink, 2.0 * s / 40.0, Qt::SolidLine, Qt::RoundCap));
    p.setBrush(Qt::NoBrush);
    p.drawPath(path);
    p.setPen(Qt::NoPen);
    p.setBrush(t.color("logo_dot"));
    p.drawEllipse(P(20, 20), 6.6 * s / 40.0, 6.6 * s / 40.0);
    p.restore();
}

QPixmap logoPixmap(const Theme &theme, int size, qreal dpr) {
    QPixmap pm(int(size * dpr), int(size * dpr));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    drawLogo(p, QRectF(0, 0, size, size), theme);
    return pm;
}

// ------------------------------------------------------------------------------------------------ sheet tag
namespace {
constexpr double PILL_H = 26, PAD = 14, GAP = 10, DOT_R = 4;
QFont sheetLabelFont() { return makeFont("mono", 7.5, QFont::DemiBold, true, 130); }
QFont sheetNameFont(bool untitled) {
    QFont f = makeFont("mono", fontSize("menu_size_pt") + 1, untitled ? QFont::Normal : QFont::DemiBold);
    f.setItalic(untitled);
    return f;
}
}  // namespace

SheetTag::SheetTag(QWidget *parent) : QWidget(parent) {
    setFixedHeight(int(PILL_H) + 4);
    setSheet(QString(), false);
}

void SheetTag::setSheet(const QString &name, bool modified) {
    name_ = name;
    modified_ = modified;
    setToolTip((name.isEmpty() ? QStringLiteral("Not saved yet") : name)
               + (modified ? QStringLiteral(" — unsaved changes") : QString()));
    updateGeometry();
    update();
}

void SheetTag::applyTheme(const Theme &theme) {
    theme_ = &theme;
    update();
}

QSize SheetTag::sizeHint() const {
    const bool untitled = name_.isEmpty();
    const double labelW = QFontMetricsF(sheetLabelFont()).horizontalAdvance(QStringLiteral("SHEET"));
    const double textW = QFontMetricsF(sheetNameFont(untitled)).horizontalAdvance(untitled ? QStringLiteral("untitled") : name_);
    return QSize(int(PAD + labelW + GAP + textW + GAP + 2 * DOT_R + PAD + 1), int(PILL_H) + 4);
}

void SheetTag::paintEvent(QPaintEvent *) {
    if (!theme_)
        return;
    const Theme &t = *theme_;
    const bool untitled = name_.isEmpty();
    const QString text = untitled ? QStringLiteral("untitled") : name_;
    const QFont label = sheetLabelFont(), nameFont = sheetNameFont(untitled);
    const double labelW = QFontMetricsF(label).horizontalAdvance(QStringLiteral("SHEET"));
    const double textW = QFontMetricsF(nameFont).horizontalAdvance(text);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing);
    const double w = width(), h = PILL_H, y0 = 0.5 * (height() - h);
    p.setPen(Qt::NoPen);
    p.setBrush(t.color("sheet_bg"));
    p.drawRoundedRect(QRectF(0.5, y0, w - 1.0, h), h / 2, h / 2);
    double x = PAD;
    p.setFont(label);
    p.setPen(t.color("sheet_label"));
    p.drawText(QRectF(x, y0, labelW + 2, h), Qt::AlignVCenter | Qt::AlignLeft, QStringLiteral("SHEET"));
    x += labelW + GAP;
    p.setFont(nameFont);
    p.setPen(t.color("sheet_text"));
    p.drawText(QRectF(x, y0, textW + 2, h), Qt::AlignVCenter | Qt::AlignLeft, text);
    if (modified_) {
        p.setPen(Qt::NoPen);
        p.setBrush(t.color("sheet_dot"));
        p.drawEllipse(QPointF(x + textW + GAP + DOT_R, y0 + 0.5 * h), DOT_R, DOT_R);
    }
}

// ------------------------------------------------------------------------------------------------ plank
Plank::Plank(QWidget *parent) : QWidget(parent) {
    setFixedHeight(int(layoutValue("plank_height")));
    auto *lay = new QHBoxLayout(this);
    lay->setContentsMargins(20, 0, 20, 0);
    lay->setSpacing(14);
    logo_ = new QLabel(this);
    title_ = new QLabel(QString::fromUtf8(app_info::APP_NAME), this);
    title_->setObjectName(QStringLiteral("PlankTitle"));
    title_->setFont(makeFont("mono", fontSize("title_size_pt"), QFont::DemiBold, true, 114));
    subtitle_ = new QLabel(QString::fromUtf8(app_info::APP_SUBTITLE).toUpper(), this);
    subtitle_->setObjectName(QStringLiteral("PlankMuted"));
    sheet_ = new SheetTag(this);                   // on the right (the beaver sits above Help)
    lay->addWidget(logo_);
    lay->addWidget(title_);
    lay->addWidget(subtitle_);
    lay->addStretch(1);
    lay->addWidget(sheet_);
    lay->addSpacing(18);
    gpu_ = new QCheckBox(QStringLiteral("GPU"), this);
    gpu_->setObjectName(QStringLiteral("PlankGpu"));
    gpu_->setFont(makeFont("mono", fontSize("menu_size_pt"), QFont::DemiBold, true, 110));
    gpu_->setCursor(Qt::PointingHandCursor);
    gpu_->setFocusPolicy(Qt::NoFocus);            // (Space belongs to the plot: pause)
    lay->addWidget(gpu_);
    lay->addSpacing(-8);
    gpuMore_ = new QToolButton(this);             // opens / closes the Graphics card panel
    gpuMore_->setObjectName(QStringLiteral("PlankGpuMore"));
    gpuMore_->setCheckable(true);
    gpuMore_->setText(QStringLiteral("\u25be"));
    gpuMore_->setFont(makeFont("mono", fontSize("menu_size_pt") + 2, QFont::DemiBold));
    gpuMore_->setCursor(Qt::PointingHandCursor);
    gpuMore_->setFocusPolicy(Qt::NoFocus);
    gpuMore_->setToolTip(QStringLiteral("Graphics card: frame rate, frames per second, what the program runs on"));
    connect(gpuMore_, &QToolButton::toggled, this,
            [this](bool on) { gpuMore_->setText(on ? QStringLiteral("\u25b4") : QStringLiteral("\u25be")); });
    lay->addWidget(gpuMore_);
}

void Plank::applyTheme(const Theme &theme) {
    theme_ = &theme;
    logo_->setPixmap(logoPixmap(theme, int(layoutValue("logo_px")), devicePixelRatioF()));
    sheet_->applyTheme(theme);
    update();
}

void Plank::paintEvent(QPaintEvent *) {
    if (!theme_)
        return;
    const Theme &t = *theme_;
    QPainter p(this);
    const double w = width(), h = height();
    p.fillRect(rect(), t.color("plank"));
    // wood grain: nearly horizontal stripes, slightly tilted
    p.setRenderHint(QPainter::Antialiasing);
    const double tilt = w * std::tan(1.5 * std::numbers::pi / 180.0);
    const QColor light = t.color("plank_grain_light"), dark = t.color("plank_grain_dark");
    const double period = 17.0;
    for (int k = -int(tilt / period) - 2; k * period < h + 2; ++k) {
        const double y = k * period;
        p.setPen(QPen(light, 2.0));
        p.drawLine(QPointF(0, y + 1.0 + tilt), QPointF(w, y + 1.0));
        p.setPen(QPen(dark, 1.0));
        p.drawLine(QPointF(0, y + 9.5 + tilt), QPointF(w, y + 9.5));
    }
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setPen(QPen(t.color("plank_edge"), 1));
    p.drawLine(0, int(h) - 1, int(w), int(h) - 1);
}

// ------------------------------------------------------------------------------------------------ ruler
Ruler::Ruler(QWidget *parent) : QWidget(parent) {
    setFixedHeight(int(layoutValue("ruler_height")));
    auto *lay = new QHBoxLayout(this);
    lay->setContentsMargins(14, 1, 18, 0);
    lay->setSpacing(0);
    menuBar_ = new QMenuBar(this);
    menuBar_->setObjectName(QStringLiteral("RulerMenu"));
    menuBar_->setNativeMenuBar(false);
    menuBar_->setFont(makeFont("heading", fontSize("menu_size_pt"), QFont::DemiBold, true, 110));
    menuBar_->setSizePolicy(QSizePolicy::Maximum, QSizePolicy::Preferred);
    lay->addWidget(menuBar_, 0, Qt::AlignTop);
    perch_ = new QWidget(this);                                  // the beaver's perch (app/beaver)
    perch_->setObjectName(QStringLiteral("BeaverPerch"));
    perch_->setFixedWidth(int(layoutValue("beaver_perch_px")));
    lay->addWidget(perch_);
    lay->addStretch(1);
    scale_ = new QLabel(QStringLiteral("0   1   2   3   4   5 cm"), this);
    scale_->setFont(makeFont("mono", 8.5));
    scale_->setContentsMargins(0, 8, 0, 0);
    lay->addWidget(scale_, 0, Qt::AlignTop);
}

void Ruler::applyTheme(const Theme &theme) {
    theme_ = &theme;
    scale_->setStyleSheet(QStringLiteral("color: %1;").arg(theme.value("ruler_text")));
    menuBar_->setStyleSheet(QStringLiteral(
        "QMenuBar#RulerMenu { background: transparent; border: none; padding: 0; spacing: 2px; }"
        "QMenuBar#RulerMenu::item { color: %1; padding: 5px 12px; margin-top: 2px; background: transparent; }"
        "QMenuBar#RulerMenu::item:selected, QMenuBar#RulerMenu::item:pressed { background: %2; color: %3; }"
        "QMenu { background: %4; color: %3; border: 1px solid %5; padding: 4px; }"
        "QMenu::item { padding: 6px 26px 6px 22px; }"
        "QMenu::item:selected { background: %2; color: %3; }"
        "QMenu::item:disabled { color: %6; }"
        "QMenu::separator { height: 1px; background: %7; margin: 4px 8px; }")
                                .arg(theme.value("ruler_text"), theme.value("accent_soft"), theme.value("text"),
                                     theme.value("panel_bg"), theme.value("border"), theme.value("text_disabled"),
                                     theme.value("border_soft")));
    update();
}

void Ruler::paintEvent(QPaintEvent *) {
    if (!theme_)
        return;
    const Theme &t = *theme_;
    QPainter p(this);
    const int w = width(), h = height();
    p.fillRect(rect(), t.color("ruler"));
    p.setPen(QPen(t.color("ruler_tick"), 1));
    int k = 0;
    for (int x = 0; x < w; x += 8, ++k) {           // 1 mm = 8 px, a long tick every 5 mm
        const int length = (k % 5 == 0) ? 10 : 5;
        p.drawLine(x, h - 1 - length, x, h - 1);
    }
    p.setPen(QPen(t.color("ruler_edge"), 1));
    p.drawLine(0, h - 1, w, h - 1);
}

// ------------------------------------------------------------------------------------------------ header bar
HeaderBar::HeaderBar(QWidget *parent) : QWidget(parent) {
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, int(layoutValue("gap")));
    lay->setSpacing(0);
    plank_ = new Plank(this);
    ruler_ = new Ruler(this);
    lay->addWidget(plank_);
    lay->addWidget(ruler_);
}

void HeaderBar::applyTheme(const Theme &theme) {
    plank_->applyTheme(theme);
    ruler_->applyTheme(theme);
}

}  // namespace flowy
