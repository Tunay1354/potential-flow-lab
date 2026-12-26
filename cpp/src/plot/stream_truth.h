// stream_truth.h — the streamlines' exact values, for the checks (V2-12; once test_stream's Truth): ψ(z) / N and
// w(z) / N in double-double on the same branches as the plot (sources: the cut along sourceCutAngle; channel rows:
// the stable log sin / cot), and a pixel's line coverage from them with the plot's levels (streamCoverage in double).
// The tests compare the shader's twin with it; the verification report (verify/program_checks) measures the drawn
// lines against it. No Qt.
#pragma once

#include "physics/ddouble.h"
#include "physics/images.h"
#include "plot/stream_field.h"

#include <vector>

namespace flowy::plot {

class StreamTruth {
public:
    explicit StreamTruth(const physics::Scene &s);
    // the flow of an image system; quarter: it is i·F (quarterTurn: its ψ is F's φ; a sector keeps its type, F → i F)
    StreamTruth(const physics::ImageSystem &system, bool quarter);
    physics::dd psi(physics::cplx z, double N) const;          // ψ / N
    physics::cplx velocity(physics::cplx z, double N) const;   // w / N (deep in a slow corner the speed is far below
                                                               // a double's rounding of the sum)
    // the line coverage of a pixel from the exact ψ and speed, with the plot's levels (streamCoverage in double)
    double coverage(const StreamFrame &f, const physics::Scene &scene, float x, float y, float areaW, float areaH,
                    float dpr) const;

private:
    physics::ImageSystem sys;
    physics::Scene plain;
    std::vector<physics::ImageSystem> rows;     // each channel row alone
    std::vector<double> cuts;
    bool turned = false;
};

}  // namespace flowy::plot
