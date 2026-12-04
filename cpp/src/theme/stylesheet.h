// stylesheet.h — the window's Qt style sheet from a palette (port of 1.x app/theme.py build_stylesheet, V2-13).
// Capitals and letter spacing (which style sheets cannot do) are set on the fonts (makeFont).
#pragma once

#include <QString>

namespace flowy {

class Theme;

QString buildStyleSheet(const Theme &t);

// the drop-down lists' chevron in the theme's ink, as a PNG the style sheet can name (1.x: assets/icons/*.svg — the
// SVG image plugin is not part of every Qt, so it is drawn here; @2x beside it for high-DPI screens)
QString chevronFile(const Theme &t);

}  // namespace flowy
