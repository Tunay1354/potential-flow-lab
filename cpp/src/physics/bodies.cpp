#include "physics/bodies.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <thread>
#include <tuple>

namespace flowy::physics {

int BodyMap::bodyAt(cplx z) const {
    if (rows <= 0 || cols <= 0)
        return 0;
    const double i = std::floor((z.real() - box.x0) / (box.x1 - box.x0) * cols);
    const double j = std::floor((z.imag() - box.y0) / (box.y1 - box.y0) * rows);
    if (!(i >= 0 && i < cols && j >= 0 && j < rows))
        return 0;
    return labels[size_t(j) * size_t(cols) + size_t(i)];
}

namespace {

// parameter range [t0, t1] of the segment p + t·d (0 ≤ t ≤ 1) inside [−margin, cols + margin] × [−margin, rows +
// margin] (Liang–Barsky); t0 > t1: outside (1.x _clip_segments, one segment)
void clipSegment(double px, double py, double dx, double dy, int cols, int rows, double margin, double &t0,
                 double &t1) {
    t0 = 0.0;
    t1 = 1.0;
    const double ps[2] = {px, py}, ds[2] = {dx, dy}, his[2] = {double(cols), double(rows)};
    for (int a = 0; a < 2; ++a) {
        const double p = ps[a], d = ds[a], hi = his[a];
        double lo_t, hi_t;
        if (d == 0) {
            const bool inside = p >= -margin && p <= hi + margin;
            lo_t = inside ? -INFINITY : INFINITY;
            hi_t = inside ? INFINITY : -INFINITY;
        } else {
            const double ta = (-margin - p) / d, tb = (hi + margin - p) / d;
            lo_t = std::min(ta, tb);
            hi_t = std::max(ta, tb);
        }
        t0 = std::max(t0, lo_t);
        t1 = std::min(t1, hi_t);
    }
    if (!(std::isfinite(px) && std::isfinite(py) && std::isfinite(dx) && std::isfinite(dy)))
        t1 = -1.0;
}

}  // namespace

std::vector<std::uint8_t> drawBarriers(const std::vector<std::vector<cplx>> &lines, const Box &box, int rows,
                                       int cols) {
    std::vector<std::uint8_t> out(size_t(rows) * size_t(cols), 0);
    const double sx = cols / (box.x1 - box.x0), sy = rows / (box.y1 - box.y0);
    auto mark = [&](double qx, double qy) {
        if (!(std::isfinite(qx) && std::isfinite(qy)))
            return;
        const double i = std::floor(qx), j = std::floor(qy);
        if (i >= 0 && i < cols && j >= 0 && j < rows)
            out[size_t(j) * size_t(cols) + size_t(i)] = 1;
    };
    for (const std::vector<cplx> &ln : lines) {
        if (ln.size() < 2)
            continue;
        const size_t m = ln.size();
        std::vector<double> px(m), py(m);
        for (size_t k = 0; k < m; ++k) {
            px[k] = (ln[k].real() - box.x0) * sx;
            py[k] = (ln[k].imag() - box.y0) * sy;
        }
        // samples k / n (k = 0 … n − 1) of every segment, less than a cell apart, only in the part inside the grid
        long total = 0;
        std::vector<long> n(m - 1);
        for (size_t s = 0; s + 1 < m; ++s) {
            const double seg = std::hypot(px[s + 1] - px[s], py[s + 1] - py[s]);
            n[s] = std::isfinite(seg) ? long(std::ceil(seg / 0.35)) : 0;
            total += n[s];
        }
        if (total == 0)
            continue;
        for (size_t s = 0; s + 1 < m; ++s) {
            if (n[s] <= 0)
                continue;
            const double dx = px[s + 1] - px[s], dy = py[s + 1] - py[s];
            double t0, t1;
            clipSegment(px[s], py[s], dx, dy, cols, rows, 2.0, t0, t1);
            if (!(t0 <= t1))
                continue;
            const long k0 = std::max(0L, long(std::floor(t0 * double(n[s]))));
            const long k1 = std::min(long(std::ceil(t1 * double(n[s]))), n[s] - 1);
            for (long k = k0; k <= k1; ++k) {
                const double t = double(k) / double(n[s]);
                mark(px[s] + t * (px[s + 1] - px[s]), py[s] + t * (py[s + 1] - py[s]));
            }
        }
        mark(px[m - 1], py[m - 1]);
    }
    return out;
}

int labelRegions(const std::vector<std::uint8_t> &free, int rows, int cols, std::vector<std::int32_t> &labels) {
    labels.assign(size_t(rows) * size_t(cols), 0);
    std::vector<std::int64_t> stack;
    int n = 0;
    for (int j0 = 0; j0 < rows; ++j0)
        for (int i0 = 0; i0 < cols; ++i0) {
            const std::int64_t k0 = std::int64_t(j0) * cols + i0;
            if (!free[size_t(k0)] || labels[size_t(k0)] != 0)
                continue;
            ++n;
            labels[size_t(k0)] = n;
            stack.assign(1, k0);
            while (!stack.empty()) {
                const std::int64_t k = stack.back();
                stack.pop_back();
                const std::int64_t j = k / cols, i = k % cols;
                auto visit = [&](bool ok, std::int64_t q) {
                    if (ok && free[size_t(q)] && labels[size_t(q)] == 0) {
                        labels[size_t(q)] = n;
                        stack.push_back(q);
                    }
                };
                visit(j > 0, k - cols);
                visit(j < rows - 1, k + cols);
                visit(i > 0, k - 1);
                visit(i < cols - 1, k + 1);
            }
        }
    return n;
}

namespace {

// what the classification needs of the regions (two passes over the cells, not every region's cell list): the cell
// counts, BODY_SAMPLES cells of every region with BODY_MIN_CELLS or more spread over it in raster order (1.x: at
// random), and the cells of the regions small enough to be slivers
struct Regions {
    std::vector<std::int64_t> count;
    std::vector<std::vector<std::int64_t>> samples, small;
};
Regions regionInfo(const std::vector<std::int32_t> &labels, int n, double smallLimit) {
    Regions r;
    r.count.assign(size_t(n) + 1, 0);
    for (std::int32_t l : labels)
        ++r.count[size_t(l)];
    r.samples.resize(size_t(n) + 1);
    r.small.resize(size_t(n) + 1);
    std::vector<std::int64_t> seen(size_t(n) + 1, 0);
    std::vector<size_t> next(size_t(n) + 1, 0);
    auto target = [&](size_t k, size_t s) {
        const auto c = size_t(r.count[k]);
        const size_t take = std::min<size_t>(BODY_SAMPLES, c);
        return s < take ? std::int64_t((2 * s + 1) * c / (2 * take)) : std::int64_t(-1);
    };
    for (size_t q = 0; q < labels.size(); ++q) {
        const size_t k = size_t(labels[q]);
        if (k == 0)
            continue;
        if (r.count[k] >= BODY_MIN_CELLS && seen[k] == target(k, next[k])) {
            r.samples[k].push_back(std::int64_t(q));
            ++next[k];
        }
        if (double(r.count[k]) <= smallLimit)
            r.small[k].push_back(std::int64_t(q));
        ++seen[k];
    }
    return r;
}

std::vector<bool> classify(const Scene &els, const Box &box, int n, int rows, int cols, const Regions &regions,
                           const BodyMap *hint) {
    std::vector<bool> body(size_t(n) + 1, false);
    std::vector<cplx> seeds;
    std::vector<int> owner;
    const double cw = (box.x1 - box.x0) / cols, ch = (box.y1 - box.y0) / rows;
    for (int k = 1; k <= n; ++k)
        for (std::int64_t pick : regions.samples[size_t(k)]) {               // (spread over the region)
            seeds.push_back(cplx(box.x0 + (double(pick % cols) + 0.5) * cw, box.y0 + (double(pick / cols) + 0.5) * ch));
            owner.push_back(k);
        }
    if (seeds.empty())
        return body;
    const double width = std::max(box.x1 - box.x0, box.y1 - box.y0);
    const ImageSystem sys = buildImageSystem(els);
    Ends found = traceEnds(els, sys, seeds, box, width, -1.0);
    // body fluid of a group without net outflow (a doublet, a Rankine oval) must go back into it: if it goes off to
    // the far field, it is a hair of free stream passing through (no body)
    const std::set<int> closed = noOutflowElements(els, sys);
    if (!closed.empty()) {
        std::vector<size_t> check;
        std::vector<cplx> again;
        for (size_t k = 0; k < seeds.size(); ++k)
            if (found.kind[k] == BODY && closed.count(found.element[k])) {
                check.push_back(k);
                again.push_back(seeds[k]);
            }
        if (!check.empty()) {
            const Ends goes = traceEnds(els, sys, again, box, width, 1.0);
            for (size_t j = 0; j < check.size(); ++j)
                if (goes.kind[j] == FAR)
                    found.kind[check[j]] = OPEN;
        }
    }
    // the votes: the most frequent known origin (ties: the smallest, as numpy's unique + argmax)
    std::map<int, std::array<int, 5>> votes;
    std::map<int, std::pair<int, int>> hintVotes;      // (inside, all)
    for (size_t k = 0; k < seeds.size(); ++k) {
        auto &v = votes[owner[k]];
        if (found.kind[k] != STOPPED)
            ++v[size_t(found.kind[k])];
        if (hint) {
            auto &h = hintVotes[owner[k]];
            h.first += hint->contains(seeds[k]) ? 1 : 0;
            ++h.second;
        }
    }
    for (const auto &[k, v] : votes) {
        int best = -1;
        for (int o = 0; o < 5; ++o)
            if (v[size_t(o)] > 0 && (best < 0 || v[size_t(o)] > v[size_t(best)]))
                best = o;
        if (best >= 0)
            body[size_t(k)] = best == BODY;
        else if (hint)                                       // nothing known: as in the coarse map
            body[size_t(k)] = double(hintVotes[k].first) / double(hintVotes[k].second) > 0.5;
    }
    return body;
}

// tiny regions surrounded mostly by body become body (1.x _absorb_slivers: a wedge of a few pixels next to the
// stagnation points of a practically closed body looked like a crack)
double sliverLimit(int rows, int cols) { return std::max(double(BODY_MIN_CELLS), SLIVER_SHARE * double(rows) * double(cols)); }

void absorbSlivers(const std::vector<std::int32_t> &labels, int n, int rows, int cols, const Regions &regions,
                   std::vector<bool> &body) {
    if (std::none_of(body.begin(), body.end(), [](bool b) { return b; }))
        return;
    for (int k = 1; k <= n; ++k) {
        const auto &c = regions.small[size_t(k)];
        if (c.empty() || body[size_t(k)])
            continue;
        std::int64_t r0 = rows, r1 = -1, c0 = cols, c1 = -1;
        for (std::int64_t q : c) {
            r0 = std::min(r0, q / cols);
            r1 = std::max(r1, q / cols);
            c0 = std::min(c0, q % cols);
            c1 = std::max(c1, q % cols);
        }
        // only a compact wedge: a long thin channel of free stream between two bodies is real and stays
        if (std::max(r1 - r0, c1 - c0) > SLIVER_LENGTH || r0 == 0 || c0 == 0 || r1 == rows - 1 || c1 == cols - 1)
            continue;
        long inBody = 0, near = 0;
        for (int dr = -SLIVER_REACH; dr <= SLIVER_REACH; ++dr)
            for (int dc = -SLIVER_REACH; dc <= SLIVER_REACH; ++dc) {
                if (dr == 0 && dc == 0)
                    continue;
                for (std::int64_t q : c) {
                    const std::int64_t rr = q / cols + dr, cc = q % cols + dc;
                    if (rr < 0 || rr >= rows || cc < 0 || cc >= cols)
                        continue;
                    const int l = labels[size_t(rr * cols + cc)];
                    if (l > 0 && l != k) {
                        ++near;
                        inBody += body[size_t(l)] ? 1 : 0;
                    }
                }
            }
        if (near > 0 && double(inBody) / double(near) > 0.5)
            body[size_t(k)] = true;
    }
}

}  // namespace

std::optional<BodyMap> bodyMap(const Scene &elements, const Box &box, int rows, int cols,
                               const std::vector<std::vector<cplx>> &lines, const BodyMap *hint) {
    const Scene els = activeElements(elements);
    if (!hasFreeStream(els) || rows <= 0 || cols <= 0)
        return std::nullopt;
    const size_t N = size_t(rows) * size_t(cols);
    std::vector<std::uint8_t> solid(N, 0);
    if (std::any_of(els.begin(), els.end(), [](const Element &e) { return fluidRegion(e, cplx(0, 0)).has_value(); })) {
        const double cw = (box.x1 - box.x0) / cols, ch = (box.y1 - box.y0) / rows;
        const int T = int(std::max(1u, std::min(16u, std::thread::hardware_concurrency())));
        std::vector<std::thread> pool;
        for (int t = 0; t < T; ++t)
            pool.emplace_back([&, t] {
                for (int j = t; j < rows; j += T)
                    for (int i = 0; i < cols; ++i)
                        solid[size_t(j) * cols + size_t(i)] =
                            !inFluid(els, cplx(box.x0 + (i + 0.5) * cw, box.y0 + (j + 0.5) * ch));
            });
        for (std::thread &th : pool)
            th.join();
    }
    const std::vector<std::uint8_t> barrier = drawBarriers(lines, box, rows, cols);
    std::vector<std::uint8_t> free(N);
    for (size_t k = 0; k < N; ++k)
        free[k] = !barrier[k] && !solid[k];
    std::vector<std::int32_t> labels;
    const int n = labelRegions(free, rows, cols, labels);
    const Regions regions = regionInfo(labels, n, sliverLimit(rows, cols));
    std::vector<bool> body = classify(els, box, n, rows, cols, regions, hint);
    absorbSlivers(labels, n, rows, cols, regions, body);
    std::vector<std::int32_t> numbers(size_t(n) + 1, 0);
    int count = 0;
    for (int k = 1; k <= n; ++k)
        if (body[size_t(k)])
            numbers[size_t(k)] = ++count;
    BodyMap out;
    out.box = box;
    out.rows = rows;
    out.cols = cols;
    out.count = count;
    out.labels.resize(N);
    for (size_t k = 0; k < N; ++k)
        out.labels[k] = numbers[size_t(labels[k])];
    // over the barrier cells next to a body (twice, in 1.x's order: up, down, right, left; only barrier cells change)
    std::vector<std::int64_t> bar;
    for (size_t k = 0; k < N; ++k)
        if (barrier[k])
            bar.push_back(std::int64_t(k));
    std::vector<std::int32_t> grow(bar.size());
    for (int pass = 0; pass < 2; ++pass) {
        for (size_t b = 0; b < bar.size(); ++b)
            grow[b] = out.labels[size_t(bar[b])];
        auto step = [&](int dr, int dc) {        // dst = src + (dr, dc)
            for (size_t b = 0; b < bar.size(); ++b) {
                const std::int64_t d = bar[b], r = d / cols, c = d % cols;
                const std::int64_t sr = r - dr, sc = c - dc;
                if (sr < 0 || sr >= rows || sc < 0 || sc >= cols)
                    continue;
                const std::int32_t from = out.labels[size_t(sr * cols + sc)];
                if (grow[b] == 0 && from > 0)
                    grow[b] = from;
            }
        };
        step(1, 0);
        step(-1, 0);
        step(0, 1);
        step(0, -1);
        for (size_t b = 0; b < bar.size(); ++b)
            out.labels[size_t(bar[b])] = grow[b];
    }
    return out;
}

std::optional<BodyMap> sceneMap(const Scene &elements, const FlowFeatures &scene, int cells) {
    if (scene.dividing.empty())
        return std::nullopt;
    const Box &r = scene.region;
    const double w = r.x1 - r.x0, h = r.y1 - r.y0;
    const int rows = std::max(8, int(std::nearbyint(cells * h / std::max(w, h))));
    const int cols = std::max(8, int(std::nearbyint(cells * w / std::max(w, h))));
    std::vector<std::vector<cplx>> lines = scene.dividing;
    lines.insert(lines.end(), scene.inner.begin(), scene.inner.end());
    return bodyMap(elements, r, rows, cols, lines);
}

namespace {

// in place: short runs of 0 between two runs of the same body on the same side take that value (1.x _bridge)
void bridge(std::vector<int> &side, const std::vector<double> &s, double gap) {
    size_t k = 0;
    const size_t n = side.size();
    while (k < n) {
        if (side[k] != 0) {
            ++k;
            continue;
        }
        size_t j = k;
        while (j < n && side[j] == 0)
            ++j;
        if (k > 0 && j < n && side[k - 1] == side[j] && s[j] - s[k - 1] <= gap)
            std::fill(side.begin() + long(k), side.begin() + long(j), side[j]);
        k = j;
    }
}

double length(const std::vector<cplx> &z) {
    double L = 0;
    for (size_t k = 1; k < z.size(); ++k)
        L += std::abs(z[k] - z[k - 1]);
    return L;
}

}  // namespace

std::vector<SurfacePiece> surfacePieces(const BodyMap &map, const std::vector<std::vector<cplx>> &lines) {
    const double cell = std::max((map.box.x1 - map.box.x0) / map.cols, (map.box.y1 - map.box.y0) / map.rows);
    const double probe = BODY_PROBE_CELLS * cell;
    std::vector<SurfacePiece> pieces;
    for (const std::vector<cplx> &z : lines) {
        const size_t n = z.size();
        if (n < 2)
            continue;
        std::vector<int> side(n);
        std::vector<double> s(n, 0.0);
        for (size_t k = 0; k < n; ++k) {
            // numpy.gradient: central differences inside, one-sided at the ends
            const cplx t = k == 0 ? z[1] - z[0] : k == n - 1 ? z[n - 1] - z[n - 2] : (z[k + 1] - z[k - 1]) / 2.0;
            const double a = std::abs(t);
            const cplx nrm = cplx(0, 1) * t / (a > 0 ? a : 1.0);          // left normal
            const int left = map.bodyAt(z[k] + probe * nrm), right = map.bodyAt(z[k] - probe * nrm);
            side[k] = left > 0 && right == 0 ? left : right > 0 && left == 0 ? -right : 0;
            if (k > 0)
                s[k] = s[k - 1] + std::abs(z[k] - z[k - 1]);
        }
        bridge(side, s, GAP_CELLS * cell);
        size_t k = 0;
        while (k < n) {
            if (side[k] == 0) {
                ++k;
                continue;
            }
            size_t j = k;
            while (j + 1 < n && side[j + 1] == side[k])
                ++j;
            if (j > k) {
                SurfacePiece p;
                p.body = std::abs(side[k]);
                p.pts.assign(z.begin() + long(k), z.begin() + long(j) + 1);
                if (side[k] < 0)
                    std::reverse(p.pts.begin(), p.pts.end());
                pieces.push_back(std::move(p));
            }
            k = j + 1;
        }
    }
    std::stable_sort(pieces.begin(), pieces.end(),
                     [](const SurfacePiece &a, const SurfacePiece &b) { return length(a.pts) > length(b.pts); });
    std::vector<SurfacePiece> kept;
    const double tol = 2.0 * probe;
    for (SurfacePiece &p : pieces) {
        bool repeat = false;
        for (const SurfacePiece &q : kept) {
            if (q.body != p.body)
                continue;
            const size_t stride = std::max<size_t>(1, q.pts.size() / 400);
            std::vector<double> d(p.pts.size());
            for (size_t i = 0; i < p.pts.size(); ++i) {
                double best = INFINITY;
                for (size_t m = 0; m < q.pts.size(); m += stride)
                    best = std::min(best, std::abs(p.pts[i] - q.pts[m]));
                d[i] = best;
            }
            // numpy.median: the middle value, or the mean of the middle two
            std::sort(d.begin(), d.end());
            const size_t h = d.size();
            const double med = h % 2 ? d[h / 2] : 0.5 * (d[h / 2 - 1] + d[h / 2]);
            if (med < tol) {
                repeat = true;
                break;
            }
        }
        if (!repeat)
            kept.push_back(std::move(p));
    }
    return kept;
}

std::vector<std::vector<cplx>> bodyOutline(const std::vector<SurfacePiece> &pieces,
                                           const std::vector<cplx> &stagnation, double reach) {
    std::vector<std::vector<cplx>> out;
    // a body surface runs through its stagnation points, but next to them a piece can stop a few pixels short
    for (const SurfacePiece &p : pieces) {
        std::vector<cplx> z = p.pts;
        if (!stagnation.empty() && z.size() >= 2) {
            for (int end = 0; end < 2; ++end) {
                const cplx e = end == 0 ? z.front() : z.back();
                double best = INFINITY;
                cplx at{};
                for (const cplx &s : stagnation)
                    if (std::abs(s - e) < best) {
                        best = std::abs(s - e);
                        at = s;
                    }
                if (best > 1e-12 && best < reach) {
                    if (end == 0)
                        z.insert(z.begin(), at);
                    else
                        z.push_back(at);
                }
            }
        }
        out.push_back(std::move(z));
    }
    // short bridges between piece ends near each other (each end once, nearest first): the surface of a practically
    // closed body changes from one line to another a few pixels before a stagnation point
    std::vector<std::pair<size_t, cplx>> ends;
    const size_t np = out.size();
    for (size_t k = 0; k < np; ++k)
        if (out[k].size() >= 2) {
            ends.push_back({k, out[k].front()});
            ends.push_back({k, out[k].back()});
        }
    std::vector<std::tuple<double, size_t, size_t>> pairs;
    for (size_t a = 0; a < ends.size(); ++a)
        for (size_t b = a + 1; b < ends.size(); ++b)
            if (ends[a].first != ends[b].first) {
                const double d = std::abs(ends[a].second - ends[b].second);
                if (d > 1e-12 && d < reach)
                    pairs.push_back({d, a, b});
            }
    std::sort(pairs.begin(), pairs.end());
    std::vector<bool> used(ends.size(), false);
    for (const auto &[d, a, b] : pairs) {
        if (used[a] || used[b])
            continue;
        used[a] = used[b] = true;
        out.push_back({ends[a].second, ends[b].second});
    }
    return out;
}

}  // namespace flowy::physics
