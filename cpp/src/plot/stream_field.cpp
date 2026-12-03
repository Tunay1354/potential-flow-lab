#include "plot/stream_field.h"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace flowy::plot {

using physics::cplx;
using physics::Element;
using physics::ElementType;

namespace {

constexpr double PI = std::numbers::pi;
constexpr int SAMPLES = 33;                       // 33 × 33 samples of the view: fluid share; every other: speed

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

StreamFrame prepareStream(const physics::Scene &elements, const View &view, const StreamSettings &settings) {
    return prepareStream(elements, physics::buildImageSystem(elements), view, settings);
}

StreamFrame prepareStream(const physics::Scene &elements, const physics::ImageSystem &system, const View &view,
                          const StreamSettings &settings) {
    StreamFrame f;
    if (system.flows.empty())
        return f;
    const Rect r = view.shown();
    const double upp = view.unitsPerPixel();
    const double W = view.pixelWidth(), H = view.pixelHeight();
    const cplx c(r.cx(), r.cy());
    // the view: fluid share (line spacing as 1.x: lines across the fluid part) and the typical speed (fewer samples:
    // with wall images every sample sums many terms)
    std::vector<double> speeds;
    int fluid = 0;
    for (int i = 0; i < SAMPLES; ++i)
        for (int j = 0; j < SAMPLES; ++j) {
            const cplx z(r.x0 + r.width() * i / (SAMPLES - 1), r.y0 + r.height() * j / (SAMPLES - 1));
            if (!physics::inFluid(elements, z))
                continue;
            ++fluid;
            if (i % 2 || j % 2)
                continue;
            const double s = std::abs(physics::complexVelocity(system, z));
            if (std::isfinite(s))
                speeds.push_back(s);
        }
    if (speeds.empty())
        return f;
    std::nth_element(speeds.begin(), speeds.begin() + long(speeds.size() * 9 / 10), speeds.end());
    const double p90 = speeds[speeds.size() * 9 / 10];
    if (!(p90 > 0) || !std::isfinite(p90 * upp))
        return f;
    const int k = int(std::lround(std::log2(p90 * upp)));
    const double N = std::ldexp(1.0, k);         // a power of two: dividing by it changes no digit
    const double share = std::max(double(fluid) / (SAMPLES * SAMPLES), 0.02);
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
    f.slowFloor = float(STREAM_SLOW_FLOOR * p90 / N);
    f.lineWidthPx = float(settings.lineWidth);
    f.cx = c.real();
    f.cy = c.imag();
    const double halfDiag = 0.5 * std::hypot(r.width(), r.height());
    const double far = STREAM_FAR * halfDiag;

    double psiRef = 0.0;
    auto push = [&f](const std::array<float, 16> &t) {
        f.elements.insert(f.elements.end(), t.begin(), t.end());
        ++f.count;
    };
    for (size_t i = 0; i < plain.size(); ++i) {
        const Element &e = plain[i];
        std::array<float, 16> t{};
        const cplx d = c - e.z0();
        const bool isFar = std::abs(d) > far;
        t[1] = isFar ? 1.0f : 0.0f;
        t[2] = float(d.real());
        t[3] = float(d.imag());
        switch (e.type) {
        case ElementType::Uniform: {
            const cplx Wn = physics::complexVelocity(e, c) / N;      // V e^{−iα} / N
            t[0] = float(ST_UNIFORM);
            t[2] = t[3] = 0.0f;
            t[4] = float(Wn.real());
            t[5] = float(Wn.imag());
            psiRef += (Wn * c).imag();
            break;
        }
        case ElementType::Source: {
            const double s = e.v[physics::P::S_M] / (2.0 * PI) / N;
            const double cut = sourceCutAngle(plain, i);
            const cplx rot = std::exp(cplx(0, -(cut - PI)));       // ψ jumps along the direction `cut`
            const double thc = std::arg(d * rot);
            t[0] = float(ST_SOURCE);
            t[4] = float(s);
            t[5] = float(rot.real());
            t[6] = float(rot.imag());
            t[7] = float(thc);
            if (isFar)
                psiRef += s * thc;
            break;
        }
        case ElementType::Vortex: {
            const double g = e.v[physics::P::VX_GAMMA] / (2.0 * PI) / N;
            t[0] = float(ST_VORTEX);
            t[4] = float(g);
            if (isFar)
                psiRef += -g * std::log(std::abs(d));
            break;
        }
        case ElementType::Doublet: {
            const cplx A = e.v[physics::P::D_MU] * std::exp(cplx(0, physics::radians(e.v[physics::P::D_DELTA]))) / N;
            t[0] = float(ST_DOUBLET);
            t[4] = float(A.real());
            t[5] = float(A.imag());
            if (isFar)
                psiRef += (A / d).imag();
            break;
        }
        case ElementType::Sector: {
            const double V = e.v[physics::P::SEC_V], n = physics::sectorN(e), beta = physics::sectorBeta(e);
            const cplx rot = physics::sectorRot(e);
            const double thc = physics::sectorLocalAngle(e, c);
            t[0] = float(ST_SECTOR);
            t[4] = V < 0 ? -1.0f : 1.0f;
            t[5] = float(std::log(std::abs(V)) - std::log(N));
            t[6] = float(n);
            t[7] = float(beta);
            t[8] = float(rot.real());
            t[9] = float(rot.imag());
            t[10] = float(thc);
            t[11] = float(std::log(n * std::abs(V)) - std::log(N));
            if (isFar) {
                const double rc = std::abs(d);
                const cplx Fc = (V < 0 ? -1.0 : 1.0)
                                * std::exp(std::log(std::abs(V)) - std::log(N) + n * std::log(rc))
                                * std::exp(cplx(0, n * thc));
                t[12] = float(Fc.real());
                t[13] = float(Fc.imag());
                psiRef += Fc.imag();
            }
            f.masked = true;
            break;
        }
        case ElementType::Wall:
            continue;
        }
        push(t);
    }
    // rows (a channel): every copy of every row is one term; relative forms when the view is small next to the
    // period (deep zoom keeps its digits), direct ones otherwise (zoomed out the digits are not needed)
    for (const physics::Flow &fl : system.flows) {
        if (!fl.periodic)
            continue;
        const Element &e = fl.e;
        const cplx s = PI / fl.period;
        const bool rel = halfDiag < STREAM_ROW_RELATIVE * std::abs(fl.period);
        cplx coef;                                   // source / vortex: F = coef · log sin u; doublet: F = coef · cot u
        if (e.type == ElementType::Source)
            coef = e.v[physics::P::S_M] / (2.0 * PI) / N;
        else if (e.type == ElementType::Vortex)
            coef = cplx(0, -e.v[physics::P::VX_GAMMA] / (2.0 * PI)) / N;
        else
            coef = e.v[physics::P::D_MU] * std::exp(cplx(0, physics::radians(e.v[physics::P::D_DELTA]))) * s / N;
        for (int kc = -fl.count; kc <= fl.count; ++kc) {
            const cplx z0 = e.z0() + double(kc) * fl.shift;
            const cplx d = c - z0;
            const cplx uc = s * d;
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
            if (rel) {
                const cplx K = physics::stableCot(uc);
                t[8] = float(K.real());
                t[9] = float(K.imag());
                psiRef += (e.type == ElementType::Doublet ? coef * K : coef * physics::stableLogSin(uc)).imag();
            }
            push(t);
        }
    }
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
    f.psiRef = psiRef;
    for (int L = 0; L < STREAM_LEVELS; ++L)
        f.table[size_t(L)] = float(std::fmod(psiRef, std::ldexp(quantum, L + base)));
    f.draw = f.count > 0;
    return f;
}

// ------------------------------------------------------------------------------------------------ the shader in C++
// (float32 throughout, the same operations as cpp/shaders/streamlines.frag — keep both in step)
namespace {

struct v2 {
    float x, y;
};
v2 add(v2 a, v2 b) { return {a.x + b.x, a.y + b.y}; }
v2 mul(v2 a, v2 b) { return {a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x}; }
v2 dvd(v2 a, v2 b) {
    const float den = b.x * b.x + b.y * b.y;
    return {(a.x * b.x + a.y * b.y) / den, (a.y * b.x - a.x * b.y) / den};
}
float len(v2 a) { return std::sqrt(a.x * a.x + a.y * a.y); }
float atan2s(float y, float x) { return (x == 0.0f && y == 0.0f) ? 0.0f : std::atan2(y, x); }
// (GPU atan / log / exp / sin are only accurate to ~1e-7 absolute: the far forms use short series below 1e-2, which
// keep every digit relative to the small value; the same here so the twin computes what the GPU does)
float atanNear1(float y, float x) {
    if (std::abs(y) < 1e-2f * x) {
        const float t = y / x, t2 = t * t;
        return t * (1.0f - t2 * (1.0f / 3.0f - t2 * 0.2f));
    }
    return atan2s(y, x);
}
float log1pS(float x) {
    if (std::abs(x) < 1e-2f)
        return x * (1.0f - x * (0.5f - x * (1.0f / 3.0f - x * 0.25f)));
    return std::log(1.0f + x);
}
float expm1S(float x) {
    if (std::abs(x) < 1e-2f)
        return x * (1.0f + x * (0.5f + x * (1.0f / 6.0f + x / 24.0f)));
    return std::exp(x) - 1.0f;
}
float sinS(float b) {
    if (std::abs(b) < 1e-2f) {
        const float b2 = b * b;
        return b * (1.0f - b2 / 6.0f * (1.0f - b2 / 20.0f));
    }
    return std::sin(b);
}
float sinhS(float y) {
    if (std::abs(y) < 1e-2f)
        return y * (1.0f + y * y / 6.0f);
    return 0.5f * (std::exp(y) - std::exp(-y));
}
v2 sub(v2 a, v2 b) { return {a.x - b.x, a.y - b.y}; }
v2 scl(v2 a, float k) { return {a.x * k, a.y * k}; }
v2 csin(v2 v) { return {sinS(v.x) * std::cosh(v.y), std::cos(v.x) * sinhS(v.y)}; }
v2 ccos(v2 v) { return {std::cos(v.x) * std::cosh(v.y), -sinS(v.x) * sinhS(v.y)}; }
v2 cexpF(v2 v) { const float m = std::exp(v.x); return {m * std::cos(v.y), m * std::sin(v.y)}; }
v2 clogF(v2 v) { return {std::log(len(v)), atan2s(v.y, v.x)}; }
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
constexpr float PIF = 3.14159265358979f;

}  // namespace

StreamPixel streamPixel(const StreamFrame &f, float px, float py) {
    StreamPixel out;
    const v2 p{px, py};
    for (int i = 0; i < f.count; ++i) {
        const float *t = &f.elements[size_t(i) * 16];
        const int type = int(t[0]);
        const bool far = t[1] > 0.5f;
        const v2 d{t[2], t[3]};
        const v2 z = add(d, p);                  // (near forms: the element's offset to the pixel)
        const v2 q = dvd(p, d);                  // (far forms: p / d)
        v2 w{0, 0};
        float psi = 0;
        if (type == ST_UNIFORM) {
            psi = t[4] * p.y + t[5] * p.x;
            w = {t[4], t[5]};
        } else if (type == ST_SOURCE) {
            if (far) {
                float dth = atanNear1(q.y, 1.0f + q.x);
                const float th = t[7] + dth;
                if (th > PIF)
                    dth -= 2.0f * PIF;
                else if (th <= -PIF)
                    dth += 2.0f * PIF;
                psi = t[4] * dth;
            } else {
                const v2 zr = mul(z, v2{t[5], t[6]});
                psi = t[4] * atan2s(zr.y, zr.x);
            }
            w = dvd(v2{t[4], 0}, z);
        } else if (type == ST_VORTEX) {
            psi = far ? -0.5f * t[4] * log1pS(2.0f * q.x + q.x * q.x + q.y * q.y) : -t[4] * std::log(len(z));
            w = dvd(v2{0, -t[4]}, z);
        } else if (type == ST_DOUBLET) {
            const v2 A{t[4], t[5]};
            if (far) {
                const v2 nA{-A.x, -A.y};
                psi = dvd(mul(nA, p), mul(d, z)).y;
            } else {
                psi = dvd(A, z).y;
            }
            const v2 zz = mul(z, z);
            w = dvd(v2{-A.x, -A.y}, zz);
        } else if (type == ST_SECTOR) {
            const float sgn = t[4], logV = t[5], n = t[6], beta = t[7], logNV = t[11];
            const v2 rot{t[8], t[9]};
            float th;
            float logr;
            if (far) {
                const float lx = 0.5f * log1pS(2.0f * q.x + q.x * q.x + q.y * q.y);
                const float ly = atanNear1(q.y, 1.0f + q.x);
                th = t[10] + ly;
                logr = std::log(len(z));
                // F(z) / N − F(c) / N = F(c) / N · ((1 + q)^n − 1)
                const float a = n * lx, b = n * ly;
                const float sb = sinS(0.5f * b);
                const v2 E{expm1S(a) * std::cos(b) - 2.0f * sb * sb, std::exp(a) * sinS(b)};
                psi = mul(v2{t[12], t[13]}, E).y;
            } else {
                const v2 zeta = mul(z, rot);
                const float half = 0.5f * beta;
                const v2 zh = mul(zeta, v2{std::cos(half), -std::sin(half)});
                th = atan2s(zh.y, zh.x) + half;
                logr = std::log(len(zeta));
                psi = sgn * std::exp(logV + n * logr) * std::sin(n * th);
            }
            const float mag = sgn * std::exp(logNV + (n - 1.0f) * logr);
            w = mul(rot, v2{mag * std::cos((n - 1.0f) * th), mag * std::sin((n - 1.0f) * th)});
            if (th < -1e-6f || th > beta + 1e-6f)
                out.fluid = false;
        } else if (type >= ST_ROW_SOURCE && type <= ST_ROW_DOUBLET) {
            const v2 coef{t[4], t[5]}, sc{t[6], t[7]};
            const bool doublet = type == ST_ROW_DOUBLET;
            v2 cotu;
            if (far) {                                   // (rows: the flag means "relative to the view centre")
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
                    const v2 lg{0.5f * log1pS(2.0f * E.x + E.x * E.x + E.y * E.y), atanNear1(E.y, 1.0f + E.x)};
                    psi = mul(coef, lg).y;
                }
            } else {
                const v2 u = mul(sc, z);
                cotu = stableCotF(u);
                psi = doublet ? mul(coef, cotu).y : mul(coef, stableLogSinF(u)).y;
            }
            const v2 cs = mul(coef, sc);
            w = doublet ? scl(mul(cs, add(v2{1.0f, 0.0f}, mul(cotu, cotu))), -1.0f) : mul(cs, cotu);
        } else if (type == ST_WALL) {
            if (t[2] + p.x * t[4] + p.y * t[5] < 0.0f)   // the signed distance from the wall
                out.fluid = false;
        }
        out.psi += psi;
        out.wx += w.x;
        out.wy += w.y;
    }
    return out;
}

float streamCoverage(const StreamFrame &f, float x, float y, float areaW, float areaH, float dpr) {
    const float px = (x - 0.5f * areaW) * f.upp, py = (0.5f * areaH - y) * f.upp;
    const StreamPixel s = streamPixel(f, px, py);
    if (!s.fluid)
        return 0.0f;
    const float speed = std::sqrt(s.wx * s.wx + s.wy * s.wy);
    const float sp = std::max(speed, f.slowFloor);
    const float lev = std::log2(f.sminPx * f.upp * sp / f.q) - f.base;
    const float l0 = std::floor(lev);
    const float frac = lev - l0;
    const int m1 = std::clamp(int(l0) + 1, 0, STREAM_LEVELS - 1);
    const float s1 = f.q * std::exp2(float(m1) + f.base);
    const float v = f.table[size_t(m1)] + s.psi;
    const float r1 = v - s1 * std::floor(v / s1);                 // GLSL mod()
    const float dEven = std::min(r1, s1 - r1), dOdd = std::abs(r1 - 0.5f * s1);
    const float toPx = dpr / (std::max(speed, 1e-30f) * f.upp);   // device pixels per unit of ψ / N
    const float lw = f.lineWidthPx * dpr;
    const float covE = std::clamp(0.5f * lw + 0.5f - dEven * toPx, 0.0f, 1.0f);
    const float g = std::clamp((frac - 0.35f) / 0.65f, 0.0f, 1.0f);
    const float fade = 1.0f - g * g * (3.0f - 2.0f * g);
    const float covO = std::clamp(0.5f * lw + 0.5f - dOdd * toPx, 0.0f, 1.0f) * fade;
    const float cov = std::max(covE, covO);
    return std::isfinite(cov) ? cov : 0.0f;
}

}  // namespace flowy::plot
