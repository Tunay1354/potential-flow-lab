#include "plot/anim_raster.h"

#include "physics/parallel.h"

#include <algorithm>
#include <cmath>

namespace flowy::plot {

void AnimPicture::resize(int width, int height) {
    w = std::max(0, width);
    h = std::max(0, height);
    px.assign(size_t(w) * size_t(h) * 4, 0.0f);
}

void AnimPicture::clear() { std::fill(px.begin(), px.end(), 0.0f); }

float pulseAlpha(float t, float phase, float len) {
    const float x = t - phase;
    const float s = x - std::floor(x);                      // GLSL fract()
    return s < len ? 1.0f - s / len : 0.0f;
}

float levelWeight(const LevelRule &r, float xLine, float speed) {
    // (anim_seg.vert's lineWeight, step by step in float)
    if (!r.on || xLine < 0.0f)
        return 1.0f;
    const float v = speed * r.invN;
    if (!(v > 0.0f))
        return 0.0f;
    const float sp = std::max(v, r.floor);
    const float lev = std::log2(r.smin * r.upp * sp / r.q) - r.base;
    const float l0 = std::floor(lev), frac = lev - l0;
    const int m1 = std::clamp(int(l0) + 1, 0, 255);
    const float x = xLine * std::exp2(float(r.shift0 - m1));
    const float k = std::floor(x + 0.5f);
    if (std::abs(x - k) > 0.02f)
        return 0.0f;
    float w = 1.0f;
    if (k - 2.0f * std::floor(k * 0.5f) != 0.0f) {          // an odd line: faded as the plot fades it
        const float g = std::clamp((frac - 0.35f) / 0.65f, 0.0f, 1.0f);
        w = 1.0f - g * g * (3.0f - 2.0f * g);
    }
    return w * std::clamp(2.0f * v / r.floor - 1.0f, 0.0f, 1.0f);
}

float trailKeep(double dt, double tau) { return tau > 0 ? float(std::exp(-dt / tau)) : 0.0f; }

float trailEps(double dt) { return float(0.5 / 255.0 * std::min(dt * 60.0, 6.0)); }

void animFade(AnimPicture &pic, float keep, float eps) {
    if (!pic.valid())
        return;
    physics::parallelFor(pic.px.size(), 1 << 16, [&](size_t b, size_t e) {
        for (size_t i = b; i < e; ++i)
            pic.px[i] = std::max(pic.px[i] * keep - eps, 0.0f);
    });
}

void animCarry(AnimPicture &dst, const AnimPicture &src, float ratioX, float ratioY, float offX, float offY) {
    if (!dst.valid())
        return;
    dst.clear();
    if (!src.valid())
        return;
    auto texel = [&](int i, int j, int c) -> float {       // (outside: 0, as the GPU's border colour)
        if (i < 0 || j < 0 || i >= src.w || j >= src.h)
            return 0.0f;
        return src.px[(size_t(j) * size_t(src.w) + size_t(i)) * 4 + size_t(c)];
    };
    physics::parallelFor(size_t(dst.h), 16, [&](size_t r0, size_t r1) {
        for (int j = int(r0); j < int(r1); ++j)
            for (int i = 0; i < dst.w; ++i) {
                // bilinear between the texel centres, as texture() with GL_LINEAR
                const float u = (float(i) + 0.5f) * ratioX + offX - 0.5f;
                const float v = (float(j) + 0.5f) * ratioY + offY - 0.5f;
                const float fu = std::floor(u), fv = std::floor(v);
                const int i0 = int(fu), j0 = int(fv);
                const float a = u - fu, b = v - fv;
                float *o = &dst.px[(size_t(j) * size_t(dst.w) + size_t(i)) * 4];
                for (int c = 0; c < 4; ++c)
                    o[c] = (texel(i0, j0, c) * (1 - a) + texel(i0 + 1, j0, c) * a) * (1 - b) +
                           (texel(i0, j0 + 1, c) * (1 - a) + texel(i0 + 1, j0 + 1, c) * a) * b;
            }
    });
}

bool carryMap(const Rect &o, int ow, int oh, const Rect &n, int w, int h, float &ratioX, float &ratioY, float &offX,
              float &offY, Rect &shows) {
    if (ow <= 0 || oh <= 0 || w <= 0 || h <= 0 || !(o.x1 > o.x0) || !(o.y1 > o.y0))
        return false;
    // new pixel centre c → data n.x0 + c · (n.x1 − n.x0) / w → old pixel (· ow / (o.x1 − o.x0) from o.x0)
    const double sx = double(ow) / (o.x1 - o.x0), sy = double(oh) / (o.y1 - o.y0);
    const double rx = (n.x1 - n.x0) / w * sx, ry = (n.y1 - n.y0) / h * sy;
    if (!(rx > 0.5 && rx < 2.0 && ry > 0.5 && ry < 2.0))
        return false;
    const double fx = (n.x0 - o.x0) * sx, fy = (n.y0 - o.y0) * sy;
    shows = n;
    if (std::abs(rx - 1.0) < 1e-6 && std::abs(ry - 1.0) < 1e-6) {   // a pan: whole pixels, no blur (1.x)
        const double kx = std::round(fx), ky = std::round(fy);
        ratioX = ratioY = 1.0f;
        offX = float(kx);
        offY = float(ky);
        const double dx = (kx - fx) / sx, dy = (ky - fy) / sy;      // (the picture shows o moved by whole pixels)
        shows = {n.x0 + dx, n.x1 + dx, n.y0 + dy, n.y1 + dy};
        return true;
    }
    ratioX = float(rx);
    ratioY = float(ry);
    offX = float(fx);
    offY = float(fy);
    return true;
}

void animSegments(AnimPicture &pic, const std::vector<float> &segs, const AnimPalette &pal, float radius,
                  const PieceMap &map, bool maxBlend, float pulseT, float pulseLen, const LevelRule &rule) {
    if (!pic.valid())
        return;
    const size_t n = segs.size() / ANIM_SEG_FLOATS;
    // bands of rows on every core: every pixel sees the pieces in the same order (the same picture as one loop)
    physics::parallelFor(size_t(pic.h), 8, [&](size_t r0, size_t r1) {
        for (size_t k = 0; k < n; ++k) {
            const float *s = &segs[k * ANIM_SEG_FLOATS];
            const int band = int(std::floor(s[4] + 0.5f));
            float alpha = s[5];
            if (pulseT >= 0.0f)
                alpha = pulseAlpha(pulseT, s[5], pulseLen);
            alpha *= levelWeight(rule, s[6], s[7]);
            if (band < 0)
                continue;
            const auto &c = pal.rgba[size_t(std::clamp(band, 0, ANIM_BINS - 1))];
            const float ca = c[3] * alpha;
            if (!(ca > 0.0f))
                continue;
            const float ax = (s[0] - map.offX) * map.scaleX, ay = (s[1] - map.offY) * map.scaleY;
            const float bx = (s[2] - map.offX) * map.scaleX, by = (s[3] - map.offY) * map.scaleY;
            if (!(std::isfinite(ax) && std::isfinite(ay) && std::isfinite(bx) && std::isfinite(by)))
                continue;
            const float dx = bx - ax, dy = by - ay, L2 = dx * dx + dy * dy;
            const int i0 = std::max(int(std::floor(std::min(ax, bx) - radius - 1.0f)), 0);
            const int i1 = std::min(int(std::ceil(std::max(ax, bx) + radius + 1.0f)), pic.w - 1);
            const int j0 = std::max(int(std::floor(std::min(ay, by) - radius - 1.0f)), int(r0));
            const int j1 = std::min(int(std::ceil(std::max(ay, by) + radius + 1.0f)), int(r1) - 1);
            for (int j = j0; j <= j1; ++j) {
                const float py = float(j) + 0.5f;
                for (int i = i0; i <= i1; ++i) {
                    const float qx0 = float(i) + 0.5f;
                    float t = L2 > 0.0f ? ((qx0 - ax) * dx + (py - ay) * dy) / L2 : 0.0f;
                    t = std::clamp(t, 0.0f, 1.0f);
                    const float qx = ax + t * dx - qx0, qy = ay + t * dy - py;
                    const float cov = radius + 0.5f - std::sqrt(qx * qx + qy * qy);
                    if (cov <= 0.0f)
                        continue;
                    const float a = ca * std::min(cov, 1.0f);
                    float *o = &pic.px[(size_t(j) * size_t(pic.w) + size_t(i)) * 4];
                    const float src[4] = {c[0] * a, c[1] * a, c[2] * a, a};
                    if (maxBlend) {
                        for (int q = 0; q < 4; ++q)
                            o[q] = std::max(o[q], src[q]);
                    } else {
                        for (int q = 0; q < 4; ++q)
                            o[q] = src[q] + o[q] * (1.0f - a);
                    }
                }
            }
        }
    });
}

}  // namespace flowy::plot
