// surface_panel.h — the "Surface pressure" side panel (port of 1.x app/surface_panel.py, V2-16): Cp along one surface
// (a body surface or a wall) as a graph, and for a closed body the force from the pressure integral with the
// Kutta–Joukowski / d'Alembert values next to it.
//
// The surfaces come from the plot (PlotWidget::surfaces: physics/surface); the panel only shows them. The graph's
// colours are the surface's colours on the plot. The mouse over the graph puts a ring on the plot at that point of the
// surface. For a (lifting) cylinder the analytic curve Cp = 1 − (2 sin θ − Γ/(2πaV∞))² is drawn too (dashed).
#pragma once

#include "physics/surface.h"

#include <QScrollArea>
#include <QWidget>

#include <optional>
#include <vector>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;

namespace flowy {

class Theme;
namespace plot {
class PlotWidget;
}

// the Cp graph: coloured segments, the analytic curve (dashed), Cp = 0, the hover dot; fixed ranges (the dot never
// moves them)
class CpGraph : public QWidget {
    Q_OBJECT
public:
    explicit CpGraph(QWidget *parent = nullptr);
    void applyTheme(const Theme &theme);
    struct Data {
        std::vector<double> x, cp;
        std::vector<QColor> colours;           // per segment k → k + 1
        std::vector<bool> jump;                // per segment: not drawn (θ wraps at 360°)
        std::vector<double> exact;             // the analytic Cp (empty: none)
        QString xLabel;
        bool thetaTicks = false;               // 0, 90 … 360
        bool suctionUp = true;                 // −Cp up
        double x0 = 0, x1 = 1, y0 = -1, y1 = 1;
    };
    void setData(const Data &d);
    void clear();
    void setDot(int index);                    // −1: none
    int dot() const { return dot_; }
    QPointF toScreen(double x, double cp) const;
    QRectF area() const;                       // the plotting area (inside the axes)
    const Data &data() const { return data_; }
    bool hasData() const { return has_; }

signals:
    void hovered(int index);                   // the point nearest to the mouse on the screen; −1: left the graph

protected:
    void paintEvent(QPaintEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *e) override;

private:
    const Theme *theme_ = nullptr;
    Data data_;
    bool has_ = false;
    int dot_ = -1;
};

class SurfacePanel : public QScrollArea {
    Q_OBJECT
public:
    explicit SurfacePanel(QWidget *parent = nullptr);
    void applyTheme(const Theme &theme);
    void setPlot(plot::PlotWidget *plot);      // its surfaces, colours, reference speed and the hover ring
    void setElements(const physics::Scene &elements);
    void refresh();                            // new surfaces or colours: the list, the graph and the numbers
    QSize minimumSizeHint() const override;
    // (tests)
    QComboBox *surfaceBox() const { return surface_; }
    QComboBox *axisBox() const { return axis_; }
    QCheckBox *suctionBox() const { return suction_; }
    QDoubleSpinBox *rhoBox() const { return rho_; }
    QPushButton *exportButton() const { return export_; }
    CpGraph *graph() const { return graph_; }
    QString infoText() const;
    QString keyText() const;
    std::optional<physics::Surface> current() const;

signals:
    void cpReferenceRequested();               // "set V_ref…"
    void exportRequested();                    // Export CSV… (V2-18)

protected:
    void leaveEvent(QEvent *e) override;

private:
    void draw();
    void updateInfo();
    QString axisFor(const physics::Surface *s) const;
    const Theme *theme_ = nullptr;
    plot::PlotWidget *plot_ = nullptr;
    physics::Scene elements_;
    std::vector<physics::Surface> surfaces_;
    std::optional<physics::Surface> shown_;    // as plotted (θ: turned to start at θ = 0) — the hover ring's points
    QString chosen_;                           // the surface the user picked (kept while it exists)
    QString axisPref_ = QStringLiteral("theta");
    QComboBox *surface_ = nullptr, *axis_ = nullptr;
    QCheckBox *suction_ = nullptr;
    CpGraph *graph_ = nullptr;
    QLabel *key_ = nullptr, *info_ = nullptr;
    QDoubleSpinBox *rho_ = nullptr;
    QPushButton *export_ = nullptr;
};

}  // namespace flowy
