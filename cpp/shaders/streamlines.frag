#version 330 core
// Streamlines as multi-level ψ contours (V2-05). The same operations as streamPixel() / streamCoverage() in
// cpp/src/plot/stream_field.cpp (float32, tested there against the physics in double): keep both in step.
//
// ψ = ψ_ref (CPU, double) + δ(p) (here, float32), p = the pixel's offset from the view centre; everything / N.
// A pixel is on a line when ψ is close to a multiple of Δψ = q · 2^(L + base), L chosen from the local speed so the
// lines stay ~u_smin pixels apart; odd lines of the level (Δψ / 2 apart) fade in and out with the speed.
out vec4 frag;
uniform vec2 u_origin;       // the data area's bottom-left corner in device pixels
uniform vec2 u_size;         // the data area in logical pixels
uniform float u_dpr;
uniform float u_upp;         // data units per logical pixel
uniform int u_count;         // elements
uniform sampler2D u_elems;   // 4 RGBA32F texels per element (the 16 floats of stream_field.cpp: prepareStream)
uniform sampler2D u_table;   // R32F, 256 texels: fmod(ψ_ref, Δψ_L)
uniform float u_q;
uniform float u_base;
uniform float u_smin;        // logical px
uniform float u_floor;       // slowest speed counted (normalised)
uniform float u_width;       // line width, logical px
uniform float u_minLine;     // at least this wide (device px): 0, or ~1.2 when drawn at a lowered resolution
uniform vec3 u_color;

const float PI = 3.14159265358979;

vec2 cmul(vec2 a, vec2 b) { return vec2(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x); }
vec2 cdiv(vec2 a, vec2 b) {
    float den = b.x * b.x + b.y * b.y;
    return vec2((a.x * b.x + a.y * b.y) / den, (a.y * b.x - a.x * b.y) / den);
}
// GPU atan / log / exp / sin are only accurate to ~1e-7 absolute: the far forms (tiny angles, log(1 + tiny)) use
// short series below 1e-2, which keep every digit relative to the small value.
float atan2s(float y, float x) { return (x == 0.0 && y == 0.0) ? 0.0 : atan(y, x); }
float atanNear1(float y, float x) {              // the angle of (x, y), x ≈ 1 > 0 (far forms)
    if (abs(y) < 1e-2 * x) { float t = y / x, t2 = t * t; return t * (1.0 - t2 * (1.0 / 3.0 - t2 * 0.2)); }
    return atan2s(y, x);
}
float log1pS(float x) {
    if (abs(x) < 1e-2) return x * (1.0 - x * (0.5 - x * (1.0 / 3.0 - x * 0.25)));
    return log(1.0 + x);
}
float expm1S(float x) {
    if (abs(x) < 1e-2) return x * (1.0 + x * (0.5 + x * (1.0 / 6.0 + x / 24.0)));
    return exp(x) - 1.0;
}
float sinS(float b) {
    if (abs(b) < 1e-2) { float b2 = b * b; return b * (1.0 - b2 / 6.0 * (1.0 - b2 / 20.0)); }
    return sin(b);
}
float sinhS(float y) {
    if (abs(y) < 1e-2) return y * (1.0 + y * y / 6.0);
    return 0.5 * (exp(y) - exp(-y));
}
vec2 csin(vec2 v) { return vec2(sinS(v.x) * cosh(v.y), cos(v.x) * sinhS(v.y)); }
vec2 ccos(vec2 v) { return vec2(cos(v.x) * cosh(v.y), -sinS(v.x) * sinhS(v.y)); }
vec2 cexpF(vec2 v) { float m = exp(v.x); return vec2(m * cos(v.y), m * sin(v.y)); }
vec2 clogF(vec2 v) { return vec2(log(length(v)), atan2s(v.y, v.x)); }
vec2 stableCotF(vec2 u) {                        // physics::stableCot in float (|q| <= 1: no overflow)
    bool up = u.y > 0.0;
    vec2 q = cexpF(up ? vec2(-2.0 * u.y, 2.0 * u.x) : vec2(2.0 * u.y, -2.0 * u.x));
    vec2 a = up ? vec2(q.x + 1.0, q.y) : vec2(1.0 + q.x, q.y);
    vec2 b = up ? vec2(q.x - 1.0, q.y) : vec2(1.0 - q.x, -q.y);
    vec2 r = cdiv(a, b);
    return vec2(-r.y, r.x);
}
vec2 stableLogSinF(vec2 u) {
    bool up = u.y > 0.0;
    vec2 q = cexpF(up ? vec2(-2.0 * u.y, 2.0 * u.x) : vec2(2.0 * u.y, -2.0 * u.x));
    vec2 w = up ? vec2(q.x - 1.0, q.y) : vec2(1.0 - q.x, -q.y);
    vec2 l = clogF(vec2(0.5 * w.y, -0.5 * w.x));
    return up ? vec2(u.y + l.x, -u.x + l.y) : vec2(-u.y + l.x, u.x + l.y);
}
vec4 tex(int i, int k) { return texelFetch(u_elems, ivec2(4 * i + k, 0), 0); }

void main() {
    vec2 dev = gl_FragCoord.xy - u_origin;
    vec2 p = vec2((dev.x / u_dpr - 0.5 * u_size.x) * u_upp, (dev.y / u_dpr - 0.5 * u_size.y) * u_upp);
    float psiSum = 0.0;
    vec2 wSum = vec2(0.0);
    bool fluid = true;
    for (int i = 0; i < u_count; ++i) {
        vec4 t0 = tex(i, 0), t1 = tex(i, 1);
        int type = int(t0.x);
        bool far = t0.y > 0.5;
        vec2 d = t0.zw;
        vec2 z = d + p;
        vec2 q = cdiv(p, d);
        vec2 w = vec2(0.0);
        float psi = 0.0;
        if (type == 0) {                                   // uniform flow
            psi = t1.x * p.y + t1.y * p.x;
            w = t1.xy;
        } else if (type == 1) {                            // source / sink
            if (far) {
                float dth = atanNear1(q.y, 1.0 + q.x);
                float th = t1.w + dth;
                if (th > PI) dth -= 2.0 * PI;
                else if (th <= -PI) dth += 2.0 * PI;
                psi = t1.x * dth;
            } else {
                vec2 zr = cmul(z, t1.yz);
                psi = t1.x * atan2s(zr.y, zr.x);
            }
            w = cdiv(vec2(t1.x, 0.0), z);
        } else if (type == 2) {                            // vortex
            psi = far ? -0.5 * t1.x * log1pS(2.0 * q.x + q.x * q.x + q.y * q.y) : -t1.x * log(length(z));
            w = cdiv(vec2(0.0, -t1.x), z);
        } else if (type == 3) {                            // doublet
            vec2 A = t1.xy;
            psi = far ? cdiv(cmul(-A, p), cmul(d, z)).y : cdiv(A, z).y;
            w = cdiv(-A, cmul(z, z));
        } else if (type == 4) {                            // sector (wedge) flow
            vec4 t2 = tex(i, 2), t3 = tex(i, 3);
            float sgn = t1.x, logV = t1.y, n = t1.z, beta = t1.w, logNV = t2.w;
            vec2 rot = t2.xy;
            float th, logr;
            if (far) {
                float lx = 0.5 * log1pS(2.0 * q.x + q.x * q.x + q.y * q.y);
                float ly = atanNear1(q.y, 1.0 + q.x);
                th = t2.z + ly;
                logr = log(length(z));
                float a = n * lx, b = n * ly;
                float sb = sinS(0.5 * b);
                vec2 E = vec2(expm1S(a) * cos(b) - 2.0 * sb * sb, exp(a) * sinS(b));
                psi = cmul(t3.xy, E).y;
            } else {
                vec2 zeta = cmul(z, rot);
                float hb = 0.5 * beta;
                vec2 zh = cmul(zeta, vec2(cos(hb), -sin(hb)));
                th = atan2s(zh.y, zh.x) + hb;
                logr = log(length(zeta));
                psi = sgn * exp(logV + n * logr) * sin(n * th);
            }
            float mag = sgn * exp(logNV + (n - 1.0) * logr);
            w = cmul(rot, vec2(mag * cos((n - 1.0) * th), mag * sin((n - 1.0) * th)));
            if (th < -1e-6 || th > beta + 1e-6) fluid = false;
        } else if (type >= 5 && type <= 7) {               // one copy of a channel's row (closed form)
            vec4 t2 = tex(i, 2);
            vec2 coef = t1.xy, sc = t1.zw;
            bool doublet = type == 7;
            vec2 cotu;
            if (far) {                                     // (rows: relative to the view centre)
                vec2 K = t2.xy;
                vec2 v = cmul(sc, p);
                vec2 sv = csin(v), cv = ccos(v);
                vec2 den = cmul(K, sv) + cv;
                cotu = cdiv(cmul(K, cv) - sv, den);
                if (doublet) {
                    vec2 g = cdiv(cmul(vec2(1.0, 0.0) + cmul(K, K), sv), den);
                    psi = -cmul(coef, g).y;
                } else {
                    vec2 sh = csin(0.5 * v);
                    vec2 E = -2.0 * cmul(sh, sh) + cmul(K, sv);
                    vec2 lg = vec2(0.5 * log1pS(2.0 * E.x + E.x * E.x + E.y * E.y), atanNear1(E.y, 1.0 + E.x));
                    psi = cmul(coef, lg).y;
                }
            } else {
                vec2 u = cmul(sc, z);
                cotu = stableCotF(u);
                psi = doublet ? cmul(coef, cotu).y : cmul(coef, stableLogSinF(u)).y;
            }
            vec2 cs = cmul(coef, sc);
            w = doublet ? -cmul(cs, vec2(1.0, 0.0) + cmul(cotu, cotu)) : cmul(cs, cotu);
        } else if (type == 8) {                            // a wall: no lines on its solid side
            if (t0.z + p.x * t1.x + p.y * t1.y < 0.0) fluid = false;
        }
        psiSum += psi;
        wSum += w;
    }
    if (!fluid) discard;
    float speed = length(wSum);
    float sp = max(speed, u_floor);
    float lev = log2(u_smin * u_upp * sp / u_q) - u_base;
    float l0 = floor(lev);
    float frac = lev - l0;
    int m1 = clamp(int(l0) + 1, 0, 255);
    float s1 = u_q * exp2(float(m1) + u_base);
    float v = texelFetch(u_table, ivec2(m1, 0), 0).r + psiSum;
    float r1 = v - s1 * floor(v / s1);
    float dEven = min(r1, s1 - r1), dOdd = abs(r1 - 0.5 * s1);
    float toPx = u_dpr / (max(speed, 1e-30) * u_upp);
    float lw = max(u_width * u_dpr, u_minLine);
    float covE = clamp(0.5 * lw + 0.5 - dEven * toPx, 0.0, 1.0);
    float g = clamp((frac - 0.35) / 0.65, 0.0, 1.0);
    float fade = 1.0 - g * g * (3.0 - 2.0 * g);
    float covO = clamp(0.5 * lw + 0.5 - dOdd * toPx, 0.0, 1.0) * fade;
    float cov = max(covE, covO);
    if (isnan(cov) || isinf(cov)) cov = 0.0;
    frag = vec4(u_color * cov, cov);
}
