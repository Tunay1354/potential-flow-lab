#include "physics/origin.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <mutex>
#include <numbers>
#include <string>

namespace flowy::physics {

namespace {

constexpr double STAGE_GROWTH = 8.0;      // staged tracing: each stage's box (and step) this many times the one before
constexpr double MAX_STAGE_SPAN = 200.0;  // the first stage's box at most this many tracing scales wide
constexpr int RING_POINTS = 64;           // openElements: points round every source / doublet

bool isMass(const Element &e) { return e.type == ElementType::Source || e.type == ElementType::Doublet; }

std::optional<double> streamSpeed(const Scene &els, cplx p) {
    if (auto v = referenceSpeed(els); v && *v != 0)
        return v;
    Scene sectors;
    for (const Element &e : els)
        if (e.type == ElementType::Sector)
            sectors.push_back(e);
    if (sectors.empty())
        return std::nullopt;
    const ImageSystem far = buildImageSystem(sectors);
    for (cplx z : {p, p + std::abs(p) + 1.0}) {          // (at a corner vertex the speed is 0)
        const double w = std::abs(complexVelocity(far, z));
        if (std::isfinite(w) && w > 0)
            return w;
    }
    return std::nullopt;
}

struct Staged {
    std::vector<std::vector<cplx>> lines;
    std::vector<bool> closed, left;
    std::vector<double> rSing;
};

Staged traceStaged(const Scene &els, const ImageSystem &sys, const std::vector<cplx> &z, double sign,
                   const Box &region, double scale) {
    const double L = region.size();
    const Box far = farFieldBox(region, els);
    Box box{region.x0 - L, region.x1 + L, region.y0 - L, region.y1 + L};
    if (box.size() > MAX_STAGE_SPAN * scale) {
        const double h = 0.5 * MAX_STAGE_SPAN * scale;
        double rx0 = z[0].real(), rx1 = z[0].real(), ry0 = z[0].imag(), ry1 = z[0].imag();
        for (const cplx &p : z) {
            rx0 = std::min(rx0, p.real());
            rx1 = std::max(rx1, p.real());
            ry0 = std::min(ry0, p.imag());
            ry1 = std::max(ry1, p.imag());
        }
        box = Box{std::max(box.x0, rx0 - h), std::min(box.x1, rx1 + h), std::max(box.y0, ry0 - h),
                  std::min(box.y1, ry1 + h)};
    }
    const size_t n = z.size();
    Staged st;
    st.lines.assign(n, {});
    st.closed.assign(n, false);
    st.left.assign(n, false);
    st.rSing.assign(n, 0.0);
    std::vector<size_t> todo(n);
    for (size_t k = 0; k < n; ++k)
        todo[k] = k;
    std::vector<cplx> starts = z;
    double s = scale;
    std::optional<double> vMin;
    while (true) {
        const bool last = far.size() <= STAGE_GROWTH * box.size() * (1.0 + 1e-12);
        if (last)
            box = far;
        Tracer tracer(els, sys, s);
        if (!vMin)                         // "too slow = stopped" as for one trace across the far-field box
            vMin = stagnationSpeed(els, sys, far).value_or(0.0);
        tracer.vMin = vMin;
        const std::vector<Trace> got = tracer.freeTrace(starts, sign, box);
        std::vector<size_t> next;
        std::vector<cplx> nextStarts;
        for (size_t j = 0; j < todo.size(); ++j) {
            const size_t k = todo[j];
            if (got[j].closed)
                st.lines[k] = got[j].pts;
            else
                st.lines[k].insert(st.lines[k].end(), got[j].pts.begin(), got[j].pts.end());
            st.closed[k] = got[j].closed;
            st.rSing[k] = tracer.rSing;
            if (got[j].left && !got[j].closed) {
                next.push_back(k);
                nextStarts.push_back(got[j].pts.empty() ? starts[j] : got[j].pts.back());
            }
        }
        if (last || next.empty()) {
            for (size_t k : next)
                st.left[k] = true;
            return st;
        }
        starts = nextStarts;
        todo = next;
        const double cx = 0.5 * (box.x0 + box.x1), cy = 0.5 * (box.y0 + box.y1), h = 0.5 * STAGE_GROWTH * box.size();
        box = Box{std::max(cx - h, far.x0), std::min(cx + h, far.x1), std::max(cy - h, far.y0),
                  std::min(cy + h, far.y1)};
        s *= STAGE_GROWTH;
    }
}

struct Raw {
    std::vector<Origin> kind;
    std::vector<int> which;
    std::map<size_t, std::set<int>> loops;     // a BODY loop: the mass elements it goes round
};

Raw traceRaw(const Scene &els, const ImageSystem &sys, const std::vector<cplx> &z, const Box &region, double scale,
             double sign) {
    Raw r;
    r.kind.assign(z.size(), STOPPED);
    r.which.assign(z.size(), -1);
    if (z.empty())
        return r;
    if (!(scale > 0))
        scale = region.size();
    const Staged st = traceStaged(els, sys, z, sign, region, scale);
    for (size_t k = 0; k < z.size(); ++k) {
        if (st.left[k])
            r.kind[k] = FAR;
        else if (st.closed[k])
            r.kind[k] = LOOP;
    }
    std::vector<std::pair<int, cplx>> owner;
    for (size_t i = 0; i < els.size(); ++i)
        if (isMass(els[i]))
            for (const cplx &p : singularPoints(els[i]))
                owner.push_back({int(i), p});
    if (owner.empty())
        return r;
    for (size_t k = 0; k < z.size(); ++k) {
        if (st.left[k])
            continue;
        const std::vector<cplx> &ln = st.lines[k];
        if (st.closed[k]) {
            if (ln.size() > 2) {
                std::set<int> inside;
                for (const auto &[i, p] : owner)
                    if (encloses(ln, p))
                        inside.insert(i);
                if (!inside.empty()) {
                    r.kind[k] = BODY;
                    r.loops[k] = inside;
                }
            }
        } else {
            const cplx end = ln.empty() ? z[k] : ln.back();
            double best = INFINITY;
            int bi = -1;
            for (const auto &[i, p] : owner) {
                const double d = std::abs(p - end);
                if (d < best) {
                    best = d;
                    bi = i;
                }
            }
            if (best < 4.0 * st.rSing[k]) {                     // lines stop r_sing before a singular point
                r.kind[k] = BODY;
                r.which[k] = bi;
            }
        }
    }
    return r;
}

std::string sceneKey(const Scene &els) {
    std::string key;
    char buf[48];
    for (const Element &e : els) {
        std::snprintf(buf, sizeof buf, "%d%d", int(e.type), int(e.enabled));
        key += buf;
        for (double v : e.v) {
            std::snprintf(buf, sizeof buf, ":%a", v);
            key += buf;
        }
        key += ';';
    }
    return key;
}

std::pair<std::set<int>, std::set<int>> groups(const Scene &els, const ImageSystem &sys) {
    if (!hasFreeStream(els))
        return {};
    static std::mutex lock;
    static std::map<std::string, std::pair<std::set<int>, std::set<int>>> cache;
    const std::string key = sceneKey(els);
    {
        std::lock_guard<std::mutex> g(lock);
        if (auto it = cache.find(key); it != cache.end())
            return it->second;
    }
    std::vector<std::pair<int, cplx>> mass;
    for (size_t i = 0; i < els.size(); ++i)
        if (isMass(els[i]))
            for (const cplx &p : singularPoints(els[i]))
                mass.push_back({int(i), p});
    const std::vector<cplx> sing = singularPoints(els);
    std::map<int, int> parent;
    for (const auto &[i, p] : mass)
        parent[i] = i;
    auto find = [&](int i) {
        while (parent[i] != i) {
            parent[i] = parent[parent[i]];
            i = parent[i];
        }
        return i;
    };
    std::set<int> takesFar, sendsFar;
    for (size_t i = 0; i < els.size(); ++i)
        if (els[i].type == ElementType::Doublet) {
            const auto al = doubletAlignment(els, els[i], sys, sing);
            if (al && std::abs(al->second) > ALIGN_TOL_DEG)
                takesFar.insert(int(i));
        }
    for (const auto &[i, p] : mass) {
        const Element &e = els[size_t(i)];
        if ((e.type == ElementType::Source && e.v[P::S_M] == 0) || (e.type == ElementType::Doublet && e.v[P::D_MU] == 0))
            continue;
        const auto size = bodySize(els, e, p);
        if (!size || !(*size > 0))
            continue;
        double r = e.type == ElementType::Doublet ? 0.3 * *size : 0.2 * *size / (2.0 * std::numbers::pi);
        double nearest = INFINITY;
        for (const cplx &s : sing) {
            const double d = std::abs(s - p);
            if (d > 1e-9 * (1.0 + std::abs(p)))
                nearest = std::min(nearest, d);
        }
        if (std::isfinite(nearest))
            r = std::min(r, 0.3 * nearest);
        std::vector<cplx> ring;
        for (int k = 0; k < RING_POINTS; ++k) {
            const cplx q = p + r * std::exp(cplx(0, 2.0 * std::numbers::pi * (k + 0.5) / RING_POINTS));
            if (inFluid(els, q))
                ring.push_back(q);
        }
        if (ring.empty())
            continue;
        const Box region{p.real() - r, p.real() + r, p.imag() - r, p.imag() + r};
        for (double sign : {-1.0, 1.0}) {
            const Raw raw = traceRaw(els, sys, ring, region, 20.0 * r, sign);
            bool anyFar = false;
            for (Origin o : raw.kind)
                anyFar |= o == FAR;
            if (anyFar && e.type != ElementType::Doublet)
                (sign < 0 ? takesFar : sendsFar).insert(i);
            for (int j : raw.which)
                if (j >= 0 && parent.count(j))
                    parent[find(j)] = find(i);
        }
    }
    std::map<int, std::set<int>> members;
    for (const auto &[i, p] : mass)
        members[find(i)].insert(i);
    std::set<int> opened, noOutflow;
    for (const auto &[root, group] : members) {
        double net = 0, scale = 0;
        bool takes = false, through = false;
        for (int i : group) {
            const Element &e = els[size_t(i)];
            if (e.type == ElementType::Source) {
                net += e.v[P::S_M];
                scale += std::abs(e.v[P::S_M]);
            }
        }
        for (int i : group)
            if (takesFar.count(i) && !(els[size_t(i)].type == ElementType::Source && els[size_t(i)].v[P::S_M] > 0))
                takes = true;
        const bool zero = net <= 1e-9 * (1.0 + scale);
        for (int i : group)
            if (sendsFar.count(i))
                through = zero;
        if (takes || through)
            opened.insert(group.begin(), group.end());
        else if (zero)
            noOutflow.insert(group.begin(), group.end());
    }
    std::pair<std::set<int>, std::set<int>> out{opened, noOutflow};
    std::lock_guard<std::mutex> g(lock);
    if (cache.size() > 16)
        cache.clear();
    cache[key] = out;
    return out;
}

}  // namespace

Scene activeElements(const Scene &elements) {
    Scene out;
    for (const Element &e : elements)
        if (e.enabled)
            out.push_back(e);
    return out;
}

bool hasFreeStream(const Scene &els) {
    if (referenceSpeed(els))
        return true;
    for (const Element &e : els)
        if (e.type == ElementType::Sector && e.v[P::SEC_V] != 0)
            return true;
    return false;
}

std::optional<double> bodySize(const Scene &els, const Element &e, cplx p) {
    const auto v = streamSpeed(els, p);
    if (!v)
        return std::nullopt;
    if (e.type == ElementType::Doublet)
        return std::sqrt(std::abs(e.v[P::D_MU]) / *v);
    if (e.type == ElementType::Source)
        return std::abs(e.v[P::S_M]) / *v;
    if (e.type == ElementType::Vortex)
        return std::abs(e.v[P::VX_GAMMA]) / (2.0 * std::numbers::pi * *v);
    return std::nullopt;
}

std::optional<Box> bodiesBox(const Scene &els, double margin) {
    if (els.empty() || !hasFreeStream(els))
        return std::nullopt;
    std::optional<Box> box;
    for (const Element &e : els) {
        if (e.type != ElementType::Doublet && e.type != ElementType::Source && e.type != ElementType::Vortex)
            continue;
        for (const cplx &p : singularPoints(e)) {
            const auto size = bodySize(els, e, p);
            if (!size || *size == 0)
                continue;
            const double r = margin * *size;
            const Box b{p.real() - r, p.real() + r, p.imag() - r, p.imag() + r};
            box = box ? Box{std::min(box->x0, b.x0), std::max(box->x1, b.x1), std::min(box->y0, b.y0),
                            std::max(box->y1, b.y1)}
                      : b;
        }
    }
    return box;
}

Box boxUnion(const Box &a, const std::optional<Box> &b) {
    if (!b)
        return a;
    return Box{std::min(a.x0, b->x0), std::max(a.x1, b->x1), std::min(a.y0, b->y0), std::max(a.y1, b->y1)};
}

Box farFieldBox(const Box &region, const Scene &els) {
    const double L = region.size();
    return boxUnion(Box{region.x0 - L, region.x1 + L, region.y0 - L, region.y1 + L}, bodiesBox(els));
}

std::optional<cplx> flowAt(const ImageSystem &system, const std::vector<cplx> &sing, cplx p) {
    double nearest = INFINITY;
    for (const cplx &s : sing) {
        const double d = std::abs(s - p);
        if (d > 1e-9 * (1.0 + std::abs(p)))
            nearest = std::min(nearest, d);
    }
    const double r = 1e-3 * (std::isfinite(nearest) ? std::min(1.0, nearest) : 1.0);
    cplx w = 0.0;
    for (int k = 0; k < 32; ++k)
        w += complexVelocity(system, p + r * std::exp(cplx(0, 2.0 * std::numbers::pi * (k + 0.5) / 32)));
    w /= 32.0;
    if (!(std::isfinite(w.real()) && std::isfinite(w.imag())) || std::abs(w) < 1e-12)
        return std::nullopt;
    return std::conj(w);
}

double speedAt(const ImageSystem &system, const std::vector<cplx> &sing, cplx p) {
    const auto v = flowAt(system, sing, p);
    return v ? std::abs(*v) : 0.0;
}

std::optional<std::pair<double, double>> doubletAlignment(const Scene &, const Element &e, const ImageSystem &system,
                                                          const std::vector<cplx> &sing) {
    const auto local = flowAt(system, sing, e.z0());
    if (!local || e.v[P::D_MU] == 0)
        return std::nullopt;
    const double angle = std::arg(*local) * 180.0 / std::numbers::pi;
    const double axis = e.v[P::D_DELTA] + (e.v[P::D_MU] < 0 ? 180.0 : 0.0);
    double d = std::fmod(axis - angle + 180.0, 360.0);
    if (d < 0)
        d += 360.0;                                            // (Python's % is never negative)
    return std::pair{angle, d - 180.0};
}

Ends traceEnds(const Scene &els, const ImageSystem &system, const std::vector<cplx> &z, const Box &region, double scale,
               double sign) {
    Raw raw = traceRaw(els, system, z, region, scale, sign);
    Ends out{raw.kind, raw.which};
    bool anyBody = false;
    for (Origin o : out.kind)
        anyBody |= o == BODY;
    if (!anyBody)
        return out;
    const std::set<int> opened = openElements(els, system);
    if (opened.empty())
        return out;
    for (size_t k = 0; k < out.kind.size(); ++k) {
        if (out.kind[k] != BODY)
            continue;
        if (auto it = raw.loops.find(k); it != raw.loops.end()) {
            bool all = true;
            for (int i : it->second)
                all &= opened.count(i) > 0;
            if (all)
                out.kind[k] = OPEN;
        } else if (opened.count(out.element[k])) {
            out.kind[k] = OPEN;
        }
    }
    return out;
}

std::vector<Origin> traceOrigin(const Scene &els, const ImageSystem &system, const std::vector<cplx> &z,
                                const Box &region, double scale) {
    return traceEnds(els, system, z, region, scale, -1.0).kind;
}

std::set<int> openElements(const Scene &els, const ImageSystem &system) { return groups(els, system).first; }
std::set<int> noOutflowElements(const Scene &els, const ImageSystem &system) { return groups(els, system).second; }

bool encloses(const std::vector<cplx> &ring, cplx p) {
    const size_t n = ring.size();
    int count = 0;
    for (size_t k = 0; k < n; ++k) {
        const cplx a = ring[k], b = ring[(k + 1) % n];
        const bool up = (a.imag() > p.imag()) != (b.imag() > p.imag());
        if (!up)
            continue;
        const double x = a.real() + (p.imag() - a.imag()) * (b.real() - a.real()) / (b.imag() - a.imag());
        if (p.real() < x)
            ++count;
    }
    return count % 2 == 1;
}

}  // namespace flowy::physics
