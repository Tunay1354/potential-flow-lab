// verification.h — the velocity formulas checked against the analytic solutions of the course (port of 1.x
// physics/verification.py and diagnostics.py, V2-12). No Qt here.
//
// verificationChecks() gives (case, quantity, analytic value, numerical value, |error|) rows for the verification
// report (`Flowy --verify`) and the tests; exact up to round-off. verify/program_checks adds what the program computes
// numerically (the drawn streamlines, the stagnation point search, body surfaces, surface pressure), each with its own
// tolerance. Γ > 0 is counter-clockwise; the course's lifting cylinder uses Γ_cw = −Γ, its lift is L′ = ρ V∞ Γ_cw.
#pragma once

#include "physics/field.h"

#include <string>
#include <vector>

namespace flowy::physics {

inline constexpr double VERIFY_TOLERANCE = 1e-9;     // largest error accepted (exact up to round-off)

struct Check {
    std::string section = "Analytic formulas";
    std::string caseName;
    std::string quantity;
    double analytic = 0.0, numerical = 0.0;
    double tolerance = VERIFY_TOLERANCE;
    std::string how;             // "Theory: …\nProgram: …\nTolerance: …"
    double error() const { return std::abs(numerical - analytic); }
    bool ok() const { return error() < tolerance; }   // (NaN / inf: not OK)
};

// diagnostics (1.x diagnostics.py): n points on a circle (endpoint excluded) and their angles
std::vector<cplx> circlePoints(cplx center, double radius, int n = 4096, std::vector<double> *theta = nullptr);
// (V_r, V_θ) relative to `center`: V_r − i V_θ = w e^{iθ}
std::pair<double, double> polarComponents(const Scene &elements, cplx z, cplx center = {});
double fluxThroughCircle(const Scene &elements, cplx center, double radius, int n = 4096);
double circulationAroundCircle(const Scene &elements, cplx center, double radius, int n = 4096);
// force per unit span on a circular body from Bernoulli's pressure: (lift, drag) relative to the free stream
std::pair<double, double> surfaceForces(const Scene &elements, cplx center, double radius, double rho = 1.0,
                                        int n = 4096);

std::vector<Check> verificationChecks();

}  // namespace flowy::physics
