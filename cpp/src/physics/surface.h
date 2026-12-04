// surface.h — pressure on the surfaces of a scene: the surfaces of the solid bodies and the walls, Cp along them, and
// the force on a closed body from the pressure integral (port of 1.x physics/surface.py, V2-11). No Qt here.
//
// Bodies (found once for the whole scene, independent of the view): the parts of the dividing streamlines with body
// fluid on one side and other fluid on the other, joined into outlines through the stagnation points. A thin channel of
// free stream between two bodies, too thin for the grid of cells, is told by tracing the streamlines just beside the
// line. A closed body has one closed surface, counter-clockwise (body on the left); an open body (a Rankine half-body)
// has a surface that ends where the search region ends. Walls: symmetry walls and a sector flow's two sides, where
// fluid touches them, over the view. The points are spaced evenly; the velocity is evaluated exactly there.
//
// Force on a closed body (per unit span, / ρ):  F′ = −½ V_ref² ∮ Cp n ds  (n outward). Lift = the component across
// the free stream (90° counter-clockwise from it), drag along it. Alone in a uniform stream: L′ = −V∞ Γ
// (Kutta–Joukowski, Γ counter-clockwise positive), D′ = 0 (d'Alembert).
#pragma once

#include "physics/bodies.h"

#include <optional>
#include <string>
#include <vector>

namespace flowy::physics {

inline constexpr double POINTS_PER_SIZE = 240;   // surface points per body size (cylinder radius, half-body width …)
inline constexpr int SURFACE_MAX_POINTS = 4000;
inline constexpr int WALL_POINTS = 600;          // points along the visible part of a wall
inline constexpr double GROUP_GAP = 50.0;        // bodies farther apart than this × their sizes: found apart
inline constexpr int SIDE_SAMPLES = 80;          // side tests along a dividing streamline (at most)
inline constexpr double MIN_GAP = 1e-3;          // … not where another dividing streamline is closer (× the region)

struct Surface {
    std::string kind;            // "body" | "wall"
    std::string name;            // "Body 1", "Wall 1", "Sector wall θ₁ = 0°"
    std::vector<cplx> z;         // points; bodies: counter-clockwise (body on the left)
    std::vector<double> s;       // arc length from z[0]
    std::vector<cplx> vel;       // u + i v at the points
    bool closed = false;         // a closed body (z.back() is next to z[0]; not repeated)
    cplx center{};               // closed bodies: the centre of the area; θ is measured round it
    std::vector<cplx> inside;    // singular points inside (bodies)
    double gamma = 0.0;          // circulation of the vortices inside (counter-clockwise positive)
    bool alone = false;          // a closed body alone in a uniform stream (Kutta–Joukowski applies)
    std::string note;            // why there is no comparison with the theory

    std::vector<double> speed() const;
    std::vector<double> cp(std::optional<double> vRef) const;   // 1 − (V / V_ref)²; NaN without a reference speed
    std::vector<double> theta(double alphaDeg = 0.0) const;     // round the centre, 0 … 360°, from the free stream
    std::vector<double> alongFlow(double alphaDeg = 0.0) const; // along the free stream from the most upstream point
};

struct Force {                   // per unit span / ρ
    double fx = 0, fy = 0;
    std::optional<double> lift, drag;   // across / along the free stream (none without a uniform flow)
    std::optional<double> kjLift;       // −V∞ Γ for a body alone in a uniform stream
};

std::vector<Surface> bodySurfaces(const Scene &elements);
// the walls where fluid touches them, over the view and a little beyond
std::vector<Surface> wallSurfaces(const Scene &elements, const Box &view);
std::optional<Force> pressureForce(const Surface &surface, const Scene &elements, std::optional<double> vRef);
// the analytic Cp when the scene is exactly a (lifting) cylinder (uniform flow + doublet along it + a vortex at its
// centre, Γ ≤ 4πV∞a): 1 − (2 sin θ − Γ / (2π a V∞))²; nullopt otherwise
std::optional<std::vector<double>> cylinderCp(const Scene &elements, const Surface &surface);
double freeStreamAngle(const Scene &elements);   // α of the uniform flow(s) in degrees (0 without one)
Surface rotateToTheta0(const Surface &surface, double alphaDeg = 0.0);   // a closed surface starting at θ = 0

}  // namespace flowy::physics
