// images.h — the method of images for symmetry walls (port of 1.x physics/images.py). No Qt here.
//
// buildImageSystem(elements) turns the user's elements into the terms that are actually summed: the enabled flow
// elements plus their images in every wall (walls themselves add no velocity).
//
//   * one wall                     → one level of images (exact)
//   * two walls meeting at π/k     → 2k − 1 images (exact), e.g. a 90° corner: 3
//   * other angles                 → an image falls inside the fluid: error (V·n = 0 cannot hold exactly)
//   * a channel (two parallel walls) with 0, 1 or 2 walls across it → infinite rows summed in closed form, e.g.
//     Σ 1/(z − a − nP) = (π/P) cot(π(z − a)/P); two walls across (a rectangle) repeat the rows every 2L, a few
//     copies each side (they die out like e^(−π d/H)); the sources inside a closed box must add up to zero
//   * 3 or more walls otherwise    → breadth-first reflections, truncated after 16 levels / 200 images (warning)
// A sector flow's sides are walls for the OTHER elements (its own flow is not imaged).
#pragma once

#include "physics/element.h"

#include <optional>
#include <vector>

namespace flowy::physics {

inline constexpr int DEFAULT_MAX_LEVELS = 16;
inline constexpr int MAX_IMAGES = 200;
inline constexpr double ROW_TOL = 1e-12;        // rectangle: the copies of a row left out are smaller than this
inline constexpr double PARALLEL_TOL = 1e-12;   // |sin| (|cos|) of the angle between walls counted as parallel (⟂)

// one summed term: an element, or that element repeated every `period` (closed form) and the row again at
// k · shift for k = −count … count (a rectangle)
struct Flow {
    Element e;
    bool periodic = false;
    cplx period = 0.0, shift = 0.0;
    int count = 0;
};

struct ImageSystem {
    std::vector<Flow> flows;                    // originals + images
    std::vector<Element> walls;                 // the walls the images are made for (a sector's sides too)
    int nImages = 0;                            // −1: infinitely many (rows)
    bool closed = true;                         // false: the series was truncated
    bool periodic = false;                      // a channel: rows in closed form
    std::vector<Issue> issues;
    bool exact() const;
};

ImageSystem buildImageSystem(const std::vector<Element> &elements, int maxLevels = DEFAULT_MAX_LEVELS,
                             int maxImages = MAX_IMAGES);

// the image of an element in a straight wall: a source of the same m, a vortex of −Γ, a doublet with δ* = 2θ_w − δ;
// nullopt = not imaged (a uniform flow parallel to the wall, a sector flow, a wall)
std::optional<Element> mirrored(const Element &e, const Element &wall);

// rows: Σ_n w(z − nP), Σ_n F(z − nP) (source, vortex, doublet)
cplx periodicVelocity(const Element &e, cplx z, cplx period);
cplx periodicPotential(const Element &e, cplx z, cplx period);
cplx stableCot(cplx u);                         // cot u without overflow for large |Im u|
cplx stableLogSin(cplx u);                      // log sin u without overflow (up to multiples of 2πi)

cplx flowVelocity(const Flow &f, cplx z);
cplx flowPotential(const Flow &f, cplx z);

}  // namespace flowy::physics
