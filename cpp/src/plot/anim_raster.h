// anim_raster.h — the animation picture (Particles' fading trails, Pulses' lit pieces), worked out by the processor:
// the C++ twin of the GPU's animation pass (plot/anim_gl, cpp/shaders/anim_*.{vert,frag}) — the same steps in the
// same order — used when the graphics card cannot draw it, by test_gpu (the GPU's picture against this one) and by the
// exports. No Qt here.
//
// The picture: RGBA in float, premultiplied, row 0 = the bottom (as the GPU's), one per animation, the plot's data
// area in device pixels. Line pieces (1.x kernel.draw_segments): a round-ended line of half-width r from (ax, ay) to
// (bx, by) covers a pixel centre p by clamp(r + 0.5 − dist(p, piece), 0, 1), in its speed band's colour; Particles
// blend each piece OVER the picture, Pulses keep the brighter value per channel (pieces of one line overlap at their
// round ends without darker beads; the GPU's MAX blending). Trails: every frame c ← max(c · keep − eps, 0) (eps takes
// the last faint values away for good: 1.x rounded down in bytes).
#pragma once

#include "plot/view.h"

#include <array>
#include <vector>

namespace flowy::plot {

inline constexpr int ANIM_BINS = 8;              // speed colours (and the legend's bands; 1.x BINS)
inline constexpr int ANIM_SEG_FLOATS = 8;        // a piece: ax, ay, bx, by, band (< 0: not drawn), alpha (Pulses: phase),
                                                 // line (Pulses: its ψ in the lines' level units, < 0: none), |V|

struct AnimPalette {
    std::array<std::array<float, 4>, ANIM_BINS> rgba{};   // r, g, b 0 … 1, alpha 0 … 1 (not premultiplied)
};

struct AnimPicture {
    int w = 0, h = 0;
    std::vector<float> px;                       // w · h · 4, premultiplied RGBA, row 0 = bottom
    bool valid() const { return w > 0 && h > 0 && px.size() == size_t(w) * size_t(h) * 4; }
    void resize(int width, int height);          // (cleared)
    void clear();
};

// where the pieces are: pixel = (stored − off) · scale (Particles: pixels already, off 0, scale 1; Pulses: data
// coordinates about a reference point, so a pan only changes off)
struct PieceMap {
    float offX = 0, offY = 0, scaleX = 1, scaleY = 1;
};

// Pulses: a piece with phase φ is lit at time t (in periods) while s = fract(t − φ) < its length, brightest at the head
float pulseAlpha(float t, float phase, float len);

// Pulses (V2-17a): how visibly the plot draws a piece's line NOW — the streamlines' level rule (plot/stream_field.cpp
// streamProbe) for the view as it is this frame: the level follows the local speed, a line of that level is drawn
// fully, an odd one fades, a value between them is no line (0), and lines fade out at a stagnation point. The line's ψ
// comes as xLine = ψ / (½ q 2^E) mod 2^20 (E: the exponent of the lines' frame), shift0 = E − (kN + base) of the frame now.
struct LevelRule {
    bool on = false;
    float smin = 1, upp = 1, q = 1, base = 0, invN = 1, floor = 0;
    int shift0 = 0;
};
float levelWeight(const LevelRule &r, float xLine, float speed);

void animFade(AnimPicture &pic, float keep, float eps);
// the old picture into a new one (a new view / size): new pixel (i, j) shows the old picture at
// (i + 0.5) · ratio + offset (old pixels; ratio 1 and a whole offset: a pan, the same values moved)
void animCarry(AnimPicture &dst, const AnimPicture &src, float ratioX, float ratioY, float offX, float offY);
// the old picture's place in the new one: (ratio, offset) for animCarry / the GPU's fade pass; false when the picture
// would be stretched or shrunk more than 2× (a big zoom: start empty, 1.x). The same scale: a pan by whole pixels —
// `shows` = what the carried picture really shows then (the new view moved by less than half a pixel): the next carry
// starts from it, so many small pans never add up their roundings.
bool carryMap(const Rect &oldView, int ow, int oh, const Rect &newView, int w, int h, float &ratioX, float &ratioY,
              float &offX, float &offY, Rect &shows);
// pieces (ANIM_SEG_FLOATS each) of half-width radius (device px); maxBlend: Pulses (keep the brighter), pulseT >= 0:
// their alpha from the phase (pulseAlpha with pulseLen)
void animSegments(AnimPicture &pic, const std::vector<float> &segs, const AnimPalette &pal, float radius,
                  const PieceMap &map, bool maxBlend, float pulseT = -1.0f, float pulseLen = 0.0f,
                  const LevelRule &rule = {});

// how much the trails keep per frame: keep = exp(−dt / τ), and eps = 0.5 / 255 per 1/60 s (1.x: a byte rounded down
// every 60 fps frame) — the same fading at any frame rate
float trailKeep(double dt, double tau);
float trailEps(double dt);

}  // namespace flowy::plot
