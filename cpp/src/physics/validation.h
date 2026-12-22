// validation.h — checks of the whole scene (port of 1.x physics/validation.py check_scene).
//
// Every element's own checks, elements behind / on a wall, outside a sector's wedge, walls that leave no fluid, the
// image system's checks (V2-06: uniform flow parallel to the walls, truncated images, one sector only …), coincident
// singular points, doublets whose axis is not along the flow at them (V2-22).
#pragma once

#include "physics/field.h"

#include <optional>

namespace flowy::physics {

struct SceneIssue {
    std::optional<int> index;      // the element it is about (nullopt: the scene as a whole)
    Issue issue;
    bool isError() const { return issue.isError(); }
    bool operator==(const SceneIssue &) const = default;
};

std::vector<SceneIssue> checkScene(const Scene &elements);

// Doublets whose axis is not along the flow AT the doublet (made by the other elements; origin's doubletAlignment):
// the flow angle (°), the δ that fixes it (°), and whether only the uniform flow is there. Uniform flow + doublet is the
// flow past a cylinder only for δ = α; other elements turn the flow there too. Solid bodies uses the same test; the
// beaver's tour explains the warning. (1.x validation.doublet_misalignment)
struct Misalignment {
    double angle = 0.0, want = 0.0;
    bool onlyUniform = false;
};
std::vector<std::pair<int, Misalignment>> doubletMisalignment(const Scene &elements);

}  // namespace flowy::physics
