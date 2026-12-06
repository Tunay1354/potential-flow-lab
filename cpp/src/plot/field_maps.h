// field_maps.h — the colour maps of the plot: |V| and Cp in colour bands with a legend (V2-07; 1.x
// app/canvas/contours.py: speed_bands, cp_bands, nice_step, ramp, mix — the same numbers, golden-tested). No Qt here.
//
// The bands' edges come from the visible fluid away from the singular points (otherwise a zoom near a source would
// stretch the scale to huge values and wash out the bands), worked out on the CPU in double when the view settles;
// the GPU colours every pixel by its own |V| (plot/stream_field: the shader's w).
#pragma once

#include "physics/field.h"
#include "plot/view.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace flowy::plot {

inline constexpr int MAP_BANDS = 12;             // about this many colour bands (1.x BANDS)
inline constexpr double CROWD_SPEED = 5.0;       // "much faster than typical": × the median speed (1.x)
inline constexpr int MAP_SAMPLES = 160;          // samples across the view for the bands' range
inline constexpr int MAP_MAX_BANDS = 32;         // the shader's arrays (edges: + 1)

enum class MapKind { None = 0, Speed = 1, Cp = 2 };

using Rgb = std::array<int, 3>;
Rgb parseHex(const std::string &hex);            // "#RRGGBB"

struct Bands {
    std::vector<double> edges;                   // rising; band k = [edges[k], edges[k + 1]) (the ends open)
    std::vector<Rgb> colours;                    // one per band
};

double niceStep(double span, int count);         // a round step (1, 2, 2.5, 5 × 10^k) dividing span into ~count
double percentile(std::vector<double> values, double q);   // NumPy's (linear)
double median(std::vector<double> values);                 // NumPy's
Rgb mix(const Rgb &a, const Rgb &b, double t);
Rgb ramp(const std::vector<Rgb> &stops, double t);
Bands speedBands(const std::vector<double> &speed, const std::vector<Rgb> &stops);
Bands cpBands(const std::vector<double> &cp, const std::array<Rgb, 3> &colours);   // suction, 0, stagnation

// a map's bands for a view: |V| or Cp of the visible fluid. noReference: Cp without V∞ (no bands, a note instead)
struct MapBands {
    MapKind kind = MapKind::None;
    Bands bands;
    bool noReference = false;
    double vRef = 0.0;
    bool valid() const { return kind != MapKind::None && bands.edges.size() >= 2; }
};
// vRef: Cp's reference speed (Computation → Cp reference: a custom V_ref); none = V∞ of the uniform flow(s)
MapBands mapBands(MapKind kind, const physics::Scene &elements, const physics::ImageSystem &system, const View &view,
                  const std::vector<Rgb> &speedStops, const std::array<Rgb, 3> &cpColours,
                  std::optional<double> vRef = std::nullopt);

}  // namespace flowy::plot
