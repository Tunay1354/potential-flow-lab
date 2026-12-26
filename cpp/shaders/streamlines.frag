#version 330 core
// Streamlines as multi-level ψ contours (V2-05). The same operations as streamPixel() / streamCoverage() in
// cpp/src/plot/stream_field.cpp (float32, tested there against the physics in double-double): keep both in step.
//
// ψ = ψ_ref of the pixel's tile (CPU, double-double) + δ (here, float32): the terms relative to the view centre, the
// view's series and the tile's own series (about the tile's centre); everything / N.
// A pixel is on a line when ψ is close to a multiple of Δψ = q · 2^(L + base), L chosen from the local speed so the
// lines stay ~u_smin pixels apart; odd lines of the level (Δψ / 2 apart) fade in and out with the speed.
out vec4 frag;
uniform vec2 u_origin;       // the data area's bottom-left corner in device pixels
uniform vec2 u_size;         // the data area in logical pixels
uniform float u_dpr;
uniform float u_upp;         // data units per logical pixel
uniform int u_count;         // element records
uniform sampler2D u_elems;   // 4 RGBA32F texels per record (the 16 floats of stream_field.cpp: prepareStream)
uniform sampler2D u_table;   // R32F, one row: 256 per tile, tile after tile: fmod(ψ_ref of the tile, Δψ_L)
uniform sampler2D u_tiles;   // 2 RGBA32F texels per tile: (its series' head record or −1, J, 1 / R, 0), (offset, 0, 0)
uniform vec2 u_half;         // half the data area, data units
uniform vec2 u_tileSize;     // a tile, data units
uniform int u_tilesN;        // tiles per side (STREAM_TILES)
uniform float u_q;
uniform float u_base;        // (an integer)
uniform int u_kN;            // N = 2^u_kN
uniform float u_jump;        // q / N: a source's cut adds (m / q) of these
uniform int u_jumpWhole;     // 1: every m / q is whole (the jumps are added exactly, modulo the spacing)
uniform float u_smin;        // logical px
uniform float u_floor;       // the lowest speed floor (normalised); each pixel's own (V2-22a): from the rounding of its
uniform float u_errPsi;      // terms — max(u_floor, u_errPsi × Σ |ψ terms| + u_truncK × the series' truncation,
uniform float u_errW;        // u_errW × Σ |w terms|) (the twin: pixelFloor)
uniform float u_truncK;
uniform float u_width;       // line width, logical px
uniform float u_minLine;     // at least this wide (device px): 0, or ~1.2 when drawn at a lowered resolution
uniform vec3 u_color;
uniform float u_lineAlpha;   // the streamlines' opacity: 1, faint under an animation (V2-17)
// V2-07: the equipotential lines (frame B: the flow i·F, whose ψ is F's φ; the same layout as frame A) and the
// colour maps. Frame A (the uniforms above) always runs: its speed and its ψ (the φ lines' dashes) are needed.
uniform int u_layers;        // bit 0: streamlines, bit 1: φ lines (frame B); 1 alone = the V2-06 picture exactly
uniform int u_countB;
uniform sampler2D u_elemsB;
uniform sampler2D u_tableB;
uniform sampler2D u_tilesB;
uniform float u_qB;
uniform float u_baseB;
uniform int u_kNB;
uniform float u_jumpB;
uniform int u_jumpWholeB;
uniform float u_errPsiB;
uniform float u_truncKB;
uniform vec3 u_phiColor;
uniform float u_phiWidth;    // logical px
uniform float u_dashK;       // the dashes' period: s1 / K and s1 / 2K of frame A's level, blended by its fraction
uniform int u_map;           // 0: none, 1: |V| bands, 2: Cp bands
uniform int u_bands;         // colour bands (edges: u_bands + 1)
uniform float u_edges[33];   // |V| / N or Cp, rising
uniform vec3 u_bandColor[32];
uniform float u_cpScale;     // N / V_ref (Cp = 1 − (speed · this)²)
uniform float u_mapAlpha;
uniform vec4 u_mapLine;      // the band edges' lines: colour, alpha
uniform float u_mapLineWidth;   // logical px
uniform float u_arrowK;      // V2-09 direction arrows (u_layers bit 2): their level above the lines' (≥ 0)
uniform int u_arrowShift;    // frame B's level for frame A's level m: m + this
uniform float u_arrowHalf;   // half the head's width, device px
uniform float u_arrowLen;    // the head's length, device px
uniform float u_arrowInv;    // 1 / sqrt(len² + half²)
uniform int u_debug;         // 0: the lines; 1–3: this pixel's values, for Help → Save a GPU report (V2-06e):
                             // 1 (ψ, w, jumps), 2 (tile + 1, level, table value, tile's head), 3 (J, 1 / R, offset)

const float PI = 3.14159265358979;

vec2 cmul(vec2 a, vec2 b) { return vec2(a.x * b.x - a.y * b.y, a.x * b.y + a.y * b.x); }
vec2 cdiv(vec2 a, vec2 b) {
    float den = b.x * b.x + b.y * b.y;
    return vec2((a.x * b.x + a.y * b.y) / den, (a.y * b.x - a.x * b.y) / den);
}

// The elementary functions from + − × ÷ only (V2-06b): a graphics card's own atan / log / exp / sin are fast
// approximations whose error differs from card to card (~1e-6 on some): the picture then differs from what the
// tests check, and terms that nearly cancel turn the difference into noise. These match the C++ twin.
const float LN2_HI = 0.693145751953125, LN2_LO = 1.428606765330187e-06;
float pow2(int e) {                              // 2^e exactly
    if (e < -126) return 0.0;
    if (e > 127) return intBitsToFloat(0x7f800000);
    return intBitsToFloat((e + 127) << 23);
}
float expF(float x) {
    if (x < -87.0) return 0.0;
    x = min(x, 88.0);
    float kf = floor(x * 1.44269504 + 0.5);
    float r = (x - kf * LN2_HI) - kf * LN2_LO;
    float pl = 1.0 / 40320.0;
    pl = pl * r + 1.0 / 5040.0;
    pl = pl * r + 1.0 / 720.0;
    pl = pl * r + 1.0 / 120.0;
    pl = pl * r + 1.0 / 24.0;
    pl = pl * r + 1.0 / 6.0;
    pl = pl * r + 0.5;
    pl = pl * r + 1.0;
    pl = pl * r + 1.0;
    return pl * pow2(int(kf));
}
float logF(float x) {
    if (!(x > 0.0)) return intBitsToFloat(int(0xff800000u));
    int adj = 0;
    if (x < 1.17549435e-38) { x *= 8388608.0; adj = -23; }
    int bits = floatBitsToInt(x);
    int e = ((bits >> 23) & 255) - 127 + adj;
    float m = intBitsToFloat((bits & 0x7fffff) | 0x3f800000);
    if (m > 1.41421356) { m *= 0.5; e += 1; }
    float t = (m - 1.0) / (m + 1.0);
    float t2 = t * t;
    float sr = 2.0 / 11.0;
    sr = sr * t2 + 2.0 / 9.0;
    sr = sr * t2 + 2.0 / 7.0;
    sr = sr * t2 + 2.0 / 5.0;
    sr = sr * t2 + 2.0 / 3.0;
    sr = sr * t2 + 2.0;
    float fe = float(e);
    return fe * LN2_HI + (fe * LN2_LO + t * sr);
}
float atanF(float y, float x) {
    float ax = abs(x), ay = abs(y);
    float mx = max(ax, ay), mn = min(ax, ay);
    if (mx == 0.0) return 0.0;
    float a = mn / mx;
    float off = 0.0;
    if (a > 0.26794919) { a = (a * 1.73205081 - 1.0) / (a + 1.73205081); off = 0.52359878; }
    float a2 = a * a;
    float sr = 1.0 / 13.0;
    sr = sr * a2 - 1.0 / 11.0;
    sr = sr * a2 + 1.0 / 9.0;
    sr = sr * a2 - 1.0 / 7.0;
    sr = sr * a2 + 1.0 / 5.0;
    sr = sr * a2 - 1.0 / 3.0;
    sr = sr * a2 + 1.0;
    float r = off + a * sr;
    if (ay > ax) r = 1.57079633 - r;
    if (x < 0.0) r = PI - r;
    return y < 0.0 ? -r : r;
}
vec2 sinCosF(float x) {                          // (sin x, cos x)
    float kf = floor(x * 0.63661977 + 0.5);
    float r = ((x - kf * 1.5703125) - kf * 4.837512969970703125e-4) - kf * 7.54978995489188216e-8;
    float r2 = r * r;
    float ps = 1.0 / 362880.0, pc = -1.0 / 3628800.0;
    ps = ps * r2 - 1.0 / 5040.0;
    ps = ps * r2 + 1.0 / 120.0;
    ps = ps * r2 - 1.0 / 6.0;
    ps = ps * r2 + 1.0;
    pc = pc * r2 + 1.0 / 40320.0;
    pc = pc * r2 - 1.0 / 720.0;
    pc = pc * r2 + 1.0 / 24.0;
    pc = pc * r2 - 0.5;
    pc = pc * r2 + 1.0;
    float sr = r * ps;
    int qd = int(kf) & 3;
    float sn = qd == 0 ? sr : qd == 1 ? pc : qd == 2 ? -sr : -pc;
    float cs = qd == 0 ? pc : qd == 1 ? -sr : qd == 2 ? -pc : sr;
    return vec2(sn, cs);
}
float sinF(float x) { return sinCosF(x).x; }
float cosF(float x) { return sinCosF(x).y; }
float sinhS(float y) {
    if (abs(y) < 1e-2) return y * (1.0 + y * y / 6.0);
    return 0.5 * (expF(y) - expF(-y));
}
float coshF(float y) { return 0.5 * (expF(y) + expF(-y)); }
vec2 csin(vec2 v) { return vec2(sinF(v.x) * coshF(v.y), cosF(v.x) * sinhS(v.y)); }
vec2 ccos(vec2 v) { return vec2(cosF(v.x) * coshF(v.y), -sinF(v.x) * sinhS(v.y)); }
vec2 cexpF(vec2 v) { float m = expF(v.x); vec2 sc = sinCosF(v.y); return vec2(m * sc.y, m * sc.x); }
vec2 clogF(vec2 v) { return vec2(logF(length(v)), atanF(v.y, v.x)); }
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
// log(1 + q) with every digit relative to q: 2 atanh(w), w = q / (2 + q); |q| <= 0.3 → |w| <= 0.18, 7 terms
vec2 clog1pSeries(vec2 q) {
    vec2 w = cdiv(q, vec2(2.0 + q.x, q.y));
    vec2 w2 = cmul(w, w);
    vec2 s = vec2(1.0 / 13.0, 0.0);
    s = cmul(s, w2) + vec2(1.0 / 11.0, 0.0);
    s = cmul(s, w2) + vec2(1.0 / 9.0, 0.0);
    s = cmul(s, w2) + vec2(1.0 / 7.0, 0.0);
    s = cmul(s, w2) + vec2(1.0 / 5.0, 0.0);
    s = cmul(s, w2) + vec2(1.0 / 3.0, 0.0);
    s = cmul(s, w2) + vec2(1.0, 0.0);
    return 2.0 * cmul(w, s);
}
vec2 cexpm1(vec2 z) {                            // e^z − 1: the series up to |z| = 0.3 (11 terms)
    if (dot(z, z) < 0.09) {
        vec2 s = vec2(1.0 / 39916800.0, 0.0);
        s = cmul(s, z) + vec2(1.0 / 3628800.0, 0.0);
        s = cmul(s, z) + vec2(1.0 / 362880.0, 0.0);
        s = cmul(s, z) + vec2(1.0 / 40320.0, 0.0);
        s = cmul(s, z) + vec2(1.0 / 5040.0, 0.0);
        s = cmul(s, z) + vec2(1.0 / 720.0, 0.0);
        s = cmul(s, z) + vec2(1.0 / 120.0, 0.0);
        s = cmul(s, z) + vec2(1.0 / 24.0, 0.0);
        s = cmul(s, z) + vec2(1.0 / 6.0, 0.0);
        s = cmul(s, z) + vec2(1.0 / 2.0, 0.0);
        s = cmul(s, z) + vec2(1.0, 0.0);
        return cmul(z, s);
    }
    vec2 e = cexpF(z);
    return vec2(e.x - 1.0, e.y);
}
vec2 clog1pAny(vec2 q) {
    if (dot(q, q) < 0.09) return clog1pSeries(q);
    return clogF(vec2(1.0 + q.x, q.y));
}
vec4 texS(sampler2D el, int i, int k) { return texelFetch(el, ivec2(4 * i + k, 0), 0); }
// coefficient k (0 = b_1) of the far series whose head record is i: 8 per record, 2 per texel
vec2 coefT(sampler2D el, int i, int k) {
    vec4 t = texelFetch(el, ivec2(4 * (i + 1) + k / 2, 0), 0);
    return (k % 2 == 0) ? t.xy : t.zw;
}
// a source's angle at the pixel measured from its angle at a centre (d = centre − z0, pp = the pixel's offset from
// that centre): arg(1 + pp / d), every digit relative
float relAngle(vec2 d, vec2 pp) {
    vec2 z = d + pp, q = cdiv(pp, d);
    return dot(q, q) < 0.09 ? clog1pSeries(q).y : atanF(z.y * d.x - z.x * d.y, z.x * d.x + z.y * d.y);
}
// the angle θ_c + dθ beyond ±π: the pixel is across the cut, n quanta less / more
void countCut(float thc, float dth, float n, inout float jumps) {
    float th = thc + dth;
    if (th > PI) jumps -= n;
    else if (th <= -PI) jumps += n;
}
// a series about a centre (head record h: (9, J, 1 / R, its truncation); its coefficients in the next records), pp =
// the pixel's offset from the centre, u = pp / R: S(u) = Σ b_j u^j by Horner for Q and Q'; ψ = Im(u Q), w = (Q + u Q')
// / R; + the sizes of its terms (Σ |b_j| r^j, its derivative / R; r = |u|) and its truncation (V2-22a)
void seriesAt(sampler2D el, int h, vec2 pp, out float psi, out vec2 w, inout float mag, inout float magW,
              inout float trunc) {
    vec4 head = texS(el, h, 0);
    int J = int(head.y);
    vec2 u = pp * head.z;
    float r = sqrt(u.x * u.x + u.y * u.y);
    vec2 qv = coefT(el, h, J - 1), dq = vec2(0.0);
    float br = sqrt(qv.x * qv.x + qv.y * qv.y), dbr = 0.0;
    for (int j = J - 1; j >= 1; --j) {
        dq = cmul(dq, u) + qv;
        vec2 bj = coefT(el, h, j - 1);
        qv = cmul(qv, u) + bj;
        dbr = dbr * r + br;
        br = br * r + sqrt(bj.x * bj.x + bj.y * bj.y);
    }
    psi = cmul(u, qv).y;
    w = (qv + cmul(u, dq)) * head.z;
    mag += r * br;
    magW += (br + r * dbr) * head.z;
    trunc += head.w;
}

// One frame's ψ / N relative to its tile's ψ_ref, w / N and the cuts crossed at the pixel p (data units from the view
// centre) in tile ti. The records one after another. (V2-06f: written as a plain while loop — no `continue`, the
// index changed in one place only, the tile mask tested with float arithmetic. The for loop with a `continue` on the
// mask and the index stepped over a series' coefficients inside its body lost its FIRST record whenever that record
// had a mask, on his NVIDIA card (its compiler; every report: the card's ψ / w = the frame without record 0), never
// on Mesa. The twin is unchanged: the same records, the same sums.)
void evalFrame(sampler2D el, sampler2D tilesT, int count, vec2 p, int ti, out float psiSum, out vec2 wSum,
               out float jumps, inout bool fluid, out vec4 info0, out vec4 info1, out float mag, out float magW,
               out float trunc) {
    psiSum = 0.0;
    wSum = vec2(0.0);
    jumps = 0.0;
    mag = 0.0;
    magW = 0.0;
    trunc = 0.0;
    info0 = texelFetch(tilesT, ivec2(2 * ti, 0), 0);
    info1 = texelFetch(tilesT, ivec2(2 * ti + 1, 0), 0);
    vec2 pt = p - info1.xy;
    float tileBit = pow2(-ti);                             // a mask's bit for this tile: floor(mask / 2^ti) odd
    int i = 0;
    while (i < count) {
        vec4 t0 = texS(el, i, 0), t1 = texS(el, i, 1), t2 = texS(el, i, 2);
        int type = int(t0.x);
        int next = type == 9 ? i + 1 + (int(t0.y) + 7) / 8 : i + 1;   // (a series: its coefficients' records too)
        // (sources / vortices / doublets / cut records: only in the tiles of their mask)
        // (V2-22a: a channel's row copy: the tiles of its mask in float 10)
        bool maskedType = type == 1 || type == 2 || type == 3 || type == 10;
        bool rowType = type >= 5 && type <= 7;
        bool here = (!maskedType || mod(floor(t2.y * tileBit), 2.0) > 0.5)
                    && (!rowType || mod(floor(t2.z * tileBit), 2.0) > 0.5);
        if (here) {
            bool flag = t0.y > 0.5;
            vec2 d = t0.zw;
            vec2 z = d + p;
            vec2 w = vec2(0.0);
            float psi = 0.0;
            float grow = 1.0;                                  // (its rounding: grow × |ψ| ulps)
            if (type == 0) {                                   // uniform flow
                psi = t1.x * p.y + t1.y * p.x;
                w = t1.xy;
            } else if (type == 1) {                            // source / sink: relative to the view centre
                if (flag) {                                    // (the view centre is on it: the plain form)
                    vec2 zr = cmul(z, vec2(t1.z, t2.x));
                    psi = t1.x * atanF(zr.y, zr.x);
                } else {
                    float dth = relAngle(d, p);
                    countCut(t1.w, dth, t1.y, jumps);
                    psi = t1.x * dth;
                }
                w = cdiv(vec2(t1.x, 0.0), z);
            } else if (type == 2) {                            // vortex
                if (flag) {
                    psi = -t1.x * logF(length(z));
                } else {                                       // −g log|1 + p / d|
                    vec2 q = cdiv(p, d);
                    psi = -t1.x * (dot(q, q) < 0.09
                                       ? clog1pSeries(q).x
                                       : 0.5 * (logF(z.x * z.x + z.y * z.y) - logF(d.x * d.x + d.y * d.y)));
                }
                w = cdiv(vec2(0.0, -t1.x), z);
            } else if (type == 3) {                            // doublet: A / z − A / d = −A p / (d z)
                vec2 A = t1.xy;
                psi = flag ? cdiv(A, z).y : cdiv(cmul(-A, p), cmul(d, z)).y;
                w = cdiv(-A, cmul(z, z));
            } else if (type == 4) {                            // sector (wedge) flow
                vec4 t3 = texS(el, i, 3);
                float sgn = t1.x, logV = t1.y, n = t1.z, beta = t1.w, logNV = t2.w;
                vec2 rot = t2.xy;
                float th, logr;
                if (flag) {                                    // (far: relative to the view centre)
                    vec2 L1 = clog1pSeries(cdiv(p, d));
                    th = t2.z + L1.y;
                    logr = logF(length(z));
                    vec2 E = cexpm1(vec2(n * L1.x, n * L1.y));       // (1 + q)^n − 1
                    psi = cmul(t3.xy, E).y;
                } else {
                    vec2 zeta = cmul(z, rot);
                    float hb = 0.5 * beta;
                    vec2 zh = cmul(zeta, vec2(cosF(hb), -sinF(hb)));
                    th = atanF(zh.y, zh.x) + hb;
                    logr = logF(length(zeta));
                    float ex = logV + n * logr;
                    psi = sgn * expF(ex) * (sinF(n * th) * t3.z + cosF(n * th) * t3.w);
                    grow = 1.0 + abs(ex);                      // (exp of a rounded exponent)
                }
                float mag = sgn * expF(logNV + (n - 1.0) * logr);
                w = cmul(t3.zw, cmul(rot, vec2(mag * cosF((n - 1.0) * th), mag * sinF((n - 1.0) * th))));
                if (th < -1e-6 || th > beta + 1e-6) fluid = false;
            } else if (type >= 5 && type <= 7) {               // one copy of a channel's row (closed form)
                vec2 coef = t1.xy, sc = t1.zw;
                bool doublet = type == 7;
                vec2 cotu = vec2(0.0);
                if (t0.y > 1.5) {                              // split (V2-22a; stream_field.cpp: prepareStream)
                    float st = t0.y < 2.5 ? 1.0 : -1.0;        // the tile's side σ_t
                    vec2 u = cmul(sc, z);
                    bool up = u.y > 0.0;
                    float sp = up ? 1.0 : -1.0;
                    vec2 q = cexpF(up ? vec2(-2.0 * u.y, 2.0 * u.x) : vec2(2.0 * u.y, -2.0 * u.x));   // e^{2iσu}
                    vec2 om = vec2(1.0 - q.x, -q.y);
                    vec2 g = cdiv(q, om);
                    vec2 cs = cmul(coef, sc);
                    vec2 F, wv;
                    if (doublet) {
                        F = cmul(coef, vec2(-g.y, g.x) * (-2.0 * sp));
                        wv = cmul(cs, cdiv(q, cmul(om, om))) * 4.0;
                        if (sp != st) F = F + cmul(coef, vec2(0.0, -2.0 * sp));
                    } else {
                        F = cmul(coef, clog1pAny(vec2(-q.x, -q.y)));
                        wv = cmul(cs, vec2(-g.y, g.x) * (-2.0 * sp));
                        if (sp != st) {
                            F = F + cmul(coef, vec2(2.0 * u.y, PI - 2.0 * u.x) * sp);
                            wv = wv + cmul(cs, vec2(0.0, -2.0 * sp));
                        }
                    }
                    psi = F.y;
                    w = wv;
                } else if (flag) {                             // (rows: relative to the view centre)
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
                        psi = cmul(coef, clog1pAny(E)).y;
                    }
                } else {
                    vec2 u = cmul(sc, z);
                    cotu = stableCotF(u);
                    psi = doublet ? cmul(coef, cotu).y : cmul(coef, stableLogSinF(u)).y;
                }
                if (t0.y < 1.5) {
                    vec2 cs = cmul(coef, sc);
                    w = doublet ? -cmul(cs, vec2(1.0, 0.0) + cmul(cotu, cotu)) : cmul(cs, cotu);
                }
            } else if (type == 8) {                            // a wall: no lines on its solid side
                if (t0.z + p.x * t1.x + p.y * t1.y < 0.0) fluid = false;
            } else if (type == 10) {                           // a source in a series whose cut may cross its disc
                countCut(t1.w, relAngle(d, flag ? pt : p), t1.y, jumps);   // (flag: measured from the tile's centre)
            } else if (type == 9) {                            // the view's series
                seriesAt(el, i, p, psi, w, mag, magW, trunc);
                grow = 0.0;                                    // (its size: counted in seriesAt)
            }
            psiSum += psi;
            wSum += w;
            mag += grow * abs(psi);
            magW += grow * length(w);
        }
        i = next;
    }
    if (info0.x >= 0.0) {                                  // the tile's own series
        float psi;
        vec2 w;
        seriesAt(el, int(info0.x), pt, psi, w, mag, magW, trunc);
        psiSum += psi;
        wSum += w;
    }
}

// A frame's line coverage at the pixel: the level from the speed, ψ modulo its spacing (the tile's table + δ + the
// cuts crossed), the even lines and the fading odd ones. r1 / s1 / frac: ψ mod s1, the spacing s1 (/ N), the level's
// fraction (frame A's: the φ lines' dashes).
float lineCover(float psiSum, float jumps, float speed, float floorV, int ti, sampler2D tableT, float q, float base,
                int kN, float jumpU, int jumpWhole, float width, out float r1, out float s1, out float frac,
                out float toPx) {
    float sp = max(speed, floorV);
    float lev = log2(u_smin * u_upp * sp / q) - base;
    float l0 = floor(lev);
    frac = lev - l0;
    int m1 = clamp(int(l0) + 1, 0, 255);
    int e1 = m1 + int(base);
    s1 = q * pow2(e1);
    float tableValue = texelFetch(tableT, ivec2(ti * 256 + m1, 0), 0).r;
    float v = tableValue + psiSum;
    r1 = v - s1 * floor(v / s1);
    if (jumps != 0.0 && jumpWhole == 0) {                  // no common quantum: added as they are
        float v2 = r1 + jumps * jumpU;
        r1 = v2 - s1 * floor(v2 / s1);
    } else if (jumps != 0.0) {                             // the cuts crossed: (jumps × q / N) mod s1, exact
        int E = e1 + kN;
        if (E > 0) {
            float k = E >= 24 ? jumps : jumps - pow2(E) * floor(jumps / pow2(E));
            float v2 = r1 + k * jumpU;
            r1 = v2 - s1 * floor(v2 / s1);
        }
    }
    float dEven = min(r1, s1 - r1), dOdd = abs(r1 - 0.5 * s1);
    toPx = u_dpr / (max(speed, 1e-30) * u_upp);
    float lw = max(width * u_dpr, u_minLine);
    float covE = clamp(0.5 * lw + 0.5 - dEven * toPx, 0.0, 1.0);
    float g = clamp((frac - 0.35) / 0.65, 0.0, 1.0);
    float fade = 1.0 - g * g * (3.0 - 2.0 * g);
    float covO = clamp(0.5 * lw + 0.5 - dOdd * toPx, 0.0, 1.0) * fade;
    // right at a stagnation point (slower than the floor) the lines fade out, gone at half of it
    float still = clamp(2.0 * speed / floorV - 1.0, 0.0, 1.0);
    float cov = max(covE, covO) * still;
    if (isnan(cov) || isinf(cov)) cov = 0.0;
    return cov;
}
// ψ / N modulo the spacing of level m (lineCover's steps for any level; the C++ twin: streamResidual)
float levelResidual(float psiSum, float jumps, int ti, sampler2D tableT, float q, float base, int kN, float jumpU,
                    int jumpWhole, int m, out float s) {
    int e1 = m + int(base);
    float s1 = q * pow2(e1);
    s = s1;
    float tableValue = texelFetch(tableT, ivec2(ti * 256 + m, 0), 0).r;
    float v = tableValue + psiSum;
    float r1 = v - s1 * floor(v / s1);
    if (jumps != 0.0 && jumpWhole == 0) {
        float v2 = r1 + jumps * jumpU;
        r1 = v2 - s1 * floor(v2 / s1);
    } else if (jumps != 0.0) {
        int E = e1 + kN;
        if (E > 0) {
            float k = E >= 24 ? jumps : jumps - pow2(E) * floor(jumps / pow2(E));
            float v2 = r1 + k * jumpU;
            r1 = v2 - s1 * floor(v2 / s1);
        }
    }
    return r1;
}

// V2-09: the direction arrows where the streamlines meet the φ levels (the C++ twin: arrowLevel / arrowCoverage in
// stream_field.cpp). The arrows' level (from the speed, as the lines'), its fraction, px per ψ, an arrow line in reach?
bool arrowLevel(float psiSum, float jumps, float speed, float floorV, int ti, out int m, out float frac,
                out float toPx) {
    float sp = max(speed, floorV);
    float lev = log2(u_smin * u_upp * sp / u_q) - u_base + u_arrowK;
    float l0 = floor(lev);
    frac = lev - l0;
    m = clamp(int(l0) + 1, 0, 253);
    toPx = u_dpr / (max(speed, 1e-30) * u_upp);
    float S;
    float r = levelResidual(psiSum, jumps, ti, u_table, u_q, u_base, u_kN, u_jump, u_jumpWhole, m, S);
    return min(r, S - r) * toPx <= u_arrowHalf + 1.0;
}
// the arrows of level m at the pixel: on the arrow lines ψ = i S, tips at φ = (j + i / 2) P
float arrowsAt(float psiSum, float jumps, float psiB, float jumpsB, int ti, int m, float toPx) {
    float S, S2, P;
    float r = levelResidual(psiSum, jumps, ti, u_table, u_q, u_base, u_kN, u_jump, u_jumpWhole, m, S);
    float r2 = levelResidual(psiSum, jumps, ti, u_table, u_q, u_base, u_kN, u_jump, u_jumpWhole, m + 1, S2);
    float dpsi = r < 0.5 * S ? r : r - S;
    float c = abs(dpsi) * toPx;
    if (c > u_arrowHalf + 1.0) return 0.0;
    float t = r2 - dpsi;
    t = t - S2 * floor(t / S2);
    bool odd = abs(t - S) < 0.5 * S;
    float rf = levelResidual(psiB, jumpsB, ti, u_tableB, u_qB, u_baseB, u_kNB, u_jumpB, u_jumpWholeB,
                             clamp(m + u_arrowShift, 0, 255), P);
    if (odd) {
        rf = rf - 0.5 * P;
        rf = rf - P * floor(rf / P);
    }
    float along = (rf > 0.5 * P ? rf - P : rf) * toPx;
    float d1 = -(along + u_arrowLen);
    float d2 = (c * u_arrowLen + u_arrowHalf * along) * u_arrowInv;
    return clamp(0.5 - max(d1, d2), 0.0, 1.0);
}
float arrowCover(float psiSum, float jumps, float psiB, float jumpsB, float speed, float floorV, int ti, int m,
                 float frac, float toPx) {
    float lo = arrowsAt(psiSum, jumps, psiB, jumpsB, ti, m, toPx);
    float hi = arrowsAt(psiSum, jumps, psiB, jumpsB, ti, m + 1, toPx);
    float g = clamp((frac - 0.6) / 0.3, 0.0, 1.0);        // (a shorter fade than the lines': few half-faded arrows)
    float fade = 1.0 - g * g * (3.0 - 2.0 * g);
    float still = clamp(2.0 * speed / floorV - 1.0, 0.0, 1.0);
    float cov = max(lo * fade, hi) * still;
    if (isnan(cov) || isinf(cov)) cov = 0.0;
    return cov;
}

// a dash of the φ lines at ψ mod P (P: the dash period in ψ / N): on in the first half, soft-edged (toPx: px per ψ)
float dashOn(float r1, float P, float toPx) {
    float t = mod(r1, P) / P;
    float dc = abs(fract(t + 0.25) - 0.5);                // from the dash's centre (t = 0.25), in periods
    return clamp((0.25 - dc) * P * toPx + 0.5, 0.0, 1.0);
}

void main() {
    vec2 dev = gl_FragCoord.xy - u_origin;
    vec2 p = vec2((dev.x / u_dpr - 0.5 * u_size.x) * u_upp, (dev.y / u_dpr - 0.5 * u_size.y) * u_upp);
    bool fluid = true;
    // the pixel's tile (the same tiles in both frames)
    int tx = clamp(int(floor((p.x + u_half.x) / u_tileSize.x)), 0, u_tilesN - 1);
    int ty = clamp(int(floor((p.y + u_half.y) / u_tileSize.y)), 0, u_tilesN - 1);
    int ti = ty * u_tilesN + tx;
    float psiSum, jumps;
    vec2 wSum;
    vec4 info0, info1;
    float mag, magW, trunc;
    evalFrame(u_elems, u_tiles, u_count, p, ti, psiSum, wSum, jumps, fluid, info0, info1, mag, magW, trunc);
    float speed = length(wSum);
    float floorA = max(max(u_floor, u_errPsi * mag + u_truncK * trunc), u_errW * magW);
    if (u_debug != 0) {
        if (!fluid) discard;
        float sp = max(speed, floorA);
        int m1 = clamp(int(floor(log2(u_smin * u_upp * sp / u_q) - u_base)) + 1, 0, 255);
        float tableValue = texelFetch(u_table, ivec2(ti * 256 + m1, 0), 0).r;
        if (u_debug == 1) frag = vec4(psiSum, wSum.x, wSum.y, jumps);
        else if (u_debug == 2) frag = vec4(float(ti) + 1.0, float(m1), tableValue, info0.x);   // (0: discarded)
        else frag = vec4(info0.y, info0.z, info1.x, info1.y);
        return;
    }
    // the colour map's value and its change per device pixel (taken before any pixel leaves: derivatives need the
    // neighbours); singular points (|V| → ∞) are capped beyond the last band
    float mv = 0.0, mg = 0.0;
    if (u_map != 0) {
        float lo = u_edges[0], hi = u_edges[u_bands];
        float span = hi - lo;
        mv = u_map == 1 ? speed : 1.0 - (speed * u_cpScale) * (speed * u_cpScale);
        if (isnan(mv)) mv = u_map == 1 ? hi + span : lo - span;
        mv = clamp(mv, lo - span, hi + span);
    }
    mg = length(vec2(dFdx(mv), dFdy(mv)));
    if (!fluid) discard;
    float r1, s1, frac, toPx;
    float cov = lineCover(psiSum, jumps, speed, floorA, ti, u_table, u_q, u_base, u_kN, u_jump, u_jumpWhole, u_width,
                          r1, s1, frac, toPx);
    if (u_layers == 1 && u_map == 0) {                     // the streamlines alone (V2-05 … V2-06f, exactly)
        cov *= u_lineAlpha;
        frag = vec4(u_color * cov, cov);
        return;
    }
    vec3 col = vec3(0.0);
    float a = 0.0;
    if (u_map != 0) {
        int idx = 0;                                       // band k: edges[k] <= value < edges[k + 1] (ends open)
        for (int k = 1; k < u_bands; ++k)
            if (mv >= u_edges[k]) idx = k;
        col = u_bandColor[idx] * u_mapAlpha;
        a = u_mapAlpha;
        float dist = 1e30;                                 // the nearest band edge between two bands
        if (idx >= 1) dist = mv - u_edges[idx];
        if (idx + 1 <= u_bands - 1) dist = min(dist, u_edges[idx + 1] - mv);
        float lc = mg > 0.0 ? clamp(0.5 * u_mapLineWidth * u_dpr + 0.5 - dist / mg, 0.0, 1.0) : 0.0;
        if (isnan(lc) || isinf(lc)) lc = 0.0;
        float al = u_mapLine.a * lc;
        col = u_mapLine.rgb * al + col * (1.0 - al);
        a = al + a * (1.0 - al);
    }
    // frame B where it is needed: the φ lines, or an arrow line within reach
    int am = -1;
    float afrac = 0.0, atoPx = 0.0;
    bool arrows = (u_layers & 4) != 0 && arrowLevel(psiSum, jumps, speed, floorA, ti, am, afrac, atoPx);
    float psiB = 0.0, jumpsB = 0.0, floorB = floorA;
    if ((u_layers & 2) != 0 || arrows) {
        vec2 wB;
        vec4 b0, b1;
        bool fluidB = true;
        float magB, magWB, truncB;
        evalFrame(u_elemsB, u_tilesB, u_countB, p, ti, psiB, wB, jumpsB, fluidB, b0, b1, magB, magWB, truncB);
        floorB = max(floorA, u_errPsiB * magB + u_truncKB * truncB);
    }
    if ((u_layers & 2) != 0) {                             // φ lines: frame B, dashed along frame A's ψ
        float rB, sB, fB, tB;
        float covB = lineCover(psiB, jumpsB, speed, floorB, ti, u_tableB, u_qB, u_baseB, u_kNB, u_jumpB,
                               u_jumpWholeB, u_phiWidth, rB, sB, fB, tB);
        float P1 = s1 / u_dashK;
        float on = dashOn(r1, 0.5 * P1, toPx) * (1.0 - frac) + dashOn(r1, P1, toPx) * frac;
        float al = covB * on;
        col = u_phiColor * al + col * (1.0 - al);
        a = al + a * (1.0 - al);
    }
    if (arrows)
        cov = max(cov, arrowCover(psiSum, jumps, psiB, jumpsB, speed, floorA, ti, am, afrac, atoPx));
    if ((u_layers & 1) != 0) {
        cov *= u_lineAlpha;
        col = u_color * cov + col * (1.0 - cov);
        a = cov + a * (1.0 - cov);
    }
    frag = vec4(col, a);
}
