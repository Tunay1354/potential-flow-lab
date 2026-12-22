#include "beaver/spotlight.h"

#include "theme/theme.h"

#include <QPainter>
#include <QPainterPath>

#include <cmath>

namespace flowy::beaver {

Spotlight::Spotlight(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setObjectName(QStringLiteral("BeaverSpotlight"));
    hide();
}

void Spotlight::applyTheme(const Theme &theme) {
    color_ = theme.color(QStringLiteral("danger"));
    update();
}

void Spotlight::showOn(std::optional<QRectF> rect) {
    target_ = rect ? std::optional<QRectF>(rect->adjusted(-SPOT_PAD, -SPOT_PAD, SPOT_PAD, SPOT_PAD)) : std::nullopt;
    setGeometry(parentWidget()->rect());
    show();
    update();
}

void Spotlight::advance(double dt) {
    phase_ += dt;
    update();
}

void Spotlight::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, false);
    QPainterPath dim;
    dim.addRect(QRectF(rect()));
    if (target_) {
        QPainterPath hole;
        hole.addRect(*target_);
        dim = dim.subtracted(hole);
    }
    p.fillPath(dim, QColor(20, 14, 8, 55));
    if (!target_)
        return;
    const QRectF r = *target_;
    constexpr double a = 3;                                      // pixel frame, blinking
    QColor c = color_;
    c.setAlphaF(float(0.55 + 0.45 * (0.5 + 0.5 * std::sin(phase_ * 6.0))));
    for (const QRectF &rr : {QRectF(r.left(), r.top() - a, r.width(), a), QRectF(r.left(), r.bottom(), r.width(), a),
                             QRectF(r.left() - a, r.top(), a, r.height()), QRectF(r.right(), r.top(), a, r.height())})
        p.fillRect(rr, c);
    constexpr double k = 4 * a;                                  // corner brackets
    const struct {
        double cx, cy;
        int sx, sy;
    } corners[] = {{r.left(), r.top(), 1, 1}, {r.right(), r.top(), -1, 1}, {r.left(), r.bottom(), 1, -1},
                   {r.right(), r.bottom(), -1, -1}};
    for (const auto &q : corners) {
        const double x = q.cx - (q.sx > 0 ? 2 * a : -a), y = q.cy - (q.sy > 0 ? 2 * a : -a);
        p.fillRect(QRectF(x, y, q.sx > 0 ? q.sx * k : -k, 2 * a).normalized(), c);
        p.fillRect(QRectF(x, y, 2 * a, q.sy > 0 ? q.sy * k : -k).normalized(), c);
    }
}

}  // namespace flowy::beaver
