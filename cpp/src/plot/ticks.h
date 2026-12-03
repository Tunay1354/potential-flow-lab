// ticks.h — where the axes put their tick marks and what the numbers say: a port of pyqtgraph 0.14's AxisItem
// (tickSpacing, tickValues, tickStrings), which 1.x's axes use, so 2.0's axes show the same numbers at the same
// places. No Qt here. Checked against 1.x by the golden data (cpp/tests/golden/v204_view.json).
#pragma once

#include <string>
#include <vector>

namespace flowy::plot {

struct TickLevel {
    double spacing = 0;
    std::vector<double> values;      // ticks of this level (those of a coarser level are left out)
};

// up to 3 levels (major, minor, extra) for an axis showing minVal … maxVal over sizePx pixels
std::vector<TickLevel> tickValues(double minVal, double maxVal, double sizePx);
// the labels, like pyqtgraph: "%.Nf" with N from the spacing, "%g" below 0.001 or from 10 000 up
std::vector<std::string> tickStrings(const std::vector<double> &values, double spacing);

}  // namespace flowy::plot
