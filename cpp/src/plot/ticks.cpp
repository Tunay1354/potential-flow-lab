#include "plot/ticks.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <utility>

namespace flowy::plot {

namespace {

constexpr double TICK_DENSITY = 1.0;   // AxisItem._tickDensity
constexpr int MAX_TICK_LEVEL = 2;      // style maxTickLevel

std::vector<std::pair<double, double>> tickSpacing(double minVal, double maxVal, double size) {
    const double dif = std::abs(maxVal - minVal);
    if (dif == 0)
        return {};
    const double refSize = 300.0;
    const double minNumberOfIntervals = std::max(2.25, 2.25 * TICK_DENSITY * std::sqrt(size / refSize));
    const double majorMaxSpacing = dif / minNumberOfIntervals;
    int exp2 = 0;
    (void)std::frexp(majorMaxSpacing, &exp2);
    double p10unit = std::pow(10.0, std::floor((exp2 - 1) / 3.32192809488736) - 1);
    double majorScaleFactor = 10;
    if (100.0 * p10unit <= majorMaxSpacing) {
        majorScaleFactor = 10;
        p10unit *= 10.0;
    } else {
        for (double f : {50.0, 20.0, 10.0}) {
            majorScaleFactor = f;
            if (f * p10unit <= majorMaxSpacing)
                break;
        }
    }
    const double majorInterval = majorScaleFactor * p10unit;
    std::vector<std::pair<double, double>> levels{{majorInterval, 0.0}};
    double minorInterval = 0;
    const double minorMinSpacing = 2 * dif / size;
    if constexpr (MAX_TICK_LEVEL >= 1) {
        const std::vector<double> trials =
            majorScaleFactor == 10 ? std::vector<double>{5, 10} : std::vector<double>{10, 20, 50};
        for (double f : trials) {
            minorInterval = f * p10unit;
            if (minorInterval >= minorMinSpacing)
                break;
        }
        levels.emplace_back(minorInterval, 0.0);
    }
    if constexpr (MAX_TICK_LEVEL >= 2) {
        std::vector<double> trials;
        if (majorScaleFactor == 10)
            trials = {1, 2, 5, 10};
        else if (majorScaleFactor == 20)
            trials = {2, 5, 10, 20};
        else if (majorScaleFactor == 50)
            trials = {5, 10, 50};
        double extraInterval = minorInterval;
        for (double f : trials) {
            extraInterval = f * p10unit;
            if (extraInterval >= minorMinSpacing || extraInterval == minorInterval)
                break;
        }
        if (extraInterval < minorInterval)
            levels.emplace_back(extraInterval, 0.0);
    }
    return levels;
}

}  // namespace

std::vector<TickLevel> tickValues(double minVal, double maxVal, double sizePx) {
    if (minVal > maxVal)
        std::swap(minVal, maxVal);
    std::vector<TickLevel> out;
    std::vector<double> all;
    for (const auto &[spacing, offset] : tickSpacing(minVal, maxVal, sizePx)) {
        const double start = std::ceil((minVal - offset) / spacing) * spacing + offset;
        const double count = (maxVal - start) / spacing;
        const long long num = count < 1e5 ? (long long)(count) + 1 : 100000;   // int(): towards zero (capped)
        TickLevel lv;
        lv.spacing = spacing;
        const double atol = spacing * 0.01;
        for (long long k = 0; k < std::max(0LL, num); ++k) {
            const double v = double(k) * spacing + start;                     // np.arange(num) * spacing + start
            // (a tick of a coarser level within spacing / 100: the same tick; `all` is sorted → binary search)
            const auto it = std::lower_bound(all.begin(), all.end(), v - atol);
            if (!(it != all.end() && std::abs(*it - v) <= atol))
                lv.values.push_back(v);
        }
        all.insert(all.end(), lv.values.begin(), lv.values.end());
        std::sort(all.begin(), all.end());
        out.push_back(std::move(lv));
    }
    return out;
}

std::vector<std::string> tickStrings(const std::vector<double> &values, double spacing) {
    const int places = std::max(0, int(std::ceil(-std::log10(spacing))));
    std::vector<std::string> out;
    char buf[64];
    for (double v : values) {
        if (std::abs(v) < 0.001 || std::abs(v) >= 10000)
            std::snprintf(buf, sizeof buf, "%g", v);
        else
            std::snprintf(buf, sizeof buf, "%.*f", places, v);
        out.emplace_back(buf);
    }
    return out;
}

}  // namespace flowy::plot
