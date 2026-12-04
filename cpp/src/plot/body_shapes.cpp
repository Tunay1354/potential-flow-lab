#include "plot/body_shapes.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <unordered_map>

namespace flowy::plot {

using physics::cplx;

std::vector<std::vector<cplx>> maskLoops(const physics::BodyMap &map) {
    // the values at the cells' centres, padded: one ring with the edge cells' values (1.x np.pad mode "edge"), then
    // one ring of 0 so every loop closes (outside the region: the drawing is clipped to it)
    const int R = map.rows, C = map.cols;
    const int PH = R + 4, PW = C + 4;
    std::vector<std::uint8_t> pad(size_t(PH) * size_t(PW), 0);
    for (int pj = 1; pj < PH - 1; ++pj) {
        const int j = std::clamp(pj - 2, 0, R - 1);
        for (int pi = 1; pi < PW - 1; ++pi)
            pad[size_t(pj) * PW + size_t(pi)] = map.labels[size_t(j) * size_t(C) + size_t(std::clamp(pi - 2, 0, C - 1))] > 0;
    }
    auto inside = [&](int pi, int pj) -> int { return pad[size_t(pj) * PW + size_t(pi)]; };
    const double cw = (map.box.x1 - map.box.x0) / C, ch = (map.box.y1 - map.box.y0) / R;
    auto cx = [&](double pi) { return map.box.x0 + (pi - 2.0 + 0.5) * cw; };
    auto cy = [&](double pj) { return map.box.y0 + (pj - 2.0 + 0.5) * ch; };
    // a crossing point: the middle of a horizontal (between (pi, pj) and (pi + 1, pj)) or vertical edge
    auto H = [&](int pi, int pj) { return 2 * (std::int64_t(pj) * PW + pi); };
    auto V = [&](int pi, int pj) { return 2 * (std::int64_t(pj) * PW + pi) + 1; };
    auto point = [&](std::int64_t id) {
        const std::int64_t cell = id / 2;
        const int pi = int(cell % PW), pj = int(cell / PW);
        return id % 2 == 0 ? cplx(cx(pi + 0.5), cy(pj)) : cplx(cx(pi), cy(pj + 0.5));
    };
    std::vector<std::array<std::int64_t, 2>> segs;
    std::unordered_map<std::int64_t, std::array<int, 2>> at;     // crossing → its two segments
    auto add = [&](std::int64_t a, std::int64_t b) {
        const int s = int(segs.size());
        segs.push_back({a, b});
        for (std::int64_t e : {a, b}) {
            auto [it, fresh] = at.try_emplace(e, std::array<int, 2>{s, -1});
            if (!fresh)
                it->second[1] = s;
        }
    };
    for (int pj = 0; pj + 1 < PH; ++pj)
        for (int pi = 0; pi + 1 < PW; ++pi) {
            const int bl = inside(pi, pj), br = inside(pi + 1, pj), tr = inside(pi + 1, pj + 1),
                      tl = inside(pi, pj + 1);
            const int k = bl | br << 1 | tr << 2 | tl << 3;
            if (k == 0 || k == 15)
                continue;
            const std::int64_t b = H(pi, pj), t = H(pi, pj + 1), l = V(pi, pj), r = V(pi + 1, pj);
            switch (k) {
            case 1: case 14: add(l, b); break;
            case 2: case 13: add(b, r); break;
            case 4: case 11: add(r, t); break;
            case 8: case 7: add(t, l); break;
            case 3: case 12: add(l, r); break;
            case 6: case 9: add(b, t); break;
            case 5: add(l, b); add(t, r); break;          // (diagonal corners inside: kept apart, as 4-neighbours)
            case 10: add(b, r); add(l, t); break;
            default: break;
            }
        }
    // join the segments into loops
    std::vector<std::vector<cplx>> loops;
    std::vector<bool> used(segs.size(), false);
    for (size_t s0 = 0; s0 < segs.size(); ++s0) {
        if (used[s0])
            continue;
        std::vector<cplx> loop;
        size_t s = s0;
        std::int64_t from = segs[s0][0];
        loop.push_back(point(from));
        while (!used[s]) {
            used[s] = true;
            const std::int64_t to = segs[s][0] == from ? segs[s][1] : segs[s][0];
            loop.push_back(point(to));
            const auto &pair = at[to];
            const int next = pair[0] == int(s) ? pair[1] : pair[0];
            if (next < 0)
                break;
            from = to;
            s = size_t(next);
        }
        // straight runs: their middle points add nothing
        std::vector<cplx> out;
        for (size_t k = 0; k < loop.size(); ++k) {
            if (out.size() >= 2) {
                const cplx a = out[out.size() - 2], b = out.back(), c = loop[k];
                if (std::abs(((b - a) * std::conj(c - b)).imag()) <= 1e-12 * std::norm(c - a)) {
                    out.back() = c;
                    continue;
                }
            }
            out.push_back(loop[k]);
        }
        if (out.size() >= 3)
            loops.push_back(std::move(out));
    }
    return loops;
}

namespace {

// the fill's loop points within `reach` of the drawn surface moved onto it: the fill's edge then lies under the edge
// line exactly (not a cell's staircase), also when zoomed in before the next map
void snapToOutline(std::vector<std::vector<cplx>> &loops, const std::vector<std::vector<cplx>> &outline, double reach) {
    if (outline.empty() || !(reach > 0))
        return;
    // the segments in a grid of buckets `reach` wide
    struct Seg {
        cplx a, b;
    };
    std::vector<Seg> segs;
    std::unordered_map<std::int64_t, std::vector<int>> grid;
    auto key = [&](double x, double y) {
        return (std::int64_t(std::floor(x / reach)) << 32) ^ (std::int64_t(std::floor(y / reach)) & 0xffffffff);
    };
    for (const auto &ln : outline)
        for (size_t k = 0; k + 1 < ln.size(); ++k) {
            const int id = int(segs.size());
            segs.push_back({ln[k], ln[k + 1]});
            const double x0 = std::min(ln[k].real(), ln[k + 1].real()), x1 = std::max(ln[k].real(), ln[k + 1].real());
            const double y0 = std::min(ln[k].imag(), ln[k + 1].imag()), y1 = std::max(ln[k].imag(), ln[k + 1].imag());
            if ((x1 - x0) > 64 * reach || (y1 - y0) > 64 * reach)
                continue;                                    // (a very long chord: far from the cells)
            for (double x = std::floor(x0 / reach) * reach; x <= x1 + reach; x += reach)
                for (double y = std::floor(y0 / reach) * reach; y <= y1 + reach; y += reach)
                    grid[key(x, y)].push_back(id);
        }
    for (auto &loop : loops)
        for (cplx &p : loop) {
            const auto it = grid.find(key(p.real(), p.imag()));
            if (it == grid.end())
                continue;
            double best = reach;
            cplx to = p;
            for (int id : it->second) {
                const cplx a = segs[size_t(id)].a, d = segs[size_t(id)].b - a;
                const double L2 = std::norm(d);
                const double t = L2 > 0 ? std::clamp(((p - a) * std::conj(d)).real() / L2, 0.0, 1.0) : 0.0;
                const cplx q = a + t * d;
                if (std::abs(q - p) < best) {
                    best = std::abs(q - p);
                    to = q;
                }
            }
            p = to;
        }
}

}  // namespace

BodyShapes makeBodyShapes(const physics::Scene &elements, const physics::FlowFeatures &features, const physics::Box &region,
                          int rows, int cols, const physics::BodyMap *hint) {
    BodyShapes out;
    std::vector<std::vector<cplx>> lines = features.dividing;
    lines.insert(lines.end(), features.inner.begin(), features.inner.end());
    const auto map = physics::bodyMap(elements, region, rows, cols, lines, hint);
    if (!map || map->count == 0)
        return out;
    out.count = map->count;
    out.fill = maskLoops(*map);
    const double cell = std::max(region.width() / cols, region.height() / rows);
    std::vector<cplx> stag;
    for (const physics::StagnationPoint &p : features.points)
        stag.push_back(p.z);
    out.edge = physics::bodyOutline(physics::surfacePieces(*map, features.dividing), stag, BODY_JOIN_CELLS * cell);
    snapToOutline(out.fill, out.edge, 1.5 * cell);
    const physics::ImageSystem sys = physics::buildImageSystem(physics::activeElements(elements));
    for (const std::vector<cplx> &ln : out.edge) {
        std::vector<cplx> t(ln.size());
        if (ln.size() > 2)                                   // (a bridge of two points: straight)
            for (size_t k = 0; k < ln.size(); ++k) {
                const cplx u = std::conj(physics::complexVelocity(sys, ln[k]));
                const double a = std::abs(u);
                if (std::isfinite(a) && a > 0)
                    t[k] = u / a;
            }
        out.edgeTangents.push_back(std::move(t));
    }
    return out;
}

}  // namespace flowy::plot
