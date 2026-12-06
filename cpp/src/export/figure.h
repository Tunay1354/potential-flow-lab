// figure.h — File → Export figure / Export animation (1.x app/export/figure.py, animation.py): the plot as it is on
// the screen (view, layers, selection) with its axes, without the program round it.
//
// PNG: 1× … 4× the screen; lines, symbols, text and the animation picture grow with it (a 3× PNG looks like the
// screen, only sharper). SVG / PDF: axes, symbols, text and lines drawn by QPainter stay vectors; the per-pixel layers
// (streamlines, φ lines, colour maps) and the animation are a picture inside at VECTOR_PICTURE_SCALE × (his choice,
// 6 Dec: the same lines as on the screen). GIF / MP4: the animation stepped by exactly 1 / fps per frame and every
// frame drawn like a PNG — it plays smoothly however fast the computer is; ~1.5 s run unseen first (trails and pulses
// already there in frame 1).
#pragma once

#include <QString>

#include <functional>

namespace flowy::plot {
class PlotWidget;
}

namespace flowy::exporting {

inline constexpr double VECTOR_PICTURE_SCALE = 4.0;     // the per-pixel picture inside an SVG / PDF
inline constexpr int FIGURE_WARMUP_FRAMES = 60;         // animating: 1 s at 60 fps unseen before a figure (trails)
inline constexpr double ANIMATION_WARMUP_S = 1.5;

enum class Background { Paper, White, Transparent };

struct FigureOptions {
    QString format = QStringLiteral("png");      // png, svg, pdf
    double scale = 2.0;                          // PNG: 1 … 4
    Background background = Background::Paper;
    bool light = false;                          // the dark theme exported in the light one's colours
    bool mirror = true;                          // axes on all four sides
    bool mirrorNumbers = true;                   // … with numbers and axis titles
};

struct AnimationOptions {
    QString format = QStringLiteral("mp4");      // gif, mp4
    int seconds = 3;
    int fps = 30;
    double scale = 2.0;
    Background background = Background::Paper;   // (no transparent video)
    bool light = false;
    bool mirror = true;
    bool mirrorNumbers = true;
};

// the figure's size in pixels for these options (the dialogs show it)
int figurePixelsW(const plot::PlotWidget &plot, double scale, bool mirror);
int figurePixelsH(const plot::PlotWidget &plot, double scale, bool mirror);

// writes the figure; false + error when it cannot be written
bool renderFigure(plot::PlotWidget &plot, const QString &path, const FigureOptions &o, QString *error = nullptr);

// progress(done, total) after every frame; false from it cancels (the file is removed). Returns false + error (or
// "cancelled") when nothing was written. The plot must be animated (Particles or Pulses).
bool renderAnimation(plot::PlotWidget &plot, const QString &path, const AnimationOptions &o,
                     const std::function<bool(int, int)> &progress = {}, QString *error = nullptr);
int frameCount(int seconds, int fps);

}  // namespace flowy::exporting
