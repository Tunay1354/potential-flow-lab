#include "chrome/header.h"

#include "app_info.h"
#include "theme/theme.h"

#include <QHBoxLayout>
#include <QLabel>
#include <QMenuBar>
#include <QPainter>
#include <QPainterPath>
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
    stage_ = new QLabel(QStringLiteral("2.0 · %1").arg(QString::fromUtf8(app_info::STAGE)), this);
    stage_->setObjectName(QStringLiteral("PlankMuted"));
    stage_->setFont(makeFont("mono", fontSize("mono_size_pt"), QFont::Medium));
    lay->addWidget(logo_);
    lay->addWidget(title_);
    lay->addWidget(subtitle_);
    lay->addStretch(1);
    lay->addWidget(stage_);
}

void Plank::applyTheme(const Theme &theme) {
    theme_ = &theme;
    logo_->setPixmap(logoPixmap(theme, int(layoutValue("logo_px")), devicePixelRatioF()));
    const QString text = theme.value("plank_text"), muted = theme.value("plank_text_muted");
    title_->setStyleSheet(QStringLiteral("color: %1;").arg(text));
    subtitle_->setStyleSheet(QStringLiteral("color: %1;").arg(muted));
    stage_->setStyleSheet(QStringLiteral("color: %1;").arg(muted));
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
    lay->addSpacing(int(layoutValue("beaver_perch_px")));      // the beaver's perch (V2-21)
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
