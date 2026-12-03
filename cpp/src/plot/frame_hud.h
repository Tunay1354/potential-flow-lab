// frame_hud.h — the frame rate meter (View → Frame rate meter, F3): a small card in the plot's top left corner, as in
// 1.x (app/canvas/frame_hud.py). It shows how smooth the plot is while you work, with the numbers games use:
//     NOW        frames drawn in the last second ("still" when nothing moves: the plot is drawn only on a change)
//     LAST 5 s   average fps, the 1 % low (the slowest 1 % of the frames) and the worst frame
//     < 45 fps   share of the time spent in frames slower than 45 fps
//     draw       one frame's drawing time on the processor (median), and the frame rate setting
// Mouse clicks pass through it; never in exports.
#pragma once

#include <QLabel>

class QTimer;

namespace flowy {
class Theme;
namespace plot {

class PlotWidget;

inline constexpr double HUD_WINDOW_S = 5.0;     // the averages cover the last 5 seconds of movement
inline constexpr double HUD_IDLE_GAP_S = 0.5;   // a longer pause between two frames = the plot stood still
inline constexpr double TARGET_FPS = 45.0;      // Flowy 2.0's floor: the 1 % low turns red below it

class FrameHud : public QLabel {
    Q_OBJECT
public:
    explicit FrameHud(PlotWidget *plot);
    void setOn(bool on);
    void applyTheme(const Theme &theme);
    QString textNow() const;
    void refresh();

private:
    PlotWidget *plot_;
    const Theme *theme_ = nullptr;
    QTimer *timer_;
};

}  // namespace plot
}  // namespace flowy
