// field.h — superposition of the elements (port of 1.x physics/field.py).
//
// The assignment's rule "superpose velocity components, not streamline images": the complex velocities of
// all enabled elements are added, w = Σ w_k, and only then u = Re w, v = −Im w. With symmetry walls (or a sector
// flow with other elements) the sum runs over the elements AND their wall images (physics/images.h): the walls
// become streamlines.
#pragma once

#include "physics/element.h"
#include "physics/images.h"

#include <optional>
#include <utility>
#include <vector>

namespace flowy::physics {

using Scene = std::vector<Element>;

bool imagesNeeded(const Scene &elements);            // walls, or a sector flow with other elements

cplx complexVelocity(const Scene &elements, cplx z); // w = Σ w_k over the enabled elements and their images
cplx complexPotential(const Scene &elements, cplx z);// F = Σ F_k
// the same with the images worked out once (buildImageSystem): for many points
cplx complexVelocity(const ImageSystem &system, cplx z);
cplx complexPotential(const ImageSystem &system, cplx z);
inline double u(cplx w) { return w.real(); }
inline double v(cplx w) { return -w.imag(); }

std::optional<double> referenceSpeed(const Scene &elements);   // |V∞| of the uniform flow(s); none → nullopt
double pressureCoefficient(cplx w, double vRef);                // Cp = 1 − (V / V∞)²

bool inFluid(const Scene &elements, cplx z);         // intersection of every element's fluid region
std::vector<cplx> singularPoints(const Scene &elements);
// index pairs (i, j) of enabled elements whose singular points coincide (e.g. a lifting cylinder's centre)
std::vector<std::pair<int, int>> coincidentSingularities(const Scene &elements, double tol = 1e-9);

}  // namespace flowy::physics
