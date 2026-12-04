// particles.h — tracer particles carried by the flow (the "Particles" animation) and travel times along streamlines
// (the "Pulses" animation): port of 1.x physics/particles.py and kernel.advect_particles (V2-11). No Qt here.
//
// Every particle moves with the local velocity (midpoint RK2; where the flow is fast a step is split so no sub-step is
// longer than 1/300 of the view). A particle starts again at a random point of the view when it leaves the view or the
// fluid, comes close to a singular point, crosses a plate, or is older than its lifetime; lifetimes start staggered.
// Time runs so a particle at the TYPICAL speed of the view (median |V|) crosses it in CROSSING_S seconds.
// Pulses: along every streamline the travel time τ(s) = ∫ ds / |V|; a pulse is where t − τ is near a multiple of the
// period, so pulses run at the local speed (the GPU animation of V2-17 draws them).
#pragma once

#include "physics/origin.h"

#include <functional>
#include <random>
#include <vector>

namespace flowy::physics {

inline constexpr double CROSSING_S = 6.0;        // a particle at the typical speed crosses the view in this many seconds
inline constexpr double LIFETIME_S = 6.0;        // … and starts again after at most this long
inline constexpr double STEPS_ACROSS = 300;      // sub-steps are at most 1/300 of the view width
inline constexpr int MAX_SUBSTEPS = 16;
inline constexpr double GUARD_ACROSS = 150;      // particles keep 1/150 of the view width away from singular points

// median |V| in the fluid part of the box (a 24 × 24 grid), away from singular points (2 % of the box)
double typicalSpeed(const Scene &active, const ImageSystem &system, const Box &box);
// animation time per real second: a particle at the typical speed crosses the box in CROSSING_S / speed seconds
double timeScale(const Box &box, double vTyp, double speed = 1.0);
double niceTop(double value);                    // a round number ≥ value (1, 2, 2.5, 5 × 10^k)

// streamlines (along the flow) cut into pieces about `step` long: piece ends, the travel time τ to every piece's
// middle from its line's start, |V| there (speeds below vFloor count as vFloor)
struct TravelPieces {
    std::vector<cplx> a, b;
    std::vector<double> tau, speed;
};
TravelPieces travelTimes(const std::vector<std::vector<cplx>> &lines, const Scene &elements, double step, double vFloor);

// the moving part of one particle's step (1.x kernel.advect_particles without the restart): z and its speed after dt,
// false when it has to start again (left the box / the fluid, too close to a singular point, crossed a plate, needed
// too many sub-steps)
struct ParticleWorld {
    Scene active;
    ImageSystem system;
    std::vector<Element> wedges;                 // sector flows (their plates)
    std::vector<cplx> sing;
};
ParticleWorld particleWorld(const Scene &elements);
bool advectParticle(const ParticleWorld &w, cplx &z, double &speed, double dt, double maxStep, int maxSub, double guard,
                    const Box &box);

// `count` particles in one scene and view (the CPU animation; the GPU one of V2-17 follows the same rules)
class Particles {
public:
    explicit Particles(int count = 1500, unsigned seed = 1);
    void setScene(const Scene &elements);
    void setView(const Box &box, bool restart = false);
    void setCount(int count);
    void setExcluded(std::function<bool(cplx)> inside);   // no particles there (the solid bodies as drawn)
    void scatter();
    double timeScale(double speed = 1.0) const;
    void step(double dtReal, double speed = 1.0);

    std::vector<cplx> pos, prev;
    std::vector<double> age, speedOf;
    std::vector<bool> fresh;                     // started again in the last step (no trail piece)
    double vTyp = 0.0;

private:
    bool usable(cplx z) const;
    cplx spawn();
    int count_;
    std::mt19937_64 rng_;
    ParticleWorld world_;
    std::optional<Box> box_;
    std::function<bool(cplx)> excluded_;
};

}  // namespace flowy::physics
