#include "physics/validation.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numbers>

namespace flowy::physics {

namespace {

std::string g4(double x) {                     // f"{x:.4g}"
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.4g", x);
    return buf;
}

std::string lower(std::string s) {
    for (char &c : s)
        if (c >= 'A' && c <= 'Z')
            c = char(c - 'A' + 'a');
    return s;
}

// Is the intersection of the walls' fluid half-planes non-empty? (candidate points, as 1.x)
bool fluidExists(const std::vector<const Element *> &walls) {
    double span = 0.0;
    for (const Element *a : walls)
        for (const Element *b : walls)
            span = std::max(span, std::abs(wallPoint(*a) - wallPoint(*b)));
    span += 1.0;
    std::vector<cplx> cand;
    for (const Element *w : walls)
        for (double t : {-1e3, -1.0, 0.0, 1.0, 1e3})
            cand.push_back(wallPoint(*w) + t * span * wallDirection(*w) + 1e-3 * span * wallNormal(*w));
    for (size_t a = 0; a < walls.size(); ++a)
        for (size_t b = a + 1; b < walls.size(); ++b) {
            const Element &wa = *walls[a], &wb = *walls[b];
            const double den = (std::conj(wallDirection(wa)) * wallDirection(wb)).imag();
            if (std::abs(den) < 1e-12)
                continue;
            const double t = (std::conj(wallDirection(wb)) * (wallPoint(wb) - wallPoint(wa))).imag() / (-den);
            const cplx x = wallPoint(wa) + t * wallDirection(wa);
            for (int k = 0; k < 16; ++k)
                cand.push_back(x + 1e-3 * span * std::exp(cplx(0, 2.0 * std::numbers::pi * k / 16)));
        }
    for (cplx c : cand) {
        bool ok = true;
        for (const Element *w : walls)
            ok = ok && signedDistance(*w, c) > 0;
        if (ok)
            return true;
    }
    return false;
}

}  // namespace

std::vector<SceneIssue> checkScene(const Scene &elements) {
    std::vector<SceneIssue> out;
    // 1) each element on its own
    for (int i = 0; i < int(elements.size()); ++i)
        for (const Issue &iss : check(elements[i]))
            out.push_back({i, iss});

    std::vector<int> act;
    std::vector<const Element *> walls;
    for (int i = 0; i < int(elements.size()); ++i)
        if (elements[i].enabled) {
            act.push_back(i);
            if (elements[i].isBoundary())
                walls.push_back(&elements[i]);
        }

    // 2) elements must be strictly on the fluid side of every wall
    for (int i : act) {
        const Element &e = elements[i];
        if (e.isBoundary())
            continue;
        for (cplx p : singularPoints(e))
            for (const Element *w : walls) {
                const double dist = signedDistance(*w, p);
                const double tol = 1e-9 * (1.0 + std::abs(p));
                const std::string name = e.info().name;
                if (std::abs(dist) <= tol)
                    out.push_back({i, {Severity::Error, name + " lies on the wall (θ_w = " + g4(w->v[P::W_THETA])
                                                            + "°); move it into the fluid."}});
                else if (dist < 0)
                    out.push_back({i, {Severity::Error, name + " is behind the wall (θ_w = " + g4(w->v[P::W_THETA])
                                                            + "°), outside the fluid."}});
            }
    }

    // 2b) the same for elements with a fluid region of their own (sector flow: inside the wedge)
    std::vector<int> domains;
    for (int i : act)
        if (!elements[i].isBoundary() && impliedWalls(elements[i]))
            domains.push_back(i);
    for (int i : act) {
        const Element &e = elements[i];
        if (e.isBoundary() || std::find(domains.begin(), domains.end(), i) != domains.end())
            continue;
        for (cplx p : markerPoints(e))
            for (int di : domains) {
                const Element &d = elements[di];
                const double dist = signedDistance(d, p);
                const double tol = 1e-9 * (1.0 + std::abs(p));
                const std::string name = e.info().name, dname = lower(d.info().name);
                if (std::abs(dist) <= tol)
                    out.push_back({i, {Severity::Error, name + " lies on a wall of the " + dname
                                                            + "; move it inside the wedge."}});
                else if (dist < 0)
                    out.push_back({i, {Severity::Error, name + " is outside the wedge of the " + dname
                                                            + " (outside the fluid)."}});
            }
    }

    // 3) the walls must leave some fluid
    if (walls.size() >= 2 && !fluidExists(walls))
        out.push_back({std::nullopt, {Severity::Error, "The walls leave no fluid region (check their fluid sides)."}});

    // 4) image system (uniform flow parallel to the walls, exact / truncated images, one sector only …)
    if (!walls.empty() || !domains.empty())
        for (const Issue &iss : buildImageSystem(elements).issues)
            out.push_back({std::nullopt, iss});

    // 5) doublet alignment: V2-10.

    // 6) coincident singular points (allowed, e.g. doublet + vortex at a cylinder centre)
    for (auto [i, j] : coincidentSingularities(elements))
        out.push_back({j, {Severity::Info, std::string(elements[j].info().name) + " is at the same point as ["
                                               + std::to_string(i + 1) + "] " + elements[i].info().name
                                               + ". This is allowed (e.g. doublet + vortex of a lifting cylinder); "
                                                 "the point itself is not plotted."}});
    return out;
}

}  // namespace flowy::physics
