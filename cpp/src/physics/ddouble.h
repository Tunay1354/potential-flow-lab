// ddouble.h — "double-double" numbers: an unevaluated sum hi + lo of two doubles, ~32 significant digits, from
// + − × ÷ of doubles only (Dekker / Knuth error-free transformations: the same result on every compiler and CPU).
//
// Why (V2-06b): the streamlines are ψ = const lines. Zoomed into a slow corner (a source on the diagonal of a 90°
// corner: w ∝ z³, ψ − ψ_wall ∝ r⁴) the line spacing in ψ becomes ~1e-20 while ψ itself is ~1: the reference value
// ψ(view centre) must then be known to ~1e-22, beyond a double's 1e-16 (its rounding changed from frame to frame
// while panning: the lines jumped). The set-up of each frame works these values out here.
#pragma once

#include <cmath>
#include <complex>

namespace flowy::physics {

struct dd {
    double hi = 0.0, lo = 0.0;
    dd() = default;
    dd(double h) : hi(h), lo(0.0) {}
    dd(double h, double l) : hi(h), lo(l) {}
    double value() const { return hi + lo; }
};

namespace ddetail {
inline dd twoSum(double a, double b) {
    const double s = a + b;
    const double bb = s - a;
    return {s, (a - (s - bb)) + (b - bb)};
}
inline dd quickTwoSum(double a, double b) {
    const double s = a + b;
    return {s, b - (s - a)};
}
inline void split(double a, double &h, double &l) {
    const double t = 134217729.0 * a;            // 2^27 + 1
    h = t - (t - a);
    l = a - h;
}
inline dd twoProd(double a, double b) {
    const double p = a * b;
    double ah, al, bh, bl;
    split(a, ah, al);
    split(b, bh, bl);
    return {p, ((ah * bh - p) + ah * bl + al * bh) + al * bl};
}
}  // namespace ddetail

inline dd operator+(dd a, dd b) {
    dd s = ddetail::twoSum(a.hi, b.hi);
    const dd t = ddetail::twoSum(a.lo, b.lo);
    s.lo += t.hi;
    s = ddetail::quickTwoSum(s.hi, s.lo);
    s.lo += t.lo;
    return ddetail::quickTwoSum(s.hi, s.lo);
}
inline dd operator-(dd a) { return {-a.hi, -a.lo}; }
inline dd operator-(dd a, dd b) { return a + (-b); }
inline dd operator*(dd a, dd b) {
    dd p = ddetail::twoProd(a.hi, b.hi);
    p.lo += a.hi * b.lo + a.lo * b.hi;
    return ddetail::quickTwoSum(p.hi, p.lo);
}
inline dd operator/(dd a, dd b) {
    const double q1 = a.hi / b.hi;
    dd r = a - b * dd(q1);
    const double q2 = r.hi / b.hi;
    r = r - b * dd(q2);
    const double q3 = r.hi / b.hi;
    return ddetail::quickTwoSum(q1, q2) + dd(q3);
}
inline dd &operator+=(dd &a, dd b) { return a = a + b; }
inline dd &operator-=(dd &a, dd b) { return a = a - b; }
inline dd &operator*=(dd &a, dd b) { return a = a * b; }
inline bool operator<(dd a, dd b) { return a.hi < b.hi || (a.hi == b.hi && a.lo < b.lo); }
inline bool operator>(dd a, dd b) { return b < a; }
inline dd ldexp(dd a, int e) { return {std::ldexp(a.hi, e), std::ldexp(a.lo, e)}; }   // exact
inline dd abs(dd a) { return a.hi < 0 ? -a : a; }
inline dd sqrt(dd a) {
    if (a.hi <= 0.0)
        return {};
    const double x = std::sqrt(a.hi);
    const dd r = a - ddetail::twoProd(x, x);
    return ddetail::quickTwoSum(x, r.hi / (2.0 * x));
}

inline const dd DD_PI{3.141592653589793, 1.2246467991473532e-16};
inline const dd DD_PI_2{1.5707963267948966, 6.123233995736766e-17};
inline const dd DD_LN2{0.6931471805599453, 2.3190468138462996e-17};

// atan2(y, x) to ~1e-31: octant reduction, then t' = (t − k/8) / (1 + t k/8) and the series
inline dd atan2(dd y, dd x) {
    static const dd ATAN_K8[9] = {
        {0.0, 0.0},
        {0.12435499454676144, -3.1253241424539383e-18},
        {0.24497866312686414, 1.0698755618734451e-17},
        {0.35877067027057225, -2.4623815582638635e-17},
        {0.4636476090008061, 2.2698777452961687e-17},
        {0.5585993153435624, -5.4556305485916264e-18},
        {0.6435011087932844, 1.5834785051444286e-17},
        {0.7188299996216245, -2.1478388444456983e-17},
        {0.7853981633974483, 3.061616997868383e-17}};
    if (x.hi == 0.0 && y.hi == 0.0)
        return {};
    const dd ax = abs(x), ay = abs(y);
    const bool swap = ay > ax;
    const dd t = swap ? ax / ay : ay / ax;              // 0 … 1
    const int k = int(std::lround(t.hi * 8.0));
    const dd k8 = dd(k / 8.0);
    const dd tt = (t - k8) / (dd(1.0) + t * k8);         // |tt| < 1/16
    const dd t2 = tt * tt;
    dd sum{}, power = tt;
    for (int n = 1; n < 40; n += 2) {
        const dd term = power / dd(double(n));
        sum = ((n / 2) % 2 == 0) ? sum + term : sum - term;
        if (std::abs(term.hi) < 1e-34 * (std::abs(sum.hi) + 1e-300))
            break;
        power = power * t2;
    }
    dd r = ATAN_K8[k] + sum;                              // atan(t), 0 … π/4
    if (swap)
        r = DD_PI_2 - r;
    if (x.hi < 0.0)
        r = DD_PI - r;
    return y.hi < 0.0 || (y.hi == 0.0 && std::signbit(y.hi) && x.hi < 0.0) ? -r : r;
}

// natural log of a positive dd to ~1e-31: x = m 2^e, log m = 2 atanh((m − 1) / (m + 1)), |t| <= 0.172
inline dd log(dd x) {
    if (!(x.hi > 0.0))
        return {-INFINITY, 0.0};
    int e = 0;
    std::frexp(x.hi, &e);
    dd m = ldexp(x, -e);                                  // [0.5, 1)
    if (m.hi < 0.7071067811865476) {
        m = ldexp(m, 1);
        --e;
    }
    const dd t = (m - dd(1.0)) / (m + dd(1.0));
    const dd t2 = t * t;
    dd sum{}, power = t;
    for (int n = 1; n < 80; n += 2) {
        const dd term = power / dd(double(n));
        sum += term;
        if (std::abs(term.hi) < 1e-34 * (std::abs(sum.hi) + 1e-300))
            break;
        power = power * t2;
    }
    return DD_LN2 * dd(double(e)) + ldexp(sum, 1);
}

// e^x to ~1e-31: x = k ln 2 + r, e^r = (e^(r / 1024))^1024 with the series for the small argument
inline dd exp(dd x) {
    if (x.hi > 709.0)
        return {INFINITY, 0.0};
    if (x.hi < -745.0)
        return {};
    const double k = std::nearbyint(x.hi / DD_LN2.hi);
    const dd r = ldexp(x - DD_LN2 * dd(k), -10);         // |r| <= 3.4e-4
    dd sum{}, term = r;
    for (int n = 2; n < 30; ++n) {                         // sum = e^r − 1
        sum += term;
        term = term * r / dd(double(n));
        if (std::abs(term.hi) < 1e-34 * (std::abs(sum.hi) + 1e-300))
            break;
    }
    for (int i = 0; i < 10; ++i)                           // (1 + s)² − 1 = 2 s + s²
        sum = ldexp(sum, 1) + sum * sum;
    return ldexp(sum + dd(1.0), int(k));
}

// sin and cos to ~1e-31 (for |x| up to ~1e6): x = k π/2 + r, the series for |r| <= π/4
inline void sincos(dd x, dd &sn, dd &cs) {
    const double k = std::nearbyint(x.hi / DD_PI_2.hi);
    const dd r = x - DD_PI_2 * dd(k);
    const dd r2 = r * r;
    dd s{}, c{}, ts = r, tc(1.0);
    for (int n = 0; n < 30; ++n) {
        s = (n % 2 == 0) ? s + ts : s - ts;
        c = (n % 2 == 0) ? c + tc : c - tc;
        ts = ts * r2 / dd(double((2 * n + 2) * (2 * n + 3)));
        tc = tc * r2 / dd(double((2 * n + 1) * (2 * n + 2)));
        if (std::abs(ts.hi) < 1e-34 && std::abs(tc.hi) < 1e-34)
            break;
    }
    const int q = int(std::fmod(std::fmod(k, 4.0) + 4.0, 4.0));
    sn = q == 0 ? s : q == 1 ? c : q == 2 ? -s : -c;
    cs = q == 0 ? c : q == 1 ? -s : q == 2 ? -c : s;
}

// x − s ⌊x / s⌋ for s > 0 (a double), the result in [0, s)
inline double fmod(dd x, double s) {
    const double a = std::fmod(x.hi, s), b = std::fmod(x.lo, s);   // (both exact)
    double r = std::fmod(a + b, s);
    if (r < 0)
        r += s;
    return r >= s ? 0.0 : r;
}

// complex numbers of dd
struct cdd {
    dd re, im;
    cdd() = default;
    cdd(dd r, dd i = {}) : re(r), im(i) {}
    cdd(std::complex<double> z) : re(z.real()), im(z.imag()) {}
};
inline cdd operator+(cdd a, cdd b) { return {a.re + b.re, a.im + b.im}; }
inline cdd operator-(cdd a, cdd b) { return {a.re - b.re, a.im - b.im}; }
inline cdd operator-(cdd a) { return {-a.re, -a.im}; }
inline cdd operator*(cdd a, cdd b) { return {a.re * b.re - a.im * b.im, a.re * b.im + a.im * b.re}; }
inline cdd operator/(cdd a, cdd b) {
    const dd den = b.re * b.re + b.im * b.im;
    return {(a.re * b.re + a.im * b.im) / den, (a.im * b.re - a.re * b.im) / den};
}
inline cdd operator*(cdd a, dd k) { return {a.re * k, a.im * k}; }
inline cdd &operator+=(cdd &a, cdd b) { return a = a + b; }
inline dd arg(cdd z) { return atan2(z.im, z.re); }
inline dd logAbs(cdd z) { return ldexp(log(z.re * z.re + z.im * z.im), -1); }   // log |z| (halving: exact)
inline std::complex<double> toComplex(cdd z) { return {z.re.value(), z.im.value()}; }
inline cdd exp(cdd z) {
    const dd m = exp(z.re);
    dd sn, cs;
    sincos(z.im, sn, cs);
    return {m * cs, m * sn};
}
inline cdd log(cdd z) { return {logAbs(z), arg(z)}; }
// physics::stableCot / stableLogSin (images.cpp) in dd, the same branches: q = e^{±2iu}, |q| <= 1
inline cdd stableCot(cdd u) {
    const bool up = u.im.hi > 0;
    const cdd q = exp(up ? cdd(ldexp(-u.im, 1), ldexp(u.re, 1)) : cdd(ldexp(u.im, 1), ldexp(-u.re, 1)));
    const cdd one(dd(1.0)), i(dd(0.0), dd(1.0));
    return up ? i * (q + one) / (q - one) : i * (one + q) / (one - q);
}
inline cdd stableLogSin(cdd u) {
    const bool up = u.im.hi > 0;
    const cdd q = exp(up ? cdd(ldexp(-u.im, 1), ldexp(u.re, 1)) : cdd(ldexp(u.im, 1), ldexp(-u.re, 1)));
    const cdd one(dd(1.0)), i(dd(0.0), dd(1.0)), twoI(dd(0.0), dd(2.0));
    return up ? -(i * u) + log((q - one) / twoI) : i * u + log((one - q) / twoI);
}

}  // namespace flowy::physics
