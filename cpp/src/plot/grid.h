// grid.h — the plot's background grid in data coordinates (port of 1.x PaperGridItem = pyqtgraph's GridItem with two
// levels): lines every power of ten that suits the view, the finer level fading in as its lines move apart. No Qt.
// The plot draws it per pixel on the GPU; this file only says where the lines are, in pixels.
#pragma once

#include "plot/view.h"

#include <array>

namespace flowy::plot {

struct GridAxis {
    double spacing = 0;       // in data units (a power of ten)
    double firstPx = 0;       // pixel position of one line, in [0, stepPx) from the area's left / top
    double stepPx = 0;        // pixels between two lines
    double alpha = 0;         // 0 … 50/255: invisible until the lines are 3 px apart, full from 13 px
};

// [level][axis]: level 0 = coarse (≈ the view's size / 1), level 1 = fine (/ 10); axis 0 = x (vertical lines),
// axis 1 = y (horizontal lines). widgetW / widgetH: pyqtgraph measures the line density against the whole plot
// widget (axes included), not the data area — kept so the grid fades in and out exactly where 1.x's does.
using GridSpec = std::array<std::array<GridAxis, 2>, 2>;
GridSpec gridSpec(const View &view, double widgetW, double widgetH);

}  // namespace flowy::plot
