// icons.h — icons drawn in code (port of 1.x app/icons.py, V2-13): no image files; their colours come from the theme.
//   elementIcon   an element type in its colour (the Elements list, the Elements menu); sign −1: a sink (arrows
//                 inwards) for "source", a clockwise vortex for "vortex"
//   toolIcon      the bar above the plot: select, move, pan, fit, export (24 × 24 design)
//   paletteIcon   the element palette beside the plot: one-colour line drawings (24 × 24 design)
#pragma once

#include <QIcon>
#include <QString>

namespace flowy {

class Theme;
namespace physics {
struct Element;
}

QIcon elementIcon(const QString &key, const Theme &theme, int size = 96, int sign = 1);
QIcon elementIcon(const physics::Element &e, const Theme &theme, int size = 48);   // (its sign from its parameters)
QIcon toolIcon(const QString &name, const QColor &colour, int size = 32);
QIcon paletteIcon(const QString &key, const QColor &colour, int size = 52);

}  // namespace flowy
