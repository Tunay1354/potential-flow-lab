#include "chrome/icons.h"

#include "physics/element.h"
#include "theme/theme.h"

#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPolygonF>

#include <cmath>
#include <numbers>
#include <vector>

namespace flowy {

namespace {

constexpr double PI = std::numbers::pi;

// filled triangular head pointing along `angle` (screen coordinates); `half` = half the opening angle
void arrowHead(QPainter &p, QPointF tip, double angle, double size, const QColor &c, double half = 0.45) {
    const QPointF left(tip.x() - size * std::cos(angle - half), tip.y() - size * std::sin(angle - half));
    const QPointF right(tip.x() - size * std::cos(angle + half), tip.y() - size * std::sin(angle + half));
    p.setBrush(c);
    p.setPen(Qt::NoPen);
    p.drawPolygon(QPolygonF({tip, left, right}));
}

void drawElement(const QString &key, QPainter &p, double s, const QColor &c, int sign) {
    const QPen pen(c, s * 0.06, Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
    p.setPen(pen);
    p.setBrush(Qt::NoBrush);
    const double head = s * 0.16;
    if (key == QLatin1String("uniform")) {
        for (double y : {0.28, 0.5, 0.72}) {
            p.setPen(pen);
            p.drawLine(QPointF(s * 0.12, s * y), QPointF(s * 0.78, s * y));
            arrowHead(p, QPointF(s * 0.9, s * y), 0.0, head, c);
        }
    } else if (key == QLatin1String("source")) {
        const double cx = s * 0.5, cy = s * 0.5;
        for (int k = 0; k < 8; ++k) {
            const double a = k * PI / 4;
            p.setPen(pen);
            if (sign > 0) {                       // source: arrows outwards
                p.drawLine(QPointF(cx + s * 0.12 * std::cos(a), cy + s * 0.12 * std::sin(a)),
                           QPointF(cx + s * 0.33 * std::cos(a), cy + s * 0.33 * std::sin(a)));
                arrowHead(p, QPointF(cx + s * 0.44 * std::cos(a), cy + s * 0.44 * std::sin(a)), a, head * 0.8, c);
            } else {                              // sink: arrows inwards
                p.drawLine(QPointF(cx + s * 0.27 * std::cos(a), cy + s * 0.27 * std::sin(a)),
                           QPointF(cx + s * 0.46 * std::cos(a), cy + s * 0.46 * std::sin(a)));
                arrowHead(p, QPointF(cx + s * 0.15 * std::cos(a), cy + s * 0.15 * std::sin(a)), a + PI, head * 0.8, c);
            }
        }
        p.setBrush(c);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(cx, cy), s * 0.07, s * 0.07);
    } else if (key == QLatin1String("vortex")) {
        if (sign < 0) {                           // clockwise: the counter-clockwise drawing mirrored
            p.translate(s, 0);
            p.scale(-1, 1);
        }
        const QRectF rect(s * 0.16, s * 0.16, s * 0.68, s * 0.68);
        const double start = 120.0, span = 250.0;
        p.drawArc(rect, int(start * 16), int(span * 16));
        const double r = s * 0.34, aEnd = (start + span) * PI / 180.0, aTip = aEnd + 0.62;
        const QPointF tip(s * 0.5 + r * std::cos(aTip), s * 0.5 - r * std::sin(aTip));
        const QPointF base(s * 0.5 + r * std::cos(aEnd), s * 0.5 - r * std::sin(aEnd));
        arrowHead(p, tip, std::atan2(tip.y() - base.y(), tip.x() - base.x()), s * 0.26, c, 0.42);
        p.setBrush(c);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(s * 0.5, s * 0.5), s * 0.06, s * 0.06);
    } else if (key == QLatin1String("doublet")) {
        const double r = s * 0.2;
        p.drawEllipse(QPointF(s * 0.5, s * 0.5 - r), r, r);
        p.drawEllipse(QPointF(s * 0.5, s * 0.5 + r), r, r);
        p.drawLine(QPointF(s * 0.1, s * 0.5), QPointF(s * 0.9, s * 0.5));
        p.setBrush(c);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(s * 0.5, s * 0.5), s * 0.06, s * 0.06);
    } else if (key == QLatin1String("sector")) {
        const QPointF v(s * 0.16, s * 0.84);
        p.drawLine(v, QPointF(s * 0.92, s * 0.84));
        p.drawLine(v, QPointF(s * 0.16, s * 0.08));
        p.setPen(QPen(c, s * 0.045, Qt::SolidLine, Qt::RoundCap));
        QPainterPath path;                        // hyperbola (x − x_v)(y_v − y) = const: corner flow, n = 2
        for (int i = 0; i <= 30; ++i) {
            const double x = 0.22 + 0.66 * i / 30.0;
            const QPointF pt(s * x, s * (0.84 - 0.045 / (x - 0.16)));
            if (i == 0)
                path.moveTo(pt);
            else
                path.lineTo(pt);
        }
        p.drawPath(path);
        arrowHead(p, QPointF(s * 0.88, s * (0.84 - 0.045 / 0.72)), 0.0, head * 0.85, c);
    } else if (key == QLatin1String("wall")) {
        p.setPen(QPen(c, s * 0.09, Qt::SolidLine, Qt::FlatCap));
        p.drawLine(QPointF(s * 0.1, s * 0.42), QPointF(s * 0.9, s * 0.42));
        p.setPen(QPen(c, s * 0.04, Qt::SolidLine, Qt::RoundCap));
        for (int k = 0; k < 6; ++k) {
            const double x = 0.14 + k * 0.14;
            p.drawLine(QPointF(s * x, s * 0.47), QPointF(s * (x - 0.1), s * 0.66));
        }
        p.setPen(pen);
        p.drawLine(QPointF(s * 0.18, s * 0.24), QPointF(s * 0.66, s * 0.24));
        arrowHead(p, QPointF(s * 0.8, s * 0.24), 0.0, head * 0.85, c);
    } else {                                      // a type without its own drawing
        p.drawEllipse(QPointF(s * 0.5, s * 0.5), s * 0.32, s * 0.32);
        p.setBrush(c);
        p.setPen(Qt::NoPen);
        p.drawEllipse(QPointF(s * 0.5, s * 0.5), s * 0.09, s * 0.09);
    }
}

using Line = std::vector<QPointF>;

const std::vector<Line> &toolPaths(const QString &name) {
    static const std::vector<Line> select{{{5, 3}, {19, 11}, {12.8, 12.8}, {10.8, 19}, {5, 3}}};
    static const std::vector<Line> move{{{12, 3}, {12, 21}},           {{3, 12}, {21, 12}},
                                        {{9.5, 5.5}, {12, 3}, {14.5, 5.5}}, {{9.5, 18.5}, {12, 21}, {14.5, 18.5}},
                                        {{5.5, 9.5}, {3, 12}, {5.5, 14.5}}, {{18.5, 9.5}, {21, 12}, {18.5, 14.5}}};
    static const std::vector<Line> pan{{{8, 12}, {8, 5.5}}, {{11, 11}, {11, 3.5}}, {{14, 11}, {14, 4}}, {{17, 12}, {17, 6.5}},
                                       {{17, 12}, {17, 16}, {15.5, 20.5}, {9.5, 20.5}, {5, 15}, {4, 12.5}, {5.5, 11.5}, {8, 13.5}}};
    static const std::vector<Line> fit{{{4, 9}, {4, 4}, {9, 4}}, {{20, 9}, {20, 4}, {15, 4}}, {{4, 15}, {4, 20}, {9, 20}},
                                       {{20, 15}, {20, 20}, {15, 20}}};
    static const std::vector<Line> exportPaths{{{12, 3}, {12, 15}}, {{7, 10}, {12, 15}, {17, 10}}, {{5, 21}, {19, 21}}};
    static const std::vector<Line> none;
    if (name == QLatin1String("select"))
        return select;
    if (name == QLatin1String("move"))
        return move;
    if (name == QLatin1String("pan"))
        return pan;
    if (name == QLatin1String("fit"))
        return fit;
    if (name == QLatin1String("export"))
        return exportPaths;
    return none;
}

QPainterPath palettePath(const QString &key) {
    QPainterPath path;
    auto poly = [&path](std::initializer_list<QPointF> pts) {
        auto it = pts.begin();
        path.moveTo(*it);
        for (++it; it != pts.end(); ++it)
            path.lineTo(*it);
    };
    if (key == QLatin1String("uniform")) {
        for (double y : {7.0, 12.0, 17.0}) {
            poly({{3, y}, {18, y}});
            poly({{15, y - 2.5}, {18, y}, {15, y + 2.5}});
        }
    } else if (key == QLatin1String("source")) {
        path.addEllipse(QPointF(12, 12), 2.6, 2.6);
        for (int k = 0; k < 8; ++k) {
            const double a = k * PI / 4;
            poly({{12 + 4.5 * std::cos(a), 12 + 4.5 * std::sin(a)}, {12 + 9.5 * std::cos(a), 12 + 9.5 * std::sin(a)}});
        }
    } else if (key == QLatin1String("vortex")) {
        path.arcMoveTo(QRectF(5, 5, 14, 14), 0);
        path.arcTo(QRectF(5, 5, 14, 14), 0, -270);
        poly({{11, 2.2}, {13.8, 5}, {11, 7.8}});
        path.addEllipse(QPointF(12, 12), 1.6, 1.6);
    } else if (key == QLatin1String("doublet")) {
        path.moveTo(12, 12);
        path.cubicTo(9.4, 8.4, 3.5, 8.4, 3.5, 12);
        path.cubicTo(3.5, 15.6, 9.4, 15.6, 12, 12);
        path.cubicTo(14.6, 8.4, 20.5, 8.4, 20.5, 12);
        path.cubicTo(20.5, 15.6, 14.6, 15.6, 12, 12);
    } else if (key == QLatin1String("wall")) {
        path.moveTo(3, 9.5);
        path.cubicTo(9, 6.5, 15, 6.5, 21, 9.5);
        poly({{3, 15}, {21, 15}});
        for (double x : {6.0, 10.5, 15.0, 19.5})
            poly({{x, 15}, {x - 2.5, 19.5}});
    } else if (key == QLatin1String("sector")) {
        poly({{4, 4}, {4, 20}, {20, 20}});
        path.moveTo(8.5, 4);
        path.cubicTo(8.5, 11, 13, 15.5, 20, 15.5);
    } else {
        path.addEllipse(QPointF(12, 12), 7, 7);
        path.addEllipse(QPointF(12, 12), 1.6, 1.6);
    }
    return path;
}

QPixmap blank(int size) {
    QPixmap pm(size, size);
    pm.fill(Qt::transparent);
    return pm;
}

}  // namespace

QIcon elementIcon(const QString &key, const Theme &theme, int size, int sign) {
    QPixmap pm = blank(size);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const QString colourKey = key == QLatin1String("source") && sign < 0 ? QStringLiteral("el_sink")
                                                                          : QStringLiteral("el_") + key;
    drawElement(key, p, double(size), theme.color(theme.has(colourKey) ? colourKey : QStringLiteral("plot_axis")), sign);
    p.end();
    return QIcon(pm);
}

QIcon elementIcon(const physics::Element &e, const Theme &theme, int size) {
    using physics::ElementType;
    namespace P = physics::P;
    const bool negative = (e.type == ElementType::Source && e.v[P::S_M] < 0)
                          || (e.type == ElementType::Vortex && e.v[P::VX_GAMMA] < 0);
    return elementIcon(QString::fromLatin1(e.info().key), theme, size, negative ? -1 : 1);
}

QIcon toolIcon(const QString &name, const QColor &colour, int size) {
    QPixmap pm = blank(size);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const double k = size / 24.0;
    p.setPen(QPen(colour, 1.9 * k, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    for (const Line &line : toolPaths(name)) {
        QPainterPath path(QPointF(line[0].x() * k, line[0].y() * k));
        for (size_t i = 1; i < line.size(); ++i)
            path.lineTo(line[i].x() * k, line[i].y() * k);
        p.drawPath(path);
    }
    p.end();
    return QIcon(pm);
}

QIcon paletteIcon(const QString &key, const QColor &colour, int size) {
    QPixmap pm = blank(size);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing);
    const double k = size / 24.0;
    p.scale(k, k);
    p.setPen(QPen(colour, 1.5, Qt::SolidLine, Qt::SquareCap, Qt::MiterJoin));
    p.setBrush(Qt::NoBrush);
    p.drawPath(palettePath(key));
    p.end();
    return QIcon(pm);
}

}  // namespace flowy
