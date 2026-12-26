#include "plot/field_render.h"

#include <algorithm>
#include <cmath>
#include <thread>

namespace flowy::plot {

FieldFrame prepareField(const physics::Scene &elements, const physics::ImageSystem &system, const View &view,
                        const StreamSettings &settings, const FieldLayers &layers, const MapBands &bands) {
    FieldFrame f;
    f.streamlines = layers.streamlines;
    f.psi = prepareStream(elements, system, view, settings, StreamPart::Psi);
    if (!f.psi.draw)
        return f;
    const bool arrows = settings.arrows && layers.streamlines;
    if (layers.equipotentials || arrows) {
        StreamSettings s = settings;
        s.lineWidth = PHI_LINE_WIDTH;
        f.phi = prepareStream(elements, system, view, s, StreamPart::Phi);
        // the levels come from frame A's speed, floor and spacing (one set of uniforms in the shader)
        f.phi.slowFloor = f.psi.slowFloor;
        f.phi.sminPx = f.psi.sminPx;
        f.phi.upp = f.psi.upp;
        if (f.phi.kN != f.psi.kN)                            // (|i w| = |w|: the same N, but never mix two)
            f.phi.draw = false;
        f.phiLines = layers.equipotentials && f.phi.draw;
        f.arrows = arrows && f.phi.draw;
        if (f.arrows)
            f.arrow = arrowSpec(f.psi, f.phi, settings.arrowDensity);
        const double k = std::max(0.0, std::round(std::log2(double(f.psi.sminPx) / PHI_DASH_PX)));
        f.dashK = float(std::ldexp(1.0, int(k)));
    }
    if (layers.map != MapKind::None && bands.kind == layers.map && bands.valid()) {
        f.map = layers.map;
        const double N = f.psi.norm;
        for (double e : bands.bands.edges)
            f.edges.push_back(float(layers.map == MapKind::Speed ? e / N : e));
        for (const Rgb &c : bands.bands.colours)
            f.colours.push_back({float(c[0]) / 255.0f, float(c[1]) / 255.0f, float(c[2]) / 255.0f});
        f.cpScale = layers.map == MapKind::Cp ? float(N / bands.vRef) : 0.0f;
    }
    return f;
}

namespace {

// the map's value at a pixel (|V| / N or Cp), capped beyond the last band (singular points: |V| → ∞)
float mapValue(const FieldFrame &f, float speed) {
    if (f.map == MapKind::None)
        return 0.0f;
    const int n = int(f.colours.size());
    const float lo = f.edges[0], hi = f.edges[size_t(n)];
    const float span = hi - lo;
    float mv = f.map == MapKind::Speed ? speed : 1.0f - (speed * f.cpScale) * (speed * f.cpScale);
    if (std::isnan(mv))
        mv = f.map == MapKind::Speed ? hi + span : lo - span;
    return std::clamp(mv, lo - span, hi + span);
}

float dashOn(float r1, float P, float toPx) {
    const float m = r1 - P * std::floor(r1 / P);                // GLSL mod()
    const float t = m / P;
    const float u = t + 0.25f;
    const float dc = std::abs((u - std::floor(u)) - 0.5f);    // GLSL fract()
    return std::clamp((0.25f - dc) * P * toPx + 0.5f, 0.0f, 1.0f);
}

}  // namespace

std::vector<float> renderField(const FieldFrame &f, const FieldStyle &style, int W, int H, float areaW, float areaH,
                               float dpr, int threads) {
    std::vector<float> out(size_t(W) * size_t(H) * 4, 0.0f);
    if (!f.any() || W <= 0 || H <= 0)
        return out;
    const StreamFrame &A = f.psi;
    // 1) frame A at every pixel: the speed, the map's value (its change per pixel needs the neighbours: pass 2)
    std::vector<StreamProbe> probes(size_t(W) * size_t(H));
    std::vector<float> mv(size_t(W) * size_t(H), 0.0f);
    auto rows = [&](auto &&work) {
        const int n = threads > 0 ? threads : std::max(1u, std::thread::hardware_concurrency());
        std::vector<std::thread> pool;
        for (int t = 0; t < n; ++t)
            pool.emplace_back([&, t] {
                for (int row = t; row < H; row += n)
                    work(row);
            });
        for (std::thread &th : pool)
            th.join();
    };
    auto position = [&](int col, int row, float &px, float &py) {   // as the shader: gl_FragCoord − origin (0)
        const float devX = float(col) + 0.5f, devY = float(row) + 0.5f;
        px = (devX / dpr - 0.5f * areaW) * A.upp;
        py = (devY / dpr - 0.5f * areaH) * A.upp;
    };
    rows([&](int row) {
        for (int col = 0; col < W; ++col) {
            float px, py;
            position(col, row, px, py);
            const size_t k = size_t(row) * W + size_t(col);
            probes[k] = streamProbe(A, px, py, dpr);
            mv[k] = mapValue(f, probes[k].speed);
        }
    });
    // 2) the colour: the derivatives as a graphics card takes them (within each 2 × 2 block of pixels)
    const bool plain = f.streamlines && !f.phiLines && !f.arrows && f.map == MapKind::None;
    const ArrowShape shape = arrowShape(f.arrow, dpr);
    rows([&](int row) {
        for (int col = 0; col < W; ++col) {
            const size_t k = size_t(row) * W + size_t(col);
            const StreamProbe &a = probes[k];
            if (!a.pixel.fluid)
                continue;
            float *o = &out[k * 4];
            float cov = a.coverage;
            if (plain) {
                cov *= style.streamlineAlpha;
                o[0] = style.streamline[0] * cov;
                o[1] = style.streamline[1] * cov;
                o[2] = style.streamline[2] * cov;
                o[3] = cov;
                continue;
            }
            float col3[3] = {0, 0, 0}, alpha = 0.0f;
            auto over = [&](const Rgbf &c, float al) {
                for (int i = 0; i < 3; ++i)
                    col3[i] = c[size_t(i)] * al + col3[i] * (1.0f - al);
                alpha = al + alpha * (1.0f - al);
            };
            if (f.map != MapKind::None) {
                const int c0 = col & ~1, r0 = row & ~1;
                const int c1 = std::min(c0 + 1, W - 1), r1 = std::min(r0 + 1, H - 1);
                const float dx = mv[size_t(row) * W + size_t(c1)] - mv[size_t(row) * W + size_t(c0)];
                const float dy = mv[size_t(r1) * W + size_t(col)] - mv[size_t(r0) * W + size_t(col)];
                const float mg = std::sqrt(dx * dx + dy * dy);
                const float v = mv[k];
                const int n = int(f.colours.size());
                int idx = 0;
                for (int b = 1; b < n; ++b)
                    if (v >= f.edges[size_t(b)])
                        idx = b;
                const Rgbf &bc = f.colours[size_t(idx)];
                for (int i = 0; i < 3; ++i)
                    col3[i] = bc[size_t(i)] * style.mapAlpha;
                alpha = style.mapAlpha;
                float dist = 1e30f;
                if (idx >= 1)
                    dist = v - f.edges[size_t(idx)];
                if (idx + 1 <= n - 1)
                    dist = std::min(dist, f.edges[size_t(idx + 1)] - v);
                float lc = mg > 0.0f ? std::clamp(0.5f * style.mapLineWidth * dpr + 0.5f - dist / mg, 0.0f, 1.0f) : 0.0f;
                if (!std::isfinite(lc))
                    lc = 0.0f;
                over(style.mapLine, style.mapLineAlpha * lc);
            }
            // frame B where it is needed: the φ lines, or an arrow line within reach
            const ArrowLevel al = f.arrows ? arrowLevel(A, a, f.arrow, shape, dpr) : ArrowLevel{};
            StreamProbe b;
            if (f.phiLines || al.near) {
                float px, py;
                position(col, row, px, py);
                b = streamProbe(f.phi, px, py, dpr, a.speed, a.floor);
            }
            if (f.phiLines) {
                const float P1 = a.s1 / f.dashK;
                const float on = dashOn(a.r1, 0.5f * P1, a.toPx) * (1.0f - a.frac) + dashOn(a.r1, P1, a.toPx) * a.frac;
                over(style.equipotential, b.coverage * on);
            }
            if (al.near)
                cov = std::max(cov, arrowCoverage(A, a, f.phi, b.pixel, f.arrow, shape, al));
            if (f.streamlines)
                over(style.streamline, cov * style.streamlineAlpha);
            o[0] = col3[0];
            o[1] = col3[1];
            o[2] = col3[2];
            o[3] = alpha;
        }
    });
    return out;
}

}  // namespace flowy::plot
