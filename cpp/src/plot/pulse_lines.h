// pulse_lines.h — the lines the Pulses animation runs along (V2-17). No Qt here.
//
// 1.x cut its traced streamlines into ~2 px pieces. 2.0 traces no lines to draw them (every pixel finds its ψ line),
// so here the drawn lines are found and followed: plot/drawn_lines gives points on every line of the region round the
// view (the view and half a view on every side) at ONE LEVEL FINER than the view draws (the lines a zoom in brings
// are there already; the coarser ones are among them); from each point not near a line already followed, the
// streamline is traced (physics::Tracer, steps of about a pixel) both ways through the region — a pan or zoom finds
// its lines traced. Each line, from its upstream end, is cut into pieces about PULSE_STEP_PX long with the travel
// time τ = ∫ ds / |V| to every piece (1.x travel_times). Which of them show is decided per pixel on the GPU: a
// pulse shows only where a streamline is drawn now (the plot's line picture as a mask: plot/anim_gl).
//
// A pulse is lit where s = fract(t − phase) < its length, phase = τ / T + the line's offset (T: the period). When
// the lines are worked out again (the view moved far, the zoom changed, the scene changed) a line that was there
// before keeps its pulses where they were: its offset is chosen so its phase matches the old pieces it lies on.
#pragma once

#include "physics/element.h"
#include "plot/stream_field.h"
#include "plot/view.h"

#include <memory>
#include <vector>

namespace flowy::plot {

inline constexpr double PULSE_PX = 3.0;          // width of a pulse (logical px; 1.x)
inline constexpr double PULSE_MASK_PX = 5.0;     // the mask's lines (logical px): a pulse on a drawn line is inside
inline constexpr double PULSE_STEP_PX = 2.0;     // the lines cut into pieces about this long (1.x)
inline constexpr int PULSE_EVERY_PX = 4;         // drawn lines looked for along every 4th row / column (the region's
                                                 // finer lines: every 8th — every line longer than that crosses one)
inline constexpr double PULSE_MARGIN = 0.5;      // the region: the view and this many views on every side
inline constexpr double PULSE_FINER = 4.0;       // its lines' density × this: one level finer (the region is 2× the view)
inline constexpr double PULSE_TRACE_PX = 1.0;    // the traces' step (logical px)

// Spacing slider 1 … 10 → distance between pulses at the typical speed, in line spacings; Pulse length slider 0 … 10
// → the lit part of a period (1.x pulse_spacing / pulse_length)
double pulseSpacing(int slider);
double pulseLength(int slider);

struct PulseLines {
    physics::cplx ref;                           // the pieces' coordinates are about this point
    Rect box;                                    // the region the lines were followed in (the view ± PULSE_MARGIN)
    Rect view;                                   // the view they were found for
    double upp = 0.0;                            // its data units per logical px
    double sep = 0.0;                            // its line spacing at the typical speed (data units; 1.x separation)
    bool quick = false;                          // only the view's own lines (while an element is dragged)
    std::vector<float> a, b;                     // piece ends, x y x y … (about ref)
    std::vector<double> tau;                     // travel time to the piece's middle from its line's start
    std::vector<float> speed;                    // |V| there
    std::vector<int> line;                       // the line of every piece
    std::vector<double> offset;                  // per line: its phase offset (periods)
    std::vector<double> value;                   // per line: its ψ (absolute, as drawn: plot/drawn_lines)
    std::vector<float> xLine;                    // per line: ψ / (½ q 2^levelExp) mod 2^20 (anim_raster LevelRule)
    int levelExp = 0;                            // kN + base + STREAM_MID_LEVEL − 8 of the view's frame they were found for
    size_t pieces() const { return tau.size(); }
    // the phase of piece k for the period T (in periods, 0 … 1)
    double phase(size_t k, double period) const;
};

// the lines the plot draws in `view` (a data area widthPx logical px wide), each followed once as a polyline through
// the view (points about 2 px apart): File → Export data, "Streamlines in view" (V2-18; 1.x: its traced lines)
std::vector<std::vector<physics::cplx>> drawnStreamlines(const physics::Scene &elements, const Rect &view, int widthPx,
                                                        const StreamSettings &settings);

// the lines of `view` (shown in a data area widthPx logical px wide) as the plot draws them with `settings`; `previous`
// (may be null): the last lines, whose pulses go on where the new lines lie on old ones (period: the one they ran with)
// quick (while an element is dragged: a new scene every frame): only the view's own lines, in the view
std::shared_ptr<const PulseLines> pulseLines(const physics::Scene &elements, const Rect &view, int widthPx,
                                             const StreamSettings &settings, const PulseLines *previous = nullptr,
                                             double period = 0.0, bool quick = false);

}  // namespace flowy::plot
