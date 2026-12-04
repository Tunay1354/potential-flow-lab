// tracer.h — following one streamline (port of 1.x physics/streamlines/level.py StreamlineField.free_trace and
// kernel.trace_batch, V2-08). No Qt here.
//
// RK4 along the unit direction (u + i v) / |V| with the arc-length step h = d / 3 (d = scale / 80), shorter next to a
// singular point (0.2 × its distance, at least h / 8). The step is NOT taken when its end is not finite / not in the
// fluid / closer than r_sing = d / 2 to a singular point / slower than v_min / turns more than ~45° (a saddle) /
// makes no progress / crosses a plate (a sector's cut); the line ends AFTER the step when it leaves the box or comes
// back to its seed (closed). Used for the dividing streamlines, "where does the fluid come from" (origin.h) and later
// the bodies' surfaces.
#pragma once

#include "physics/field.h"

#include <optional>
#include <vector>

namespace flowy::physics {

struct Box {
    double x0 = 0, x1 = 0, y0 = 0, y1 = 0;
    double width() const { return x1 - x0; }
    double height() const { return y1 - y0; }
    double size() const { return std::max(x1 - x0, y1 - y0); }
    bool contains(const Box &o) const { return x0 <= o.x0 && o.x1 <= x1 && y0 <= o.y0 && o.y1 <= y1; }
};

inline constexpr double MAX_TURN_COS = 0.7;     // 1.x streamlines/common.py

struct Trace {
    std::vector<cplx> pts;       // from the seed on (a closed line ends exactly at its seed)
    bool closed = false;         // came back to its seed
    bool left = false;           // reached the box's border
};

// "too slow = a stagnation point": 1e-4 × the median speed of the fluid on a 17 × 17 grid of the box (nullopt: none)
std::optional<double> stagnationSpeed(const Scene &elements, const ImageSystem &system, const Box &box);

class Tracer {
public:
    Tracer(const Scene &elements, const ImageSystem &system, double scale);   // d = scale / 80 (1.x make_tracer)
    // lines from the seeds in one direction (sign +1 with the flow, −1 against it) inside the box, not avoiding
    // each other; `slowest` < v_min: a lower "too slow" speed for these lines only
    std::vector<Trace> freeTrace(const std::vector<cplx> &seeds, double sign, const Box &box,
                                 std::optional<double> slowest = std::nullopt);
    double d = 0, h = 0, rSing = 0;
    std::optional<double> vMin;  // set by the first freeTrace (1.x: from its box), or by the caller
private:
    Trace one(cplx seed, double sign, const Box &box, double vmin, long nMax) const;
    bool direction(cplx z, cplx &dir, double &speed) const;
    const Scene &els_;
    const ImageSystem &sys_;
    std::vector<cplx> sing_;
    std::vector<Element> wedges_;   // sectors: a step across their cut crosses a plate / their solid part
};

}  // namespace flowy::physics
