// origin.h — where the fluid at a point comes from (and goes to): the definition of a solid body (port of 1.x
// physics/origin.py, V2-08). No Qt here.
//
// A streamline is followed backwards (or forwards) from the point: it comes from the far field (free stream), from a
// source / doublet or a closed loop round one (body fluid: inside a cylinder, a Rankine oval or half-body), from any
// other closed loop (e.g. round a free vortex: real flow), or it stops somewhere unknown. A source / doublet the free
// stream passes THROUGH makes no body (openElements). The stagnation points' kinds and which dividing streamlines are
// drawn use it now; the Solid bodies layer and the body surfaces (V2-10, V2-11) later.
#pragma once

#include "physics/tracer.h"

#include <optional>
#include <set>
#include <vector>

namespace flowy::physics {

enum Origin : signed char { FAR = 0, LOOP = 1, BODY = 2, STOPPED = 3, OPEN = 4 };

Scene activeElements(const Scene &elements);             // 1.x active(): the enabled elements, in order

bool hasFreeStream(const Scene &active);                 // a uniform flow, or a sector flow with V ≠ 0
std::optional<double> bodySize(const Scene &active, const Element &e, cplx p);   // √(μ/V), m/V, Γ/(2πV)
std::optional<Box> bodiesBox(const Scene &active, double margin = 4.0);
Box boxUnion(const Box &a, const std::optional<Box> &b);
Box farFieldBox(const Box &region, const Scene &active);

// the flow at the point p made by everything EXCEPT the singular points at p (mean of w over a small ring), u + i v
std::optional<cplx> flowAt(const ImageSystem &system, const std::vector<cplx> &sing, cplx p);
double speedAt(const ImageSystem &system, const std::vector<cplx> &sing, cplx p);
// (angle of the flow at the doublet in degrees, axis − angle in −180 … 180)
std::optional<std::pair<double, double>> doubletAlignment(const Scene &active, const Element &e,
                                                          const ImageSystem &system, const std::vector<cplx> &sing);
inline constexpr double ALIGN_TOL_DEG = 0.5;

struct Ends {
    std::vector<Origin> kind;
    std::vector<int> element;    // index in the active elements of the source / doublet a line ends at, −1: none
};
// where the fluid at every point comes from (sign −1: backwards; +1: where it goes); `scale` 0: the region's size
std::vector<Origin> traceOrigin(const Scene &active, const ImageSystem &system, const std::vector<cplx> &z,
                                const Box &region, double scale = 0.0);
Ends traceEnds(const Scene &active, const ImageSystem &system, const std::vector<cplx> &z, const Box &region,
               double scale = 0.0, double sign = -1.0);

// the sources / doublets (indices in the active elements) the free stream passes THROUGH; and those of closed groups
// that give out no more than they take in (cached per scene)
std::set<int> openElements(const Scene &active, const ImageSystem &system);
std::set<int> noOutflowElements(const Scene &active, const ImageSystem &system);

bool encloses(const std::vector<cplx> &ring, cplx p);   // even-odd rule

}  // namespace flowy::physics
