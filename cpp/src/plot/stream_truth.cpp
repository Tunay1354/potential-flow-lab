#include "plot/stream_truth.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace flowy::plot {

using physics::cdd;
using physics::cplx;
using physics::dd;
using physics::Element;
using physics::ElementType;

StreamTruth::StreamTruth(const physics::Scene &s) : StreamTruth(physics::buildImageSystem(s), false) {}

StreamTruth::StreamTruth(const physics::ImageSystem &system, bool quarter) : sys(system), turned(quarter) {
    for (const physics::Flow &f : sys.flows) {
        if (!f.periodic) {
            plain.push_back(f.e);
            continue;
        }
        physics::ImageSystem one;                // (a row alone: its velocity's size, for the double / dd choice)
        one.flows = {f};
        one.periodic = true;
        rows.push_back(one);
    }
    for (size_t i = 0; i < plain.size(); ++i)
        cuts.push_back(plain[i].type == ElementType::Source ? sourceCutAngle(plain, i) : 0.0);
}

dd StreamTruth::psi(cplx z, double N) const {
    constexpr double PI = std::numbers::pi;
    const dd twoPi = physics::ldexp(physics::DD_PI, 1);
    dd psi{};
    for (size_t i = 0; i < plain.size(); ++i) {
        const Element &e = plain[i];
        const cdd d = cdd(z) - cdd(e.z0());
        if (e.type == ElementType::Source) {
            dd th = physics::arg(d) + (physics::DD_PI - dd(cuts[i]));
            while (th > physics::DD_PI)
                th -= twoPi;
            while (!(th > -physics::DD_PI))
                th += twoPi;
            psi += dd(e.v[physics::P::S_M] / (2 * PI) / N) * th;
        } else if (e.type == ElementType::Vortex) {
            psi += dd(-e.v[physics::P::VX_GAMMA] / (2 * PI) / N) * physics::logAbs(d);
        } else if (e.type == ElementType::Doublet) {
            const cplx A = e.v[physics::P::D_MU] * physics::unitDeg(e.v[physics::P::D_DELTA]) / N;
            psi += (cdd(A) / d).im;
        } else if (e.type == ElementType::Uniform) {
            psi += (cdd(physics::complexVelocity(e, z) / N) * cdd(z)).im;
        } else if (e.type == ElementType::Sector) {
            const cplx F = physics::complexPotential(e, z);
            psi += dd((turned ? F.real() : F.imag()) / N);
        }
    }
    for (const physics::Flow &f : sys.flows) {
        if (!f.periodic)
            continue;
        const Element &e = f.e;
        const cplx s = PI / f.period;
        const bool doublet = e.type == ElementType::Doublet;
        cplx coef;
        if (e.type == ElementType::Source)
            coef = e.v[physics::P::S_M] / (2 * PI) / N;
        else if (e.type == ElementType::Vortex)
            coef = cplx(0, -e.v[physics::P::VX_GAMMA] / (2 * PI)) / N;
        else
            coef = e.v[physics::P::D_MU] * physics::unitDeg(e.v[physics::P::D_DELTA]) * s / N;
        for (int k = -f.count; k <= f.count; ++k) {
            const cdd u = cdd(s) * (cdd(z) - cdd(e.z0() + double(k) * f.shift));
            psi += (cdd(coef) * (doublet ? physics::stableCot(u) : physics::stableLogSin(u))).im;
        }
    }
    return psi;
}

// w(z) / N in double-double (deep in a slow corner the speed is far below a double's rounding of the sum)
cplx StreamTruth::velocity(cplx z, double N) const {
    constexpr double PI = std::numbers::pi;
    cdd w{};
    for (const Element &e : plain) {
        const cdd d = cdd(z) - cdd(e.z0());
        if (e.type == ElementType::Source)
            w += cdd(dd(e.v[physics::P::S_M] / (2 * PI) / N)) / d;
        else if (e.type == ElementType::Vortex)
            w += cdd(dd(0.0), dd(-e.v[physics::P::VX_GAMMA] / (2 * PI) / N)) / d;
        else if (e.type == ElementType::Doublet)
            w += -(cdd(e.v[physics::P::D_MU] * physics::unitDeg(e.v[physics::P::D_DELTA]) / N) / (d * d));
        else if (e.type == ElementType::Uniform)
            w += cdd(physics::complexVelocity(e, z) / N);
        else if (e.type == ElementType::Sector)
            w += cdd(physics::complexVelocity(e, z) * (turned ? cplx(0, 1) : cplx(1, 0)) / N);
    }
    for (const physics::Flow &f : sys.flows) {
        if (!f.periodic)
            continue;
        const Element &e = f.e;
        const cplx s = PI / f.period;
        cplx coef;
        if (e.type == ElementType::Source)
            coef = e.v[physics::P::S_M] / (2 * PI) / N;
        else if (e.type == ElementType::Vortex)
            coef = cplx(0, -e.v[physics::P::VX_GAMMA] / (2 * PI)) / N;
        else
            coef = e.v[physics::P::D_MU] * physics::unitDeg(e.v[physics::P::D_DELTA]) * s / N;
        for (int k = -f.count; k <= f.count; ++k) {
            const cdd K = physics::stableCot(cdd(s) * (cdd(z) - cdd(e.z0() + double(k) * f.shift)));
            const cdd cs = cdd(coef) * cdd(s);
            w += e.type == ElementType::Doublet ? -(cs * (cdd(dd(1.0)) + K * K)) : cs * K;
        }
    }
    return physics::toComplex(w);
}

// the line coverage of a pixel from the exact ψ and speed, with the plot's levels (streamCoverage in double)
double StreamTruth::coverage(const StreamFrame &f, const physics::Scene &scene, float x, float y, float areaW, float areaH,
                         float dpr) const {
    const double px = (x - 0.5 * areaW) * f.upp, py = (0.5 * areaH - y) * f.upp;
    const cplx z(f.cx + px, f.cy + py);
    if (!physics::inFluid(scene, z))
        return 0.0;
    const double N = f.norm;
    // (in double where that is enough; in dd where the terms cancel below 1e-9 of their size)
    double scale = 0.0;
    for (const Element &e : plain)
        scale += std::abs(physics::complexVelocity(e, z));
    for (const physics::ImageSystem &row : rows)  // (V2-22a: a channel's rows cancel far out of the elements)
        scale += std::abs(physics::complexVelocity(row, z));
    const double wd = std::abs(physics::complexVelocity(sys, z));
    const double speed = wd > 1e-9 * scale ? wd / N : std::abs(velocity(z, N));
    // (the floor is the plot's choice for this pixel: the twin's, from the rounding of its terms)
    const double floorV = pixelFloor(f, streamPixel(f, float(px), float(py)));
    const double sp = std::max(speed, floorV);
    const double lev = std::log2(f.sminPx * f.upp * sp / f.q) - f.base;
    const double l0 = std::floor(lev), frac = lev - l0;
    const int m1 = std::clamp(int(l0) + 1, 0, STREAM_LEVELS - 1);
    const double s1 = f.quantum * std::ldexp(1.0, m1 + int(f.base));
    const double v = physics::fmod(psi(z, N), s1);
    const double dEven = std::min(v, s1 - v), dOdd = std::abs(v - 0.5 * s1);
    const double toPx = dpr / (std::max(speed, 1e-300) * f.upp), lw = f.lineWidthPx * dpr;
    const double covE = std::clamp(0.5 * lw + 0.5 - dEven * toPx, 0.0, 1.0);
    const double g = std::clamp((frac - 0.35) / 0.65, 0.0, 1.0);
    const double covO = std::clamp(0.5 * lw + 0.5 - dOdd * toPx, 0.0, 1.0) * (1.0 - g * g * (3.0 - 2.0 * g));
    return std::max(covE, covO) * std::clamp(2.0 * speed / floorV - 1.0, 0.0, 1.0);
}

}  // namespace flowy::plot
