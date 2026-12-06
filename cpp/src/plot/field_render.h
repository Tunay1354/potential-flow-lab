// field_render.h — everything the plot draws per pixel (V2-07): the streamlines (ψ), the equipotential lines (φ,
// dashed) and a colour map (|V| or Cp bands with their edge lines), as one frame for the GPU (plot/stream_gl,
// cpp/shaders/streamlines.frag) — and the same picture on the CPU (renderField: the shader's C++ twin, in threads),
// for a computer without OpenGL 3.3 and for the tests (GPU ↔ CPU, pixel by pixel). No Qt here.
#pragma once

#include "plot/field_maps.h"
#include "plot/stream_field.h"

#include <array>
#include <vector>

namespace flowy::plot {

struct FieldLayers {
    bool streamlines = true;
    bool equipotentials = false;
    MapKind map = MapKind::None;
};

using Rgbf = std::array<float, 3>;               // 0 … 1

struct FieldStyle {
    Rgbf streamline{0, 0, 0};
    float streamlineAlpha = 1.0f;                // faint under an animation (1.x ANIMATED_ALPHA: 0.35 / 0.45)
    Rgbf equipotential{0, 0, 0};
    Rgbf mapLine{0, 0, 0};                       // the bands' edge lines (1.x: plot_axis, alpha 0.28, 0.8 px)
    float mapLineAlpha = 0.28f;
    float mapLineWidth = 0.8f;                   // logical px
    float mapAlpha = 0.82f;                      // 1.x MAP_ALPHA
};

inline constexpr float PHI_LINE_WIDTH = 1.0f;    // logical px (1.x: a 1 px dashed pen)
inline constexpr float PHI_DASH_PX = 7.5f;       // the dashes' period aimed at (1.x: 3 + 3 px; here soft, a bit longer)

struct FieldFrame {
    StreamFrame psi;                             // always set up (its speed: the map; its ψ: the φ lines' dashes)
    StreamFrame phi;                             // frame B: φ (draw = false: not set up)
    bool streamlines = true;
    bool phiLines = false;                       // the φ lines (frame B)
    bool arrows = false;                         // the streamlines' direction arrows (frames A and B, V2-09)
    ArrowSpec arrow;
    MapKind map = MapKind::None;
    std::vector<float> edges;                    // |V| / N or Cp (edges.size() = colours.size() + 1)
    std::vector<Rgbf> colours;
    float cpScale = 0.0f;                        // N / V_ref
    float dashK = 1.0f;                          // a power of two: dash periods s1 / K, s1 / 2K
    bool any() const { return psi.draw && (streamlines || phiLines || map != MapKind::None); }
};

// the frame of a view: the ψ frame, the φ frame when wanted, the map's bands (from mapBands, absolute values)
FieldFrame prepareField(const physics::Scene &elements, const physics::ImageSystem &system, const View &view,
                        const StreamSettings &settings, const FieldLayers &layers, const MapBands &bands);

// the picture on the CPU, exactly the shader's steps: premultiplied RGBA (0 … 1) of W × H device pixels, bottom row
// first (as glReadPixels), the data area areaW × areaH logical px at dpr; `threads` 0: all cores
std::vector<float> renderField(const FieldFrame &f, const FieldStyle &style, int W, int H, float areaW, float areaH,
                               float dpr, int threads = 0);

}  // namespace flowy::plot
