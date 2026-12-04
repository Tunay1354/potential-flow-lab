#include "physics/surface.h"

#include "physics/numpy_sum.h"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <set>

namespace flowy::physics {

namespace {

constexpr double PI = std::numbers::pi;

// numpy.linspace(a, b, n, endpoint): a + i · step, the last exactly b with the end point
std::vector<double> linspace(double a, double b, int n, bool endpoint = true) {
    std::vector<double> out(size_t(std::max(n, 0)));
    if (n <= 0)
        return out;
    const int div = endpoint ? n - 1 : n;
    const double step = div > 0 ? (b - a) / div : 0.0;
    for (int i = 0; i < n; ++i)
        out[size_t(i)] = double(i) * step + a;
    if (endpoint && n > 1)
        out.back() = b;
    return out;
}

// numpy.interp(t, xp, fp) for a rising xp (repeats allowed): xp[j] ≤ t < xp[j + 1], the ends held
double interp(double t, const std::vector<double> &xp, const std::vector<double> &fp) {
    const size_t n = xp.size();
    if (t >= xp[n - 1])
        return fp[n - 1];
    if (t <= xp[0])
        return t < xp[0] ? fp[0] : fp[0];
    const size_t j = size_t(std::upper_bound(xp.begin(), xp.end(), t) - xp.begin()) - 1;
    const double slope = (fp[j + 1] - fp[j]) / (xp[j + 1] - xp[j]);
    double r = slope * (t - xp[j]) + fp[j];
    if (std::isnan(r)) {
        r = slope * (t - xp[j + 1]) + fp[j + 1];
        if (std::isnan(r) && fp[j] == fp[j + 1])
            r = fp[j];
    }
    return r;
}

std::vector<double> arc(const std::vector<cplx> &z) {
    std::vector<double> s(z.size(), 0.0);
    for (size_t k = 1; k < z.size(); ++k)
        s[k] = s[k - 1] + std::abs(z[k] - z[k - 1]);
    return s;
}

std::vector<cplx> velocityAt(const ImageSystem &sys, const std::vector<cplx> &z) {
    std::vector<cplx> out(z.size());
    for (size_t k = 0; k < z.size(); ++k)
        out[k] = std::conj(complexVelocity(sys, z[k]));
    return out;
}

bool same(cplx p, cplx q) { return std::abs(p - q) < 1e-9 * (1.0 + std::abs(p)); }

cplx centroid(const std::vector<cplx> &z) {
    // (numpy's sums: the same digits as 1.x)
    const size_t n = z.size();
    std::vector<double> cross(n), xs(n), ys(n);
    for (size_t k = 0; k < n; ++k) {
        const cplx a = z[k], b = z[(k + 1) % n];
        cross[k] = a.real() * b.imag() - b.real() * a.imag();
    }
    const double area = 0.5 * npSum(cross);
    if (std::abs(area) < 1e-15)
        return npSum(z) / double(n);
    for (size_t k = 0; k < n; ++k) {
        const cplx a = z[k], b = z[(k + 1) % n];
        xs[k] = (a.real() + b.real()) * cross[k];
        ys[k] = (a.imag() + b.imag()) * cross[k];
    }
    return {npSum(xs) / (6.0 * area), npSum(ys) / (6.0 * area)};
}

// points evenly spaced along the polyline, about ds apart (64 … SURFACE_MAX_POINTS)
std::vector<cplx> resample(const std::vector<cplx> &z, bool closed, double ds) {
    std::vector<cplx> zz = z;
    if (closed)
        zz.push_back(z[0]);
    const std::vector<double> s = arc(zz);
    const double total = s.back();
    const int n = int(std::clamp(total / std::max(ds, 1e-12), 64.0, double(SURFACE_MAX_POINTS)));
    std::vector<double> xs(zz.size()), ys(zz.size());
    for (size_t k = 0; k < zz.size(); ++k) {
        xs[k] = zz[k].real();
        ys[k] = zz[k].imag();
    }
    std::vector<cplx> out;
    for (double t : linspace(0.0, total, n, !closed))
        out.push_back(cplx(interp(t, s, xs), interp(t, s, ys)));
    return out;
}

double median(std::vector<double> d) {
    std::sort(d.begin(), d.end());
    const size_t h = d.size();
    return h % 2 ? d[h / 2] : 0.5 * (d[h / 2 - 1] + d[h / 2]);
}

struct Piece {
    int body;
    std::vector<cplx> z;
};

// a surface traced from both of its stagnation points is there twice: keep the longer copy (1.x _drop_repeats)
std::vector<Piece> dropRepeats(std::vector<Piece> pieces, double tol) {
    std::stable_sort(pieces.begin(), pieces.end(),
                     [](const Piece &a, const Piece &b) { return npLength(a.z) > npLength(b.z); });
    // two copies of one surface (traced from either end) are as long to the last digits: then the one without a long
    // first chord from its stagnation point goes first (1.x: whichever the rounding made longer)
    auto maxStep = [](const std::vector<cplx> &z) {
        double m = 0;
        for (size_t k = 1; k < z.size(); ++k)
            m = std::max(m, std::abs(z[k] - z[k - 1]));
        return m;
    };
    for (size_t k = 0; k + 1 < pieces.size(); ++k) {
        const double a = npLength(pieces[k].z), b = npLength(pieces[k + 1].z);
        if (pieces[k].body == pieces[k + 1].body && std::abs(a - b) <= 1e-9 * std::max(a, b)
            && maxStep(pieces[k + 1].z) < maxStep(pieces[k].z))
            std::swap(pieces[k], pieces[k + 1]);
    }
    std::vector<Piece> kept;
    for (Piece &p : pieces) {
        const size_t sub = std::max<size_t>(1, p.z.size() / 200);
        bool repeat = false;
        for (const Piece &q : kept) {
            if (q.body != p.body)
                continue;
            const size_t stride = std::max<size_t>(1, q.z.size() / 400);
            std::vector<double> d;
            for (size_t i = 0; i < p.z.size(); i += sub) {
                double best = INFINITY;
                for (size_t m = 0; m < q.z.size(); m += stride)
                    best = std::min(best, std::abs(p.z[i] - q.z[m]));
                d.push_back(best);
            }
            if (median(d) < tol) {
                repeat = true;
                break;
            }
        }
        if (!repeat)
            kept.push_back(std::move(p));
    }
    return kept;
}

// the parts of the dividing streamlines that are a body surface, body on their left (1.x _surface_parts): each side
// looked up in the body map; where BOTH sides are body of two different regions, the sides are tested by tracing the
// streamline just beside the line back to where it starts
std::vector<Piece> surfaceParts(const Scene &els, const ImageSystem &sys, const BodyMap &bmap,
                                const std::vector<std::vector<cplx>> &lines, const Box &box, double scale, double cell) {
    const double L = std::max(box.x1 - box.x0, box.y1 - box.y0);
    const double probe = BODY_PROBE_CELLS * cell;
    std::vector<std::vector<int>> flags(lines.size());
    struct Ask {
        size_t line, k;
        int lid, rid;
        cplx n;
    };
    std::vector<Ask> ask;
    std::map<size_t, std::vector<size_t>> ambiguous;
    for (size_t li = 0; li < lines.size(); ++li) {
        const std::vector<cplx> &z = lines[li];
        const size_t m = z.size();
        if (m < 2)
            continue;
        std::vector<int> f(m);
        std::vector<int> left(m), right(m);
        std::vector<cplx> nrm(m);
        std::vector<size_t> both;
        for (size_t k = 0; k < m; ++k) {
            const cplx t = k == 0 ? z[1] - z[0] : k == m - 1 ? z[m - 1] - z[m - 2] : (z[k + 1] - z[k - 1]) / 2.0;
            const double a = std::abs(t);
            nrm[k] = cplx(0, 1) * t / (a > 0 ? a : 1.0);
            left[k] = bmap.bodyAt(z[k] + probe * nrm[k]);
            right[k] = bmap.bodyAt(z[k] - probe * nrm[k]);
            f[k] = left[k] > 0 && right[k] == 0 ? left[k] : right[k] > 0 && left[k] == 0 ? -right[k] : 0;
            if (left[k] > 0 && right[k] > 0 && left[k] != right[k])
                both.push_back(k);
        }
        if (!both.empty()) {
            ambiguous[li] = both;
            const int count = int(std::min<size_t>(SIDE_SAMPLES, both.size()));
            std::set<size_t> picks;                          // numpy: unique(linspace(…).astype(int))
            for (double v : linspace(0.0, double(both.size() - 1), count))
                picks.insert(size_t(v));
            for (size_t i : picks) {
                const size_t k = both[i];
                ask.push_back({li, k, left[k], right[k], nrm[k]});
            }
        }
        flags[li] = std::move(f);
    }
    if (!ask.empty()) {
        std::vector<std::vector<cplx>> every(lines.size());
        for (size_t li = 0; li < lines.size(); ++li) {
            const size_t stride = std::max<size_t>(1, lines[li].size() / 300);
            for (size_t k = 0; k < lines[li].size(); k += stride)
                every[li].push_back(lines[li][k]);
        }
        std::vector<cplx> probes;
        std::vector<double> eps;
        std::vector<size_t> keep;
        for (size_t q = 0; q < ask.size(); ++q) {
            const Ask &a = ask[q];
            const cplx p = lines[a.line][a.k];
            double gap = INFINITY;
            bool any = false;
            for (size_t lj = 0; lj < lines.size(); ++lj)
                if (lj != a.line)
                    for (const cplx &w : every[lj]) {
                        gap = std::min(gap, std::abs(w - p));
                        any = true;
                    }
            if (!any)
                gap = L;
            if (gap < MIN_GAP * L)
                continue;                  // where the lines meet (a stagnation point): the neighbours tell
            const double e = std::clamp(0.3 * gap, 1e-4 * L, 4e-3 * L);
            probes.push_back(p + e * a.n);
            probes.push_back(p - e * a.n);
            eps.push_back(e);
            eps.push_back(e);
            keep.push_back(q);
        }
        if (!probes.empty()) {
            std::vector<Origin> kinds(probes.size(), STOPPED);
            std::map<int, std::vector<size_t>> byLevel;       // tracer ≈ 40 × the offset (sorted levels)
            for (size_t i = 0; i < probes.size(); ++i)
                byLevel[int(std::nearbyint(std::log2(std::min(40.0 * eps[i], scale))))].push_back(i);
            for (const auto &[lev, idx] : byLevel) {
                std::vector<cplx> z;
                for (size_t i : idx)
                    z.push_back(probes[i]);
                const Ends got = traceEnds(els, sys, z, box, std::ldexp(1.0, lev), -1.0);
                for (size_t j = 0; j < idx.size(); ++j)
                    kinds[idx[j]] = got.kind[j];
            }
            std::map<size_t, std::vector<std::pair<size_t, int>>> decided;   // line → (point, flag)
            for (size_t j = 0; j < keep.size(); ++j) {
                const Ask &a = ask[keep[j]];
                const bool b0 = kinds[2 * j] == BODY, b1 = kinds[2 * j + 1] == BODY;
                decided[a.line].push_back({a.k, b0 && !b1 ? a.lid : b1 && !b0 ? -a.rid : 0});
            }
            for (const auto &[li, items] : decided) {     // each ambiguous point: its nearest test
                std::vector<int> &f = flags[li];
                for (size_t k : ambiguous[li]) {
                    size_t best = 0;
                    long bestD = -1;
                    for (size_t i = 0; i < items.size(); ++i) {
                        const long d = std::labs(long(k) - long(items[i].first));
                        if (bestD < 0 || d < bestD) {
                            bestD = d;
                            best = i;
                        }
                    }
                    f[k] = items[best].second;
                }
            }
        }
    }
    std::vector<Piece> out;
    for (size_t li = 0; li < lines.size(); ++li) {
        const std::vector<int> &f = flags[li];
        const std::vector<cplx> &z = lines[li];
        size_t k = 0;
        while (k < f.size()) {
            if (f[k] == 0) {
                ++k;
                continue;
            }
            size_t j = k;
            while (j + 1 < f.size() && f[j + 1] == f[k])
                ++j;
            if (j > k) {
                Piece p{std::abs(f[k]), std::vector<cplx>(z.begin() + long(k), z.begin() + long(j) + 1)};
                if (f[k] < 0)
                    std::reverse(p.z.begin(), p.z.end());
                out.push_back(std::move(p));
            }
            k = j + 1;
        }
    }
    return dropRepeats(std::move(out), 2.0 * probe);
}

// join pieces end to start into outlines (1.x _outlines): a link from the end of a piece to the start of another (or
// of itself: closed) when they are less than `tol` apart, or both within `reach` of one stagnation point (put between
// them); cheapest links first, a link between two body regions costs more
std::vector<std::pair<std::vector<cplx>, bool>> outlines(const std::vector<Piece> &pieces,
                                                         const std::vector<cplx> &stag, double tol, double reach) {
    const size_t n = pieces.size();
    struct Link {
        double cost;
        size_t i, j;
        std::optional<cplx> via;
    };
    std::vector<Link> links;
    for (size_t i = 0; i < n; ++i) {
        const cplx e = pieces[i].z.back();
        for (size_t j = 0; j < n; ++j) {
            const cplx st = pieces[j].z.front();
            double d = std::abs(e - st);
            std::optional<cplx> via;
            if (d > tol || pieces[i].body != pieces[j].body) {
                if (stag.empty())
                    continue;
                size_t k = 0;
                double best = INFINITY;
                for (size_t q = 0; q < stag.size(); ++q) {
                    const double ds = std::abs(stag[q] - e) + std::abs(stag[q] - st);
                    if (ds < best) {
                        best = ds;
                        k = q;
                    }
                }
                if (std::abs(stag[k] - e) > reach || std::abs(stag[k] - st) > reach)
                    continue;
                via = stag[k];
                d = best;
            }
            links.push_back({d + (pieces[i].body == pieces[j].body ? 0.0 : 2.0 * reach), i, j, via});
        }
    }
    std::stable_sort(links.begin(), links.end(), [](const Link &a, const Link &b) { return a.cost < b.cost; });
    std::map<size_t, std::pair<size_t, std::optional<cplx>>> nxt;
    std::set<size_t> prev;
    for (const Link &l : links) {
        if (nxt.count(l.i) || prev.count(l.j))
            continue;
        nxt[l.i] = {l.j, l.via};
        prev.insert(l.j);
    }
    std::vector<std::pair<std::vector<cplx>, bool>> out;
    std::set<size_t> seen;
    std::vector<size_t> starts;
    for (size_t i = 0; i < n; ++i)
        if (!prev.count(i))
            starts.push_back(i);
    for (size_t i = 0; i < n; ++i)
        starts.push_back(i);
    for (size_t s0 : starts) {
        if (seen.count(s0))
            continue;
        std::vector<cplx> z;
        size_t i = s0;
        bool closed = false;
        while (true) {
            seen.insert(i);
            z.insert(z.end(), pieces[i].z.begin(), pieces[i].z.end());
            const auto it = nxt.find(i);
            if (it == nxt.end())
                break;
            const auto [j, via] = it->second;
            if (via)
                z.push_back(*via);
            if (j == s0) {
                closed = true;
                break;
            }
            if (seen.count(j))
                break;
            i = j;
        }
        out.push_back({std::move(z), closed});
    }
    return out;
}

struct Group {
    Box box;
    std::vector<double> sizes;
};

// the groups of sources / doublets / vortices near each other (closer than GROUP_GAP × their sizes), each with the
// box bodiesBox would give it alone and its sources' and doublets' sizes (a group without them makes no body)
std::vector<Group> groups(const Scene &els) {
    struct Item {
        cplx p;
        double size;
        bool mass;
    };
    std::vector<Item> items;
    for (const Element &e : els)
        if (e.type == ElementType::Source || e.type == ElementType::Doublet || e.type == ElementType::Vortex)
            for (const cplx &p : singularPoints(e)) {
                const auto size = bodySize(els, e, p);
                if (size && *size != 0.0)
                    items.push_back({p, *size, e.type != ElementType::Vortex});
            }
    std::vector<size_t> group(items.size());
    for (size_t i = 0; i < items.size(); ++i)
        group[i] = i;
    auto root = [&](size_t i) {
        while (group[i] != i)
            i = group[i];
        return i;
    };
    for (size_t i = 0; i < items.size(); ++i)
        for (size_t j = 0; j < i; ++j)
            if (std::abs(items[i].p - items[j].p) <= GROUP_GAP * (items[i].size + items[j].size))
                group[root(i)] = root(j);
    std::vector<size_t> order;                                // (insertion order of the roots, as a dict)
    std::map<size_t, Group> out;
    for (size_t i = 0; i < items.size(); ++i) {
        const double r = 4.0 * items[i].size;
        const Box b{items[i].p.real() - r, items[i].p.real() + r, items[i].p.imag() - r, items[i].p.imag() + r};
        const size_t g = root(i);
        auto it = out.find(g);
        if (it == out.end()) {
            order.push_back(g);
            it = out.emplace(g, Group{b, {}}).first;
        }
        Box &box = it->second.box;
        box = Box{std::min(box.x0, b.x0), std::max(box.x1, b.x1), std::min(box.y0, b.y0), std::max(box.y1, b.y1)};
        if (items[i].mass)
            it->second.sizes.push_back(items[i].size);
    }
    std::vector<Group> res;
    for (size_t g : order)
        if (!out[g].sizes.empty())
            res.push_back(out[g]);
    return res;
}

std::vector<Surface> groupSurfaces(const Scene &els, const Box &box, const std::vector<double> &sizes) {
    const double L = std::max(box.x1 - box.x0, box.y1 - box.y0);
    const double scale = std::min(L, 8.0 * *std::max_element(sizes.begin(), sizes.end()));
    const FlowFeatures feats = flowFeatures(els, box, true, scale);
    const int cells = 700;
    const int rows = std::max(8, int(std::nearbyint(cells * (box.y1 - box.y0) / L)));
    const int cols = std::max(8, int(std::nearbyint(cells * (box.x1 - box.x0) / L)));
    std::vector<std::vector<cplx>> lines = feats.dividing;
    lines.insert(lines.end(), feats.inner.begin(), feats.inner.end());
    const auto bmap = bodyMap(els, box, rows, cols, lines);
    if (!bmap || bmap->count == 0)
        return {};
    const double cell = L / cells;
    const ImageSystem sys = buildImageSystem(els);
    const std::vector<Piece> pieces = surfaceParts(els, sys, *bmap, feats.dividing, box, scale, cell);
    if (pieces.empty())
        return {};
    std::vector<cplx> stag;
    for (const StagnationPoint &p : feats.points)
        stag.push_back(p.z);
    auto outs = outlines(pieces, stag, 4.0 * cell, 0.04 * L + 6.0 * cell);
    std::stable_sort(outs.begin(), outs.end(), [](const auto &a, const auto &b) {
        double ma = INFINITY, mb = INFINITY;
        for (const cplx &p : a.first)
            ma = std::min(ma, p.real());
        for (const cplx &p : b.first)
            mb = std::min(mb, p.real());
        return ma < mb;
    });
    const std::vector<cplx> sing = singularPoints(els);
    cplx fs{};
    for (const Element &e : els)
        if (const auto v = freestreamVelocity(e))
            fs += *v;
    const bool walls = std::any_of(els.begin(), els.end(), [](const Element &e) { return fluidRegion(e, cplx(0, 0)).has_value(); });
    const double size = *std::min_element(sizes.begin(), sizes.end());
    std::vector<Surface> out;
    for (auto &[zIn, closed] : outs) {
        if (zIn.size() < 4 || npLength(zIn) < std::max(16.0 * cell, 0.5 * size))
            continue;                                       // a scrap (a wedge next to a stagnation point)
        Surface surf;
        surf.kind = "body";
        surf.z = resample(zIn, closed, size / POINTS_PER_SIZE);
        surf.s = arc(surf.z);
        surf.vel = velocityAt(sys, surf.z);
        surf.closed = closed;
        if (closed)
            for (const cplx &p : sing)
                if (encloses(surf.z, p))
                    surf.inside.push_back(p);
        double gamma = 0.0;
        for (const Element &e : els)
            if (e.type == ElementType::Vortex) {
                bool in = false;
                for (const cplx &p : singularPoints(e))
                    for (const cplx &q : surf.inside)
                        in |= same(p, q);
                if (in)
                    gamma += e.v[P::VX_GAMMA];
            }
        surf.gamma = gamma;
        if (closed) {
            surf.center = centroid(surf.z);
            bool others = false;
            for (const cplx &p : sing) {
                bool in = false;
                for (const cplx &q : surf.inside)
                    in |= same(p, q);
                others |= !in;
            }
            if (walls)
                surf.note = "Walls take part in the flow (ground effect): no closed-form value to compare with.";
            else if (std::abs(fs) == 0)
                surf.note = "No uniform flow: no Kutta–Joukowski value to compare with.";
            else if (others)
                surf.note = "Other elements outside the body also push on it: the Kutta–Joukowski value holds for a "
                            "body alone in a uniform stream.";
            else
                surf.alone = true;
        } else {
            surf.note = "Open body (it goes on downstream without end): no closed surface, no force.";
        }
        out.push_back(std::move(surf));
    }
    return out;
}

// parameters t0 < t1 where p + t·d is inside the box (−inf, −inf if it misses)
std::pair<double, double> clipLine(cplx p, cplx d, const Box &box) {
    double t0 = -INFINITY, t1 = INFINITY;
    const double as[2] = {p.real(), p.imag()}, das[2] = {d.real(), d.imag()};
    const double los[2] = {box.x0, box.y0}, his[2] = {box.x1, box.y1};
    for (int k = 0; k < 2; ++k) {
        if (std::abs(das[k]) < 1e-15) {
            if (!(los[k] <= as[k] && as[k] <= his[k]))
                return {-INFINITY, -INFINITY};
            continue;
        }
        const double ta = (los[k] - as[k]) / das[k], tb = (his[k] - as[k]) / das[k];
        t0 = std::max(t0, std::min(ta, tb));
        t1 = std::min(t1, std::max(ta, tb));
    }
    return {t0, t1};
}

}  // namespace

std::vector<double> Surface::speed() const {
    std::vector<double> out(vel.size());
    for (size_t k = 0; k < vel.size(); ++k)
        out[k] = std::abs(vel[k]);
    return out;
}

std::vector<double> Surface::cp(std::optional<double> vRef) const {
    std::vector<double> out(z.size(), NAN);
    if (!vRef || *vRef == 0.0)
        return out;
    for (size_t k = 0; k < vel.size(); ++k) {
        const double r = std::abs(vel[k]) / *vRef;
        out[k] = 1.0 - r * r;
    }
    return out;
}

std::vector<double> Surface::theta(double alphaDeg) const {
    std::vector<double> out(z.size());
    for (size_t k = 0; k < z.size(); ++k) {
        const double a = std::arg(z[k] - center) * 180.0 / PI - alphaDeg;
        double m = std::fmod(a, 360.0);
        if (m < 0)
            m += 360.0;
        out[k] = m;
    }
    return out;
}

std::vector<double> Surface::alongFlow(double alphaDeg) const {
    const cplx rot = std::exp(cplx(0, -alphaDeg * PI / 180.0));
    std::vector<double> x(z.size());
    double lo = INFINITY;
    for (size_t k = 0; k < z.size(); ++k) {
        x[k] = (z[k] * rot).real();
        if (!std::isnan(x[k]))
            lo = std::min(lo, x[k]);
    }
    for (double &v : x)
        v -= lo;
    return x;
}

std::vector<Surface> bodySurfaces(const Scene &elements) {
    const Scene els = activeElements(elements);
    if (!hasFreeStream(els))
        return {};
    std::vector<Surface> out;
    for (const Group &g : groups(els)) {
        auto got = groupSurfaces(els, g.box, g.sizes);
        for (Surface &s : got)
            out.push_back(std::move(s));
    }
    for (size_t k = 0; k < out.size(); ++k)
        out[k].name = "Body " + std::to_string(k + 1) + (out[k].closed ? "" : " (open)");
    return out;
}

std::vector<Surface> wallSurfaces(const Scene &elements, const Box &view) {
    const Scene els = activeElements(elements);
    const double W = view.x1 - view.x0, H = view.y1 - view.y0;
    const Box box{view.x0 - 0.05 * W, view.x1 + 0.05 * W, view.y0 - 0.05 * H, view.y1 + 0.05 * H};
    const ImageSystem sys = buildImageSystem(els);
    const double eps = 1e-6 * std::max(W, H);
    struct Line {
        std::string name;
        cplx p, d;
        bool ray;
        cplx normal;
    };
    std::vector<Line> lines;
    int nWall = 0;
    for (const Element &e : els) {
        if (e.type == ElementType::Wall) {
            ++nWall;
            lines.push_back({"Wall " + std::to_string(nWall), wallPoint(e), wallDirection(e), false, wallNormal(e)});
        } else if (e.type == ElementType::Sector) {
            for (int side = 0; side < 2; ++side) {
                const double ang = e.v[side == 0 ? P::SEC_T1 : P::SEC_T2];
                const cplx d = std::exp(cplx(0, radians(ang)));
                lines.push_back({std::string("Sector wall ") + (side == 0 ? "θ₁" : "θ₂") + " = " + shortNumber(ang) + "°",
                                 e.z0(), d, true, d * (side == 0 ? cplx(0, 1) : cplx(0, -1))});
            }
        }
    }
    std::vector<Surface> out;
    for (const Line &l : lines) {
        const size_t first = out.size();
        auto [t0, t1] = clipLine(l.p, l.d, box);
        if (l.ray)
            t0 = std::max(t0, 0.0);
        if (!(t1 > t0))
            continue;
        const std::vector<double> t = linspace(t0, t1, WALL_POINTS);
        std::vector<cplx> z(t.size());
        std::vector<bool> wet(t.size());
        for (size_t k = 0; k < t.size(); ++k) {
            z[k] = l.p + t[k] * l.d;
            wet[k] = inFluid(els, z[k] + eps * l.normal);
        }
        size_t k = 0;
        while (k < wet.size()) {
            if (!wet[k]) {
                ++k;
                continue;
            }
            size_t j = k;
            while (j < wet.size() && wet[j])
                ++j;
            if (j - k >= 8) {
                Surface s;
                s.kind = "wall";
                s.name = l.name;
                s.z.assign(z.begin() + long(k), z.begin() + long(j));
                s.s.assign(t.begin() + long(k), t.begin() + long(j));
                s.vel = velocityAt(sys, s.z);
                out.push_back(std::move(s));
            }
            k = j;
        }
        if (out.size() - first > 1)                         // a wall wetted in several parts
            for (size_t i = first; i < out.size(); ++i)
                out[i].name = l.name + " (part " + std::to_string(i - first + 1) + ")";
    }
    return out;
}

std::optional<Force> pressureForce(const Surface &surf, const Scene &elements, std::optional<double> vRef) {
    if (!surf.closed || !vRef || *vRef == 0.0)
        return std::nullopt;
    const std::vector<double> cp = surf.cp(vRef);
    const size_t n = surf.z.size();
    std::vector<cplx> terms(n);
    for (size_t k = 0; k < n; ++k) {
        const cplx dz = surf.z[(k + 1) % n] - surf.z[k];       // closed polygon, counter-clockwise
        const double cpMid = 0.5 * (cp[k] + cp[(k + 1) % n]);
        terms[k] = cpMid * cplx(0, 1) * dz;
    }
    const cplx sum = npSum(terms);                               // (numpy's order)
    // outward normal n = −i t (body on the left): F / ρ = −½V² ∮ Cp n ds = ½V² ∮ Cp i dz
    const cplx F = 0.5 * *vRef * *vRef * sum;
    Force f;
    f.fx = F.real();
    f.fy = F.imag();
    cplx fs{};
    for (const Element &e : activeElements(elements))
        if (const auto v = freestreamVelocity(e))
            fs += *v;
    if (std::abs(fs) > 0) {
        const cplx ed = fs / std::abs(fs), el = cplx(0, 1) * ed;
        f.drag = (F * std::conj(ed)).real();
        f.lift = (F * std::conj(el)).real();
        if (surf.alone)
            f.kjLift = -std::abs(fs) * surf.gamma;
    }
    return f;
}

std::optional<std::vector<double>> cylinderCp(const Scene &elements, const Surface &surf) {
    const Scene els = activeElements(elements);
    std::vector<const Element *> uni, dbl, vor;
    for (const Element &e : els) {
        if (e.type == ElementType::Uniform)
            uni.push_back(&e);
        else if (e.type == ElementType::Doublet)
            dbl.push_back(&e);
        else if (e.type == ElementType::Vortex)
            vor.push_back(&e);
    }
    if (uni.size() != 1 || dbl.size() != 1 || vor.size() > 1 || els.size() != 2 + vor.size() || !surf.closed)
        return std::nullopt;
    const Element &u = *uni[0], &d = *dbl[0];
    const double V = u.v[P::U_V], alpha = u.v[P::U_ALPHA], mu = d.v[P::D_MU], delta = d.v[P::D_DELTA];
    double diff = std::fmod((delta - alpha) + 180.0, 360.0);       // Python % (the divisor's sign)
    if (diff < 0)
        diff += 360.0;
    if (V <= 0 || mu <= 0 || std::abs(diff - 180.0) > 1e-9)
        return std::nullopt;
    double gamma = 0.0;
    if (!vor.empty()) {
        if (std::abs(vor[0]->z0() - d.z0()) > 1e-9 * (1 + std::abs(d.z0())))
            return std::nullopt;
        gamma = vor[0]->v[P::VX_GAMMA];
    }
    const double a = std::sqrt(mu / V);
    if (std::abs(gamma) > 4.0 * PI * V * a)
        return std::nullopt;
    std::vector<double> out(surf.z.size());
    for (size_t k = 0; k < surf.z.size(); ++k) {
        const double th = std::arg(surf.z[k] - d.z0()) - radians(alpha);
        const double q = 2.0 * std::sin(th) - gamma / (2.0 * PI * a * V);
        out[k] = 1.0 - q * q;
    }
    return out;
}

double freeStreamAngle(const Scene &elements) {
    cplx fs{};
    for (const Element &e : activeElements(elements))
        if (const auto v = freestreamVelocity(e))
            fs += *v;
    return std::abs(fs) > 0 ? std::arg(fs) * 180.0 / PI : 0.0;
}

Surface rotateToTheta0(const Surface &surf, double alphaDeg) {
    if (!surf.closed)
        return surf;
    const std::vector<double> th = surf.theta(alphaDeg);
    const size_t k = size_t(std::min_element(th.begin(), th.end()) - th.begin());
    Surface out = surf;
    std::rotate(out.z.begin(), out.z.begin() + long(k), out.z.end());
    std::rotate(out.vel.begin(), out.vel.begin() + long(k), out.vel.end());
    out.s = arc(out.z);
    return out;
}

}  // namespace flowy::physics
