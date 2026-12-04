// program_checks.h — what the PROGRAM computes, checked against the theory (the verification report, V2-12; port of
// 1.x physics/program_checks.py). No Qt.
//
//   sceneChecks(title, elements, view)   the checks that fit a scene, chosen by what it contains:
//       uniform flow only       the drawn streamlines are straight lines at the angle α
//       one source / sink       the drawn streamlines are radial; the flow goes out of a source, into a sink
//       one vortex              the drawn streamlines are circles; the sense of rotation
//       (lifting) cylinder      stagnation points found by the program at sin θ = Γ/(4πV∞a); the body surface is the
//                               circle r = a; Cp on it; lift and drag from the pressure integral against
//                               Kutta–Joukowski and d'Alembert
//       source above a wall     no flow through the wall; the stagnation point on the wall under the source
//       sector flow only        no flow through its two walls; the drawn streamlines are the curves
//                               ψ = V rⁿ sin(n(θ − θ₁)) = const; the speed on them is nV rⁿ⁻¹
//   accuracyChecks()                     the numerical methods on their own: ψ along the drawn streamlines, the
//                                        stagnation point search, body shapes from the surfaces, lift for several Γ
//
// 2.0 draws the streamlines per pixel (ψ contours, plot/stream_field) instead of tracing them (1.x: RK4): the drawn
// lines are read off a picture of the view (plot/drawn_lines) and measured — their tolerances come from the float32
// arithmetic of the graphics card instead of the integration.
#pragma once

#include "physics/verification.h"
#include "plot/view.h"

#include <string>
#include <vector>

namespace flowy::verify {

inline constexpr const char *SCENES = "The program's results for the scene";
inline constexpr const char *ACCURACY = "Accuracy of the numerical methods";
inline constexpr double RHO = 1.225;
inline constexpr int LINES_PX = 1200;            // the picture the drawn lines are read from: px across the view
inline constexpr int LINES_EVERY = 2;            // … every second row and column

std::vector<physics::Check> sceneChecks(const std::string &title, const physics::Scene &elements, const plot::Rect &view);
std::vector<physics::Check> accuracyChecks();

}  // namespace flowy::verify
