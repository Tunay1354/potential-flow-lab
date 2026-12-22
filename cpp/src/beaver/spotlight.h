// spotlight.h — the tour's highlight (1.x app/beaver/spotlight.py): the rest of the window slightly dimmed, a blinking
// pixel frame with corner brackets round the part being explained. It never takes the mouse itself: what the user may
// click during the tour is decided by Tour::allows (the lock, checked in Beaver's event filter).
#pragma once

#include <QColor>
#include <QRectF>
#include <QWidget>

#include <optional>

namespace flowy {
class Theme;
}

namespace flowy::beaver {

inline constexpr double SPOT_PAD = 6;

class Spotlight : public QWidget {
    Q_OBJECT
public:
    explicit Spotlight(QWidget *parent);
    void applyTheme(const Theme &theme);
    void showOn(std::optional<QRectF> rect);     // nullopt: dim only
    void advance(double dt);
    std::optional<QRectF> target() const { return target_; }

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    std::optional<QRectF> target_;               // parent coordinates (the frame's inside)
    double phase_ = 0.0;
    QColor color_{0xB0, 0x3A, 0x2E};
};

}  // namespace flowy::beaver
