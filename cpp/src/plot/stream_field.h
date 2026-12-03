// stream_field.h — the streamlines of Flowy 2.0 as multi-level ψ contours (V2-05, the method of the approved
// mock-up). No Qt here.
//
// A streamline is a line ψ = const. Every pixel of the plot evaluates ψ and the speed |w| from the formulas (the GPU
// shader cpp/shaders/streamlines.frag) and is part of a line when ψ lies close to a multiple of the line spacing Δψ.
// The spacing is chosen per pixel from the local speed so the lines stay ~SMIN pixels apart on screen whatever the
// zoom: Δψ = q · 2^L (nested levels: every line of level L is also a line of level L − 1), the finer odd lines fade
// in and out as the speed changes. Lines therefore never need to be traced, cached or computed in the background.
//
// Precision (float32 on the GPU): ψ = ψ_ref (double, CPU, at the view centre) + δ(p) (float32, per pixel, p = the
// pixel's offset from the view centre). Elements far from the view use relative forms (log1p, p / d) so δ keeps its
// digits even 10 000× zoomed in a million units from the origin. Everything is divided by a power of two N (≈ the
// speed × pixel size of the view) so float32 never overflows; the level structure is unchanged by that.
//
// Far elements and wall images: their sum F_far(c + p) − F_far(c) = Σ b_j (p / R)^j is summed in double on the CPU
// (R = the view's half diagonal) and the pixel only evaluates the series. Near a slow wall corner the images' terms
// nearly cancel: summed in float32 pixel by pixel the rounding of the large terms was bigger than the line spacing
// there (noise in the lines, V2-06a); summed as coefficients in double they cancel exactly.
//
// Branch cuts: a source's ψ = m θ / 2π jumps by m across a ray. The ray is laid along the free stream (inside a
// half-body, along the axis of a Rankine oval / behind it, where no line crosses it), or towards the source's
// partner of opposite sign; and the levels are built on q = the scene's "flux quantum" (all |m| are integer
// multiples of q when they can be), so lines match across the ray whenever Δψ ≤ q. A sector flow's ray lies in its
// solid part (or along the plate).
//
// streamPixel() is the shader written in C++ (float32, operation for operation): the tests check it against the
// physics in double, the GPU picture against it, and V2-07 uses it as the CPU renderer.
#pragma once

#include "physics/field.h"
#include "plot/view.h"

#include <array>
#include <string>
#include <vector>

namespace flowy::plot {

inline constexpr int STREAM_LEVELS = 256;        // levels in the table (L = 0 … 255)
inline constexpr int STREAM_MID_LEVEL = 128;     // the view's typical spacing sits here
inline constexpr double STREAM_LINES_ACROSS = 26.0;   // 1.x BASE_LINES_ACROSS: spacings across the view at density 1
inline constexpr double STREAM_SPACING_SCALE = 0.85;  // multi-level contours look as dense as 1.x's lines with this
inline constexpr double STREAM_FAR = 4.0;        // a sector farther than this × the view's half diagonal: relative form
inline constexpr double STREAM_SERIES_RATIO = 0.625;  // sources / vortices / doublets farther than 1.6 × the half diagonal:
                                                      // in the far series (when it needs at most STREAM_TAYLOR_MAX terms)
inline constexpr double STREAM_SERIES_TOL = 1e-3;     // the series' truncation error: below this × the finest spacing
inline constexpr double STREAM_SLOW_FLOOR = 0.000244140625;   // 2^-12: slower than this × the view's 90 % speed: lines spread out
                                                      // (V2-06b: was 1.2 %, which left slow corners nearly empty)

inline constexpr double STREAM_ROW_RELATIVE = 0.05;  // a view smaller than this × a row's period: relative forms

enum StreamType : int {
    ST_UNIFORM = 0, ST_SOURCE = 1, ST_VORTEX = 2, ST_DOUBLET = 3, ST_SECTOR = 4,
    ST_ROW_SOURCE = 5, ST_ROW_VORTEX = 6, ST_ROW_DOUBLET = 7,   // one copy of a channel's row (closed form)
    ST_WALL = 8,                                                 // no velocity: lines only on its fluid side
    ST_TAYLOR = 9,     // all far sources / vortices / doublets as one series about the view centre (+ its records)
    ST_CUT = 10        // a source in the series whose cut may cross the view: counts the cut crossings only
};
inline constexpr int STREAM_TAYLOR_MAX = 64;          // terms of the far series at most (8 per record)
inline constexpr int STREAM_TILES = 4;                // the view's tiles (4 × 4), each with its own series (V2-06b)

struct StreamSettings {
    double density = 1.0;        // 1 = 1.x's default number of lines, 2 = twice as many
    double lineWidth = 1.4;      // logical pixels (1.x line_width)
};

struct StreamFrame {
    bool draw = false;           // false: nothing to draw (no flow, or the scene needs wall images: V2-06)
    std::string why;             // when not drawn and it matters: the reason (shown on the plot)
    // per element: 4 texels × RGBA (the layout: prepareStream in stream_field.cpp)
    std::vector<float> elements; // 16 floats per record
    int count = 0;               // the records every pixel goes through (the tiles' series follow them)
    int records = 0;             // all records
    // per tile (STREAM_TILES² of them, row by row from the bottom left): 8 floats — [0] its series' head record
    // (−1: none), [1] J, [2] 1 / R, [4..5] its centre's offset from the view centre; its level table, its ψ_ref
    std::vector<float> tiles;
    std::vector<float> tables;   // STREAM_LEVELS per tile: fmod(ψ_ref / N, Δψ_L / N)
    std::vector<double> refHi, refLo;   // ψ_ref / N per tile (double-double)
    float halfW = 0.0f, halfH = 0.0f, tileW = 1.0f, tileH = 1.0f;   // the data area and a tile, data units
    float q = 1.0f;              // the flux quantum: the levels are Δψ_L / N = q · 2^(L + base)
    float base = 0.0f;           // (an integer: base = −k + …, N = 2^k)
    float upp = 1.0f;            // data units per logical pixel
    float sminPx = 20.0f;        // the level spacing on screen (logical px)
    float slowFloor = 0.0f;      // speed floor (/ N)
    float lineWidthPx = 1.4f;
    bool masked = false;         // a sector: lines only inside its wedge
    // for the tests
    int kN = 0;                  // N = 2^kN
    double jumpUnit = 1.0;       // q / N: a source's ψ jumps across its cut by (m / q) of these
    bool jumpsWhole = true;      // every m / q is a whole number (then the jumps are added exactly, modulo the spacing)
    double norm = 1.0;           // N
    double quantum = 1.0;        // q in absolute units (Δψ_L = quantum · 2^k)
    double cx = 0.0, cy = 0.0;   // the view centre
};

// one frame's set-up (CPU, double): ψ_ref, the elements and their wall images in view-relative float32 form, the
// walls, the level table. (The plot works the image system out once per scene and passes it.)
StreamFrame prepareStream(const physics::Scene &elements, const View &view, const StreamSettings &settings);
StreamFrame prepareStream(const physics::Scene &elements, const physics::ImageSystem &system, const View &view,
                          const StreamSettings &settings);

// the scene's flux quantum q: all enabled sources' |m| are integer multiples of q (up to 1 / 64 of the largest)
double fluxQuantum(const physics::Scene &elements);

// where each source's ψ jumps (radians): along the free stream, else towards its nearest partner of opposite sign
double sourceCutAngle(const physics::Scene &elements, size_t index);

struct StreamPixel {
    float psi = 0;               // δ / N  (ψ = (ψ_ref of its tile + psi) · N)
    float wx = 0, wy = 0;        // w / N (complex velocity u − i v)
    float jumps = 0;             // sources' cuts crossed: ψ is (jumps × q) / N higher (added modulo the spacing)
    int tile = 0;                // the pixel's tile (its ψ_ref and level table)
    bool fluid = true;
};

// the shader's per-pixel work, in float32 like the GPU: p = offset from the view centre in data units
StreamPixel streamPixel(const StreamFrame &f, float px, float py);
// the line coverage (0 … 1) of the pixel whose centre is (x, y) logical px from the data area's top left
float streamCoverage(const StreamFrame &f, float x, float y, float areaW, float areaH, float dpr);

}  // namespace flowy::plot
