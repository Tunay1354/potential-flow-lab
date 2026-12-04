// bodies.h — the solid bodies of a scene: where they are (a picture of a region) and their surfaces (port of 1.x
// physics/bodies.py, V2-10). No Qt here.
//
// In potential flow a body is not a solid object: its surface is a streamline that closes round sources or doublets,
// and the mathematics also gives a (fictitious) flow inside it. The body is the fluid whose streamline, followed
// backwards, starts at a source or a doublet or turns round one (origin.h: BODY): the inside of a cylinder, a Rankine
// oval or half-body. Fluid turning round a free vortex is real flow, fluid from far away is the free stream. Without a
// free stream there are no bodies. A source / doublet the free stream passes THROUGH makes no body (openElements).
//
// How (bodyMap): the region is cut into cells; the dividing streamlines are drawn into them as barriers; the cells
// between them form regions (4-neighbour), and every region is tested with a few streamlines traced backwards from its
// cells (the most frequent origin wins; lines that stopped do not count). Streamlines never cross a dividing
// streamline, so a region is all body or all other fluid. surfacePieces: the parts of the dividing streamlines with a
// body on one side (the body's edge on the plot, the surfaces of Surface pressure later).
//
// One difference from 1.x: a region's sample cells are spread evenly over it (1.x picked them at random with NumPy's
// generator); the vote is the same unless a region's lines disagree.
#pragma once

#include "physics/stagnation.h"

#include <cstdint>
#include <optional>
#include <vector>

namespace flowy::physics {

inline constexpr int BODY_SAMPLES = 5;           // cells traced per region
inline constexpr int BODY_MIN_CELLS = 12;        // smaller regions (slivers between two dividing lines) stay free stream
inline constexpr double BODY_PROBE_CELLS = 3.0;  // surface test: this many cells to each side of a line
inline constexpr double SLIVER_SHARE = 5e-4;     // regions up to this share of the cells (at least MIN_CELLS) …
inline constexpr int SLIVER_REACH = 2;           // … with body on most sides within this many cells become body
inline constexpr int SLIVER_LENGTH = 30;         // … and at most this long (cells), away from the border
inline constexpr double GAP_CELLS = 12.0;        // a surface piece broken for at most this long goes on

// cells of `box`: labels[row * cols + col] = the number of the body there (1 … count), 0 = none; row 0 = the bottom
struct BodyMap {
    Box box;
    int rows = 0, cols = 0;
    std::vector<std::int32_t> labels;
    int count = 0;
    int bodyAt(cplx z) const;                    // 0 = none, or outside the box
    bool contains(cplx z) const { return bodyAt(z) > 0; }
};

// cells crossed by the polylines (data coordinates) as 8-connected chains (a 4-neighbour fill cannot pass them)
std::vector<std::uint8_t> drawBarriers(const std::vector<std::vector<cplx>> &lines, const Box &box, int rows, int cols);
// connected regions (4-neighbour) of the free cells: labels 1 … n (row by row, as 1.x kernel.label_regions), 0 others
int labelRegions(const std::vector<std::uint8_t> &free, int rows, int cols, std::vector<std::int32_t> &labels);

// the bodies in `box` on a grid of rows × cols cells; `lines` = the dividing streamlines (and the branches into the
// bodies) of the region; `hint`: a coarser map of the whole scene, asked for regions none of whose traced lines tell
// anything. nullopt: no free stream.
std::optional<BodyMap> bodyMap(const Scene &elements, const Box &box, int rows, int cols,
                               const std::vector<std::vector<cplx>> &lines, const BodyMap *hint = nullptr);
// a coarse map of the whole scene from its features (the hint): `cells` along the longer side
std::optional<BodyMap> sceneMap(const Scene &elements, const FlowFeatures &scene, int cells = 400);

struct SurfacePiece {
    int body = 0;
    std::vector<cplx> pts;                       // the body on its LEFT (counter-clockwise round the body)
};
// the parts of the lines with a body on one side and none on the other; a surface drawn twice is kept once; long first
std::vector<SurfacePiece> surfacePieces(const BodyMap &map, const std::vector<std::vector<cplx>> &lines);
// the bodies' edge as drawn (1.x body_layer._surface): the pieces with their ends joined to a stagnation point within
// `reach`, and short bridges between piece ends within `reach` of each other
std::vector<std::vector<cplx>> bodyOutline(const std::vector<SurfacePiece> &pieces,
                                           const std::vector<cplx> &stagnation, double reach);

}  // namespace flowy::physics
