// gpu_panel.h — the "Graphics card" panel (the look of 1.x app/gpu_panel.py, V2-13): a drop-down card hanging from the
// small arrow beside the GPU box in the header (a notch points at the arrow; ink frame, hard shadow), over whatever is
// below it; the same arrow closes it. It shows which card draws, the frames per second (live), the frame rate setting
// (View → Frame rate) and, while 2.0 is being built, what the program runs on and whether it computes what 1.x does.
#pragma once

#include <QFrame>

class QComboBox;
class QLabel;
class QTimer;

namespace flowy {

class Theme;
struct GpuInfo;
namespace plot {
class PlotWidget;
}

class GpuPanel : public QFrame {
    Q_OBJECT
public:
    GpuPanel(plot::PlotWidget *plot, QWidget *parent);
    void applyTheme(const Theme &theme);
    // the card OpenGL runs on and who draws now (onCard false: the processor — note says why)
    void setCard(const GpuInfo &info, bool onCard, const QString &note = QString());
    void setBuildFacts(const QString &text);      // Program / Screen / Same as 1.x (the old engine room card)
    void setNotchX(int x);                         // where the notch points (panel coordinates)
    void refresh();
    void fit();                                    // its height for the texts it shows

signals:
    void frameRateChosen(bool unlimited);

protected:
    void paintEvent(QPaintEvent *e) override;
    void showEvent(QShowEvent *e) override;
    void hideEvent(QHideEvent *e) override;

private:
    QRectF cardRect() const;
    const Theme *theme_ = nullptr;
    plot::PlotWidget *plot_;
    QLabel *head_ = nullptr, *mode_ = nullptr, *card_ = nullptr, *detail_ = nullptr;
    QLabel *fps_ = nullptr, *fpsNote_ = nullptr, *facts_ = nullptr;
    QComboBox *rate_ = nullptr;
    QTimer *timer_ = nullptr;
    int notchX_ = 290;
};

}  // namespace flowy
