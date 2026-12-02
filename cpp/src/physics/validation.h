// validation.h — checks of the whole scene (port of 1.x physics/validation.py check_scene).
//
// Ported in V2-03: every element's own checks, elements behind / on a wall, outside a sector's wedge, walls that
// leave no fluid, coincident singular points. Still to come: the image system's checks (V2-06: uniform flow
// parallel to the walls, truncated images, one sector only …) and the doublet alignment warning (V2-10).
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

}  // namespace flowy::physics
