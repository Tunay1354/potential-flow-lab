// stream_field.h — the streamlines of Flowy 2.0 as multi-level ψ contours (V2-05, the method of the approved
// mock-up). No Qt here.
//
// A streamline is a line ψ = const. Every pixel of the plot evaluates ψ and the speed |w| from the formulas (the GPU
// shader cpp/shaders/streamlines.frag) and is part of a line when ψ lies close to a multiple of the line spacing Δψ.
// The spacing is chosen per pixel from the local speed so the lines stay ~SMIN pixels apart on screen whatever the
// zoom: Δψ = q · 2^L (nested levels: every line of level L is also a line of level L − 1), the finer odd lines fade
// in and out as the speed changes. Lines therefore never need to be traced, cached or computed in the background.
//
// Precision (float32 on the GPU): ψ = ψ_ref (CPU, double-double, physics/ddouble.h) + δ(p) (float32, per pixel, p =
// the pixel's offset from a centre). Everything is divided by a power of two N (≈ the speed × pixel size of the view)
// so float32 never overflows; the level structure is unchanged by that. Terms that may nearly cancel (wall images
// next to a slow corner) are never summed in float32: every source / vortex / doublet / channel-row copy far enough
// away is in a series Σ b_j (p / R)^j whose coefficients are summed on the CPU in double-double — one series about
// the view centre for the far ones, and one per tile (the view cut into STREAM_TILES × STREAM_TILES) for those close
// to the view; a term evaluates its own form (relative to the view centre: log1p, p / d) only in the tiles it is
// close to, where the flow is fast. The shader's atan / log / exp / sin / cos are its own, from + − × ÷ only (a
// graphics card's built-in ones differ from card to card). V2-06a / V2-06b.
//
// Branch cuts: a source's ψ = m θ / 2π jumps by m across a ray. The ray is laid along the free stream (inside a
// half-body, along the axis of a Rankine oval / behind it, where no line crosses it), or towards the source's
// partner of opposite sign; and the levels are built on q = the scene's "flux quantum" (all |m| are integer
// multiples of q when they can be), so lines match across the ray whenever Δψ ≤ q; a pixel counts the rays it is
// across (StreamPixel::jumps) and the m's are added modulo the spacing. A sector flow's ray lies in its solid part
// (or along the plate).
//
// streamPixel() is the shader written in C++ (float32, operation for operation): the tests check it against the
// physics in double-double, the GPU picture against it, and V2-07 uses it as the CPU renderer.
#pragma once

#include "physics/field.h"
#include "plot/view.h"

#include <array>
#include <vector>

namespace flowy::plot {

inline constexpr int STREAM_LEVELS = 256;        // levels in the table (L = 0 … 255)
inline constexpr int STREAM_MID_LEVEL = 128;     // the view's typical spacing sits here
inline constexpr double STREAM_LINES_ACROSS = 26.0;   // 1.x BASE_LINES_ACROSS: spacings across the view at density 1
inline constexpr double STREAM_SPACING_SCALE = 0.85;  // multi-level contours look as dense as 1.x's lines with this
inline constexpr double STREAM_FAR = 4.0;        // a sector farther than this × the view's half diagonal: relative form
inline constexpr double STREAM_SERIES_RATIO = 0.625;  // farther than 1.6 × a series' radius: in that series (when it
                                                      // needs at most STREAM_TAYLOR_MAX terms)
inline constexpr double STREAM_SERIES_TOL = 1e-3;     // the series' truncation error: below this × the finest spacing
inline constexpr double STREAM_SLOW_FLOOR = 0.000244140625;   // 2^-12 × the view's 90 % speed: the series' accuracy
                                                      // is set for lines down to this speed; the pulses fade below it
                                                      // (V2-06b … V2-22: the lines' floor too)
inline constexpr double STREAM_SLOW_FLOOR_ALONE = 9.094947017729282e-13;   // 2^-40 × the 90 % speed: the lowest floor
// V2-22a: each pixel's own floor from its rounding. The float32 sum of terms that nearly cancel (wall images in a slow
// corner, a channel's rows far from the elements) is off by ~ulps of the terms' sizes: a line there is off by
// (that error) / (speed × upp) px. Below the speed where that reaches STREAM_LINE_SHIFT px — or where the speed itself
// is off by STREAM_SPEED_SHARE — the lines fade (gone at half of it), as at a stagnation point.
inline constexpr double STREAM_ROUNDING = 1.1920928955078125e-07;  // 2^-23: 2 float32 ulps per unit of a term's size
inline constexpr double STREAM_LINE_SHIFT = 0.5;      // px
inline constexpr double STREAM_SPEED_SHARE = 0.125;
inline constexpr double STREAM_TRUNC_SHIFT = 0.25;    // px: a series' truncation (smooth, but differs from tile to tile)
inline constexpr double STREAM_ROW_RELATIVE = 0.05;   // a view smaller than this × a row's period: relative forms

enum StreamType : int {
    ST_UNIFORM = 0, ST_SOURCE = 1, ST_VORTEX = 2, ST_DOUBLET = 3, ST_SECTOR = 4,
    ST_ROW_SOURCE = 5, ST_ROW_VORTEX = 6, ST_ROW_DOUBLET = 7,   // one copy of a channel's row (closed form)
    ST_WALL = 8,                                                 // no velocity: lines only on its fluid side
    ST_TAYLOR = 9,     // a series' head (its coefficients in the next records): the view's in the loop, the tiles' after
    ST_CUT = 10        // a source in a series whose cut may cross that series' disc: counts the crossings only
};
inline constexpr int STREAM_TAYLOR_MAX = 64;          // terms of a series at most (8 per record)
inline constexpr int STREAM_TILES = 4;                // the view's tiles per side (4 × 4), each with its own series

struct StreamSettings {
    double density = 1.0;        // 1 = 1.x's default number of lines, 2 = twice as many
    double lineWidth = 1.4;      // logical pixels (1.x line_width)
    bool arrows = false;         // direction arrows on the streamlines (V2-09; the window turns them on, as 1.x)
    double arrowDensity = 1.0;   // 1.x arrow_density: 1 … 3
};

struct StreamFrame {
    bool draw = false;           // false: nothing to draw (no flow in the view)
    // the records: 16 floats each (4 RGBA texels; the layout: prepareStream in stream_field.cpp)
    std::vector<float> elements;
    int count = 0;               // the records every pixel goes through (the tiles' series follow them)
    int records = 0;             // all records
    // (a series' head: [1] J, [2] 1 / R, [3] its truncation error (/ N); a row copy: [1] 0 direct, 1 relative to the
    // view centre, 2 / 3 split for tiles on its line's side + / − (V2-22a), [10] its tiles' mask)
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
    float slowFloor = 0.0f;      // the lowest speed floor (/ N); each pixel's own: pixelFloor
    float errPsi = 0.0f;         // a pixel's floor from Σ |ψ terms| (/ N): this × it (STREAM_ROUNDING / (shift × upp))
    float errW = 0.0f;           // … from Σ |w terms|: this × it
    float truncK = 0.0f;         // … from the series' truncation (/ N): this × it (1 / (STREAM_TRUNC_SHIFT × upp))
    float pulseFloor = 0.0f;     // the pulses' floor (STREAM_SLOW_FLOOR × the 90 % speed / N)
    float lineWidthPx = 1.4f;
    bool masked = false;         // a sector: lines only inside its wedge
    int kN = 0;                  // N = 2^kN
    double jumpUnit = 1.0;       // q / N: a source's ψ jumps across its cut by (m / q) of these
    bool jumpsWhole = true;      // every m / q is a whole number (then the jumps are added exactly, modulo the spacing)
    // for the tests
    double norm = 1.0;           // N
    double quantum = 1.0;        // q in absolute units (Δψ_L = quantum · 2^k)
    double cx = 0.0, cy = 0.0;   // the view centre
};

// which lines a frame draws: ψ (streamlines) or φ (equipotential lines: φ of F is ψ of i·F, quarterTurn, V2-07)
enum class StreamPart { Psi, Phi };

// one frame's set-up (CPU, double / double-double): the records (elements and their wall images, the series, the walls),
// the tiles, ψ_ref and the level tables. (The plot works the image system out once per scene and passes it.)
StreamFrame prepareStream(const physics::Scene &elements, const View &view, const StreamSettings &settings,
                          StreamPart part = StreamPart::Psi);
StreamFrame prepareStream(const physics::Scene &elements, const physics::ImageSystem &system, const View &view,
                          const StreamSettings &settings, StreamPart part = StreamPart::Psi);

// the image system of the flow i·F (its ψ is F's φ): sources ↔ vortices (Γ = −m, m = Γ), doublets and the uniform
// flow turned by 90°; a sector keeps its type (its records carry the turn as a phase)
physics::ImageSystem quarterTurn(const physics::ImageSystem &system);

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
    float mag = 0, magW = 0;     // Σ |ψ terms| and Σ |w terms| (/ N; series: Σ |b_j| r^j …): their rounding (V2-22a)
    float trunc = 0;             // the truncation of the series evaluated (/ N)
};
// the pixel's speed floor (/ N): slower, its lines fade out (gone at half of it) — the frame's lowest floor, or
// where the rounding of its terms would move a line by STREAM_LINE_SHIFT px / the speed by STREAM_SPEED_SHARE
float pixelFloor(const StreamFrame &f, const StreamPixel &s);

// the shader's per-pixel work, in float32 like the GPU: p = offset from the view centre in data units
StreamPixel streamPixel(const StreamFrame &f, float px, float py);
// the shader's whole work for one pixel (p = offset from the view centre, data units), with its steps: the level m1, its
// spacing s1 (/ N) and the table value it reads (Help → Save a GPU report compares them with the card's, V2-06e)
struct StreamProbe {
    StreamPixel pixel;
    float speed = 0.0f;          // |w| / N
    int m1 = -1;                 // −1: not fluid (no line)
    float s1 = 0.0f, table = 0.0f, coverage = 0.0f;
    float r1 = 0.0f, frac = 0.0f, toPx = 0.0f;   // ψ mod s1, the level's fraction, device px per unit of ψ / N
    float floor = 0.0f;          // the pixel's speed floor (/ N)
};
// speedOf ≥ 0: the levels from this speed instead of the frame's own (the φ frame uses the ψ frame's, as the shader),
// floorOf: that frame's pixel floor (the floor is then the larger of it and this frame's ψ rounding)
StreamProbe streamProbe(const StreamFrame &f, float px, float py, float dpr, float speedOf = -1.0f,
                        float floorOf = 0.0f);
// ψ / N of a pixel modulo the spacing of level m (the shader's levelResidual; lineCover's steps for any level):
// `spacing` = that spacing (/ N)
float streamResidual(const StreamFrame &f, const StreamPixel &s, int m, float &spacing);

// Direction arrows (V2-09). They sit where the streamlines meet the equipotential lines (φ of the φ frame): on every
// arrow line ψ = i · S (S = a level's spacing, a whole number of the drawn lines' spacing) at φ = (j + i / 2) · P
// (P ≈ S, a level of the φ frame), staggered from line to line. ψ and φ are fixed in the plane, so the arrows never
// slide when panning; S comes from the local speed like the lines' spacing (the arrows stay ~ARROW_SPACING apart on
// screen), and the levels are nested (each level's arrows are a quarter of the finer one's), so on zooming the finer
// arrows fade in and out as the odd lines do. The arrow's shape is laid in (φ, ψ) about its tip: it follows the line.
inline constexpr float ARROW_SIZE_PX = 6.5f;     // 1.x arrow_size_px: the head's width (logical px)
inline constexpr float ARROW_LENGTH_RATIO = 1.35f;   // 1.x ArrowsItem: length = 1.35 × width
inline constexpr double ARROW_SPACING = 5.1;     // arrow lines ≈ 1.5 × 2^log2(5.1 / density) × the lines' spacing
                                                 // (1.x: 6.5 × its line distance d / arrow density)
struct ArrowSpec {
    float k = 0.0f;              // the arrows' level above the lines' (log2 of the spacing ratio, ≥ 0)
    int shift = 0;               // the φ frame's level for a ψ level m: m + shift (P ≈ S)
    float half = 0.5f * ARROW_SIZE_PX, len = ARROW_SIZE_PX * ARROW_LENGTH_RATIO;   // logical px
};
ArrowSpec arrowSpec(const StreamFrame &psi, const StreamFrame &phi, double arrowDensity);
struct ArrowShape {
    float hb = 0, L = 0, inv = 0;   // half base and length (device px), 1 / √(L² + hb²): the shader's uniforms
};
ArrowShape arrowShape(const ArrowSpec &a, float dpr);
// the level of the arrows at a pixel of frame A (−1: not fluid), its fraction, device px per unit of ψ / N; and whether
// an arrow line is within reach (then frame B is needed)
struct ArrowLevel {
    int m = -1;
    float frac = 0.0f, toPx = 0.0f;
    bool near = false;
};
ArrowLevel arrowLevel(const StreamFrame &A, const StreamProbe &a, const ArrowSpec &spec, const ArrowShape &shape,
                      float dpr);
// the arrows' coverage (0 … 1) at the pixel (frame A's probe, frame B's pixel)
float arrowCoverage(const StreamFrame &A, const StreamProbe &a, const StreamFrame &B, const StreamPixel &b,
                    const ArrowSpec &spec, const ArrowShape &shape, const ArrowLevel &level);

// the line coverage (0 … 1) of the pixel whose centre is (x, y) logical px from the data area's top left
float streamCoverage(const StreamFrame &f, float x, float y, float areaW, float areaH, float dpr);

}  // namespace flowy::plot
