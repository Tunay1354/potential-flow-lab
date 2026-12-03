// frame_meter.h — how smooth the plot is: frame times stamped as they are drawn, summed up the way games measure
// it (port of 1.x FrameMeter, app/canvas/gl_viewport.py; the same numbers in the F3 meter and the benchmark).
// No Qt here: times are seconds from any clock (the plot uses a steady clock).
#pragma once

#include <deque>
#include <optional>

namespace flowy::plot {

struct FrameSummary {
    int frames = 0;
    std::optional<double> fps;         // frames per second over the busy time
    std::optional<double> low1;        // "1 % low": the average fps of the slowest 1 % of the frames
    std::optional<double> worstMs;     // the longest gap between two frames
    std::optional<double> below45;     // share of the time (%) spent in frames slower than 45 fps
};

class FrameMeter {
public:
    explicit FrameMeter(double windowS = 1.0) : windowS_(windowS) {}
    void add(double start, double end);          // one frame drawn from start to end
    double fps(double now) const;                // frames drawn in the last window_s
    std::optional<double> paintMedianMs() const; // the median draw time of the last frames
    void clear();
    // between t0 and t1; idleGapS > 0: a longer gap is not counted (a still plot is not a slow one)
    FrameSummary summary(double t0, double t1, double idleGapS = -1.0) const;
    int size() const { return int(stamps_.size()); }

private:
    double windowS_;
    std::deque<double> stamps_;                  // (≥ 10 s at a few hundred fps)
    std::deque<double> paintMs_;
    static constexpr size_t MAX_STAMPS = 60000;  // (minutes even at 1000 fps in Unlimited)
    static constexpr size_t MAX_PAINTS = 60;
};

}  // namespace flowy::plot
