#include "plot/frame_meter.h"

#include <algorithm>
#include <numeric>
#include <vector>

namespace flowy::plot {

void FrameMeter::add(double start, double end) {
    stamps_.push_back(end);
    if (stamps_.size() > MAX_STAMPS)
        stamps_.pop_front();
    paintMs_.push_back((end - start) * 1000.0);
    if (paintMs_.size() > MAX_PAINTS)
        paintMs_.pop_front();
}

double FrameMeter::fps(double now) const {
    int n = 0;
    for (auto it = stamps_.rbegin(); it != stamps_.rend(); ++it) {
        const double age = now - *it;
        if (age > windowS_)
            break;
        if (age >= 0.0)
            ++n;
    }
    return n / windowS_;
}

std::optional<double> FrameMeter::paintMedianMs() const {
    if (paintMs_.empty())
        return std::nullopt;
    std::vector<double> v(paintMs_.begin(), paintMs_.end());
    std::sort(v.begin(), v.end());
    return v[v.size() / 2];
}

void FrameMeter::clear() {
    stamps_.clear();
    paintMs_.clear();
}

FrameSummary FrameMeter::summary(double t0, double t1, double idleGapS) const {
    std::vector<double> s;
    for (double t : stamps_)
        if (t0 <= t && t <= t1)
            s.push_back(t);
    std::vector<double> gaps;
    for (size_t k = 1; k < s.size(); ++k) {
        const double g = s[k] - s[k - 1];
        if (idleGapS < 0 || g <= idleGapS)
            gaps.push_back(g);
    }
    FrameSummary out;
    out.frames = int(s.size());
    const double busy = std::accumulate(gaps.begin(), gaps.end(), 0.0);
    if (gaps.size() < 2 || busy <= 0.0)
        return out;
    const size_t k = std::max<size_t>(1, (gaps.size() + 99) / 100);   // the slowest 1 % (at least one)
    std::vector<double> sorted = gaps;
    std::sort(sorted.begin(), sorted.end());
    const double slow = std::accumulate(sorted.end() - long(k), sorted.end(), 0.0) / double(k);
    double slowTime = 0.0;
    for (double g : gaps)
        if (g > 1.0 / 45.0)
            slowTime += g;
    out.fps = double(gaps.size()) / busy;
    if (slow > 0)
        out.low1 = 1.0 / slow;
    out.worstMs = sorted.back() * 1000.0;
    out.below45 = 100.0 * slowTime / busy;
    return out;
}

}  // namespace flowy::plot
