#include "window/surface_panel.h"

#include "chrome/cards.h"
#include "app_settings.h"
#include "plot/field_maps.h"
#include "plot/plot_widget.h"
#include "plot/ticks.h"
#include "theme/theme.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListView>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QScrollBar>
#include <QSizePolicy>
#include <QStandardItemModel>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <limits>

namespace flowy {

using physics::Surface;

namespace {
constexpr double RHO_DEFAULT = 1.225;           // kg/m³, air at sea level
constexpr int GRAPH_PX = 210;                   // the graph and the numbers fit a 1080-p screen at 125 % unscrolled
constexpr double LEFT = 46, RIGHT = 10, TOP = 8, BOTTOM = 38;
const char *AXES[3][2] = {{"theta", "θ  round the center"}, {"s", "s  along the surface"}, {"x", "x  along the flow"}};

QFont buttonFont() { return makeFont("heading", fontSize("button_size_pt"), QFont::DemiBold, true, 108); }
QString later(const char *package) {
    return QStringLiteral("Comes with %1 (Flowy 2.0 is built package by package)").arg(QLatin1String(package));
}

QString num(double v, int digits = 5) {
    // 1.x _num: `digits` significant digits, a real minus sign, no "−0"
    if (std::abs(v) < 1e-12)
        return QStringLiteral("0");
    QString t = digits == 3 ? QString::asprintf("%.3f", v) : QString::asprintf("%.*g", digits, v);
    if (t.contains(QLatin1Char('e')))
        t = QString::asprintf("%.2e", v);
    return t.replace(QLatin1Char('-'), QChar(0x2212));
}

QString head(const QString &title, const Theme &t, const QString &sub = QString()) {
    const QString s = sub.isEmpty() ? QString()
                                     : QStringLiteral("<br><span style=\"color:%1; font-size:8pt\">%2</span>")
                                           .arg(t.value("text_muted"), sub);
    return QStringLiteral("<tr><td colspan=\"2\" style=\"padding-top:8px; padding-bottom:3px; border-bottom:1px solid "
                          "%1\"><span style=\"color:%2; font-weight:600; letter-spacing:1px\">%3</span>%4</td></tr>")
        .arg(t.value("border_soft"), t.value("accent"), title.toUpper(), s);
}

QString row(const QString &name, const QString &value, bool small = false) {
    return QStringLiteral("<tr><td style=\"padding:2px 10px 2px 0; white-space:nowrap; vertical-align:top\">%1</td>"
                          "<td style=\"padding:2px 0; %2vertical-align:top\">%3</td></tr>")
        .arg(name, small ? QStringLiteral("font-size:8.5pt; ") : QString(), value);
}

struct Tick {
    double value;
    QString text;
};

std::vector<Tick> ticksFor(double lo, double hi, double lengthPx, bool vertical, const QFontMetricsF &fm) {
    // as the plot's axes (and 1.x's graph, a pyqtgraph PlotWidget): plot::tickValues' levels, the labels of a finer
    // level only while they fill little enough of the axis (pyqtgraph's textFillLimits)
    std::vector<Tick> out;
    const auto levels = plot::tickValues(lo, hi, lengthPx);
    const std::pair<size_t, double> fillLimits[] = {{0, 0.8}, {2, 0.6}, {4, 0.4}, {6, 0.2}};
    double fill = 0.0;
    for (size_t i = 0; i < levels.size() && i < 3; ++i) {
        const auto strings = plot::tickStrings(levels[i].values, levels[i].spacing);
        std::vector<Tick> level;
        double more = 0.0;
        for (size_t j = 0; j < strings.size(); ++j) {
            const QString text = QString::fromStdString(strings[j]);
            const QRectF br = fm.boundingRect(QRectF(0, 0, 100, 100), Qt::AlignCenter, text);
            more += vertical ? 0.8 * br.height() : br.width();
            level.push_back({levels[i].values[j], text});
        }
        if (i > 0) {
            bool finished = false;
            for (const auto &[n, limit] : fillLimits)
                finished = finished || (out.size() >= n && (fill + more) / lengthPx >= limit);
            if (finished)
                break;
        }
        fill += more;
        out.insert(out.end(), level.begin(), level.end());
    }
    return out;
}
}  // namespace

// ------------------------------------------------------------------------------------------------ the graph
CpGraph::CpGraph(QWidget *parent) : QWidget(parent) {
    setMouseTracking(true);
    setMinimumHeight(GRAPH_PX);
    setMaximumHeight(GRAPH_PX);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
}

void CpGraph::applyTheme(const Theme &theme) {
    theme_ = &theme;
    update();
}

void CpGraph::setData(const Data &d) {
    data_ = d;
    has_ = true;
    dot_ = -1;
    update();
}

void CpGraph::clear() {
    data_ = Data{};
    has_ = false;
    dot_ = -1;
    update();
}

void CpGraph::setDot(int index) {
    dot_ = index;
    update();
}

QRectF CpGraph::area() const { return QRectF(LEFT, TOP, width() - LEFT - RIGHT, height() - TOP - BOTTOM); }

QPointF CpGraph::toScreen(double x, double cp) const {
    // the ranges with pyqtgraph's padding (4 %); −Cp up when suctionUp (the lowest Cp on top)
    const QRectF a = area();
    const double px = 0.04 * (data_.x1 - data_.x0), py = 0.04 * (data_.y1 - data_.y0);
    const double x0 = data_.x0 - px, x1 = data_.x1 + px, y0 = data_.y0 - py, y1 = data_.y1 + py;
    const double fx = (x - x0) / std::max(x1 - x0, 1e-300), fy = (cp - y0) / std::max(y1 - y0, 1e-300);
    return {a.left() + fx * a.width(), data_.suctionUp ? a.top() + fy * a.height() : a.bottom() - fy * a.height()};
}

void CpGraph::paintEvent(QPaintEvent *) {
    if (!theme_)
        return;
    const Theme &t = *theme_;
    QPainter p(this);
    p.fillRect(rect(), t.color("plot_bg"));
    const QRectF a = area();
    const QFont tick = makeFont("mono", fontSize("plot_label_size_pt") - 1);
    p.setFont(tick);
    const QFontMetricsF fm(tick);
    QColor gridColour = t.color("plot_axis");
    gridColour.setAlphaF(0.18f);
    // ticks and grid (data ranges with padding: the same mapping as the curve)
    const double px = 0.04 * (data_.x1 - data_.x0), py = 0.04 * (data_.y1 - data_.y0);
    std::vector<Tick> xt;
    if (data_.thetaTicks)
        for (int d = 0; d <= 360; d += 90)
            xt.push_back({double(d), QString::number(d)});
    else
        xt = ticksFor(data_.x0 - px, data_.x1 + px, a.width(), false, fm);
    const std::vector<Tick> yt = ticksFor(data_.y0 - py, data_.y1 + py, a.height(), true, fm);
    if (has_) {
        p.setPen(QPen(gridColour, 1));
        for (const Tick &x : xt) {
            const double sx = toScreen(x.value, 0).x();
            p.drawLine(QPointF(sx, a.top()), QPointF(sx, a.bottom()));
        }
        for (const Tick &y : yt) {
            const double sy = toScreen(0, y.value).y();
            p.drawLine(QPointF(a.left(), sy), QPointF(a.right(), sy));
        }
    }
    // the axes
    p.setPen(QPen(t.color("plot_axis"), 1));
    p.drawLine(a.bottomLeft(), a.bottomRight());
    p.drawLine(a.topLeft(), a.bottomLeft());
    if (has_) {
        for (const Tick &x : xt) {
            const double sx = toScreen(x.value, 0).x();
            p.drawLine(QPointF(sx, a.bottom()), QPointF(sx, a.bottom() + 4));
            const QString &s = x.text;
            p.drawText(QPointF(sx - fm.horizontalAdvance(s) / 2, a.bottom() + 6 + fm.ascent()), s);
        }
        for (const Tick &y : yt) {
            const double sy = toScreen(0, y.value).y();
            p.drawLine(QPointF(a.left() - 4, sy), QPointF(a.left(), sy));
            const QString &s = y.text;
            p.drawText(QPointF(a.left() - 6 - fm.horizontalAdvance(s), sy + fm.ascent() / 2 - 1), s);
        }
        p.drawText(QRectF(a.left(), height() - fm.height() - 1, a.width(), fm.height()), Qt::AlignHCenter,
                   data_.xLabel);
    }
    p.save();                                   // "Cp" along the left axis
    p.translate(10, a.center().y());
    p.rotate(-90);
    p.drawText(QRectF(-20, -fm.ascent() + 2, 40, fm.height()), Qt::AlignCenter, QStringLiteral("Cp"));
    p.restore();
    if (!has_)
        return;
    p.setClipRect(a);
    p.setRenderHint(QPainter::Antialiasing, true);
    const double zy = toScreen(0, 0).y();       // Cp = 0
    p.setPen(QPen(t.color("plot_axis"), 1));
    p.drawLine(QPointF(a.left(), zy), QPointF(a.right(), zy));
    // the analytic curve (dashed, under the surface's colours)
    if (data_.exact.size() == data_.x.size() && !data_.exact.empty()) {
        QPen dash(t.color("ink"), 1.4);
        dash.setDashPattern({5.0 / 1.4, 4.0 / 1.4});
        p.setPen(dash);
        QPainterPath path;
        bool open = false;
        for (size_t k = 0; k < data_.x.size(); ++k) {
            if (!std::isfinite(data_.exact[k])) {
                open = false;
                continue;
            }
            const QPointF q = toScreen(data_.x[k], data_.exact[k]);
            if (!open)
                path.moveTo(q);
            else
                path.lineTo(q);
            open = !(k < data_.jump.size() && data_.jump[k]);
        }
        p.drawPath(path);
    }
    for (size_t k = 0; k + 1 < data_.x.size(); ++k) {
        if ((k < data_.jump.size() && data_.jump[k]) || !std::isfinite(data_.cp[k]) || !std::isfinite(data_.cp[k + 1]))
            continue;
        p.setPen(QPen(k < data_.colours.size() ? data_.colours[k] : t.color("ink"), 2.6, Qt::SolidLine, Qt::RoundCap));
        p.drawLine(toScreen(data_.x[k], data_.cp[k]), toScreen(data_.x[k + 1], data_.cp[k + 1]));
    }
    if (dot_ >= 0 && dot_ < int(data_.x.size())) {
        p.setPen(QPen(t.color("ink"), 1.5));
        p.setBrush(t.color("panel_bg"));
        p.drawEllipse(toScreen(data_.x[size_t(dot_)], data_.cp[size_t(dot_)]), 4.5, 4.5);
    }
}

void CpGraph::mouseMoveEvent(QMouseEvent *e) {
    // the point nearest to the mouse ON THE SCREEN (x and Cp in pixels): along x alone the upper and lower surface (same
    // x) took turns and the ring jumped between them (1.x)
    if (!has_ || !area().contains(e->position())) {
        if (dot_ != -1) {
            setDot(-1);
            emit hovered(-1);
        }
        return;
    }
    int best = -1;
    double bestD = std::numeric_limits<double>::infinity();
    for (size_t k = 0; k < data_.x.size(); ++k) {
        if (!std::isfinite(data_.cp[k]))
            continue;
        const QPointF q = toScreen(data_.x[k], data_.cp[k]) - e->position();
        const double d = q.x() * q.x() + q.y() * q.y();
        if (d < bestD) {
            bestD = d;
            best = int(k);
        }
    }
    setDot(best);
    emit hovered(best);
}

void CpGraph::leaveEvent(QEvent *) {
    setDot(-1);
    emit hovered(-1);
}

// ------------------------------------------------------------------------------------------------ the panel
SurfacePanel::SurfacePanel(QWidget *parent) : QScrollArea(parent) {
    setWidgetResizable(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *body = new QWidget;
    body->setObjectName(QStringLiteral("DockBody"));
    body->setAttribute(Qt::WA_StyledBackground, true);
    setWidget(body);
    auto *lay = new QVBoxLayout(body);
    lay->setContentsMargins(10, 4, 10, 10);
    lay->setSpacing(6);

    auto *r = new QHBoxLayout;
    r->addWidget(new QLabel(QStringLiteral("Surface")));
    surface_ = new QComboBox;
    themedCombo(surface_);
    connect(surface_, &QComboBox::currentIndexChanged, this, [this] { draw(); });
    connect(surface_, &QComboBox::activated, this, [this] { chosen_ = surface_->currentText(); });
    r->addWidget(surface_, 1);
    lay->addLayout(r);
    r = new QHBoxLayout;
    r->addWidget(new QLabel(QStringLiteral("Along")));
    axis_ = new QComboBox;
    themedCombo(axis_);
    for (const auto &a : AXES)
        axis_->addItem(QString::fromUtf8(a[1]), QString::fromLatin1(a[0]));
    connect(axis_, &QComboBox::activated, this, [this] {
        axisPref_ = axis_->currentData().toString();
        draw();
    });
    r->addWidget(axis_, 1);
    lay->addLayout(r);
    suction_ = new QCheckBox(QStringLiteral("Suction up  (−Cp up)"));
    suction_->setToolTip(QStringLiteral("Cp axis reversed, as usual in aerodynamics: suction (Cp < 0) on top"));
    suction_->setChecked(true);
    connect(suction_, &QCheckBox::toggled, this, [this] { draw(); });
    lay->addWidget(suction_);
    graph_ = new CpGraph;
    connect(graph_, &CpGraph::hovered, this, [this](int k) {
        if (!plot_)
            return;
        if (k < 0 || !shown_ || k >= int(shown_->z.size()))
            plot_->showSurfaceMarker(std::nullopt);
        else
            plot_->showSurfaceMarker(shown_->z[size_t(k)]);
    });
    lay->addWidget(graph_);
    key_ = new QLabel;
    key_->setObjectName(QStringLiteral("LayerNote"));
    key_->setStyleSheet(QStringLiteral("margin-left: 0px;"));
    key_->setWordWrap(true);
    lay->addWidget(key_);
    info_ = new QLabel;
    info_->setWordWrap(true);
    info_->setTextFormat(Qt::RichText);
    info_->setTextInteractionFlags(Qt::TextBrowserInteraction);
    connect(info_, &QLabel::linkActivated, this, [this] { emit cpReferenceRequested(); });
    lay->addWidget(info_);
    r = new QHBoxLayout;
    r->addWidget(new QLabel(QStringLiteral("ρ")));
    rho_ = new QDoubleSpinBox;
    rho_->setRange(0.001, 20000.0);
    rho_->setDecimals(3);
    rho_->setSuffix(QStringLiteral("  kg/m³"));
    rho_->setToolTip(QStringLiteral("Density for the forces in N/m (the pressure integral gives F′/ρ)"));
    bool ok = false;
    const double saved = appSettings().value(QStringLiteral("surface/rho"), RHO_DEFAULT).toDouble(&ok);
    rho_->setValue(ok && saved > 0 ? saved : RHO_DEFAULT);
    connect(rho_, &QDoubleSpinBox::valueChanged, this, [this](double v) {
        appSettings().setValue(QStringLiteral("surface/rho"), v);
        updateInfo();
    });
    rho_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);    // (may shrink: a narrow panel)
    r->addWidget(rho_);
    r->addStretch(1);
    export_ = new QPushButton(QStringLiteral("Export CSV…"));
    export_->setFont(buttonFont());
    export_->setEnabled(false);
    export_->setToolTip(QStringLiteral("Cp along all surfaces (x, y, s, θ, u, v, |V|, Cp) as a CSV table — ") +
                        later("V2-18"));
    connect(export_, &QPushButton::clicked, this, &SurfacePanel::exportRequested);
    export_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    r->addWidget(export_);
    lay->addLayout(r);
    lay->addStretch(1);
}

QSize SurfacePanel::minimumSizeHint() const {
    // as wide as the content plus the scroll bar, and only a little high: the rest scrolls (1.x)
    const int body = widget()->minimumSizeHint().width();
    const int bar = verticalScrollBar()->sizeHint().width();
    return {body + bar + 2 * frameWidth(), 160};
}

void SurfacePanel::applyTheme(const Theme &theme) {
    theme_ = &theme;
    graph_->applyTheme(theme);
    draw();
}

void SurfacePanel::setPlot(plot::PlotWidget *plot) {
    plot_ = plot;
    connect(plot, &plot::PlotWidget::surfacesChanged, this, &SurfacePanel::refresh);
}

void SurfacePanel::setElements(const physics::Scene &elements) { elements_ = elements; }

void SurfacePanel::leaveEvent(QEvent *e) {
    if (plot_)
        plot_->showSurfaceMarker(std::nullopt);
    graph_->setDot(-1);
    QScrollArea::leaveEvent(e);
}

void SurfacePanel::refresh() {
    surfaces_ = plot_ ? plot_->surfaces() : std::vector<Surface>{};
    QStringList names;
    for (const Surface &s : surfaces_)
        names << QString::fromStdString(s.name);
    surface_->blockSignals(true);
    surface_->clear();
    surface_->addItems(names);
    if (names.contains(chosen_))                // else the first one (a body before the walls)
        surface_->setCurrentIndex(int(names.indexOf(chosen_)));
    surface_->blockSignals(false);
    draw();
}

std::optional<Surface> SurfacePanel::current() const {
    const int k = surface_->currentIndex();
    if (k < 0 || k >= int(surfaces_.size()))
        return std::nullopt;
    return surfaces_[size_t(k)];
}

QString SurfacePanel::axisFor(const Surface *s) const {
    // the user's choice if it fits (θ only for closed bodies, a wall only has s), else x along the flow / s
    if (!s)
        return axisPref_;
    if (s->kind == "wall")
        return QStringLiteral("s");
    if (axisPref_ == QLatin1String("theta") && !s->closed)
        return QStringLiteral("x");
    return axisPref_;
}

QString SurfacePanel::keyText() const { return key_->text(); }
QString SurfacePanel::infoText() const { return info_->text(); }

void SurfacePanel::draw() {
    if (!theme_)
        return;
    graph_->clear();
    shown_.reset();
    const std::optional<Surface> cur = current();
    const std::optional<double> vRef = plot_ ? plot_->cpReference() : std::nullopt;
    // θ only for closed bodies, nothing but s for walls: the others are not in the list at all
    auto *model = qobject_cast<QStandardItemModel *>(axis_->model());
    auto *view = qobject_cast<QListView *>(axis_->view());
    for (int i = 0; i < 3; ++i) {
        const QString key = QString::fromLatin1(AXES[i][0]);
        const bool ok = !cur || (cur->kind == "body" && (key != QLatin1String("theta") || cur->closed)) ||
                        key == QLatin1String("s");
        if (model)
            model->item(i)->setEnabled(ok);
        if (view)
            view->setRowHidden(i, !ok);
    }
    const QString axis = axisFor(cur ? &*cur : nullptr);
    axis_->blockSignals(true);
    axis_->setCurrentIndex(axis_->findData(axis));
    axis_->blockSignals(false);
    if (cur && vRef) {
        const double alpha = physics::freeStreamAngle(elements_);
        Surface surf = axis == QLatin1String("theta") ? physics::rotateToTheta0(*cur, alpha) : *cur;
        CpGraph::Data d;
        if (surf.kind == "wall") {
            d.x = surf.s;
            d.xLabel = QStringLiteral("s  [m]  along the wall");
        } else if (axis == QLatin1String("theta")) {
            d.x = surf.theta(alpha);
            d.xLabel = QStringLiteral("θ  [°]");
        } else if (axis == QLatin1String("x")) {
            d.x = surf.alongFlow(alpha);
            d.xLabel = QStringLiteral("x  [m]  from the nose");
        } else {
            d.x = surf.s;
            d.xLabel = QStringLiteral("s  [m]  along the surface");
        }
        d.cp = surf.cp(vRef);
        double xmin = std::numeric_limits<double>::infinity(), xmax = -xmin;
        for (double x : d.x)
            if (std::isfinite(x)) {
                xmin = std::min(xmin, x);
                xmax = std::max(xmax, x);
            }
        for (size_t k = 0; k + 1 < d.x.size(); ++k) {   // θ wraps at 360°: no segment there
            d.jump.push_back(std::abs(d.x[k + 1] - d.x[k]) > 0.5 * (xmax - xmin));
            d.colours.push_back(plot_->surfaceColour(0.5 * (d.cp[k] + d.cp[k + 1])));
        }
        // (1.x colours a segment by its first point's bin; the plot by the mid value: the same within a bin)
        if (axis == QLatin1String("theta"))
            if (auto exact = physics::cylinderCp(elements_, surf)) {
                if (const auto ref = physics::referenceSpeed(elements_)) {   // (the same reference speed)
                    for (double &c : *exact)
                        c = 1.0 - (1.0 - c) * (*ref / *vRef) * (*ref / *vRef);
                    d.exact = *exact;
                }
            }
        d.suctionUp = suction_->isChecked();
        d.thetaTicks = axis == QLatin1String("theta");
        if (d.thetaTicks) {
            d.x0 = 0.0;
            d.x1 = 360.0;
        } else {
            d.x0 = xmin;
            d.x1 = xmax;
        }
        double y0 = std::numeric_limits<double>::infinity(), y1 = -y0;
        for (const std::vector<double> *v : {&d.cp, &d.exact})
            for (double c : *v)
                if (std::isfinite(c)) {
                    y0 = std::min(y0, c);
                    y1 = std::max(y1, c);
                }
        if (!std::isfinite(y0)) {
            y0 = -1.0;
            y1 = 1.0;
        }
        d.y0 = std::min(y0, 0.0);               // Cp = 0 and 1 always in view
        d.y1 = std::max(y1, 1.0);
        graph_->setData(d);
        shown_ = surf;
        key_->setText(QStringLiteral("Colored: Cp on the surface (colors as on the plot).") +
                      (d.exact.empty() ? QString()
                                       : QStringLiteral("  Dashed: analytic Cp = 1 − (2 sin θ − Γ/2πaV∞)².")));
    } else {
        key_->setText(QString());
    }
    updateInfo();
}

void SurfacePanel::updateInfo() {
    // the numbers under the graph, in short sections (each line fits a narrow panel; 1.x _update_info)
    if (!theme_)
        return;
    const Theme &t = *theme_;
    if (!plot_) {
        info_->setText(QString());
        return;
    }
    const std::optional<double> vRef = plot_->cpReference();
    const QString muted = t.value("text_muted"), good = t.value("el_sector");
    const QString link = QStringLiteral("<a href=\"vref\" style=\"color:%1\">set V_ref…</a>").arg(t.value("accent"));
    if (!vRef && !surfaces_.empty()) {
        info_->setText(QStringLiteral("Cp needs a reference speed: this scene has no uniform flow (V∞).<br>") + link);
        return;
    }
    const std::optional<Surface> surf = current();
    if (!surf) {
        info_->setText(plot_->surfacesComputing()
                           ? QStringLiteral("Computing the body surfaces…")
                           : QStringLiteral("<span style=\"color:%1\">No surfaces here. Solid bodies come with a uniform "
                                            "(or sector) flow and a source or doublet; walls are surfaces too.</span>")
                                 .arg(muted));
        return;
    }
    const double alpha = physics::freeStreamAngle(elements_);
    const std::vector<double> cp = surf->cp(vRef);
    int k = -1;
    for (size_t i = 0; i < cp.size(); ++i)
        if (std::isfinite(cp[i]) && (k < 0 || cp[i] < cp[size_t(k)]))
            k = int(i);
    QString rows = head(QStringLiteral("Cp on the surface"), t);
    if (k >= 0) {
        const QString where = surf->closed ? QStringLiteral("at θ = %1°").arg(surf->theta(alpha)[size_t(k)], 0, 'f', 0)
                                           : QStringLiteral("at (%1, %2)")
                                                 .arg(num(surf->z[size_t(k)].real(), 3), num(surf->z[size_t(k)].imag(), 3));
        rows += row(QStringLiteral("Lowest Cp"),
                    QStringLiteral("<b>%1</b>&nbsp;&nbsp;%2").arg(num(cp[size_t(k)], 4), where));
    }
    if (surf->kind == "wall") {                 // (a body: 1, at its stagnation point)
        double hi = -std::numeric_limits<double>::infinity();
        for (double c : cp)
            if (std::isfinite(c))
                hi = std::max(hi, c);
        rows += row(QStringLiteral("Highest Cp"), QStringLiteral("<b>%1</b>").arg(num(hi, 4)));
    }
    QStringList notes;
    if (const auto force = physics::pressureForce(*surf, elements_, vRef)) {
        const double rho = rho_->value();
        rows += head(QStringLiteral("Force per unit span"), t, QStringLiteral("from the pressure integral −∮ p n ds"));
        const double scale = std::max({std::abs(force->fx), std::abs(force->fy), std::abs(force->kjLift.value_or(0.0)),
                                       1e-12});
        struct Item {
            QString name;
            double value;
            std::optional<double> theory;
            QString theoryName;
        };
        std::vector<Item> items;
        if (force->lift)
            items = {{QStringLiteral("Lift L′"), *force->lift, force->kjLift, QStringLiteral("Kutta–Joukowski −ρV∞Γ")},
                     {QStringLiteral("Drag D′"), *force->drag, surf->alone ? std::optional<double>(0.0) : std::nullopt,
                      QStringLiteral("d'Alembert")}};
        else
            items = {{QStringLiteral("Force F′x"), force->fx, std::nullopt, QString()},
                     {QStringLiteral("Force F′y"), force->fy, std::nullopt, QString()}};
        for (Item &it : items) {
            const double value = std::abs(it.value) < 1e-5 * scale ? 0.0 : it.value;
            rows += row(it.name, QStringLiteral("<b>%1</b> N/m").arg(num(value * rho, 4)));
            if (it.theory) {
                const double diff = std::abs(value - *it.theory) / scale * 100.0;
                const QString mark = diff < 1.0 ? QStringLiteral("<span style=\"color:%1\">✓</span> ").arg(good) : QString();
                rows += row(QString(),
                            QStringLiteral("<span style=\"color:%1\">%2: %3 N/m<br>%4difference %5 %</span>")
                                .arg(muted, it.theoryName, num(*it.theory * rho, 4), mark,
                                     QString::asprintf("%.2g", diff)),
                            true);
            }
        }
        if (surf->gamma != 0.0)
            rows += row(QStringLiteral("Γ inside"), QStringLiteral("%1 m²/s").arg(num(surf->gamma, 4)));
        double a = force->lift ? *force->lift : force->fx, b = force->lift ? *force->drag : force->fy;
        a = std::abs(a) < 1e-5 * scale ? 0.0 : a;
        b = std::abs(b) < 1e-5 * scale ? 0.0 : b;
        const QString na = force->lift ? QStringLiteral("L′/ρ") : QStringLiteral("F′x/ρ");
        const QString nb = force->lift ? QStringLiteral("D′/ρ") : QStringLiteral("F′y/ρ");
        notes << QStringLiteral("With ρ = %1 kg/m³ (set below). Without ρ: %2 = %3, %4 = %5 m³/s².")
                     .arg(num(rho, 4), na, num(a), nb, num(b));
    }
    if (!surf->note.empty())
        notes << QString::fromStdString(surf->note);
    QString text = QStringLiteral("<table cellspacing='0' cellpadding='0' width='100%'>") + rows + QStringLiteral("</table>");
    for (const QString &n : notes)
        text += QStringLiteral("<p style=\"color:%1; margin-top:6px\">%2</p>").arg(muted, n);
    info_->setText(text);
}

}  // namespace flowy
