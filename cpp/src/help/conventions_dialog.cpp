#include "help/conventions_dialog.h"

#include "chrome/window_chrome.h"
#include "theme/theme.h"

#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollArea>
#include <QVBoxLayout>

#include <cmath>
#include <vector>

namespace flowy::help {

namespace {

constexpr double PI = 3.14159265358979323846;
constexpr double DEMO_ALPHA = 30.0;              // the angles the figures show (degrees)
constexpr double DEMO_WALL = 20.0;

double rad(double deg) { return deg * PI / 180.0; }

struct Card {
    const char *key, *name, *formula;
    std::vector<const char *> rules;             // {pos} / {neg} / {el} = theme colours
};

const std::vector<Card> &cards() {
    static const std::vector<Card> c = {
        {"uniform", "Uniform flow", "F(z) = V<sub>∞</sub> e<sup>−iα</sup> z",
         {"<b>α</b> — the direction the flow goes, counter-clockwise from +x (α = 90°: upwards)",
          "<b>V<sub>∞</sub></b> — the speed (V<sub>∞</sub> &gt; 0)"}},
        {"source", "Source / sink", "F(z) = (m / 2π) log(z − z<sub>0</sub>)",
         {"<b style='color:{pos}'>m &gt; 0</b> — source: the fluid flows out",
          "<b style='color:{neg}'>m &lt; 0</b> — sink: the fluid flows in",
          "|m| — volume flow rate per unit depth (m²/s)"}},
        {"vortex", "Vortex", "F(z) = −i (Γ / 2π) log(z − z<sub>0</sub>)",
         {"<b style='color:{el}'>Γ &gt; 0</b> — counter-clockwise", "<b>Γ &lt; 0</b> — clockwise",
          "speed round it: V<sub>θ</sub> = Γ / (2π r),  V<sub>r</sub> = 0"}},
        {"doublet", "Doublet", "F(z) = μ e<sup>iδ</sup> / (z − z<sub>0</sub>)",
         {"<b>δ</b> — turns the doublet counter-clockwise; δ = 0 as in the course notes",
          "with a uniform flow: a cylinder of radius a = √(μ / V<sub>∞</sub>) when <b>δ = α</b> "
          "(μ &lt; 0: δ = α + 180°)"}},
        {"sector", "Sector (wedge) flow", "F(z) = V [(z − z<sub>0</sub>) e<sup>−iθ₁</sup>]<sup>n</sup>",
         {"<b>β = θ₂ − θ₁</b> — the opening, counter-clockwise (0° &lt; β ≤ 360°); n = π / β",
          "<b style='color:{el}'>V &gt; 0</b> — in along the θ₂ wall, out along the θ₁ wall; "
          "<b>V &lt; 0</b> — the other way"}},
        {"wall", "Symmetry wall", "F<sub>total</sub>(z) = F(z) + conj F(z*)  (mirror images)",
         {"<b>θ<sub>w</sub></b> — the wall's direction, counter-clockwise from +x",
          "<b>fluid side</b> — left or right of that direction, looking along θ<sub>w</sub>",
          "V·n = 0 on the wall (method of images)"}},
    };
    return c;
}

struct Row {
    const char *what, *formula, *note;
};

const std::vector<Row> BASICS = {
    {"Complex potential", "F(z) = φ + iψ,   w = dF/dz = u − iv", "z = x + iy;  V = |w|"},
    {"Angles", "", "in degrees, counter-clockwise from the +x axis"},
    {"Streamlines", "ψ = const", "the φ lines (equipotentials) cross them at right angles"},
};

const std::vector<Row> PRESSURE = {
    {"Pressure coefficient", "C<sub>p</sub> = 1 − (V / V<sub>ref</sub>)²",
     "V<sub>ref</sub> = V<sub>∞</sub> of the uniform flow (or Plot settings → Computation → Cp reference); "
     "C<sub>p</sub> = 1 at a stagnation point, C<sub>p</sub> &lt; 0 is suction"},
    {"Forces per unit depth", "L′ = −ρ V<sub>∞</sub> Γ",
     "lift across the free stream (90° counter-clockwise from it), drag along it; a clockwise "
     "Γ &lt; 0 lifts upwards; no drag (d'Alembert)"},
    {"Rotating cylinder", "sin θ<sub>s</sub> = Γ / (4π V<sub>∞</sub> a)",
     "stagnation points on r = a. The course notes (and Anderson) write this flow with + iΓ/2π log z, "
     "i.e. Γ &gt; 0 clockwise: their Γ is −Γ here, so their sin θ<sub>s</sub> = −Γ / (4π V<sub>∞</sub> a) "
     "and L′ = ρ V<sub>∞</sub> Γ"},
};

QString elementColourKey(const QString &key) { return QStringLiteral("el_") + key; }

// ------------------------------------------------------------------------------------------------ figure drawing
// helpers in a [−1, 1]² frame with y upwards (1.x ConventionFigure)
struct Pen {
    QPainter &p;
    const Theme &t;
    QPointF pt(double x, double y) const {
        const double h = CONVENTION_FIG / 2.0;
        return {h + x * (h - 8), h - y * (h - 8)};
    }
    QColor c(const char *key) const { return t.color(QLatin1String(key)); }
    void line(QPointF a, QPointF b, const QColor &col, double w = 1.6, bool dash = false) const {
        p.setPen(QPen(col, w, dash ? Qt::DashLine : Qt::SolidLine, Qt::RoundCap));
        p.drawLine(pt(a.x(), a.y()), pt(b.x(), b.y()));
    }
    void head(QPointF tip, double ang, const QColor &col, double size = 7.0) const {
        const QPointF t0 = pt(tip.x(), tip.y());
        QPolygonF poly{t0};
        for (double s : {+0.45, -0.45})
            poly << QPointF(t0.x() - size * std::cos(ang + s), t0.y() + size * std::sin(ang + s));
        p.setPen(Qt::NoPen);
        p.setBrush(col);
        p.drawPolygon(poly);
        p.setBrush(Qt::NoBrush);
    }
    void arrow(QPointF a, QPointF b, const QColor &col, double w = 1.6) const {
        line(a, b, col, w);
        head(b, std::atan2(b.y() - a.y(), b.x() - a.x()), col);
    }
    void arc(double r, double a0, double a1, const QColor &col, QPointF centre = {}, bool withArrow = false,
             double w = 1.2) const {
        QPainterPath path;
        const int n = 32;
        for (int k = 0; k <= n; ++k) {
            const double a = rad(a0 + (a1 - a0) * k / n);
            const QPointF q = pt(centre.x() + r * std::cos(a), centre.y() + r * std::sin(a));
            if (k == 0)
                path.moveTo(q);
            else
                path.lineTo(q);
        }
        p.setPen(QPen(col, w));
        p.drawPath(path);
        if (withArrow) {
            const double a = rad(a1);
            const double tang = a + (a1 > a0 ? PI / 2 : -PI / 2);
            head({centre.x() + r * std::cos(a), centre.y() + r * std::sin(a)}, tang, col, 6.0);
        }
    }
    void text(double x, double y, const QString &s, const QColor &col, double size = 8.5, bool italic = true) const {
        QFont f(QStringLiteral("Cambria Math"));
        f.setFamilies({QStringLiteral("Cambria Math"), QStringLiteral("STIX Two Math"),
                       QStringLiteral("Times New Roman"), QStringLiteral("serif")});
        f.setPointSizeF(size);
        f.setItalic(italic);
        p.setFont(f);
        p.setPen(col);
        const QPointF q = pt(x, y);
        p.drawText(QRectF(q.x() - 40, q.y() - 9, 80, 18), Qt::AlignCenter, s);
    }
    void hatch(QPointF a, QPointF b, double side, const QColor &col, int n = 7) const {
        // short hatch marks on one side of a–b (side +1: left of a→b, −1: right)
        const double dx = b.x() - a.x(), dy = b.y() - a.y(), L = std::hypot(dx, dy);
        const double nx = -dy / L * side, ny = dx / L * side;
        p.setPen(QPen(col, 1.0));
        for (int k = 1; k <= n; ++k) {
            const double s = double(k) / (n + 1), x = a.x() + dx * s, y = a.y() + dy * s;
            p.drawLine(pt(x, y), pt(x + 0.12 * nx - 0.08 * dx / L, y + 0.12 * ny - 0.08 * dy / L));
        }
    }
    void dot(QPointF z, const QColor &col) const {
        p.setPen(Qt::NoPen);
        p.setBrush(col);
        p.drawEllipse(pt(z.x(), z.y()), 3.2, 3.2);
        p.setBrush(Qt::NoBrush);
    }
    void axes(QPointF o, double length = 0.8) const {
        const QColor muted = c("text_muted");
        line(o, {o.x() + length, o.y()}, muted, 1.0, true);
        text(o.x() + length + 0.08, o.y() - 0.12, QStringLiteral("+x"), muted, 7.5, false);
    }
};

void figUniform(const Pen &g) {
    const QColor col = g.c("el_uniform"), ink = g.c("ink");
    const double a = rad(DEMO_ALPHA);
    const QPointF d(std::cos(a), std::sin(a)), n(-d.y(), d.x());
    for (int k = 0; k < 3; ++k) {                // the flow, upper right
        const QPointF o(-0.45 + 0.30 * k * n.x() + 0.1 * k, -0.05 + 0.30 * k * n.y());
        g.arrow(o, o + 1.05 * d, col);
    }
    const QPointF o(-0.8, -0.72);                // the angle, lower left
    g.axes(o, 1.25);
    g.line(o, o + 0.95 * d, ink, 1.0);
    g.arc(0.62, 0.0, DEMO_ALPHA, ink, o);
    g.text(o.x() + 0.82 * std::cos(a / 2), o.y() + 0.82 * std::sin(a / 2), QStringLiteral("α"), ink, 10);
}

void figSource(const Pen &g) {
    for (const auto &[cx, sign, key, label] :
         {std::tuple{-0.45, 1, "el_source", "m > 0"}, std::tuple{0.45, -1, "el_sink", "m < 0"}}) {
        const QColor col = g.c(key);
        for (int k = 0; k < 6; ++k) {
            const double a = k * PI / 3 + PI / 6;
            const QPointF u(std::cos(a), std::sin(a)), c0(cx, 0.1);
            if (sign > 0)
                g.arrow(c0 + 0.12 * u, c0 + 0.38 * u, col, 1.4);
            else
                g.arrow(c0 + 0.40 * u, c0 + 0.15 * u, col, 1.4);
        }
        g.dot({cx, 0.1}, col);
        g.text(cx, -0.62, QString::fromUtf8(label), col, 8.5);
    }
}

void figVortex(const Pen &g) {
    const QColor col = g.c("el_vortex"), muted = g.c("text_muted");
    for (double r : {0.35, 0.62})
        g.arc(r, -60.0, 230.0, r > 0.5 ? col : muted, {}, true, r > 0.5 ? 1.6 : 1.0);
    g.dot({0, 0}, col);
    g.text(0.0, -0.82, QStringLiteral("Γ > 0"), col, 8.5);
}

void figDoublet(const Pen &g) {
    const QColor col = g.c("el_doublet"), ink = g.c("ink"), flow = g.c("el_uniform");
    const double a = rad(DEMO_ALPHA);
    const QPointF d(std::cos(a), std::sin(a)), z(0.12, 0.12);   // the doublet (and the cylinder) here
    g.p.setPen(QPen(g.c("body_edge"), 1.2, Qt::DashLine));
    const double r = 0.4 * (CONVENTION_FIG / 2.0 - 8);
    g.p.drawEllipse(g.pt(z.x(), z.y()), r, r);
    const QPointF o(-0.95, -0.55);               // the free stream at α, coming in
    g.arrow(o, o + 0.55 * d, flow, 1.4);
    g.text(o.x() + 0.32, o.y() - 0.2, QStringLiteral("α"), flow, 9);
    g.line(z - 0.6 * d, z + 0.6 * d, col, 1.6);
    g.dot(z, col);
    g.line(z, {z.x() + 0.8, z.y()}, g.c("text_muted"), 1.0, true);
    g.arc(0.62, 0.0, DEMO_ALPHA, ink, z);
    g.text(z.x() + 0.76 * std::cos(a / 2) + 0.05, z.y() + 0.76 * std::sin(a / 2), QStringLiteral("δ"), ink, 10);
    g.text(0.35, -0.82, QStringLiteral("δ = α"), ink, 8.5);
}

void figSector(const Pen &g) {
    const QColor col = g.c("el_sector"), ink = g.c("ink"), wall = g.c("el_wall");
    const QPointF o(-0.72, -0.72), e1(0.9, -0.72), e2(-0.72, 0.9);   // θ₁ wall along +x, θ₂ wall at 90°
    g.line(o, e1, wall, 2.2);
    g.line(o, e2, wall, 2.2);
    g.hatch(o, e1, -1, wall);
    g.hatch(o, e2, +1, wall);
    std::vector<QPointF> pts;                    // a streamline: xy = const (β = 90°)
    for (int k = 0; k < 40; ++k) {
        const double s = 0.18 + 1.4 * k / 39.0;
        const QPointF q(o.x() + s, o.y() + 0.36 / s);
        if (q.x() <= 0.85 && q.y() <= 0.85)
            pts.push_back(q);
    }
    QPainterPath path;
    for (size_t k = 0; k < pts.size(); ++k) {
        const QPointF q = g.pt(pts[pts.size() - 1 - k].x(), pts[pts.size() - 1 - k].y());
        if (k == 0)
            path.moveTo(q);
        else
            path.lineTo(q);
    }
    g.p.setPen(QPen(col, 1.6));
    g.p.drawPath(path);
    const QPointF q0 = pts[pts.size() - 2], q1 = pts.back();   // flows out along θ₁ (to +x)
    g.head(q1, std::atan2(q1.y() - q0.y(), q1.x() - q0.x()), col);
    g.arc(0.38, 0.0, 90.0, ink, o);
    g.text(o.x() + 0.42, o.y() + 0.42, QStringLiteral("β"), ink, 10);
    g.text(0.62, -0.88, QStringLiteral("θ₁"), ink, 8.5);
    g.text(-0.48, 0.8, QStringLiteral("θ₂"), ink, 8.5);
}

void figWall(const Pen &g) {
    const QColor wall = g.c("el_wall"), ink = g.c("ink"), muted = g.c("text_muted");
    const double a = rad(DEMO_WALL);
    const QPointF d(std::cos(a), std::sin(a)), o(-0.85, -0.45), e = o + 1.7 * d;
    g.line(o, e, wall, 2.4);
    const double k0 = 0.42;                      // (the angle's room near the start)
    g.hatch(o + k0 * (e - o), e, -1, wall, 6);   // the solid side
    const QPointF n(-d.y(), d.x());
    g.arrow(o + 0.55 * d + 0.22 * n, o + 1.25 * d + 0.22 * n, ink, 1.2);
    g.line(o, {o.x() + 0.7, o.y()}, muted, 1.0, true);
    g.arc(0.5, 0.0, DEMO_WALL, ink, o);
    g.text(o.x() + 0.72, o.y() + 0.1, QStringLiteral("θ"), ink, 9);
    g.text(0.05, 0.55, QStringLiteral("fluid (left)"), g.c("el_uniform"), 8.0, false);
}

}  // namespace

ConventionFigure::ConventionFigure(const QString &key, const Theme &theme, QWidget *parent)
    : QWidget(parent), key_(key), t_(theme) {
    setFixedSize(CONVENTION_FIG, CONVENTION_FIG);
}

void ConventionFigure::paintEvent(QPaintEvent *) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.fillRect(rect(), t_.color(QStringLiteral("plot_bg")));
    p.setPen(QPen(t_.color(QStringLiteral("border_soft")), 1));
    p.drawRect(QRectF(0.5, 0.5, CONVENTION_FIG - 1, CONVENTION_FIG - 1));
    const Pen g{p, t_};
    if (key_ == QLatin1String("uniform"))
        figUniform(g);
    else if (key_ == QLatin1String("source"))
        figSource(g);
    else if (key_ == QLatin1String("vortex"))
        figVortex(g);
    else if (key_ == QLatin1String("doublet"))
        figDoublet(g);
    else if (key_ == QLatin1String("sector"))
        figSector(g);
    else if (key_ == QLatin1String("wall"))
        figWall(g);
}

ConventionsDialog::ConventionsDialog(const Theme &t, QWidget *parent) : QDialog(parent) {
    setWindowTitle(QStringLiteral("Sign conventions"));
    setObjectName(QStringLiteral("Conventions"));
    setStyleSheet(QStringLiteral(R"(
        QFrame#ConvCard { background: %1; border: 1px solid %2; }
        QFrame#ConvCard QLabel { background: transparent; border: none; }
        QLabel#ConvName { color: %3; }
        QLabel#ConvFormula { font-family: "Cambria Math", "STIX Two Math", "Times New Roman", serif; font-size: 12pt;
            color: %3; }
        QLabel#ConvRule { color: %4; }
        QLabel#ConvKey { color: %3; font-weight: 600; }
    )")
                      .arg(t.value(QStringLiteral("panel_bg")), t.value(QStringLiteral("border")),
                           t.value(QStringLiteral("text")), t.value(QStringLiteral("text_muted"))));
    auto *outer = new QVBoxLayout(this);
    outer->setContentsMargins(18, 14, 18, 12);
    outer->setSpacing(8);
    auto *head = new QLabel(QStringLiteral("Sign conventions"));
    head->setObjectName(QStringLiteral("DialogTitle"));
    auto *sub = new QLabel(QStringLiteral("How the program reads every sign and angle — the conventions of the course "
                                          "notes."));
    sub->setObjectName(QStringLiteral("Muted"));
    outer->addWidget(head);
    outer->addWidget(sub);

    auto makeCard = [] {
        auto *f = new QFrame();
        f->setObjectName(QStringLiteral("ConvCard"));
        return f;
    };
    auto heading = [](const QString &text) {
        auto *l = new QLabel(text);
        l->setObjectName(QStringLiteral("ConvName"));
        l->setFont(makeFont("heading", 11, QFont::Bold, true, 118));
        return l;
    };
    auto tableCard = [&](const QString &title, const std::vector<Row> &rows) {
        // a full-width card: what | formula | note, one row each
        QFrame *card = makeCard();
        auto *g = new QGridLayout(card);
        g->setContentsMargins(14, 8, 14, 8);
        g->setHorizontalSpacing(18);
        g->setVerticalSpacing(2);
        g->addWidget(heading(title), 0, 0, 1, 3);
        int k = 1;
        for (const Row &r : rows) {
            auto *a = new QLabel(QString::fromUtf8(r.what));
            a->setObjectName(QStringLiteral("ConvKey"));
            auto *b = new QLabel(QString::fromUtf8(r.formula));
            b->setObjectName(QStringLiteral("ConvFormula"));
            b->setTextFormat(Qt::RichText);
            auto *c = new QLabel(QString::fromUtf8(r.note));
            c->setObjectName(QStringLiteral("ConvRule"));
            c->setTextFormat(Qt::RichText);
            c->setWordWrap(true);
            g->addWidget(a, k, 0, Qt::AlignVCenter);
            g->addWidget(b, k, 1, Qt::AlignVCenter);
            g->addWidget(c, k, 2, Qt::AlignVCenter);
            ++k;
        }
        g->setColumnStretch(2, 1);
        return card;
    };

    auto *body = new QWidget();
    body->setObjectName(QStringLiteral("ConvBody"));
    auto *lay = new QVBoxLayout(body);
    lay->setContentsMargins(0, 0, 6, 0);
    lay->setSpacing(8);
    lay->addWidget(tableCard(QStringLiteral("BASICS"), BASICS));
    auto *grid = new QGridLayout();
    grid->setHorizontalSpacing(8);
    grid->setVerticalSpacing(8);
    int k = 0;
    for (const Card &c : cards()) {
        const QString key = QLatin1String(c.key);
        QFrame *card = makeCard();
        auto *h = new QHBoxLayout(card);
        h->setContentsMargins(10, 10, 12, 10);
        h->setSpacing(12);
        h->addWidget(new ConventionFigure(key, t), 0, Qt::AlignTop);
        auto *v = new QVBoxLayout();
        v->setSpacing(4);
        v->addWidget(heading(QString::fromUtf8(c.name).toUpper()));
        auto *bar = new QFrame();
        bar->setFixedHeight(2);
        bar->setStyleSheet(QStringLiteral("background: %1; border: none;").arg(t.value(elementColourKey(key))));
        v->addWidget(bar);
        auto *f = new QLabel(QString::fromUtf8(c.formula));
        f->setObjectName(QStringLiteral("ConvFormula"));
        f->setTextFormat(Qt::RichText);
        f->setWordWrap(true);
        v->addWidget(f);
        for (const char *rule : c.rules) {
            QString text = QString::fromUtf8(rule);
            text.replace(QLatin1String("{pos}"), t.value(QStringLiteral("el_source")))
                .replace(QLatin1String("{neg}"), t.value(QStringLiteral("el_sink")))
                .replace(QLatin1String("{el}"), t.value(elementColourKey(key)));
            auto *lab = new QLabel(QStringLiteral("•&nbsp; ") + text);
            lab->setObjectName(QStringLiteral("ConvRule"));
            lab->setTextFormat(Qt::RichText);
            lab->setWordWrap(true);
            v->addWidget(lab);
        }
        v->addStretch(1);
        h->addLayout(v, 1);
        grid->addWidget(card, k / CONVENTION_COLUMNS, k % CONVENTION_COLUMNS);
        ++k;
    }
    lay->addLayout(grid);
    lay->addWidget(tableCard(QStringLiteral("PRESSURE AND FORCES"), PRESSURE));
    lay->addStretch(1);
    auto *scroll = new QScrollArea();
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidget(body);
    body->setStyleSheet(QStringLiteral("QWidget#ConvBody { background: transparent; }"));
    outer->addWidget(scroll, 1);

    auto *row = new QHBoxLayout();
    row->addStretch(1);
    auto *close = new QPushButton(QStringLiteral("Close"));
    close->setDefault(true);
    makePrimary(close);
    close->setCursor(Qt::PointingHandCursor);
    connect(close, &QPushButton::clicked, this, &QDialog::accept);
    row->addWidget(close);
    outer->addLayout(row);
    resize(1180, 720);
}

}  // namespace flowy::help
