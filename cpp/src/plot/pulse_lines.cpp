#include "plot/pulse_lines.h"

#include "physics/field.h"
#include "physics/images.h"
#include "physics/parallel.h"
#include "physics/particles.h"
#include "physics/tracer.h"
#include "plot/drawn_lines.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

namespace flowy::plot {

using physics::cplx;

double pulseSpacing(int slider) { return 1.0 + 0.75 * std::clamp(slider, 1, 14); }

double pulseLength(int slider) { return 0.06 + 0.064 * std::clamp(slider, 0, 14); }

double PulseLines::phase(size_t k, double period) const {
    const double x = tau[k] / period + offset[size_t(line[k])];
    return x - std::floor(x);
}

namespace {

constexpr int MAX_LINES = 6000;                  // (never reached in a sane view; a guard)
constexpr int MAX_ROUNDS = 40;

// cells about a pixel big over the box: which places a followed line already passes near
class Occupancy {
public:
    Occupancy(const Rect &box, double cell) : box_(box), cell_(cell) {
        cols_ = std::max(1, int(std::ceil(box.width() / cell)) + 1);
        rows_ = std::max(1, int(std::ceil(box.height() / cell)) + 1);
        on_.assign(size_t(cols_) * size_t(rows_), 0);
    }
    bool at(cplx z) const {
        const int i = int(std::floor((z.real() - box_.x0) / cell_)), j = int(std::floor((z.imag() - box_.y0) / cell_));
        return i >= 0 && j >= 0 && i < cols_ && j < rows_ && on_[size_t(j) * size_t(cols_) + size_t(i)];
    }
    void mark(const std::vector<cplx> &line, int radius) {
        for (size_t k = 0; k + 1 < line.size(); ++k) {
            const cplx a = line[k], b = line[k + 1];
            const int steps = std::max(1, int(std::ceil(2.0 * std::abs(b - a) / cell_)));
            for (int s = 0; s <= steps; ++s) {
                const cplx z = a + (b - a) * (double(s) / steps);
                const int i = int(std::floor((z.real() - box_.x0) / cell_));
                const int j = int(std::floor((z.imag() - box_.y0) / cell_));
                for (int dj = -radius; dj <= radius; ++dj)
                    for (int di = -radius; di <= radius; ++di) {
                        const int ii = i + di, jj = j + dj;
                        if (ii >= 0 && jj >= 0 && ii < cols_ && jj < rows_)
                            on_[size_t(jj) * size_t(cols_) + size_t(ii)] = 1;
                    }
            }
        }
    }

private:
    Rect box_;
    double cell_;
    int cols_ = 1, rows_ = 1;
    std::vector<unsigned char> on_;
};

double pointSegment(cplx p, cplx a, cplx b) {
    const cplx d = b - a;
    const double L2 = std::norm(d);
    double t = L2 > 0 ? ((p - a) * std::conj(d)).real() / L2 : 0.0;
    t = std::clamp(t, 0.0, 1.0);
    return std::abs(a + t * d - p);
}

// every drawn line once (in rounds: the first point of every line value not near a line followed yet), traced both ways
// through the box with ~1 px steps; values: each line's ψ
std::vector<std::vector<cplx>> followLines(const physics::Scene &active, const physics::ImageSystem &system,
                                           std::initializer_list<const DrawnLines *> sources, const Rect &region,
                                           double upp, std::vector<double> &lineValue) {
    const physics::Box box{region.x0, region.x1, region.y0, region.y1};
    physics::Tracer tracer(active, system, 240.0 * PULSE_TRACE_PX * upp);   // (its step: scale / 240)
    Occupancy occ(region, upp);
    std::vector<std::vector<cplx>> lines;
    std::vector<std::vector<cplx>> byValue;
    std::vector<double> values;
    for (const DrawnLines *d : sources)
        for (const auto &[value, pts] : d->lines) {
            byValue.push_back(pts);
            values.push_back(value);
        }
    std::vector<size_t> next(byValue.size(), 0);
    for (int round = 0; round < MAX_ROUNDS && int(lines.size()) < MAX_LINES; ++round) {
        std::vector<cplx> seeds;
        std::vector<double> seedValue;
        for (size_t v = 0; v < byValue.size(); ++v) {
            while (next[v] < byValue[v].size() && occ.at(byValue[v][next[v]]))
                ++next[v];
            if (next[v] < byValue[v].size()) {
                seeds.push_back(byValue[v][next[v]++]);
                seedValue.push_back(values[v]);
            }
        }
        if (seeds.empty())
            break;
        const std::vector<physics::Trace> down = tracer.freeTrace(seeds, +1.0, box);
        const std::vector<physics::Trace> up = tracer.freeTrace(seeds, -1.0, box);
        for (size_t k = 0; k < seeds.size(); ++k) {
            if (occ.at(seeds[k]))                // (an earlier line of this round passed here: one copy)
                continue;
            std::vector<cplx> ln;
            if (down[k].closed) {
                ln = down[k].pts;
            } else {
                ln.assign(up[k].pts.rbegin(), up[k].pts.rend());
                if (ln.empty())
                    ln.push_back(seeds[k]);
                if (down[k].pts.size() > 1)
                    ln.insert(ln.end(), down[k].pts.begin() + 1, down[k].pts.end());
            }
            if (ln.size() < 2)
                continue;
            occ.mark(ln, 2);
            lines.push_back(std::move(ln));
            lineValue.push_back(seedValue[k]);
        }
    }
    return lines;
}

}  // namespace

std::vector<std::vector<cplx>> drawnStreamlines(const physics::Scene &elements, const Rect &view, int widthPx,
                                                const StreamSettings &settings) {
    if (widthPx < 2 || !(view.width() > 0) || !(view.height() > 0))
        return {};
    const DrawnLines own = drawnLines(elements, view, settings, widthPx, 2, 4.0);
    if (!own.frame.draw || own.points.empty() || !(own.upp > 0))
        return {};
    const physics::Scene active = physics::activeElements(elements);
    const physics::ImageSystem system = physics::buildImageSystem(active);
    if (system.flows.empty())
        return {};
    std::vector<double> values;
    std::vector<std::vector<cplx>> lines = followLines(active, system, {&own}, view, own.upp, values);
    // cut at the view's edges (a trace ends with its first step out of the view: the table keeps only the view, the
    // crossing point on the edge), then the points ~1 px apart thinned to every 2nd pixel (enough for a table)
    std::vector<std::vector<cplx>> out;
    for (const auto &ln : lines) {
        std::vector<cplx> piece;
        auto flush = [&] {
            if (piece.size() >= 2) {
                std::vector<cplx> thin{piece.front()};
                for (size_t k = 1; k + 1 < piece.size(); ++k)
                    if (std::abs(piece[k] - thin.back()) >= 2.0 * own.upp)
                        thin.push_back(piece[k]);
                thin.push_back(piece.back());
                out.push_back(std::move(thin));
            }
            piece.clear();
        };
        for (size_t k = 0; k + 1 < ln.size(); ++k) {
            // Liang–Barsky: the part of the step a → b inside the view
            const cplx a = ln[k], d = ln[k + 1] - ln[k];
            double t0 = 0, t1 = 1;
            const double p[4] = {-d.real(), d.real(), -d.imag(), d.imag()};
            const double q[4] = {a.real() - view.x0, view.x1 - a.real(), a.imag() - view.y0, view.y1 - a.imag()};
            bool inside = true;
            for (int i = 0; i < 4 && inside; ++i) {
                if (p[i] == 0.0) {
                    inside = q[i] >= 0;
                } else {
                    const double t = q[i] / p[i];
                    if (p[i] < 0)
                        t0 = std::max(t0, t);
                    else
                        t1 = std::min(t1, t);
                    inside = t0 <= t1;
                }
            }
            if (!inside) {
                flush();
                continue;
            }
            const cplx from = a + t0 * d, to = a + t1 * d;
            if (t0 > 0)
                flush();                         // (it comes back into the view: a new piece)
            if (piece.empty())
                piece.push_back(from);
            piece.push_back(to);
            if (t1 < 1)
                flush();
        }
        flush();
    }
    return out;
}

std::shared_ptr<const PulseLines> pulseLines(const physics::Scene &elements, const Rect &view, int widthPx,
                                             const StreamSettings &settings, const PulseLines *previous,
                                             double period, bool quick) {
    auto out = std::make_shared<PulseLines>();
    out->view = view;
    out->quick = quick;
    out->ref = cplx(view.cx(), view.cy());
    const double W = view.width(), H = view.height();
    const double margin = quick ? 0.02 : PULSE_MARGIN;
    const double mx = margin * W, my = margin * H;
    double quantum = 1.0;
    out->box = {view.x0 - mx, view.x1 + mx, view.y0 - my, view.y1 + my};
    if (widthPx < 2 || !(W > 0) || !(H > 0))
        return out;
    // the view's own lines: its spacing (the period of the pulses)
    {
        View v;
        v.setPixelSize(widthPx, std::max(2, int(std::lround(widthPx * H / W))));
        v.setTarget(view);
        const StreamFrame f = prepareStream(elements, v, settings);
        out->upp = f.upp;
        out->sep = double(f.sminPx) / STREAM_SPACING_SCALE * f.upp;
        if (!f.draw)
            return out;
        // (the unit: a level 8 below the view's typical one — the finest a line here can be; its levels sit near
        // STREAM_MID_LEVEL)
        out->levelExp = f.kN + int(f.base) + STREAM_MID_LEVEL - 8;
        quantum = f.quantum;
    }
    // the seeds: the region's drawn lines one level finer, at the view's pixel size
    StreamSettings finer = settings;
    finer.density = settings.density * PULSE_FINER;
    const int boxPx = int(std::lround(widthPx * out->box.width() / W));
    const DrawnLines dl = quick ? DrawnLines{} : drawnLines(elements, out->box, finer, boxPx, 2 * PULSE_EVERY_PX, 4.0);
    // (and the view's own lines, first: the region's frame counts a faster flow, its slow floor is higher — next to a
    // stagnation point it would miss lines the view draws)
    const DrawnLines own = drawnLines(elements, view, settings, widthPx, PULSE_EVERY_PX, 4.0);
    const double upp = out->upp;
    if (!(upp > 0) || (dl.points.empty() && own.points.empty()))
        return out;
    const physics::Scene active = physics::activeElements(elements);
    const physics::ImageSystem system = physics::buildImageSystem(active);
    if (system.flows.empty())
        return out;
    const double vTyp = physics::typicalSpeed(active, system, {view.x0, view.x1, view.y0, view.y1});

    // 1) follow every drawn line once
    std::vector<double> lineValue;
    std::vector<std::vector<cplx>> lines = followLines(active, system, {&own, &dl}, out->box, upp, lineValue);

    // 2) every line cut into pieces from its upstream end, with the travel time (1.x travel_times)
    const double step = PULSE_STEP_PX * upp;
    const double vFloor = 1e-3 * vTyp;
    struct Cut {
        std::vector<cplx> a, b;
        std::vector<double> tau;
        std::vector<float> speed;
    };
    std::vector<Cut> cuts(lines.size());
    physics::parallelFor(lines.size(), 1, [&](size_t b0, size_t b1) {
        for (size_t li = b0; li < b1; ++li) {
            const std::vector<cplx> &z = lines[li];
            std::vector<double> s(z.size(), 0.0);
            for (size_t k = 1; k < z.size(); ++k)
                s[k] = s[k - 1] + std::abs(z[k] - z[k - 1]);
            if (!(s.back() > 0))
                continue;
            const int n = std::max(2, int(std::ceil(s.back() / step)) + 1);
            std::vector<cplx> zz(static_cast<size_t>(n));
            size_t seg = 0;
            for (int i = 0; i < n; ++i) {
                const double t = s.back() * i / (n - 1);
                while (seg + 2 < s.size() && s[seg + 1] < t)
                    ++seg;
                const double L = s[seg + 1] - s[seg];
                const double u = L > 0 ? std::clamp((t - s[seg]) / L, 0.0, 1.0) : 0.0;
                zz[size_t(i)] = z[seg] + (z[seg + 1] - z[seg]) * u;
            }
            Cut &c = cuts[li];
            double run = 0.0;
            for (int i = 0; i + 1 < n; ++i) {
                const cplx a = zz[size_t(i)], b = zz[size_t(i) + 1];
                double v = std::abs(physics::complexVelocity(system, 0.5 * (a + b)));
                if (!std::isfinite(v))
                    v = INFINITY;
                const double dt = std::abs(b - a) / std::max(v, vFloor);
                c.a.push_back(a);
                c.b.push_back(b);
                c.tau.push_back(run + 0.5 * dt);
                c.speed.push_back(float(v));
                run += dt;
            }
        }
    });
    for (size_t li = 0; li < cuts.size(); ++li) {
        const Cut &c = cuts[li];
        for (size_t k = 0; k < c.a.size(); ++k) {
            out->a.push_back(float(c.a[k].real() - out->ref.real()));
            out->a.push_back(float(c.a[k].imag() - out->ref.imag()));
            out->b.push_back(float(c.b[k].real() - out->ref.real()));
            out->b.push_back(float(c.b[k].imag() - out->ref.imag()));
            out->tau.push_back(c.tau[k]);
            out->speed.push_back(c.speed[k]);
            out->line.push_back(int(li));
        }
    }
    out->offset.assign(cuts.size(), 0.0);
    out->value = lineValue;
    // every line's ψ in the view's level units (exact: ψ is a multiple of a line spacing), modulo 2^20 for float32
    const double unit = 0.5 * quantum * std::ldexp(1.0, out->levelExp);
    for (double v : lineValue) {
        double x = std::fmod(v / unit, 1048576.0);
        if (x < 0)
            x += 1048576.0;
        out->xLine.push_back(float(std::round(x * 4.0) / 4.0));
    }

    // 3) the lines that were there before keep their pulses: phase offset from an old piece they lie on
    if (previous && previous->pieces() > 0 && period > 0) {
        const double cell = 2.0 * upp;
        auto key = [&](cplx z) {
            return (int64_t(std::floor(z.real() / cell)) << 32) ^ (int64_t(std::floor(z.imag() / cell)) & 0xffffffff);
        };
        std::unordered_map<int64_t, std::vector<size_t>> grid;
        const cplx pref = previous->ref;
        auto oldA = [&](size_t k) { return pref + cplx(previous->a[2 * k], previous->a[2 * k + 1]); };
        auto oldB = [&](size_t k) { return pref + cplx(previous->b[2 * k], previous->b[2 * k + 1]); };
        for (size_t k = 0; k < previous->pieces(); ++k) {
            const cplx m = 0.5 * (oldA(k) + oldB(k));
            if (m.real() >= out->box.x0 && m.real() <= out->box.x1 && m.imag() >= out->box.y0 && m.imag() <= out->box.y1)
                grid[key(m)].push_back(k);
        }
        physics::parallelFor(cuts.size(), 4, [&](size_t b0, size_t b1) {
            for (size_t li = b0; li < b1; ++li) {
                const Cut &c = cuts[li];
                const size_t n = c.a.size();
                if (n == 0)
                    continue;
                const size_t every = std::max<size_t>(1, n / 12);
                for (size_t k = 0; k < n; k += every) {
                    const cplx m = 0.5 * (c.a[k] + c.b[k]);
                    const cplx d = c.b[k] - c.a[k];
                    const int64_t i0 = int64_t(std::floor(m.real() / cell)), j0 = int64_t(std::floor(m.imag() / cell));
                    double best = 0.5 * upp;
                    long found = -1;
                    for (int64_t dj = -1; dj <= 1; ++dj)
                        for (int64_t di = -1; di <= 1; ++di) {
                            const auto it = grid.find(((i0 + di) << 32) ^ ((j0 + dj) & 0xffffffff));
                            if (it == grid.end())
                                continue;
                            for (size_t q : it->second) {
                                const cplx oa = oldA(q), ob = oldB(q);
                                const cplx od = ob - oa;
                                if ((d * std::conj(od)).real() <= 0.8 * std::abs(d) * std::abs(od))
                                    continue;            // (another direction: not this line)
                                const double dist = pointSegment(m, oa, ob);
                                if (dist < best) {
                                    best = dist;
                                    found = long(q);
                                }
                            }
                        }
                    if (found >= 0) {
                        // the old phase at this very point: its piece's, moved along the line by the travel time
                        const cplx oa = oldA(size_t(found)), ob = oldB(size_t(found)), od = ob - oa;
                        const double along = ((m - 0.5 * (oa + ob)) * std::conj(od)).real() / std::max(std::abs(od), 1e-300);
                        const double v = std::max(double(previous->speed[size_t(found)]), 1e-300);
                        const double was = previous->phase(size_t(found), period) + along / v / period;
                        const double x = was - c.tau[k] / period;
                        out->offset[li] = x - std::floor(x);
                        break;
                    }
                }
            }
        });
    }
    return out;
}

}  // namespace flowy::plot
