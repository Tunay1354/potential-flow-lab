#include "physics/field.h"

namespace flowy::physics {

bool imagesNeeded(const Scene &elements) {
    int flows = 0;
    bool sector = false, wall = false;
    for (const Element &e : elements) {
        if (!e.enabled)
            continue;
        if (e.isBoundary())
            wall = true;
        else
            ++flows;
        if (e.type == ElementType::Sector)
            sector = true;
    }
    return wall || (sector && flows > 1);
}

cplx complexVelocity(const ImageSystem &system, cplx z) {
    cplx w = 0.0;
    for (const Flow &f : system.flows)
        w += flowVelocity(f, z);
    return w;
}

cplx complexPotential(const ImageSystem &system, cplx z) {
    cplx F = 0.0;
    for (const Flow &f : system.flows)
        F += flowPotential(f, z);
    return F;
}

cplx complexVelocity(const Scene &elements, cplx z) {
    if (!imagesNeeded(elements)) {               // (no images: the elements themselves, no image system made)
        cplx w = 0.0;
        for (const Element &e : elements)
            if (e.enabled && !e.isBoundary())
                w += complexVelocity(e, z);
        return w;
    }
    return complexVelocity(buildImageSystem(elements), z);
}

cplx complexPotential(const Scene &elements, cplx z) {
    if (!imagesNeeded(elements)) {
        cplx f = 0.0;
        for (const Element &e : elements)
            if (e.enabled && !e.isBoundary())
                f += complexPotential(e, z);
        return f;
    }
    return complexPotential(buildImageSystem(elements), z);
}

std::optional<double> referenceSpeed(const Scene &elements) {
    cplx total = 0.0;
    bool found = false;
    for (const Element &e : elements) {
        if (!e.enabled)
            continue;
        if (auto fv = freestreamVelocity(e)) {
            total += *fv;
            found = true;
        }
    }
    if (!found || std::abs(total) == 0)
        return std::nullopt;
    return std::abs(total);
}

double pressureCoefficient(cplx w, double vRef) {
    return 1.0 - (w.real() * w.real() + w.imag() * w.imag()) / (vRef * vRef);
}

bool inFluid(const Scene &elements, cplx z) {
    for (const Element &e : elements) {
        if (!e.enabled)
            continue;
        if (auto r = fluidRegion(e, z); r && !*r)
            return false;
    }
    return true;
}

std::vector<cplx> singularPoints(const Scene &elements) {
    std::vector<cplx> out;
    for (const Element &e : elements)
        if (e.enabled)
            for (cplx p : singularPoints(e))
                out.push_back(p);
    return out;
}

std::vector<std::pair<int, int>> coincidentSingularities(const Scene &elements, double tol) {
    std::vector<std::pair<int, int>> pairs;
    for (int i = 0; i < int(elements.size()); ++i) {
        if (!elements[i].enabled)
            continue;
        const auto a = singularPoints(elements[i]);
        for (int j = i + 1; j < int(elements.size()); ++j) {
            if (!elements[j].enabled)
                continue;
            const auto b = singularPoints(elements[j]);
            bool hit = false;
            for (cplx p : a)
                for (cplx q : b)
                    hit = hit || std::abs(p - q) < tol;
            if (hit)
                pairs.emplace_back(i, j);
        }
    }
    return pairs;
}

}  // namespace flowy::physics
