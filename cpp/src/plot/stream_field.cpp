#include "plot/stream_field.h"

#include "physics/ddouble.h"

#include <algorithm>
#include <bit>
#include <cstdint>
#include <cmath>
#include <numbers>

namespace flowy::plot {

using physics::cplx;
using physics::Element;
using physics::ElementType;

namespace {

constexpr double PI = std::numbers::pi;
constexpr int SAMPLES = 33;                       // 33 × 33 samples of the view: fluid share, typical speed

}  // namespace

double fluxQuantum(const physics::Scene &elements) {
    std::vector<double> ms;
    for (const Element &e : elements)
        if (e.enabled && e.type == ElementType::Source && e.v[physics::P::S_M] != 0.0)
            ms.push_back(std::abs(e.v[physics::P::S_M]));
    if (ms.empty())
        return 1.0;
    const double big = *std::max_element(ms.begin(), ms.end());
    for (int d = 1; d <= 64; ++d) {
        bool all = true;
        for (double m : ms) {
            const double k = m * d / big;
            if (std::abs(k - std::round(k)) > 1e-9 * d) {
                all = false;
                break;
            }
        }
        if (all)
            return big / d;
    }
    return big;
}

double sourceCutAngle(const physics::Scene &elements, size_t index) {
    cplx stream = 0.0;
    for (const Element &e : elements)
        if (e.enabled)
            if (const auto v = physics::freestreamVelocity(e))
                stream += *v;
    if (std::abs(stream) > 0)
        return std::arg(stream);                  // along the free stream (u + i v)
    const Element &me = elements[index];
    const double m = me.v[physics::P::S_M];
    double best = INFINITY, angle = 0.0;
    for (size_t j = 0; j < elements.size(); ++j) {
        const Element &o = elements[j];
        if (j == index || !o.enabled || o.type != ElementType::Source || o.v[physics::P::S_M] * m >= 0)
            continue;
        const cplx dz = o.z0() - me.z0();
        if (std::abs(dz) > 0 && std::abs(dz) < best) {
            best = std::abs(dz);
            angle = std::arg(m > 0 ? dz : -dz);   // source → sink, for both of them
        }
    }
    return angle;
}

physics::ImageSystem quarterTurn(const physics::ImageSystem &s) {
    physics::ImageSystem out = s;
    for (physics::Flow &fl : out.flows) {
        Element &e = fl.e;
        const Element was = e;
        switch (was.type) {
        case ElementType::Source:                    // i · (m / 2π) log z = −i (−m) / 2π log z: a vortex Γ = −m
            e = Element::make(ElementType::Vortex);
            e.enabled = was.enabled;
            e.v[1] = was.v[1];
            e.v[2] = was.v[2];
            e.v[physics::P::VX_GAMMA] = -was.v[physics::P::S_M];
            break;
        case ElementType::Vortex:                    // i · (−i Γ / 2π) log z = (Γ / 2π) log z: a source m = Γ
            e = Element::make(ElementType::Source);
            e.enabled = was.enabled;
            e.v[1] = was.v[1];
            e.v[2] = was.v[2];
            e.v[physics::P::S_M] = was.v[physics::P::VX_GAMMA];
            break;
        case ElementType::Doublet:                   // i A / z: δ + 90°
            e.v[physics::P::D_DELTA] = was.v[physics::P::D_DELTA] + 90.0;
            break;
        case ElementType::Uniform:                   // i V e^{−iα} z = V e^{−i(α − 90°)} z
            e.v[physics::P::U_ALPHA] = was.v[physics::P::U_ALPHA] - 90.0;
            break;
        default:                                     // a sector: its records carry the quarter turn (a phase)
            break;
        }
    }
    return out;
}

StreamFrame prepareStream(const physics::Scene &elements, const View &view, const StreamSettings &settings,
                          StreamPart part) {
    return prepareStream(elements, physics::buildImageSystem(elements), view, settings, part);
}

StreamFrame prepareStream(const physics::Scene &elements, const physics::ImageSystem &original, const View &view,
                          const StreamSettings &settings, StreamPart part) {
    StreamFrame f;
    if (original.flows.empty())
        return f;
    // φ of the flow F is ψ of the flow i·F (V2-07): the same machinery draws the equipotential lines
    const bool phi = part == StreamPart::Phi;
    const physics::ImageSystem turned = phi ? quarterTurn(original) : physics::ImageSystem{};
    const physics::ImageSystem &system = phi ? turned : original;
    const Rect r = view.shown();
    const double upp = view.unitsPerPixel();
    const double W = view.pixelWidth(), H = view.pixelHeight();
    const cplx c(r.cx(), r.cy());
    // the view: fluid share (line spacing as 1.x: lines across the fluid part) and the typical speed (at most ~300 of
    // the fluid samples: with wall images every sample sums many terms). A small fluid region (a box seen from far
    // away) that the 33 × 33 samples miss is looked for on a finer grid.
    std::vector<cplx> wet;
    double share = 0.0;
    auto sample = [&](const Rect &area, int n) {
        wet.clear();
        for (int i = 0; i < n; ++i)
            for (int j = 0; j < n; ++j) {
                const cplx z(area.x0 + area.width() * i / (n - 1), area.y0 + area.height() * j / (n - 1));
                if (physics::inFluid(elements, z))
                    wet.push_back(z);
            }
        share = double(wet.size()) / double(n * n) * (area.width() * area.height()) / (r.width() * r.height());
    };
    sample(r, SAMPLES);
    if (wet.size() < 4)
        sample(r, 101);
    if (wet.size() < 4) {
        // still too few: the fluid may be a small region round the elements (a closed box far out): sample the
        // elements' surroundings (their box, widened by its own size) inside the view
        double x0 = 1e300, x1 = -1e300, y0 = 1e300, y1 = -1e300;
        for (const Element &e : elements) {
            if (!e.enabled || e.type == ElementType::Uniform || e.type == ElementType::Wall)
                continue;
            const cplx z = e.z0();
            x0 = std::min(x0, z.real()), x1 = std::max(x1, z.real());
            y0 = std::min(y0, z.imag()), y1 = std::max(y1, z.imag());
        }
        if (x0 <= x1) {
            const double grow = std::max({x1 - x0, y1 - y0, 1e-9 * r.width()});
            const Rect around{std::max(r.x0, x0 - grow), std::min(r.x1, x1 + grow), std::max(r.y0, y0 - grow),
                              std::min(r.y1, y1 + grow)};
            if (around.width() > 0 && around.height() > 0)
                sample(around, SAMPLES);
        }
    }
    std::vector<double> speeds;
    const size_t stride = std::max<size_t>(1, (wet.size() + 299) / 300);
    for (size_t k = 0; k < wet.size(); k += stride) {
        // (the speeds of F itself, also for the φ frame: |i w| = |w|, and a sector's quarter turn lives only in its
        // records — the turned system's sector would give a wrong speed. V2-07a: N must be the ψ frame's, exactly)
        const double sp = std::abs(physics::complexVelocity(original, wet[k]));
        if (std::isfinite(sp))
            speeds.push_back(sp);
    }
    if (speeds.empty())
        return f;
    std::nth_element(speeds.begin(), speeds.begin() + long(speeds.size() * 9 / 10), speeds.end());
    const double p90 = speeds[speeds.size() * 9 / 10];
    if (!(p90 > 0) || !std::isfinite(p90 * upp))
        return f;
    const int k = int(std::lround(std::log2(p90 * upp)));
    const double N = std::ldexp(1.0, k);         // a power of two: dividing by it changes no digit
    share = std::max(share, 0.02);
    const double smin = std::sqrt(W * H * share) / (STREAM_LINES_ACROSS * std::max(settings.density, 0.05))
                        * STREAM_SPACING_SCALE;
    // the plain terms (elements and their images) as a scene: the sources' cuts and the flux quantum
    physics::Scene plain;
    for (const physics::Flow &fl : system.flows)
        if (!fl.periodic)
            plain.push_back(fl.e);
    physics::Scene withRows = plain;
    for (const physics::Flow &fl : system.flows)
        if (fl.periodic)
            withRows.push_back(fl.e);
    const double quantum = fluxQuantum(withRows);
    // Δψ_L / N = quantum · 2^(L + base); the view's typical spacing (smin px at the 90 % speed) near L = MID
    const int base = int(std::lround(std::log2(smin * p90 * upp / N / quantum))) - STREAM_MID_LEVEL;

    f.norm = N;
    f.quantum = quantum;
    f.q = float(quantum);
    f.base = float(base);
    f.upp = float(upp);
    f.sminPx = float(smin);
    // the floors (V2-22a): each pixel's own from the rounding of its terms (pixelFloor), at least this; the series'
    // accuracy (below) and the pulses keep the old one (one term alone: nothing cancels, its series as exact as 2^-40)
    const double slowFloor = system.flows.size() == 1 ? STREAM_SLOW_FLOOR_ALONE : STREAM_SLOW_FLOOR;
    f.slowFloor = float(STREAM_SLOW_FLOOR_ALONE * p90 / N);
    f.pulseFloor = float(slowFloor * p90 / N);
    f.errPsi = float(STREAM_ROUNDING / (STREAM_LINE_SHIFT * upp));
    f.errW = float(STREAM_ROUNDING / STREAM_SPEED_SHARE);
    f.lineWidthPx = float(settings.lineWidth);
    f.cx = c.real();
    f.cy = c.imag();
    const double halfDiag = 0.5 * std::hypot(r.width(), r.height());
    const double far = STREAM_FAR * halfDiag;
    f.kN = k;
    f.jumpUnit = quantum / N;
    for (const Element &e : withRows)
        if (e.enabled && e.type == ElementType::Source) {
            const double n = e.v[physics::P::S_M] / quantum;
            f.jumpsWhole = f.jumpsWhole && std::abs(n - std::round(n)) < 1e-6;
        }

    // ψ_ref in double-double (see physics/ddouble.h): far out of a slow corner the line spacing is far below a
    // double's rounding of ψ (~1e-16 of ψ), and the lines jumped while panning. Per tile (below): ψ_ref of tile t =
    // psiG (the terms measured from the view centre) + psiT[t] (the tile's own series, measured from its centre, and
    // the plain terms it evaluates in their own form, measured from the view centre).
    using physics::cdd;
    using physics::dd;
    dd psiG{};
    const cdd cD(c);
    auto push = [&f](const std::array<float, 16> &t) {
        f.elements.insert(f.elements.end(), t.begin(), t.end());
        ++f.records;
    };
    // the tiles (V2-06b): the data area cut into STREAM_TILES × STREAM_TILES, each with its own series about its own
    // centre. An element near the view (too close for the view's series) is far from most tiles: in their series
    // its terms and its images' cancel exactly (in a slow region next to a group of elements they did not, in
    // float32: fuzzy lines); a tile it is close to evaluates its own form (there the flow is fast).
    constexpr int GX = STREAM_TILES, GY = STREAM_TILES, NT = GX * GY;
    const double areaW = W * upp, areaH = H * upp;
    const double tw = areaW / GX, th = areaH / GY, Rt = 0.5 * std::hypot(tw, th);
    f.halfW = float(0.5 * areaW);
    f.halfH = float(0.5 * areaH);
    f.tileW = float(tw);
    f.tileH = float(th);
    std::vector<cplx> tileCentre(NT);               // (in data units, exact doubles)
    for (int iy = 0; iy < GY; ++iy)
        for (int ix = 0; ix < GX; ++ix)
            tileCentre[size_t(iy * GX + ix)] = c + cplx(-0.5 * areaW + (ix + 0.5) * tw, -0.5 * areaH + (iy + 0.5) * th);
    std::vector<dd> psiT(NT);
    // the plain sources / vortices / doublets: one series about the view centre for the far ones (their sum is
    // worked out here, exactly, so terms that nearly cancel — wall images in a slow corner — lose nothing), the
    // others in the tiles' series or, where a tile is too close, relative to the view centre (δ = F(c + p) − F(c))
    struct FarTerm {
        int kind;                    // 0: coef log z (a source: s, a vortex: −i g), 1: A / z
        cplx coef;
        cdd d;                       // (series centre) − z0, exact
    };
    std::vector<FarTerm> farTerms;
    std::vector<std::vector<FarTerm>> tileTerms(NT);
    std::vector<int> tileJ(NT, 2);
    const double floorSpacing = smin * upp * slowFloor * p90 / N;                // the finest spacing drawn (/ N)
    const double seriesTol = STREAM_SERIES_TOL * floorSpacing;
    f.truncK = float(1.0 / (STREAM_TRUNC_SHIFT * upp));
    // the terms the series needs for a term of size `mag` at R / |d| = ratio (its share of the error: below
    // STREAM_SERIES_TOL × the finest spacing over all the plain terms); more than STREAM_TAYLOR_MAX: its own form
    size_t nTerms = plain.size();
    for (const physics::Flow &fl : system.flows)
        if (fl.periodic)
            nTerms += size_t(2 * fl.count + 1);
    const double termBudget = seriesTol / double(std::max<size_t>(nTerms, 1));
    auto termsNeeded = [&](double mag, double ratio) {
        if (!(ratio < STREAM_SERIES_RATIO))
            return STREAM_TAYLOR_MAX + 1;
        const double budget = termBudget * (1.0 - ratio);
        if (!(mag > budget))
            return 2;
        return std::max(2, int(std::ceil(std::log(budget / mag) / std::log(ratio))) - 1);
    };
    const dd twoPi = physics::ldexp(physics::DD_PI, 1);
    auto wrapped = [&](dd a) {                        // into (−π, π]
        while (a > physics::DD_PI)
            a -= twoPi;
        while (!(a > -physics::DD_PI))
            a += twoPi;
        return a;
    };
    constexpr int ALL_TILES = (1 << NT) - 1;
    int J = 2;
    for (size_t i = 0; i < plain.size(); ++i) {
        const Element &e = plain[i];
        if (e.type == ElementType::Uniform) {
            const cplx Wn = physics::complexVelocity(e, c) / N;      // V e^{−iα} / N
            std::array<float, 16> t{};
            t[0] = float(ST_UNIFORM);
            t[4] = float(Wn.real());
            t[5] = float(Wn.imag());
            psiG += (cdd(Wn) * cD).im;
            push(t);
            continue;
        }
        if (e.type == ElementType::Sector) {
            const cplx d = c - e.z0();
            const bool isFar = std::abs(d) > far;
            const double V = e.v[physics::P::SEC_V], n = physics::sectorN(e), beta = physics::sectorBeta(e);
            const cplx rot = physics::sectorRot(e);
            const double thc = physics::sectorLocalAngle(e, c);
            std::array<float, 16> t{};
            t[0] = float(ST_SECTOR);
            t[1] = isFar ? 1.0f : 0.0f;
            t[2] = float(d.real());
            t[3] = float(d.imag());
            t[4] = V < 0 ? -1.0f : 1.0f;
            t[5] = float(std::log(std::abs(V)) - std::log(N));
            t[6] = float(n);
            t[7] = float(beta);
            t[8] = float(rot.real());
            t[9] = float(rot.imag());
            t[10] = float(thc);
            t[11] = float(std::log(n * std::abs(V)) - std::log(N));
            t[14] = phi ? 0.0f : 1.0f;                   // e^{i·phase}: i for i·F (φ), 1 for F
            t[15] = phi ? 1.0f : 0.0f;
            if (isFar) {
                const double rc = std::abs(d);
                const cplx Fc = (V < 0 ? -1.0 : 1.0)
                                * std::exp(std::log(std::abs(V)) - std::log(N) + n * std::log(rc))
                                * std::exp(cplx(0, n * thc)) * (phi ? cplx(0.0, 1.0) : cplx(1.0, 0.0));
                t[12] = float(Fc.real());
                t[13] = float(Fc.imag());
                psiG += dd(Fc.imag());
            }
            f.masked = true;
            push(t);
            continue;
        }
        if (e.type == ElementType::Wall)
            continue;
        // source / vortex / doublet
        const cdd dD = cD - cdd(e.z0());                 // (exact: the difference of two doubles is a dd)
        const cplx d = physics::toComplex(dD);
        const double ratio = halfDiag / std::abs(d);
        std::array<float, 16> t{};
        t[2] = float(d.real());
        t[3] = float(d.imag());
        const bool atCentre = std::abs(d) < 1e-3 * upp;  // (relative forms need d ≠ 0: then the plain form)
        t[1] = atCentre ? 1.0f : 0.0f;
        int kind = 0;
        cplx coef;
        double cut = 0.0, s = 0.0;
        if (e.type == ElementType::Source) {
            const double m = e.v[physics::P::S_M];
            s = m / (2.0 * PI) / N;
            cut = sourceCutAngle(plain, i);
            const cplx rot = std::exp(cplx(0, -(cut - PI)));       // ψ jumps along the direction `cut`
            t[0] = float(ST_SOURCE);
            t[4] = float(s);
            t[5] = float(f.jumpsWhole ? std::round(m / quantum) : m / quantum);   // the jump across the cut, in quanta
            t[6] = float(rot.real());
            t[7] = float(wrapped(physics::arg(dD) + (physics::DD_PI - dd(cut))).hi);   // θ_c = arg(d · rot)
            t[8] = float(rot.imag());
            coef = s;
        } else if (e.type == ElementType::Vortex) {
            const double g = e.v[physics::P::VX_GAMMA] / (2.0 * PI) / N;
            t[0] = float(ST_VORTEX);
            t[4] = float(g);
            coef = cplx(0.0, -g);
        } else {
            const cplx A = e.v[physics::P::D_MU] * physics::unitDeg(e.v[physics::P::D_DELTA]) / N;
            t[0] = float(ST_DOUBLET);
            t[4] = float(A.real());
            t[5] = float(A.imag());
            coef = A;
            kind = 1;
        }
        // ψ of this term at a point x, given x − z0 (dd), and its size for the series
        auto value = [&](const cdd &dx) -> dd {
            if (e.type == ElementType::Source)
                return dd(s) * wrapped(physics::arg(dx) + (physics::DD_PI - dd(cut)));
            if (e.type == ElementType::Vortex)
                return dd(coef.imag()) * physics::logAbs(dx);
            return (cdd(coef) / dx).im;
        };
        auto size = [&](double dist) { return kind == 1 ? std::abs(coef) / dist : std::abs(coef); };
        // a cut that may cross the series' disc (centre x, radius R): a record that only counts its crossings
        auto cutRecord = [&](const cdd &dx, double rRatio, bool tileRelative, int mask) {
            if (e.type != ElementType::Source)
                return;
            const dd thx = wrapped(physics::arg(dx) + (physics::DD_PI - dd(cut)));
            const double reach = std::asin(std::min(1.0, 1.05 * rRatio)) + 1e-3;
            if (PI - std::abs(thx.hi) > reach)
                return;
            std::array<float, 16> ct = t;
            const cplx dxc = physics::toComplex(dx);
            ct[0] = float(ST_CUT);
            ct[1] = tileRelative ? 1.0f : 0.0f;
            ct[2] = float(dxc.real());
            ct[3] = float(dxc.imag());
            ct[7] = float(thx.hi);
            ct[9] = float(mask);
            push(ct);
        };
        const int jg = atCentre ? STREAM_TAYLOR_MAX + 1 : termsNeeded(size(std::abs(d)), ratio);
        if (jg <= STREAM_TAYLOR_MAX) {                   // far from the view: the view's series
            farTerms.push_back({kind, coef, dD});
            J = std::max(J, jg);
            psiG += value(dD);
            cutRecord(dD, ratio, false, ALL_TILES);
            continue;
        }
        int mask = 0;                                    // the tiles that evaluate it in its own form
        for (int ti = 0; ti < NT; ++ti) {
            const cdd dT = cdd(tileCentre[size_t(ti)]) - cdd(e.z0());
            const double distT = std::abs(physics::toComplex(dT));
            const int jt = termsNeeded(size(distT), Rt / distT);
            if (jt <= STREAM_TAYLOR_MAX) {
                tileTerms[size_t(ti)].push_back({kind, coef, dT});
                tileJ[size_t(ti)] = std::max(tileJ[size_t(ti)], jt);
                psiT[size_t(ti)] += value(dT);
                cutRecord(dT, Rt / distT, true, 1 << ti);
            } else {
                mask |= 1 << ti;
                if (!atCentre)
                    psiT[size_t(ti)] += value(dD);
            }
        }
        if (mask != 0) {
            t[9] = float(mask);
            push(t);
        }
    }
    // rows (a channel): every copy of every row is one term. A copy whose nearest pole is far joins the series (the
    // Taylor coefficients of cot from its recursion, (n + 1) c_{n+1} = −(δ_n0 + Σ c_i c_{n−i}), in dd); the others:
    // relative forms when the view is small next to the period (deep zoom keeps its digits), direct ones otherwise
    struct RowTerm {
        bool doublet;
        cplx coef;
        cdd uc;                      // s (c − z0)
        cplx s;
        double mag, dist;            // its size for the series and its nearest pole's distance (the truncation)
    };
    std::vector<RowTerm> rowTerms;
    // V2-22a: the rows evaluated per pixel, split on each side of the row's line (Im u = 0): log sin u = −iσu +
    // log(iσ/2) + log(1 − e^{2iσu}) (σ = ±1, the side; physics::stableLogSin's branches exactly), cot u = −iσ −
    // 2iσ e^{2iσu} / (1 − e^{2iσu}). A tile takes the linear part for one side σ_t (its farther side) exactly: the
    // constant into its ψ_ref, the slope into its series (tileLin: w), both summed in dd — far from the elements the rows'
    // linear parts cancel exactly there, and a pixel adds only the part that decays, e^{2iσu}, in float32 (relative
    // to itself). A pixel on the other side adds the difference of the two linear parts (fast flow near the rows).
    std::vector<cdd> tileLin(NT);
    const cdd dLog2 = cdd(-physics::DD_LN2);         // log(1 / 2)
    const dd halfPi = physics::ldexp(physics::DD_PI, -1);
    for (const physics::Flow &fl : system.flows) {
        if (!fl.periodic)
            continue;
        const Element &e = fl.e;
        const cplx s = PI / fl.period;
        const bool rel = halfDiag < STREAM_ROW_RELATIVE * std::abs(fl.period);
        const bool doublet = e.type == ElementType::Doublet;
        cplx coef;                                   // source / vortex: F = coef · log sin u; doublet: F = coef · cot u
        if (e.type == ElementType::Source)
            coef = e.v[physics::P::S_M] / (2.0 * PI) / N;
        else if (e.type == ElementType::Vortex)
            coef = cplx(0, -e.v[physics::P::VX_GAMMA] / (2.0 * PI)) / N;
        else
            coef = e.v[physics::P::D_MU] * physics::unitDeg(e.v[physics::P::D_DELTA]) * s / N;
        for (int kc = -fl.count; kc <= fl.count; ++kc) {
            const cplx z0 = e.z0() + double(kc) * fl.shift;
            const cdd dD = cD - cdd(z0);
            const cplx d = physics::toComplex(dD);
            const cdd uc = cdd(s) * dD;
            // the nearest pole of the row: z0 + k P
            const double k0 = std::round((d * std::conj(fl.period)).real() / std::norm(fl.period));
            double dist = INFINITY;
            for (double kk : {k0 - 1, k0, k0 + 1})
                dist = std::min(dist, std::abs(d - kk * fl.period));
            const double ratio = halfDiag / dist;
            const double mag = doublet ? std::abs(coef) / (std::abs(s) * dist) : std::abs(coef);
            const int j = termsNeeded(mag, ratio);
            if (rel || j <= STREAM_TAYLOR_MAX) {
                const cdd F = doublet ? cdd(coef) * physics::stableCot(uc) : cdd(coef) * physics::stableLogSin(uc);
                psiG += F.im;
            }
            if (j <= STREAM_TAYLOR_MAX) {
                rowTerms.push_back({doublet, coef, uc, s, mag, dist});
                J = std::max(J, doublet ? j + 1 : j);
                continue;
            }
            std::array<float, 16> t{};
            t[0] = float(e.type == ElementType::Source ? ST_ROW_SOURCE
                         : e.type == ElementType::Vortex ? ST_ROW_VORTEX : ST_ROW_DOUBLET);
            t[1] = rel ? 1.0f : 0.0f;
            t[2] = float(d.real());
            t[3] = float(d.imag());
            t[4] = float(coef.real());
            t[5] = float(coef.imag());
            t[6] = float(s.real());
            t[7] = float(s.imag());
            t[10] = float(ALL_TILES);
            if (rel) {
                const cplx K = physics::toComplex(physics::stableCot(uc));
                t[8] = float(K.real());
                t[9] = float(K.imag());
                push(t);
                continue;
            }
            // split (above): each tile's side σ_t = the side of its corner farthest from the row's line
            int maskUp = 0, maskDown = 0;
            const cdd cc(coef), csD = cdd(coef) * cdd(s);
            for (int ti = 0; ti < NT; ++ti) {
                const cplx tc = tileCentre[size_t(ti)];
                double far1 = 0.0;
                for (double sx : {-0.5, 0.5})
                    for (double sy : {-0.5, 0.5}) {
                        const double im = (s * (tc + cplx(sx * tw, sy * th) - z0)).imag();
                        if (std::abs(im) > std::abs(far1))
                            far1 = im;
                    }
                const bool up = far1 > 0.0;
                (up ? maskUp : maskDown) |= 1 << ti;
                const dd sg(up ? 1.0 : -1.0);
                const cdd ut = cdd(s) * (cdd(tc) - cdd(z0));                     // u at the tile's centre
                const cdd mis(dd(0.0), -sg);                                     // −iσ
                if (doublet) {
                    psiT[size_t(ti)] += (cc * mis).im;
                } else {
                    // −iσ u_t + log(iσ / 2) = −iσ u_t − log 2 + iσπ/2
                    const cdd lin = mis * ut + dLog2 + cdd(dd(0.0), sg * halfPi);
                    psiT[size_t(ti)] += (cc * lin).im;
                    tileLin[size_t(ti)] += csD * mis;
                }
            }
            for (int side = 0; side < 2; ++side) {
                const int mask = side == 0 ? maskUp : maskDown;
                if (mask == 0)
                    continue;
                t[1] = side == 0 ? 2.0f : 3.0f;          // (σ_t = +1 / −1)
                t[10] = float(mask);
                push(t);
            }
        }
    }
    // the series: b_j (the coefficient of (p / R)^j, j = 1 … J), summed in dd —
    //   plain C log z:  −C (−R / d)^j / j        A / z:  (A / d) (−R / d)^j
    //   row coef log sin u:  coef σ γ_{j−1} / j   row coef cot u:  coef γ_j      (σ = s R, γ_n = c_n σ^n)
    auto series = [&](const std::vector<FarTerm> &terms, const std::vector<RowTerm> &rowsIn, double R, int Jn,
                      const cdd &lin) {
        std::vector<cdd> b(size_t(Jn) + 1);
        b[1] = lin * dd(R);                               // (a linear part: w = lin)
        // its truncation: the terms' sizes × (R / |d|)^(J + 1) / (1 − R / |d|) (V2-22a: the pixels' floor)
        double trunc = 0.0;
        auto cut = [&](double mag, double ratio) {
            if (ratio < 1.0)
                trunc += mag * std::pow(ratio, Jn + 1) / (1.0 - ratio);
            else
                trunc = INFINITY;
        };
        for (const FarTerm &ft : terms) {
            const double dist = std::abs(physics::toComplex(ft.d));
            cut(ft.kind == 0 ? std::abs(ft.coef) : std::abs(ft.coef) / dist, R / dist);
        }
        for (const RowTerm &rt : rowsIn)
            cut(rt.mag, R / rt.dist);
        for (const FarTerm &ft : terms) {
            const cdd step = cdd(dd(-R)) / ft.d;          // (−R / d)
            const cdd cc(ft.coef);
            const cdd lead = ft.kind == 0 ? cc : cc / ft.d;
            cdd rj(dd(1.0));
            for (int j = 1; j <= Jn; ++j) {
                rj = rj * step;
                const cdd term = lead * rj;
                b[size_t(j)] += ft.kind == 0 ? cdd(-(term.re / dd(double(j))), -(term.im / dd(double(j)))) : term;
            }
        }
        for (const RowTerm &rt : rowsIn) {
            const cdd sigma = cdd(rt.s) * dd(R);
            std::vector<cdd> g(size_t(Jn) + 1);
            g[0] = physics::stableCot(rt.uc);
            for (int n = 0; n < Jn; ++n) {
                cdd acc = n == 0 ? cdd(dd(1.0)) : cdd();
                for (int i2 = 0; i2 <= n; ++i2)
                    acc += g[size_t(i2)] * g[size_t(n - i2)];
                const cdd next = -(sigma * acc);
                g[size_t(n + 1)] = cdd(next.re / dd(double(n + 1)), next.im / dd(double(n + 1)));
            }
            const cdd cc(rt.coef);
            for (int j = 1; j <= Jn; ++j) {
                if (rt.doublet) {
                    b[size_t(j)] += cc * g[size_t(j)];
                } else {
                    const cdd term = cc * sigma * g[size_t(j - 1)];
                    b[size_t(j)] += cdd(term.re / dd(double(j)), term.im / dd(double(j)));
                }
            }
        }
        std::array<float, 16> head{};
        head[0] = float(ST_TAYLOR);
        head[1] = float(Jn);
        head[2] = float(1.0 / R);
        head[3] = float(trunc);
        push(head);
        for (int j0 = 1; j0 <= Jn; j0 += 8) {
            std::array<float, 16> t{};
            for (int m = 0; m < 8 && j0 + m <= Jn; ++m) {
                const cplx bj = physics::toComplex(b[size_t(j0 + m)]);
                t[size_t(2 * m)] = float(bj.real());
                t[size_t(2 * m + 1)] = float(bj.imag());
            }
            push(t);
        }
    };
    if (!farTerms.empty() || !rowTerms.empty())
        series(farTerms, rowTerms, halfDiag, J, cdd());
    // the walls (and a sector's sides that act as walls): no lines on their solid side
    for (const Element &w : system.walls) {
        std::array<float, 16> t{};
        const cplx n = physics::wallNormal(w);
        t[0] = float(ST_WALL);
        t[2] = float(physics::signedDistance(w, c));
        t[4] = float(n.real());
        t[5] = float(n.imag());
        push(t);
        f.masked = true;
    }
    // the loop's records end here; the tiles' series follow (each tile evaluates only its own)
    f.count = f.records;
    f.tiles.assign(size_t(NT) * 8, 0.0f);
    f.tables.assign(size_t(NT) * STREAM_LEVELS, 0.0f);
    f.refHi.assign(NT, 0.0);
    f.refLo.assign(NT, 0.0);
    std::vector<float> viewTable;                        // (tiles with no terms of their own: ψ_ref = psiG)
    for (int ti = 0; ti < NT; ++ti) {
        float *info = &f.tiles[size_t(ti) * 8];
        info[0] = -1.0f;                                 // the head record of its series (none: −1)
        const cplx o = tileCentre[size_t(ti)] - c;
        info[4] = float(o.real());
        info[5] = float(o.imag());
        const cdd &lin = tileLin[size_t(ti)];
        if (!tileTerms[size_t(ti)].empty() || lin.re.hi != 0.0 || lin.im.hi != 0.0) {
            info[0] = float(f.records);
            info[1] = float(tileJ[size_t(ti)]);
            info[2] = float(1.0 / Rt);
            series(tileTerms[size_t(ti)], {}, Rt, tileJ[size_t(ti)], lin);
        }
        const dd ref = psiG + psiT[size_t(ti)];
        f.refHi[size_t(ti)] = ref.hi;
        f.refLo[size_t(ti)] = ref.lo;
        const bool plainTile = psiT[size_t(ti)].hi == 0.0 && psiT[size_t(ti)].lo == 0.0;
        float *table = &f.tables[size_t(ti) * STREAM_LEVELS];
        if (plainTile && !viewTable.empty()) {
            std::copy(viewTable.begin(), viewTable.end(), table);
            continue;
        }
        for (int L = 0; L < STREAM_LEVELS; ++L)
            table[L] = float(physics::fmod(ref, std::ldexp(quantum, L + base)));
        if (plainTile)
            viewTable.assign(table, table + STREAM_LEVELS);
    }
    f.draw = f.records > 0;
    return f;
}

// ------------------------------------------------------------------------------------------------ the shader in C++
// (float32 throughout, the same operations as cpp/shaders/streamlines.frag — keep both in step)
namespace {

struct v2 {
    float x, y;
};
v2 add(v2 a, v2 b) { return {a.x + b.x, a.y + b.y}; }
v2 sub(v2 a, v2 b) { return {a.x - b.x, a.y - b.y}; }
v2 scl(v2 a, float k) { return {a.x * k, a.y * k}; }
v2 mul(v2 a, v2 b) { return {a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x}; }
v2 dvd(v2 a, v2 b) {
    const float den = b.x * b.x + b.y * b.y;
    return {(a.x * b.x + a.y * b.y) / den, (a.y * b.x - a.x * b.y) / den};
}
float len(v2 a) { return std::sqrt(a.x * a.x + a.y * a.y); }

// The elementary functions from + − × ÷ only (V2-06b): a graphics card's own atan / log / exp / sin are fast
// approximations whose error differs from card to card (~1e-6 on some): the picture then differs from what the
// tests check, and terms that nearly cancel turn the difference into noise. These give the same result on every card
// and here (to an ulp or two), ~1e-7 relative.
constexpr float PIF = 3.14159265358979f;
constexpr float LN2_HI = 0.693145751953125f, LN2_LO = 1.428606765330187e-06f;   // ln 2 = HI + LO, HI exact in 16 bits
float pow2(int e) {                              // 2^e exactly
    if (e < -126)
        return 0.0f;
    if (e > 127)
        return INFINITY;
    return std::bit_cast<float>(std::int32_t((e + 127) << 23));
}
float expF(float x) {
    if (x < -87.0f)
        return 0.0f;
    x = std::min(x, 88.0f);
    const float kf = std::floor(x * 1.44269504f + 0.5f);
    const float r = (x - kf * LN2_HI) - kf * LN2_LO;                  // |r| <= 0.35
    float pl = 1.0f / 40320.0f;
    for (float c : {1.0f / 5040.0f, 1.0f / 720.0f, 1.0f / 120.0f, 1.0f / 24.0f, 1.0f / 6.0f, 0.5f, 1.0f, 1.0f})
        pl = pl * r + c;
    return pl * pow2(int(kf));
}
float logF(float x) {                            // x > 0
    if (!(x > 0.0f))
        return -INFINITY;
    int adj = 0;
    if (x < 1.17549435e-38f) {                   // (a denormal: scale it up first)
        x *= 8388608.0f;
        adj = -23;
    }
    const std::int32_t bits = std::bit_cast<std::int32_t>(x);
    int e = ((bits >> 23) & 255) - 127 + adj;
    float m = std::bit_cast<float>(std::int32_t((bits & 0x7fffff) | 0x3f800000));   // [1, 2)
    if (m > 1.41421356f) {
        m *= 0.5f;
        e += 1;
    }
    const float t = (m - 1.0f) / (m + 1.0f);     // |t| <= 0.172
    const float t2 = t * t;
    float sr = 2.0f / 11.0f;
    for (float c : {2.0f / 9.0f, 2.0f / 7.0f, 2.0f / 5.0f, 2.0f / 3.0f, 2.0f})
        sr = sr * t2 + c;
    const float fe = float(e);
    return fe * LN2_HI + (fe * LN2_LO + t * sr);
}
float atanF(float y, float x) {                  // atan2, 0 for (0, 0)
    const float ax = std::abs(x), ay = std::abs(y);
    const float mx = std::max(ax, ay), mn = std::min(ax, ay);
    if (mx == 0.0f)
        return 0.0f;
    float a = mn / mx;                           // 0 … 1
    float off = 0.0f;
    if (a > 0.26794919f) {                       // tan 15°: a → (a √3 − 1) / (a + √3), + 30°
        a = (a * 1.73205081f - 1.0f) / (a + 1.73205081f);
        off = 0.52359878f;
    }
    const float a2 = a * a;
    float sr = 1.0f / 13.0f;
    for (float c : {-1.0f / 11.0f, 1.0f / 9.0f, -1.0f / 7.0f, 1.0f / 5.0f, -1.0f / 3.0f, 1.0f})
        sr = sr * a2 + c;
    float r = off + a * sr;
    if (ay > ax)
        r = 1.57079633f - r;
    if (x < 0.0f)
        r = PIF - r;
    return y < 0.0f ? -r : r;
}
// sin and cos: x = k π/2 + r (Cody–Waite: π/2 in three parts), |r| <= π/4
void sinCosF(float x, float &sn, float &cs) {
    const float kf = std::floor(x * 0.63661977f + 0.5f);
    const float r = ((x - kf * 1.5703125f) - kf * 4.837512969970703125e-4f) - kf * 7.54978995489188216e-8f;
    const float r2 = r * r;
    float ps = 1.0f / 362880.0f, pc = -1.0f / 3628800.0f;
    for (float c : {-1.0f / 5040.0f, 1.0f / 120.0f, -1.0f / 6.0f, 1.0f})
        ps = ps * r2 + c;
    for (float c : {1.0f / 40320.0f, -1.0f / 720.0f, 1.0f / 24.0f, -0.5f, 1.0f})
        pc = pc * r2 + c;
    const float sr = r * ps;
    const int qd = int(kf) & 3;
    sn = qd == 0 ? sr : qd == 1 ? pc : qd == 2 ? -sr : -pc;
    cs = qd == 0 ? pc : qd == 1 ? -sr : qd == 2 ? -pc : sr;
}
float sinF(float x) {
    float sn, cs;
    sinCosF(x, sn, cs);
    return sn;
}
float cosF(float x) {
    float sn, cs;
    sinCosF(x, sn, cs);
    return cs;
}
float sinhS(float y) {
    if (std::abs(y) < 1e-2f)
        return y * (1.0f + y * y / 6.0f);
    return 0.5f * (expF(y) - expF(-y));
}
float coshF(float y) { return 0.5f * (expF(y) + expF(-y)); }
v2 csin(v2 v) { return {sinF(v.x) * coshF(v.y), cosF(v.x) * sinhS(v.y)}; }
v2 ccos(v2 v) { return {cosF(v.x) * coshF(v.y), -sinF(v.x) * sinhS(v.y)}; }
v2 cexpF(v2 v) {
    const float m = expF(v.x);
    float sn, cs;
    sinCosF(v.y, sn, cs);
    return {m * cs, m * sn};
}
v2 clogF(v2 v) { return {logF(len(v)), atanF(v.y, v.x)}; }
v2 stableCotF(v2 u) {                            // physics::stableCot in float (|q| <= 1: no overflow)
    const bool up = u.y > 0.0f;
    const v2 q = cexpF(up ? v2{-2.0f * u.y, 2.0f * u.x} : v2{2.0f * u.y, -2.0f * u.x});
    const v2 a = up ? v2{q.x + 1.0f, q.y} : v2{1.0f + q.x, q.y};
    const v2 b = up ? v2{q.x - 1.0f, q.y} : v2{1.0f - q.x, -q.y};
    const v2 r = dvd(a, b);
    return {-r.y, r.x};                          // i · r
}
v2 stableLogSinF(v2 u) {
    const bool up = u.y > 0.0f;
    const v2 q = cexpF(up ? v2{-2.0f * u.y, 2.0f * u.x} : v2{2.0f * u.y, -2.0f * u.x});
    const v2 w = up ? v2{q.x - 1.0f, q.y} : v2{1.0f - q.x, -q.y};
    const v2 l = clogF(v2{0.5f * w.y, -0.5f * w.x});          // log(w / 2i)
    return up ? v2{u.y + l.x, -u.x + l.y} : v2{-u.y + l.x, u.x + l.y};
}
// log(1 + q) with every digit relative to q: 2 atanh(w), w = q / (2 + q); |q| <= 0.3 → |w| <= 0.18, 7 terms
v2 clog1pSeries(v2 q) {
    const v2 w = dvd(q, v2{2.0f + q.x, q.y});
    const v2 w2 = mul(w, w);
    v2 sr{1.0f / 13.0f, 0.0f};
    for (float c : {11.0f, 9.0f, 7.0f, 5.0f, 3.0f, 1.0f})
        sr = add(mul(sr, w2), v2{1.0f / c, 0.0f});
    return scl(mul(w, sr), 2.0f);
}
// e^z − 1 the same way (the sector's far form): the series up to |z| = 0.3 (11 terms), else exp / cos / sin
v2 cexpm1(v2 z) {
    if (z.x * z.x + z.y * z.y < 0.09f) {
        v2 sr{1.0f / 39916800.0f, 0.0f};                    // 1 / 11!
        for (float c : {3628800.0f, 362880.0f, 40320.0f, 5040.0f, 720.0f, 120.0f, 24.0f, 6.0f, 2.0f, 1.0f})
            sr = add(mul(sr, z), v2{1.0f / c, 0.0f});
        return mul(z, sr);
    }
    const v2 e = cexpF(z);
    return {e.x - 1.0f, e.y};
}
v2 clog1pAny(v2 q) {
    if (q.x * q.x + q.y * q.y < 0.09f)
        return clog1pSeries(q);
    return clogF(v2{1.0f + q.x, q.y});
}

// a source's angle at the pixel measured from its angle at a centre (d = centre − z0, pp = the pixel's offset from
// that centre): arg(1 + pp / d), every digit relative
float relAngle(v2 d, v2 pp) {
    const v2 z = add(d, pp), q = dvd(pp, d);
    return q.x * q.x + q.y * q.y < 0.09f ? clog1pSeries(q).y : atanF(z.y * d.x - z.x * d.y, z.x * d.x + z.y * d.y);
}
// the angle θ_c + dθ beyond ±π: the pixel is across the cut, n quanta less / more
void countCut(float thc, float dth, float n, float &jumps) {
    const float th = thc + dth;
    if (th > PIF)
        jumps -= n;
    else if (th <= -PIF)
        jumps += n;
}
// a series about a centre (head record t, its coefficients in the next records, 8 per record), pp = the pixel's
// offset from the centre, u = pp / R: S(u) = Σ b_j u^j by Horner for Q(u) = Σ b_j u^(j−1) and Q'; S = u Q,
// w = S' / R = (Q + u Q') / R
// (V2-22a: + the sizes of its terms for the rounding estimate: Σ |b_j| r^j and its derivative / R, r = |u|)
void seriesAt(const float *t, v2 pp, float &psi, v2 &w, float &mag, float &magW) {
    const int J = int(t[1]);
    const v2 u = scl(pp, t[2]);
    const float r = std::sqrt(u.x * u.x + u.y * u.y);
    const float *b = t + 16;
    v2 qv{b[2 * (J - 1)], b[2 * (J - 1) + 1]}, dq{0.0f, 0.0f};
    float br = len(qv), dbr = 0.0f;
    for (int j = J - 1; j >= 1; --j) {
        dq = add(mul(dq, u), qv);
        const v2 bj{b[2 * (j - 1)], b[2 * (j - 1) + 1]};
        qv = add(mul(qv, u), bj);
        dbr = dbr * r + br;
        br = br * r + len(bj);
    }
    psi = mul(u, qv).y;
    w = scl(add(qv, mul(u, dq)), t[2]);
    mag += r * br;
    magW += (br + r * dbr) * t[2];
}

}  // namespace

StreamPixel streamPixel(const StreamFrame &f, float px, float py) {
    StreamPixel out;
    const v2 p{px, py};
    // the pixel's tile, and the pixel's offset from the tile's centre
    const int tx = std::clamp(int(std::floor((p.x + f.halfW) / f.tileW)), 0, STREAM_TILES - 1);
    const int ty = std::clamp(int(std::floor((p.y + f.halfH) / f.tileH)), 0, STREAM_TILES - 1);
    const int ti = ty * STREAM_TILES + tx;
    out.tile = ti;
    const float *info = &f.tiles[size_t(ti) * 8];
    const v2 pt = sub(p, v2{info[4], info[5]});
    for (int i = 0; i < f.count; ++i) {
        const float *t = &f.elements[size_t(i) * 16];
        const int type = int(t[0]);
        // (sources / vortices / doublets / cut records: only in the tiles of their mask)
        if ((type == ST_SOURCE || type == ST_VORTEX || type == ST_DOUBLET || type == ST_CUT)
            && ((int(t[9]) >> ti) & 1) == 0)
            continue;
        if (type >= ST_ROW_SOURCE && type <= ST_ROW_DOUBLET && ((int(t[10]) >> ti) & 1) == 0)
            continue;
        const bool flag = t[1] > 0.5f;
        const v2 d{t[2], t[3]};
        const v2 z = add(d, p);                  // the element's offset to the pixel
        v2 w{0, 0};
        float psi = 0;
        float grow = 1.0f;                       // (its rounding: grow × |ψ| ulps, V2-22a)
        if (type == ST_UNIFORM) {
            psi = t[4] * p.y + t[5] * p.x;
            w = {t[4], t[5]};
        } else if (type == ST_SOURCE) {
            // relative to the view centre: δ = s (θ − θ_c), θ measured from the cut; crossing the cut adds a whole
            // number of quanta, counted apart (exact) — flag: the view centre is on the source, the plain form
            if (flag) {
                const v2 zr = mul(z, v2{t[6], t[8]});
                psi = t[4] * atanF(zr.y, zr.x);
            } else {
                const float dth = relAngle(d, p);
                countCut(t[7], dth, t[5], out.jumps);
                psi = t[4] * dth;
            }
            w = dvd(v2{t[4], 0}, z);
        } else if (type == ST_VORTEX) {
            if (flag) {
                psi = -t[4] * logF(len(z));
            } else {                                     // −g log|1 + p / d|
                const v2 q = dvd(p, d);
                psi = -t[4] * (q.x * q.x + q.y * q.y < 0.09f
                                   ? clog1pSeries(q).x
                                   : 0.5f * (logF(z.x * z.x + z.y * z.y) - logF(d.x * d.x + d.y * d.y)));
            }
            w = dvd(v2{0, -t[4]}, z);
        } else if (type == ST_DOUBLET) {
            const v2 A{t[4], t[5]};
            psi = flag ? dvd(A, z).y : dvd(mul(v2{-A.x, -A.y}, p), mul(d, z)).y;   // A / z − A / d = −A p / (d z)
            w = dvd(v2{-A.x, -A.y}, mul(z, z));
        } else if (type == ST_SECTOR) {
            const float sgn = t[4], logV = t[5], n = t[6], beta = t[7], logNV = t[11];
            const v2 rot{t[8], t[9]};
            float th;
            float logr;
            if (flag) {                                  // (far: relative to the view centre)
                const v2 L1 = clog1pSeries(dvd(p, d));
                th = t[10] + L1.y;
                logr = logF(len(z));
                // F(z) / N − F(c) / N = F(c) / N · ((1 + q)^n − 1)
                const v2 E = cexpm1(v2{n * L1.x, n * L1.y});      // (1 + q)^n − 1
                psi = mul(v2{t[12], t[13]}, E).y;
            } else {
                const v2 zeta = mul(z, rot);
                const float hb = 0.5f * beta;
                const v2 zh = mul(zeta, v2{cosF(hb), -sinF(hb)});
                th = atanF(zh.y, zh.x) + hb;
                logr = logF(len(zeta));
                const float ex = logV + n * logr;
                psi = sgn * expF(ex) * (sinF(n * th) * t[14] + cosF(n * th) * t[15]);
                grow = 1.0f + std::abs(ex);              // (exp of a rounded exponent)
            }
            const float mag = sgn * expF(logNV + (n - 1.0f) * logr);
            w = mul(v2{t[14], t[15]}, mul(rot, v2{mag * cosF((n - 1.0f) * th), mag * sinF((n - 1.0f) * th)}));
            if (th < -1e-6f || th > beta + 1e-6f)
                out.fluid = false;
        } else if (type >= ST_ROW_SOURCE && type <= ST_ROW_DOUBLET) {
            const v2 coef{t[4], t[5]}, sc{t[6], t[7]};
            const bool doublet = type == ST_ROW_DOUBLET;
            v2 cotu{0.0f, 0.0f};
            if (t[1] > 1.5f) {                           // split (V2-22a): the part that decays, + the other side's
                const float st = t[1] < 2.5f ? 1.0f : -1.0f;  // linear part where the pixel is across the line
                const v2 u = mul(sc, z);
                const bool up = u.y > 0.0f;
                const float sp = up ? 1.0f : -1.0f;
                const v2 q = cexpF(up ? v2{-2.0f * u.y, 2.0f * u.x} : v2{2.0f * u.y, -2.0f * u.x});   // e^{2iσu}
                const v2 om{1.0f - q.x, -q.y};                                                   // 1 − q
                const v2 g = dvd(q, om);                                                         // q / (1 − q)
                const v2 cs = mul(coef, sc);
                v2 F, wv;
                if (doublet) {
                    F = mul(coef, scl(v2{-g.y, g.x}, -2.0f * sp));          // −2iσ q / (1 − q)
                    wv = scl(mul(cs, dvd(q, mul(om, om))), 4.0f);            // 4 coef s q / (1 − q)²
                    if (sp != st)
                        F = add(F, mul(coef, v2{0.0f, -2.0f * sp}));         // −iσ + iσ_t
                } else {
                    F = mul(coef, clog1pAny(v2{-q.x, -q.y}));               // log(1 − q)
                    wv = mul(cs, scl(v2{-g.y, g.x}, -2.0f * sp));            // coef s (−2iσ q / (1 − q))
                    if (sp != st) {                                         // σ(−2iu + iπ); w: −2iσ coef s
                        F = add(F, mul(coef, scl(v2{2.0f * u.y, PIF - 2.0f * u.x}, sp)));
                        wv = add(wv, mul(cs, v2{0.0f, -2.0f * sp}));
                    }
                }
                psi = F.y;
                w = wv;
            } else if (flag) {                           // (rows: the flag means "relative to the view centre")
                const v2 K{t[8], t[9]};
                const v2 v = mul(sc, p);
                const v2 sv = csin(v), cv = ccos(v);
                const v2 den = add(mul(K, sv), cv);       // K sin v + cos v
                cotu = dvd(sub(mul(K, cv), sv), den);     // cot(u_c + v)
                if (doublet) {                            // cot u − K = −(1 + K²) sin v / den
                    const v2 g = dvd(mul(add(v2{1.0f, 0.0f}, mul(K, K)), sv), den);
                    psi = -mul(coef, g).y;
                } else {                                  // log sin u − log sin u_c = log(1 + cos v − 1 + K sin v)
                    const v2 sh = csin(scl(v, 0.5f));
                    const v2 E = add(scl(mul(sh, sh), -2.0f), mul(K, sv));
                    psi = mul(coef, clog1pAny(E)).y;
                }
            } else {
                const v2 u = mul(sc, z);
                cotu = stableCotF(u);
                psi = doublet ? mul(coef, cotu).y : mul(coef, stableLogSinF(u)).y;
            }
            if (t[1] < 1.5f) {
                const v2 cs = mul(coef, sc);
                w = doublet ? scl(mul(cs, add(v2{1.0f, 0.0f}, mul(cotu, cotu))), -1.0f) : mul(cs, cotu);
            }
        } else if (type == ST_WALL) {
            if (t[2] + p.x * t[4] + p.y * t[5] < 0.0f)   // the signed distance from the wall
                out.fluid = false;
        } else if (type == ST_CUT) {                     // (flag: measured from the tile's centre)
            countCut(t[7], relAngle(d, flag ? pt : p), t[5], out.jumps);
        } else if (type == ST_TAYLOR) {                  // the view's series
            seriesAt(t, p, psi, w, out.mag, out.magW);
            out.trunc += t[3];
            grow = 0.0f;                                 // (its size: counted in seriesAt)
            i += (int(t[1]) + 7) / 8;                    // (its coefficients' records)
        }
        out.psi += psi;
        out.wx += w.x;
        out.wy += w.y;
        out.mag += grow * std::abs(psi);
        out.magW += grow * len(w);
    }
    if (info[0] >= 0.0f) {                       // the tile's own series
        float psi;
        v2 w;
        const float *h = &f.elements[size_t(info[0]) * 16];
        seriesAt(h, pt, psi, w, out.mag, out.magW);
        out.trunc += h[3];
        out.psi += psi;
        out.wx += w.x;
        out.wy += w.y;
    }
    return out;
}

float pixelFloor(const StreamFrame &f, const StreamPixel &s) {
    const float fl = std::max(f.slowFloor, f.errPsi * s.mag + f.truncK * s.trunc);
    return std::max(fl, f.errW * s.magW);
}

StreamProbe streamProbe(const StreamFrame &f, float px, float py, float dpr, float speedOf, float floorOf) {
    StreamProbe r;
    r.pixel = streamPixel(f, px, py);
    const StreamPixel &s = r.pixel;
    r.speed = std::sqrt(s.wx * s.wx + s.wy * s.wy);
    if (!s.fluid)
        return r;
    const float speed = speedOf >= 0.0f ? speedOf : r.speed;     // (φ lines: the speed of frame A, as the shader)
    const float floorV = speedOf >= 0.0f
                             ? std::max(floorOf, f.errPsi * s.mag + f.truncK * s.trunc)
                             : pixelFloor(f, s);
    r.floor = floorV;
    const float sp = std::max(speed, floorV);
    const float lev = std::log2(f.sminPx * f.upp * sp / f.q) - f.base;
    const float l0 = std::floor(lev);
    const float frac = lev - l0;
    const int m1 = std::clamp(int(l0) + 1, 0, STREAM_LEVELS - 1);
    const int e1 = m1 + int(f.base);
    const float s1 = f.q * pow2(e1);
    r.m1 = m1;
    r.s1 = s1;
    r.table = f.tables[size_t(s.tile) * STREAM_LEVELS + size_t(m1)];
    const float v = r.table + s.psi;
    float r1 = v - s1 * std::floor(v / s1);                       // GLSL mod()
    if (s.jumps != 0.0f && !f.jumpsWhole) {
        // the cuts crossed, strengths with no common quantum: added as they are (the lines do not meet across the
        // cut anyway)
        const float v2_ = r1 + s.jumps * float(f.jumpUnit);
        r1 = v2_ - s1 * std::floor(v2_ / s1);
    } else if (s.jumps != 0.0f) {
        // the cuts crossed: (jumps × q / N) mod s1, exact (s1 = 2^E · q / N)
        const int E = e1 + f.kN;
        if (E > 0) {
            const float k = E >= 24 ? s.jumps : s.jumps - pow2(E) * std::floor(s.jumps / pow2(E));
            const float jm = k * float(f.jumpUnit);
            const float v2_ = r1 + jm;
            r1 = v2_ - s1 * std::floor(v2_ / s1);
        }
    }
    r.r1 = r1;
    r.frac = frac;
    const float dEven = std::min(r1, s1 - r1), dOdd = std::abs(r1 - 0.5f * s1);
    const float toPx = dpr / (std::max(speed, 1e-30f) * f.upp);   // device pixels per unit of ψ / N
    r.toPx = toPx;
    const float lw = f.lineWidthPx * dpr;
    const float covE = std::clamp(0.5f * lw + 0.5f - dEven * toPx, 0.0f, 1.0f);
    const float g = std::clamp((frac - 0.35f) / 0.65f, 0.0f, 1.0f);
    const float fade = 1.0f - g * g * (3.0f - 2.0f * g);
    const float covO = std::clamp(0.5f * lw + 0.5f - dOdd * toPx, 0.0f, 1.0f) * fade;
    // right at a stagnation point (slower than the floor) the lines fade out, gone at half of it: there any rounding
    // of ψ is a large shift on screen (ψ error / speed)
    const float still = std::clamp(2.0f * speed / floorV - 1.0f, 0.0f, 1.0f);
    const float cov = std::max(covE, covO) * still;
    r.coverage = std::isfinite(cov) ? cov : 0.0f;
    return r;
}

float streamResidual(const StreamFrame &f, const StreamPixel &s, int m, float &spacing) {
    // (exactly streamProbe's steps for its level m1)
    const int e1 = m + int(f.base);
    const float s1 = f.q * pow2(e1);
    spacing = s1;
    const float v = f.tables[size_t(s.tile) * STREAM_LEVELS + size_t(m)] + s.psi;
    float r1 = v - s1 * std::floor(v / s1);
    if (s.jumps != 0.0f && !f.jumpsWhole) {
        const float v2_ = r1 + s.jumps * float(f.jumpUnit);
        r1 = v2_ - s1 * std::floor(v2_ / s1);
    } else if (s.jumps != 0.0f) {
        const int E = e1 + f.kN;
        if (E > 0) {
            const float k = E >= 24 ? s.jumps : s.jumps - pow2(E) * std::floor(s.jumps / pow2(E));
            const float jm = k * float(f.jumpUnit);
            const float v2_ = r1 + jm;
            r1 = v2_ - s1 * std::floor(v2_ / s1);
        }
    }
    return r1;
}

ArrowSpec arrowSpec(const StreamFrame &psi, const StreamFrame &phi, double arrowDensity) {
    ArrowSpec a;
    a.k = float(std::max(0.0, std::log2(ARROW_SPACING / std::max(arrowDensity, 0.1))));
    // P = q_B 2^(m + shift + base_B) ≈ S = q 2^(m + base)
    a.shift = int(std::lround(std::log2(double(psi.q) / double(phi.q)) + double(psi.base) - double(phi.base)));
    return a;
}

ArrowShape arrowShape(const ArrowSpec &a, float dpr) {
    ArrowShape s;
    s.hb = a.half * dpr;
    s.L = a.len * dpr;
    s.inv = 1.0f / std::sqrt(s.L * s.L + s.hb * s.hb);
    return s;
}

ArrowLevel arrowLevel(const StreamFrame &A, const StreamProbe &a, const ArrowSpec &spec, const ArrowShape &shape,
                      float dpr) {
    ArrowLevel l;
    if (!a.pixel.fluid)
        return l;
    const float sp = std::max(a.speed, a.floor);
    const float lev = std::log2(A.sminPx * A.upp * sp / A.q) - A.base + spec.k;
    const float l0 = std::floor(lev);
    l.frac = lev - l0;
    l.m = std::clamp(int(l0) + 1, 0, STREAM_LEVELS - 3);
    l.toPx = dpr / (std::max(a.speed, 1e-30f) * A.upp);
    float S;
    const float r = streamResidual(A, a.pixel, l.m, S);
    l.near = std::min(r, S - r) * l.toPx <= shape.hb + 1.0f;
    return l;
}

float arrowCoverage(const StreamFrame &A, const StreamProbe &a, const StreamFrame &B, const StreamPixel &b,
                    const ArrowSpec &spec, const ArrowShape &shape, const ArrowLevel &level) {
    if (level.m < 0 || !level.near)
        return 0.0f;
    const float toPx = level.toPx;
    auto at = [&](int m) {
        float S, S2, P;
        const float r = streamResidual(A, a.pixel, m, S);
        const float r2 = streamResidual(A, a.pixel, m + 1, S2);
        const float dpsi = r < 0.5f * S ? r : r - S;                 // from the nearest arrow line
        const float c = std::abs(dpsi) * toPx;
        if (c > shape.hb + 1.0f)
            return 0.0f;
        float t = r2 - dpsi;                                         // that line's ψ mod 2S: 0 (even) or S (odd)
        t = t - S2 * std::floor(t / S2);
        const bool odd = std::abs(t - S) < 0.5f * S;
        float rf = streamResidual(B, b, std::clamp(m + spec.shift, 0, STREAM_LEVELS - 1), P);
        if (odd) {                                                   // (staggered: half a period on the odd lines)
            rf = rf - 0.5f * P;
            rf = rf - P * std::floor(rf / P);
        }
        const float along = (rf > 0.5f * P ? rf - P : rf) * toPx;    // from the tip, along the flow
        const float d1 = -(along + shape.L);
        const float d2 = (c * shape.L + shape.hb * along) * shape.inv;
        return std::clamp(0.5f - std::max(d1, d2), 0.0f, 1.0f);
    };
    const float lo = at(level.m), hi = at(level.m + 1);
    const float g = std::clamp((level.frac - 0.6f) / 0.3f, 0.0f, 1.0f);   // (a shorter fade than the lines')
    const float fade = 1.0f - g * g * (3.0f - 2.0f * g);
    const float still = std::clamp(2.0f * a.speed / a.floor - 1.0f, 0.0f, 1.0f);
    const float cov = std::max(lo * fade, hi) * still;
    return std::isfinite(cov) ? cov : 0.0f;
}

float streamCoverage(const StreamFrame &f, float x, float y, float areaW, float areaH, float dpr) {
    const float px = (x - 0.5f * areaW) * f.upp, py = (0.5f * areaH - y) * f.upp;
    return streamProbe(f, px, py, dpr).coverage;
}

}  // namespace flowy::plot
