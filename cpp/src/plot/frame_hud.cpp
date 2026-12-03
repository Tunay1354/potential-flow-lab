#include "plot/frame_hud.h"

#include "plot/plot_widget.h"
#include "theme/theme.h"

#include <QSurfaceFormat>
#include <QTimer>

namespace flowy::plot {

FrameHud::FrameHud(PlotWidget *plot) : QLabel(plot), plot_(plot) {
    setAttribute(Qt::WA_TransparentForMouseEvents);
    setTextFormat(Qt::RichText);
    setFont(makeFont("mono", 8.5));
    setMargin(7);
    timer_ = new QTimer(this);
    timer_->setInterval(250);
    connect(timer_, &QTimer::timeout, this, &FrameHud::refresh);
    hide();
}

void FrameHud::setOn(bool on) {
    setVisible(on);
    if (on) {
        refresh();
        timer_->start();
    } else {
        timer_->stop();
    }
}

void FrameHud::applyTheme(const Theme &theme) {
    theme_ = &theme;
    setStyleSheet(QStringLiteral("QLabel { background: %1; color: %2; border: 1px solid %3; }")
                      .arg(theme.value("panel_bg"), theme.value("text"), theme.value("ink")));
    if (isVisible())
        refresh();
}

QString FrameHud::textNow() const {
    if (!theme_)
        return {};
    const QString bad = theme_->value("danger"), muted = theme_->value("text_muted");
    const double now = plot_->now();
    FrameMeter &meter = plot_->meter();
    const double fpsNow = meter.fps(now);
    const FrameSummary s = meter.summary(now - HUD_WINDOW_S, now, HUD_IDLE_GAP_S);
    QStringList rows;
    rows << QStringLiteral("<b>NOW</b>&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;&nbsp;")
                + (fpsNow >= 1.5 ? QStringLiteral("<b>%1 fps</b>").arg(fpsNow, 0, 'f', 0)
                                 : QStringLiteral("<span style='color:%1'>still</span>").arg(muted));
    if (!s.fps) {
        rows << QStringLiteral("<span style='color:%1'>move, zoom or drag to measure</span>").arg(muted);
    } else {
        const double low = s.low1.value_or(0.0);
        QString lowTxt = QString::number(low, 'f', 0);
        if (low < TARGET_FPS)
            lowTxt = QStringLiteral("<span style='color:%1'><b>%2</b></span>").arg(bad, lowTxt);
        rows << QStringLiteral("<b>LAST 5 s</b> avg %1 · 1% low %2 · worst %3 ms")
                    .arg(*s.fps, 0, 'f', 0)
                    .arg(lowTxt)
                    .arg(s.worstMs.value_or(0.0), 0, 'f', 0);
        const double below = s.below45.value_or(0.0);
        QString belowTxt = QStringLiteral("%1 %").arg(below, 0, 'f', 1);
        if (below >= 1.0)
            belowTxt = QStringLiteral("<span style='color:%1'>%2</span>").arg(bad, belowTxt);
        rows << QStringLiteral("<b>&lt; 45 fps</b> %1 of the time").arg(belowTxt);
    }
    const auto paint = meter.paintMedianMs();
    const bool vsync = QSurfaceFormat::defaultFormat().swapInterval() != 0;   // (the window presents the frames)
    rows << QStringLiteral("<span style='color:%1'>draw %2 · %3</span>")
                .arg(muted, paint ? QStringLiteral("%1 ms").arg(*paint, 0, 'f', 2) : QStringLiteral("—"),
                     vsync ? QStringLiteral("screen refresh") : QStringLiteral("unlimited"));
    // the streamlines on the graphics card: their time, and the resolution while it is lowered (dynamic resolution)
    QString lines = plot_->streamPassMs() >= 0 ? QStringLiteral("lines %1 ms on the GPU").arg(plot_->streamPassMs(), 0, 'f', 2)
                                                : QStringLiteral("lines —");
    if (plot_->resolutionScale() < 0.999)
        lines += QStringLiteral(" · <b>resolution %1 %</b>").arg(qRound(100 * plot_->resolutionScale()));
    rows << QStringLiteral("<span style='color:%1'>%2</span>").arg(muted, lines);
    return rows.join(QStringLiteral("<br>"));
}

void FrameHud::refresh() {
    setText(textNow());
    adjustSize();
    const QRectF d = plot_->dataRect();
    move(int(d.left()) + 10, int(d.top()) + 10);
    raise();
}

}  // namespace flowy::plot
