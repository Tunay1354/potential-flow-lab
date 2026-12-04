#include "plot/drawn_lines.h"

#include <algorithm>
#include <cmath>
#include <thread>

namespace flowy::plot {

using physics::cplx;

namespace {

struct Sample {
    bool drawn = false;          // fluid, not slower than the floor
    int m = -1;                  // its level
    float d = 0.0f;              // signed distance (ψ / N) to the nearest line value (a multiple of s1 / 2)
    bool odd = false;            // that line is an odd one of level m
    float fade = 0.0f;           // the odd lines' weight there (0: not drawn)
};

float oddFade(float frac) {      // streamProbe's fade of the odd lines
    const float g = std::clamp((frac - 0.35f) / 0.65f, 0.0f, 1.0f);
    return 1.0f - g * g * (3.0f - 2.0f * g);
}

Sample sampleAt(const StreamFrame &f, float px, float py) {
    Sample s;
    const StreamProbe p = streamProbe(f, px, py, 1.0f);
    if (p.m1 < 0 || !(p.speed >= f.slowFloor))
        return s;
    const float h = 0.5f * p.s1;
    const float k = std::round(p.r1 / h);
    s.drawn = true;
    s.m = p.m1;
    s.d = p.r1 - k * h;
    s.odd = int(k) % 2 != 0;
    s.fade = oddFade(p.frac);
    return s;
}

// the residual about the line values of level m at a point (the same level for the whole bisection)
float residual(const StreamFrame &f, int m, float px, float py) {
    const StreamPixel s = streamPixel(f, px, py);
    float s1 = 0.0f;
    const float r = streamResidual(f, s, m, s1);
    const float h = 0.5f * s1;
    return r - std::round(r / h) * h;
}

}  // namespace

DrawnLines drawnLines(const physics::Scene &elements, const Rect &region, const StreamSettings &settings, int widthPx,
                      int every, double avoidPx) {
    DrawnLines out;
    const int W = widthPx;
    const int H = std::max(2, int(std::lround(widthPx * region.height() / region.width())));
    View view;
    view.setPixelSize(W, H);
    view.setTarget(region);
    out.frame = prepareStream(elements, view, settings);
    out.width = W;
    out.height = H;
    const StreamFrame &f = out.frame;
    out.upp = f.upp;
    if (!f.draw)
        return out;
    auto pAt = [&](double x, double y) {             // pixel position (px from the top left) → offset from the centre
        return std::pair<float, float>{float((x - 0.5 * W) * f.upp), float((0.5 * H - y) * f.upp)};
    };
    // every pixel centre (rows / columns `every` apart need all of them along the scanned lines)
    std::vector<Sample> grid(size_t(W) * size_t(H));
    {
        const int n = int(std::max(1u, std::thread::hardware_concurrency()));
        std::vector<std::thread> pool;
        for (int t = 0; t < n; ++t)
            pool.emplace_back([&, t] {
                for (int y = t; y < H; y += n)
                    for (int x = 0; x < W; ++x) {
                        if (y % every != 0 && x % every != 0)
                            continue;
                        const auto [px, py] = pAt(x + 0.5, y + 0.5);
                        grid[size_t(y) * size_t(W) + size_t(x)] = sampleAt(f, px, py);
                    }
            });
        for (std::thread &th : pool)
            th.join();
    }
    const std::vector<cplx> sing = physics::singularPoints(elements);
    const double avoid = avoidPx * f.upp;
    std::vector<DrawnPoint> pts;
    auto crossing = [&](int x0, int y0, int x1, int y1) {
        const Sample &a = grid[size_t(y0) * size_t(W) + size_t(x0)];
        const Sample &b = grid[size_t(y1) * size_t(W) + size_t(x1)];
        if (!a.drawn || !b.drawn || a.m != b.m || (a.d < 0) == (b.d < 0) || a.d == 0.0f)
            return;
        float s1 = 0.0f;
        {
            const auto [px, py] = pAt(x0 + 0.5, y0 + 0.5);
            (void)streamResidual(f, streamPixel(f, px, py), a.m, s1);
        }
        if (std::abs(a.d - b.d) > 0.25f * s1)        // a jump over ±s1 / 4 (between two line values), not a line
            return;
        if (a.odd && b.odd && a.fade <= 0.0f && b.fade <= 0.0f)
            return;                                  // an odd line faded out: not drawn here
        // bisection along the segment (float32 positions, like the GPU's)
        auto [ax, ay] = pAt(x0 + 0.5, y0 + 0.5);
        auto [bx, by] = pAt(x1 + 0.5, y1 + 0.5);
        float da = a.d;
        for (int it = 0; it < 40; ++it) {
            const float mx = 0.5f * (ax + bx), my = 0.5f * (ay + by);
            if ((mx == ax && my == ay) || (mx == bx && my == by))
                break;                               // as close as float32 positions can be
            const float dm = residual(f, a.m, mx, my);
            if ((dm < 0) == (da < 0)) {
                ax = mx;
                ay = my;
                da = dm;
            } else {
                bx = mx;
                by = my;
            }
        }
        const float px = std::abs(da) <= std::abs(residual(f, a.m, bx, by)) ? ax : bx;
        const float py = px == ax ? ay : by;
        const cplx z(f.cx + double(px), f.cy + double(py));
        for (const cplx &s : sing)
            if (std::abs(z - s) < avoid)
                return;
        // the line's ψ: the twin's ψ / N there (its tile's ψ_ref + δ + the cuts crossed), to the nearest line value
        const StreamPixel s = streamPixel(f, px, py);
        const size_t tile = size_t(s.tile);
        const double t = f.refHi[tile] + f.refLo[tile] + double(s.psi) + double(s.jumps) * f.jumpUnit;
        const double h = 0.5 * double(s1);
        pts.push_back({z, std::round(t / h) * h * f.norm, h * f.norm});
    };
    for (int y = 0; y < H; y += every)
        for (int x = 0; x + 1 < W; ++x)
            crossing(x, y, x + 1, y);
    for (int x = 0; x < W; x += every)
        for (int y = 0; y + 1 < H; ++y)
            crossing(x, y, x, y + 1);
    for (const DrawnPoint &p : pts)
        out.lines[p.value].push_back(p.z);
    out.points = std::move(pts);
    return out;
}

}  // namespace flowy::plot
