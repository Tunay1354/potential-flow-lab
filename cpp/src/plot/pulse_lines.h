// pulse_lines.h — the lines the Pulses animation runs along (V2-17). No Qt here.
//
// 1.x cut its traced streamlines into ~2 px pieces. 2.0 traces no lines to draw them (every pixel finds its ψ line),
// so here the DRAWN lines are found and followed: plot/drawn_lines gives points on every line the plot draws in the
// view (the same levels, the odd lines that are faded out left out); from each point not near a line already
// followed, the streamline is traced (physics::Tracer, steps of about a pixel) both ways through the view and one view
// size around it — the pulses then also run where a pan brings new ground. Each line, from its upstream end, is cut
// into pieces about PULSE_STEP_PX long with the travel time τ = ∫ ds / |V| to every piece (1.x travel_times).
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
inline constexpr double PULSE_STEP_PX = 2.0;     // the lines cut into pieces about this long (1.x)
inline constexpr int PULSE_EVERY_PX = 3;         // drawn lines looked for along every 3rd row / column
inline constexpr double PULSE_TRACE_PX = 1.0;    // the traces' step (logical px)

// Spacing slider 1 … 10 → distance between pulses at the typical speed, in line spacings; Pulse length slider 0 … 10
// → the lit part of a period (1.x pulse_spacing / pulse_length)
double pulseSpacing(int slider);
double pulseLength(int slider);

struct PulseLines {
    physics::cplx ref;                           // the pieces' coordinates are about this point
    Rect box;                                    // the region the lines were followed in (the view ± one view)
    Rect view;                                   // the view they were found for
    double upp = 0.0;                            // its data units per logical px
    double sep = 0.0;                            // its line spacing at the typical speed (data units; 1.x separation)
    std::vector<float> a, b;                     // piece ends, x y x y … (about ref)
    std::vector<double> tau;                     // travel time to the piece's middle from its line's start
    std::vector<float> speed;                    // |V| there
    std::vector<float> weight;                   // how visible its line is drawn there (0 … 1: lineWeight)
    std::vector<int> line;                       // the line of every piece
    std::vector<double> offset;                  // per line: its phase offset (periods)
    std::vector<double> value;                   // per line: its ψ (absolute, as drawn: plot/drawn_lines)
    size_t pieces() const { return tau.size(); }
    // the phase of piece k for the period T (in periods, 0 … 1)
    double phase(size_t k, double period) const;
};

// how visible the plot draws the line of value ψ (absolute) where the speed is |V| (absolute): 1 for a line of the
// level drawn there, the odd lines' fade, 0 where that value is no line at that speed (the levels follow the speed:
// lines go where the flow is fast and the others crowd), fading out at a stagnation point — streamProbe's rules
float lineWeight(const StreamFrame &f, double psi, double speed);

// the lines of `view` (shown in a data area widthPx logical px wide) as the plot draws them with `settings`; `previous`
// (may be null): the last lines, whose pulses go on where the new lines lie on old ones (period: the one they ran with)
std::shared_ptr<const PulseLines> pulseLines(const physics::Scene &elements, const Rect &view, int widthPx,
                                             const StreamSettings &settings, const PulseLines *previous = nullptr,
                                             double period = 0.0);

}  // namespace flowy::plot
