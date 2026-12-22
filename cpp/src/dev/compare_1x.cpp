#include "dev/compare_1x.h"

#include "beaver/art.h"

#include <regex>

#include "model/json.h"
#include "model/scene_file.h"
#include "physics/bodies.h"
#include "physics/particles.h"
#include "physics/surface.h"
#include "physics/stagnation.h"
#include "physics/validation.h"
#include "plot/field_maps.h"
#include "theme/theme.h"
#include "plot/ticks.h"
#include "plot/view.h"
#include "plot/wall_geometry.h"
#include "verify/report.h"
#include "repo_dir.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace flowy::dev {

using namespace flowy::physics;
using json::Value;

namespace {

std::filesystem::path repoPath() {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t *>(FLOWY_REPO_DIR)));
}

bool readJson(const char *name, Value &out, std::string &error) {
    const auto path = repoPath() / "cpp" / "tests" / "golden" / name;
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        error = std::string("golden data not found: cpp/tests/golden/") + name;
        return false;
    }
    std::stringstream s;
    s << f.rdbuf();
    json::ParseError err;
    if (!json::parse(s.str(), out, err)) {
        error = std::string("golden data damaged: ") + name + " (" + err.msg + ")";
        return false;
    }
    return true;
}

const json::Array &arr(const Value &v, const char *key) {
    static const json::Array empty;
    const Value *x = v.find(key);
    return (x && x->kind == Value::Kind::Array) ? *x->array : empty;
}

cplx cplxOf(const Value &v) {
    return {(*v.array)[0].number, (*v.array)[1].number};
}

Element elementOf(const Value &v) {
    const TypeInfo *t = typeByKey(v.find("type")->text);
    Element e = Element::make(t->type);
    e.enabled = v.find("enabled")->b;
    for (const auto &p : t->params)
        e.set(p.key, v.find(p.key)->number);
    return e;
}

void fail(Comparison &c, const std::string &why) {
    ++c.failed;
    if (c.failures.size() < 8)
        c.failures.push_back(why);
}

std::string sci(double x) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.1e", x);
    return buf;
}

bool close(double a, double b, double tol) {
    return std::abs(a - b) <= tol || (std::isnan(a) && std::isnan(b));
}

bool samePoints(const std::vector<cplx> &mine, const json::Array &want, double tol) {
    if (mine.size() != want.size())
        return false;
    for (size_t k = 0; k < mine.size(); ++k)
        if (std::abs(mine[k] - cplxOf(want[k])) > tol)
            return false;
    return true;
}

bool sameSegment(const std::optional<plot::Segment> &mine, const Value &want, double tol) {
    if (want.kind == Value::Kind::Null)
        return !mine;
    return mine && std::abs(mine->first - cplxOf((*want.array)[0])) <= tol
           && std::abs(mine->second - cplxOf((*want.array)[1])) <= tol;
}

void compareView(const Value &view, Report &r) {
    Comparison ticks;
    ticks.what = "Axis ticks and numbers (154 ranges, pyqtgraph's rules)";
    for (const Value &c : arr(view, "ticks")) {
        const double lo = c.find("min")->number, hi = c.find("max")->number, size = c.find("size")->number;
        const auto mine = plot::tickValues(lo, hi, size);
        const auto &want = arr(c, "levels");
        const std::string name = "[" + std::to_string(lo) + ", " + std::to_string(hi) + "] over "
                                 + std::to_string(int(size)) + " px";
        ++ticks.checked;
        if (mine.size() != want.size()) {
            fail(ticks, name + ": " + std::to_string(mine.size()) + " tick levels, 1.x " + std::to_string(want.size()));
            continue;
        }
        for (size_t i = 0; i < mine.size(); ++i) {
            const double sp = want[i].find("spacing")->number;
            const auto &vals = arr(want[i], "values");
            const auto &strs = arr(want[i], "strings");
            ticks.checked += 1 + int(vals.size());
            if (!close(mine[i].spacing, sp, 1e-12 * sp))
                fail(ticks, name + ": spacing of level " + std::to_string(i));
            if (mine[i].values.size() != vals.size()) {
                fail(ticks, name + ": number of ticks in level " + std::to_string(i));
                continue;
            }
            const auto texts = plot::tickStrings(mine[i].values, mine[i].spacing);
            for (size_t k = 0; k < vals.size(); ++k)
                if (!close(mine[i].values[k], vals[k].number, 1e-9 * sp) || texts[k] != strs[k].text)
                    fail(ticks, name + ": tick \"" + texts[k] + "\" vs \"" + strs[k].text + "\"");
        }
    }
    r.parts.push_back(ticks);

    Comparison fits;
    fits.what = "Fit view and zoom limits (presets, random scenes)";
    for (const Value &c : arr(view, "fits")) {
        Scene scene;
        for (const Value &e : arr(c, "elements"))
            scene.push_back(elementOf(e));
        const plot::Rect f = plot::fitRange(scene);
        const auto [lo, hi] = plot::sceneZoomLimits(scene);
        const auto &want = arr(c, "fit");
        const auto &lim = arr(c, "limits");
        const double scale = std::max({std::abs(want[0].number), std::abs(want[1].number), std::abs(want[2].number),
                                       std::abs(want[3].number), 1.0});
        fits.checked += 6;
        const double got[4] = {f.x0, f.x1, f.y0, f.y1};
        for (int k = 0; k < 4; ++k)
            if (!close(got[k], want[size_t(k)].number, 1e-13 * scale))
                fail(fits, c.find("name")->text + ": Fit");
        if (!close(lo, lim[0].number, 1e-13 * lim[0].number) || !close(hi, lim[1].number, 1e-13 * lim[1].number))
            fail(fits, c.find("name")->text + ": zoom limits");
    }
    r.parts.push_back(fits);

    Comparison walls;
    walls.what = "Wall drawing: fluid region, visible wall pieces, sector shading and sides";
    for (const Value &c : arr(view, "walls")) {
        const std::string name = c.find("name")->text;
        std::vector<Element> ws, secs;
        for (const Value &e : arr(c, "elements")) {
            const Element el = elementOf(e);
            if (!el.enabled)
                continue;
            if (el.type == ElementType::Wall)
                ws.push_back(el);
            else if (el.type == ElementType::Sector)
                secs.push_back(el);
        }
        const auto &v = arr(c, "view");
        const plot::Rect rect{v[0].number, v[1].number, v[2].number, v[3].number};
        const double tol = 1e-9 * std::max({rect.width(), rect.height(), std::abs(rect.x0), std::abs(rect.y0), 1.0});
        ++walls.checked;
        if (!samePoints(ws.empty() ? std::vector<cplx>{} : plot::fluidPolygon(ws, rect), arr(c, "fluid"), tol))
            fail(walls, name + ": fluid polygon");
        const auto &segs = arr(c, "segments");
        for (size_t i = 0; i < ws.size() && i < segs.size(); ++i) {
            std::vector<Element> others;
            for (size_t j = 0; j < ws.size(); ++j)
                if (j != i)
                    others.push_back(ws[j]);
            ++walls.checked;
            if (!sameSegment(plot::visibleWallSegment(ws[i], others, rect), segs[i], tol))
                fail(walls, name + ": visible piece of wall " + std::to_string(i + 1));
        }
        const auto &shading = arr(c, "shading");
        const auto &sides = arr(c, "sides");
        for (size_t i = 0; i < secs.size() && i < shading.size(); ++i) {
            const plot::SectorShading sh = plot::sectorShading(secs[i], rect);
            const char *mode = sh.mode == plot::ShadeMode::Cut ? "cut" : sh.mode == plot::ShadeMode::Fill ? "fill" : "none";
            ++walls.checked;
            if (shading[i].find("mode")->text != mode || !samePoints(sh.polygon, arr(shading[i], "polygon"), tol))
                fail(walls, name + ": sector shading");
            const auto mine = plot::sectorSides(secs[i], rect);
            const auto &want = *sides[i].array;
            ++walls.checked;
            bool same = mine.size() == want.size();
            for (size_t k = 0; same && k < mine.size(); ++k)
                same = sameSegment(mine[k].first, *want[k].find("segment"), tol)
                       && std::abs(mine[k].second - cplxOf(*want[k].find("normal"))) <= 1e-12;
            if (!same)
                fail(walls, name + ": sector sides");
        }
        if (ws.size() != segs.size() || secs.size() != shading.size())
            fail(walls, name + ": number of walls / sectors");
    }
    r.parts.push_back(walls);
}

// V2-08: stagnation points, dividing streamlines, where the fluid comes from
double distanceToLine(cplx p, const std::vector<cplx> &line) {
    double best = INFINITY;
    for (size_t k = 0; k + 1 < line.size(); ++k) {
        const cplx a = line[k], d = line[k + 1] - a;
        const double len2 = std::norm(d);
        const double t = len2 > 0 ? std::clamp(((p - a) * std::conj(d)).real() / len2, 0.0, 1.0) : 0.0;
        best = std::min(best, std::abs(p - (a + t * d)));
    }
    if (line.size() == 1)
        best = std::abs(p - line[0]);
    return best;
}

physics::StagnationKind kindOf(const std::string &k) {
    return k == "wall" ? physics::StagnationKind::Wall : k == "vertex" ? physics::StagnationKind::Vertex
           : k == "body" ? physics::StagnationKind::Body : physics::StagnationKind::Flow;
}

void compareFeatures(const std::string &name, const Scene &scene, const physics::Box &region,
                     const physics::FlowFeatures &f, const Value &want, double scale, Comparison &pts,
                     Comparison &lines, double &worstPt, double &worstLine, int &merged) {
    // 1.x's points with its noise clouds merged as the C++ side merges them (a triple root in a walled corner)
    std::vector<physics::StagnationPoint> theirs;
    for (const Value &p : arr(want, "points"))
        theirs.push_back({cplxOf(*p.find("z")), kindOf(p.find("kind")->text)});
    const size_t before = theirs.size();
    std::vector<double> extent;
    const physics::ImageSystem sys = buildImageSystem(physics::activeElements(scene));
    theirs = physics::mergeNoiseClusters(sys, theirs, physics::zeroSpeed(scene, region), &extent);
    const bool cloud = theirs.size() != before;
    merged += int(before - theirs.size());
    ++pts.checked;
    bool same = f.points.size() == theirs.size();
    for (size_t k = 0; same && k < theirs.size(); ++k) {
        const double d = std::abs(f.points[k].z - theirs[k].z);
        worstPt = std::max(worstPt, (d - extent[k]) / scale);
        same = d <= 1e-5 * scale + 2.0 * extent[k] && f.points[k].kind == theirs[k].kind;
    }
    if (!same) {
        std::string got;
        for (const auto &p : f.points)
            got += " (" + sci(p.z.real()) + ", " + sci(p.z.imag()) + ") " + physics::stagnationKindName(p.kind);
        std::string exp;
        for (const auto &p : theirs)
            exp += " (" + sci(p.z.real()) + ", " + sci(p.z.imag()) + ") " + physics::stagnationKindName(p.kind);
        fail(pts, name + ":" + got + " | 1.x" + exp);
        return;
    }
    if (cloud)
        return;                      // (1.x traced lines from every point of the cloud: not comparable one by one)
    for (int inner = 0; inner < 2; ++inner) {
        const auto &mine = inner ? f.inner : f.dividing;
        const auto &owners = inner ? f.innerOwners : f.owners;
        const auto &wl = arr(want, inner ? "inner" : "dividing");
        const auto &wo = arr(want, inner ? "inner_owners" : "owners");
        ++lines.checked;
        if (mine.size() != wl.size()) {
            fail(lines, name + ": " + std::to_string(mine.size()) + (inner ? " inner" : "") + " dividing lines, 1.x "
                            + std::to_string(wl.size()));
            continue;
        }
        for (size_t i = 0; i < wl.size(); ++i) {
            ++lines.checked;
            if (owners[i] != int(wo[i].number)) {
                fail(lines, name + ": line " + std::to_string(i) + " belongs to another point");
                continue;
            }
            double d = 0;
            for (const Value &q : arr(wl[i], "pts"))
                d = std::max(d, distanceToLine(cplxOf(q), mine[i]));
            // (and the other way: the line's ends lie on 1.x's line, it is not much longer)
            std::vector<cplx> oldLine;
            for (const Value &q : arr(wl[i], "pts"))
                oldLine.push_back(cplxOf(q));
            d = std::max({d, distanceToLine(mine[i].front(), oldLine), distanceToLine(mine[i].back(), oldLine)});
            d /= scale;
            worstLine = std::max(worstLine, d);
            if (!(d <= 5e-3))
                fail(lines, name + ": line " + std::to_string(i) + " off by " + sci(d) + " of the view");
        }
    }
}

void compareStagnation(const Value &data, Report &r) {
    Comparison pts, lines, origins;
    pts.what = "Stagnation points: positions and kinds (presets, random scenes, 3 views each)";
    lines.what = "Dividing streamlines (and the branches into bodies)";
    origins.what = "Where the fluid comes from (trace_origin) and the open sources / doublets";
    double worstPt = 0, worstLine = 0;
    int merged = 0;
    auto sceneOf = [](const Value &c) {
        Scene scene;
        for (const Value &e : arr(c, "elements"))
            scene.push_back(elementOf(e));
        return scene;
    };
    auto boxOf = [](const Value &c, const char *key) {
        const auto &b = arr(c, key);
        return physics::Box{b[0].number, b[1].number, b[2].number, b[3].number};
    };
    for (const Value &c : arr(data, "cases")) {
        const double scale = c.find("scale")->number;
        const Scene scene = sceneOf(c);
        const physics::FlowFeatures f = physics::flowFeatures(scene, boxOf(c, "region"), true, scale);
        compareFeatures(c.find("name")->text, scene, boxOf(c, "region"), f, c, scale, pts, lines, worstPt, worstLine,
                        merged);
    }
    for (const Value &c : arr(data, "context")) {
        const Scene scene = sceneOf(c);
        const physics::Box box = boxOf(c, "box");
        const physics::FlowFeatures ctx = physics::flowFeatures(scene, box, true, box.size());
        const double scale = c.find("scale")->number;
        const physics::FlowFeatures f = physics::featuresWithContext(scene, boxOf(c, "region"), scale, ctx);
        compareFeatures(c.find("name")->text + " (zoomed, with the scene's features)", scene, boxOf(c, "region"), f,
                        c, scale, pts, lines, worstPt, worstLine, merged);
    }
    for (const Value &c : arr(data, "origins")) {
        const Scene scene = physics::activeElements(sceneOf(c));
        const physics::ImageSystem sys = buildImageSystem(scene);
        std::vector<cplx> z;
        for (const Value &v : arr(c, "z"))
            z.push_back(cplxOf(v));
        const auto kinds = physics::traceOrigin(scene, sys, z, boxOf(c, "region"));
        const auto &want = arr(c, "kinds");
        for (size_t k = 0; k < z.size(); ++k) {
            ++origins.checked;
            if (int(kinds[k]) != int(want[k].number))
                fail(origins, c.find("name")->text + ": point " + std::to_string(k) + " " + std::to_string(int(kinds[k]))
                                  + ", 1.x " + std::to_string(int(want[k].number)));
        }
        const std::set<int> open = physics::openElements(scene, sys);
        std::set<int> wantOpen;
        for (const Value &v : arr(c, "open"))
            wantOpen.insert(int(v.number));
        ++origins.checked;
        if (open != wantOpen)
            fail(origins, c.find("name")->text + ": other open elements");
    }
    pts.note = "largest difference " + sci(worstPt) + " of the view; " + std::to_string(merged)
               + " of 1.x's points were rounding-noise copies of a corner's triple root (merged)";
    lines.note = "largest distance " + sci(worstLine) + " of the view";
    r.parts.push_back(pts);
    r.parts.push_back(lines);
    r.parts.push_back(origins);
}

// V2-10: the Solid bodies (1.x bodies.py: body_map as the layer calls it, surface_pieces). The C++ side works out its
// own dividing streamlines (V2-08: the same to ~1e-11 of the view); a region's sample cells are spread evenly instead
// of 1.x's random ones — so a cell may differ only where a line passes between two cells' centres within that error
// or a region's lines disagree: allowed BODY_CELLS_DIFFER of the cells
constexpr double BODY_CELLS_DIFFER = 0.002;
void compareBodies(const Value &data, Report &r) {
    Comparison maps, surfaces;
    maps.what = "Solid bodies: the body cells of the view (presets and random scenes with a free stream, 3 views)";
    surfaces.what = "Solid bodies: the surface pieces (count, bodies, lengths)";
    double worstShare = 0.0, worstLength = 0.0;
    for (const Value &c : arr(data, "cases")) {
        Scene scene;
        for (const Value &e : arr(c, "elements"))
            scene.push_back(elementOf(e));
        auto boxOf = [&](const char *key) {
            const auto &b = arr(c, key);
            return physics::Box{b[0].number, b[1].number, b[2].number, b[3].number};
        };
        const std::string name = c.find("name")->text;
        const physics::Box view = boxOf("view"), region = boxOf("region");
        const double scale = c.find("scale")->number;
        const int rows = int(c.find("rows")->number), cols = int(c.find("cols")->number);
        std::optional<physics::FlowFeatures> ctx;
        const Value *cb = c.find("context");
        if (cb && cb->kind == json::Value::Kind::Array) {
            const physics::Box box = boxOf("context");
            ctx = physics::flowFeatures(scene, box, true, box.size());
        }
        const physics::FlowFeatures f = physics::featuresWithContext(scene, region, scale, ctx);
        std::optional<physics::BodyMap> hint;
        if (ctx && !ctx->dividing.empty())
            hint = physics::sceneMap(scene, *ctx);
        std::vector<std::vector<cplx>> lines = f.dividing;
        lines.insert(lines.end(), f.inner.begin(), f.inner.end());
        const auto map = physics::bodyMap(scene, view, rows, cols, lines, hint ? &*hint : nullptr);
        ++maps.checked;
        const Value *none = c.find("none");
        if (none) {
            if (map)
                fail(maps, name + ": a map, 1.x has none (no free stream)");
            continue;
        }
        if (!map) {
            fail(maps, name + ": no map");
            continue;
        }
        // the mask from the run lengths (starting with 0s)
        std::vector<std::uint8_t> want;
        int v = 0;
        for (const Value &n : arr(c, "mask")) {
            want.insert(want.end(), size_t(n.number), std::uint8_t(v));
            v = 1 - v;
        }
        long differ = 0;
        for (size_t k = 0; k < want.size() && k < map->labels.size(); ++k)
            differ += (map->labels[k] > 0) != (want[k] != 0) ? 1 : 0;
        const double share = double(differ) / double(rows * cols);
        worstShare = std::max(worstShare, share);
        if (want.size() != map->labels.size() || share > BODY_CELLS_DIFFER)
            fail(maps, name + ": " + std::to_string(differ) + " of " + std::to_string(rows * cols) + " cells differ");
        if (map->count != int(c.find("count")->number))
            fail(maps, name + ": " + std::to_string(map->count) + " bodies, 1.x " + std::to_string(int(c.find("count")->number)));
        // the surfaces: as many pieces, of the same bodies, as long (to 2 cells)
        const auto pieces = physics::surfacePieces(*map, f.dividing);
        const auto &wantPieces = arr(c, "pieces");
        ++surfaces.checked;
        if (pieces.size() != wantPieces.size()) {
            fail(surfaces, name + ": " + std::to_string(pieces.size()) + " surface pieces, 1.x "
                               + std::to_string(wantPieces.size()));
            continue;
        }
        const double cell = std::max(view.width() / cols, view.height() / rows);
        for (size_t k = 0; k < pieces.size(); ++k) {
            double L = 0;
            for (size_t i = 1; i < pieces[k].pts.size(); ++i)
                L += std::abs(pieces[k].pts[i] - pieces[k].pts[i - 1]);
            const double wantL = wantPieces[k].find("length")->number;
            worstLength = std::max(worstLength, std::abs(L - wantL) / cell);
            if (pieces[k].body != int(wantPieces[k].find("body")->number) || std::abs(L - wantL) > 2.0 * cell)
                fail(surfaces, name + ": piece " + std::to_string(k) + " body " + std::to_string(pieces[k].body)
                                   + " length " + sci(L) + ", 1.x " + sci(wantL));
        }
    }
    maps.note = "most cells differing in a view: " + sci(100.0 * worstShare) + " %";
    surfaces.note = "largest length difference " + sci(worstLength) + " cells";
    r.parts.push_back(maps);
    r.parts.push_back(surfaces);
}

// V2-11: the body and wall surfaces (1.x surface.py), the particles' rules (particles.py, kernel.advect_particles)
void compareSurface(const Value &data, Report &r) {
    Comparison bodies, walls, parts;
    bodies.what = "Body surfaces: the outline (as a curve), Cp range, force, Kutta–Joukowski, where θ = 0 is";
    walls.what = "Wall surfaces over the Fit view: wet parts, points, velocity";
    parts.what = "Particles: typical speed, time scale, travel times, one RK2 step";
    double worstBody = 0, worstWall = 0, worstPart = 0;
    auto sceneOf = [](const Value &c) {
        Scene scene;
        for (const Value &e : arr(c, "elements"))
            scene.push_back(elementOf(e));
        return scene;
    };
    auto num = [](const Value &v) { return v.kind == json::Value::Kind::Null ? NAN : v.number; };
    auto cnum = [&](const Value &v) {
        const auto &a = *v.array;
        return cplx(num(a[0]), num(a[1]));
    };
    // |a − b| ≤ tol × scale; not finite only against not finite (1.x: NaN where C++ has ±inf, at a corner's vertex)
    auto near = [](double a, double b, double tol, double scale, double &worst) {
        if (!std::isfinite(a) || !std::isfinite(b))
            return !std::isfinite(a) && !std::isfinite(b);
        const double d = std::abs(a - b) / std::max(scale, 1e-300);
        worst = std::max(worst, d);
        return d <= tol;
    };
    for (const Value &c : arr(data, "bodies")) {
        const Scene scene = sceneOf(c);
        const std::string name = c.find("name")->text;
        const auto got = physics::bodySurfaces(scene);
        const auto &want = arr(c, "surfaces");
        const Value *vr = c.find("vref");
        const std::optional<double> vref = vr && vr->isNumber() ? std::optional<double>(vr->number) : std::nullopt;
        const double alpha = c.find("alpha")->number;
        ++bodies.checked;
        if (got.size() != want.size()) {
            fail(bodies, name + ": " + std::to_string(got.size()) + " surfaces, 1.x " + std::to_string(want.size()));
            continue;
        }
        for (size_t k = 0; k < got.size(); ++k) {
            const physics::Surface &s = got[k];
            const Value &w = want[k];
            ++bodies.checked;
            // 1.x picks where a closed outline starts between two pieces of the same length (a symmetric body, to
            // the last digit): compared as curves — every point of ours on 1.x's outline, the same length, centre,
            // force — and the facts exactly
            const double L = w.find("length")->number;
            std::vector<cplx> line;
            for (const Value &p : arr(w, "pts"))
                line.push_back(cnum(p));
            if (s.closed && !line.empty())
                line.push_back(line.front());
            bool ok = s.name == w.find("name")->text && s.closed == w.find("closed")->b && s.alone == w.find("alone")->b
                      && s.note == w.find("note")->text && int(s.inside.size()) == int(w.find("inside")->number)
                      && std::abs(int(s.z.size()) - int(w.find("n")->number)) <= 2;
            ok = ok && near(s.s.back(), L, 1e-4, L, worstBody) && near(s.gamma, w.find("gamma")->number, 1e-12, 1.0, worstBody);
            const cplx ctr = cnum(*w.find("center"));
            ok = ok && near(s.center.real(), ctr.real(), 1e-4, L, worstBody) && near(s.center.imag(), ctr.imag(), 1e-4, L, worstBody);
            // (1.x's curve between its points: the circle through the nearest three — round a stagnation point the
            // outline turns fast, and straight chords would be farther from it than any real difference)
            std::vector<cplx> stag;
            for (const Value &p : arr(c, "stag"))
                stag.push_back(cnum(p));
            const double reach = c.find("reach")->number;
            for (size_t i = 0; ok && i < s.z.size(); i += 3) {
                // (next to a stagnation point the two copies of a surface — traced from either end — differ by the
                // first chord from the point; which copy is kept is a tie to the last digit in 1.x)
                bool atPoint = false;
                for (const cplx &p : stag)
                    atPoint |= std::abs(s.z[i] - p) < reach;
                if (atPoint)
                    continue;
                size_t m = 0;
                for (size_t q = 1; q < line.size(); ++q)
                    if (std::abs(line[q] - s.z[i]) < std::abs(line[m] - s.z[i]))
                        m = q;
                double best = std::abs(line[m] - s.z[i]);
                if (m > 0 && m + 1 < line.size()) {
                    const cplx p0 = line[m - 1], p1 = line[m], p2 = line[m + 1];
                    const double den = 2.0 * ((p1 - p0) * std::conj(p2 - p0)).imag();
                    if (std::abs(den) > 1e-300) {
                        const cplx centre =
                            p0 + cplx(0, 1) * (std::norm(p1 - p0) * (p2 - p0) - std::norm(p2 - p0) * (p1 - p0)) / den;
                        best = std::min(best, std::abs(std::abs(s.z[i] - centre) - std::abs(p1 - centre)));
                    }
                }
                for (size_t q : {m == 0 ? m : m - 1, m}) {             // (and the chords beside it)
                    if (q + 1 >= line.size())
                        continue;
                    const cplx a = line[q], d = line[q + 1] - a;
                    const double L2 = std::norm(d);
                    const double t = L2 > 0 ? std::clamp(((s.z[i] - a) * std::conj(d)).real() / L2, 0.0, 1.0) : 0.0;
                    best = std::min(best, std::abs(s.z[i] - (a + t * d)));
                }
                ok = near(best, 0.0, 2e-4, L, worstBody);
            }
            if (const Value *wc = w.find("cp_range")) {
                const auto cp = s.cp(vref);
                double lo = INFINITY, hi = -INFINITY;
                for (double v : cp)
                    if (!std::isnan(v)) {
                        lo = std::min(lo, v);
                        hi = std::max(hi, v);
                    }
                ok = ok && near(lo, num((*wc->array)[0]), 1e-3, 1.0 + std::abs(lo), worstBody)
                     && near(hi, num((*wc->array)[1]), 1e-3, 1.0 + std::abs(hi), worstBody);
            }
            ok = ok && physics::cylinderCp(scene, s).has_value() == w.find("cylinder")->b;
            if (const Value *wf = w.find("force")) {
                const auto f = physics::pressureForce(s, scene, vref);
                const auto &a = *wf->array;
                const double scale = 0.5 * (vref ? *vref * *vref : 1.0) * L;      // (½ V² × the size: a force's scale)
                ok = ok && f && near(f->fx, num(a[0]), 1e-4, scale, worstBody) && near(f->fy, num(a[1]), 1e-4, scale, worstBody);
                auto opt = [&](const std::optional<double> &x, const Value &v) {
                    if (v.kind == json::Value::Kind::Null)
                        return !x.has_value();
                    return x.has_value() && near(*x, v.number, 1e-4, scale, worstBody);
                };
                ok = ok && f && opt(f->lift, a[2]) && opt(f->drag, a[3]) && opt(f->kjLift, a[4]);
            } else if (physics::pressureForce(s, scene, vref)) {
                ok = false;
            }
            if (const Value *t0 = w.find("theta0")) {
                const physics::Surface rot = physics::rotateToTheta0(s, alpha);
                const cplx z0 = cnum(*t0);
                ok = ok && near(std::abs(rot.z[0] - z0), 0.0, 2.0 / double(s.z.size()), L, worstBody);
            }
            if (!ok)
                fail(bodies, name + ": " + s.name + " differs");
        }
    }
    for (const Value &c : arr(data, "walls")) {
        const Scene scene = sceneOf(c);
        const std::string name = c.find("name")->text;
        const auto &vb = arr(c, "view");
        const physics::Box view{vb[0].number, vb[1].number, vb[2].number, vb[3].number};
        const auto got = physics::wallSurfaces(scene, view);
        const auto &want = arr(c, "surfaces");
        ++walls.checked;
        if (got.size() != want.size()) {
            fail(walls, name + ": " + std::to_string(got.size()) + " wall surfaces, 1.x " + std::to_string(want.size()));
            continue;
        }
        const double L = view.size();
        for (size_t k = 0; k < got.size(); ++k) {
            const physics::Surface &s = got[k];
            const Value &w = want[k];
            ++walls.checked;
            const auto &sr = arr(w, "s");
            bool ok = s.name == w.find("name")->text && int(s.z.size()) == int(w.find("n")->number)
                      && near(s.s.front(), sr[0].number, 1e-12, L, worstWall) && near(s.s.back(), sr[1].number, 1e-12, L, worstWall);
            double vs = 0;
            for (const cplx &v : s.vel)
                if (std::isfinite(std::abs(v)))
                    vs = std::max(vs, std::abs(v));
            const auto &idx = arr(w, "idx");
            for (size_t i = 0; ok && i < idx.size(); ++i) {
                const size_t j = size_t(idx[i].number);
                const cplx z = cnum(arr(w, "z")[i]), v = cnum(arr(w, "vel")[i]);
                ok = near(s.z[j].real(), z.real(), 1e-12, L, worstWall) && near(s.z[j].imag(), z.imag(), 1e-12, L, worstWall)
                     && near(s.vel[j].real(), v.real(), 1e-9, vs, worstWall) && near(s.vel[j].imag(), v.imag(), 1e-9, vs, worstWall);
            }
            if (!ok)
                fail(walls, name + ": " + s.name + " differs");
        }
    }
    for (const Value &c : arr(data, "particles")) {
        const Scene scene = sceneOf(c);
        const physics::Scene act = physics::activeElements(scene);
        const std::string name = c.find("name")->text;
        const auto &bb = arr(c, "box");
        const physics::Box box{bb[0].number, bb[1].number, bb[2].number, bb[3].number};
        const physics::ImageSystem sys = buildImageSystem(act);
        const double vTyp = physics::typicalSpeed(act, sys, box);
        ++parts.checked;
        const double wantTyp = c.find("v_typ")->number;
        if (!near(vTyp, wantTyp, 1e-12, std::abs(wantTyp) + 1e-300, worstPart)
            || !near(physics::timeScale(box, vTyp, 1.7), c.find("time_scale")->number, 1e-12,
                     std::abs(c.find("time_scale")->number) + 1e-300, worstPart))
            fail(parts, name + ": typical speed " + sci(vTyp) + ", 1.x " + sci(wantTyp));
        const auto &tops = arr(c, "nice_top");
        const double ins[5] = {wantTyp, 0.0, 3.2e-4, 7.77, 251.0};
        for (int i = 0; i < 5; ++i)
            if (physics::niceTop(ins[i]) != tops[size_t(i)].number)
                fail(parts, name + ": nice_top");
        if (const Value *tr = c.find("travel")) {
            ++parts.checked;
            std::vector<std::vector<cplx>> lines;
            for (const Value &ln : arr(c, "lines")) {
                lines.emplace_back();
                for (const Value &p : *ln.array)
                    lines.back().push_back(cnum(p));
            }
            const auto t = physics::travelTimes(lines, scene, tr->find("step")->number, tr->find("floor")->number);
            bool ok = int(t.a.size()) == int(tr->find("count")->number);
            const auto &idx = arr(*tr, "idx");
            for (size_t i = 0; ok && i < idx.size(); ++i) {
                const size_t j = size_t(idx[i].number);
                const double tau = num(arr(*tr, "tau")[i]), sp = num(arr(*tr, "speed")[i]);
                const cplx a = cnum(arr(*tr, "a")[i]);
                ok = near(t.tau[j], tau, 1e-9, std::abs(tau) + 1e-12, worstPart) && near(t.speed[j], sp, 1e-9, std::abs(sp) + 1e-12, worstPart)
                     && near(t.a[j].real(), a.real(), 1e-12, box.size(), worstPart) && near(t.a[j].imag(), a.imag(), 1e-12, box.size(), worstPart);
            }
            if (!ok)
                fail(parts, name + ": travel times differ");
        }
        if (const Value *ad = c.find("advect")) {
            const physics::ParticleWorld world = physics::particleWorld(scene);
            const double dt = ad->find("dt")->number, width = box.x1 - box.x0;
            const auto &start = arr(*ad, "start"), &end = arr(*ad, "end"), &fresh = arr(*ad, "fresh"),
                       &spd = arr(*ad, "speed"), &age = arr(*ad, "age");
            for (size_t i = 0; i < start.size(); ++i) {
                ++parts.checked;
                cplx z = cnum(start[i]);
                double sp = 0;
                const bool moved = physics::advectParticle(world, z, sp, dt, width / physics::STEPS_ACROSS,
                                                           physics::MAX_SUBSTEPS, width / physics::GUARD_ACROSS, box)
                                   && age[i].number + 0.02 <= physics::LIFETIME_S;
                if (moved == fresh[i].b) {
                    fail(parts, name + ": particle " + std::to_string(i) + (moved ? " moved, 1.x restarted it" : " restarted"));
                    continue;
                }
                if (moved) {
                    const cplx e = cnum(end[i]);
                    if (!near(z.real(), e.real(), 1e-11, width, worstPart) || !near(z.imag(), e.imag(), 1e-11, width, worstPart)
                        || !near(sp, spd[i].number, 1e-9, std::abs(spd[i].number) + 1e-300, worstPart))
                        fail(parts, name + ": particle " + std::to_string(i) + " at another place");
                }
            }
        }
    }
    bodies.note = "largest difference " + sci(worstBody) + " (of the surface's length / ½V²L for forces)";
    walls.note = "largest difference " + sci(worstWall);
    parts.note = "largest difference " + sci(worstPart);
    r.parts.push_back(bodies);
    r.parts.push_back(walls);
    r.parts.push_back(parts);
}

// V2-12: the verification report's rows (1.x app/cli/report.py check_jobs). The analytic formulas: the same numbers
// (to round-off). The program's checks: the same cases, analytic values and verdicts; their numbers may differ within
// the tolerance (the traced surfaces' points); the rows about the drawn streamlines measure 2.0's per-pixel lines
// (1.x: RK4) and those reworded (ψ against the line's value, the drawing's numbers after save → reopen) are compared
// by their verdict only.
void compareVerification(const Value &data, Report &r) {
    Comparison c;
    c.what = "Verification report: every row (108 in 1.x), cases, analytic values, verdicts";
    std::vector<physics::Check> got;
    for (const verify::Job &job : verify::checkJobs(verify::assignmentScenes()))
        for (physics::Check &k : job.second())
            got.push_back(std::move(k));
    const auto &want = arr(data, "rows");
    if (got.size() != want.size())
        fail(c, std::to_string(got.size()) + " rows, 1.x " + std::to_string(want.size()));
    double worst = 0.0;
    auto reworded = [](const std::string &q) {
        return (q.rfind("saved → reopened: the ", 0) == 0 && q.find(" streamlines") != std::string::npos)
               || q.rfind("ψ along each drawn line", 0) == 0 || q.rfind("drawn streamlines on ψ", 0) == 0;
    };
    for (size_t i = 0; i < std::min(got.size(), want.size()); ++i) {
        ++c.checked;
        const physics::Check &g = got[i];
        const Value &w = want[i];
        const std::string what = g.caseName + ": " + g.quantity;
        const double wa = w.find("analytic")->number;
        const Value *wn = w.find("numerical");
        const double wnum = wn->kind == json::Value::Kind::Null ? NAN : wn->number;
        if (g.section != w.find("section")->text || g.caseName != w.find("case")->text) {
            fail(c, "row " + std::to_string(i) + ": " + g.caseName + ", 1.x " + w.find("case")->text);
            continue;
        }
        if (std::abs(g.analytic - wa) > 1e-12 * std::max(1.0, std::abs(wa))) {
            fail(c, what + ": analytic " + sci(g.analytic) + ", 1.x " + sci(wa));
            continue;
        }
        if (g.ok() != w.find("ok")->b) {
            fail(c, what + (g.ok() ? ": OK, 1.x FAIL" : ": FAIL, 1.x OK"));
            continue;
        }
        if (g.quantity != w.find("quantity")->text && !reworded(w.find("quantity")->text)) {
            fail(c, what + ": 1.x asks \"" + w.find("quantity")->text + "\"");
            continue;
        }
        if (g.section == verify::ANALYTIC) {             // exact up to round-off: the same numbers
            const double d = std::abs(g.numerical - wnum);
            worst = std::max(worst, d);
            if (!(d <= 1e-12))
                fail(c, what + ": " + sci(g.numerical) + ", 1.x " + sci(wnum));
        }
    }
    c.note = "analytic formulas: largest difference " + sci(worst);
    r.parts.push_back(c);
}

// two messages the same but for round-off in their numbers (the doublet warning's flow angle near 0° is
// round-off itself: 1.x says "α = 1.157e-09°", 2.0 "α = 3.182e-09°"): the text between the numbers exactly, the
// numbers within 1e-6 (+ 1e-6 relative)
bool sameMessage(const std::string &a, const std::string &b, bool anyNumbers = false) {
    static const std::regex num(R"(-?\d+(\.\d+)?(e[+-]?\d+)?)");
    auto split = [](const std::string &s, std::vector<std::string> &text, std::vector<double> &nums) {
        size_t at = 0;
        for (auto it = std::sregex_iterator(s.begin(), s.end(), num); it != std::sregex_iterator(); ++it) {
            text.push_back(s.substr(at, size_t(it->position()) - at));
            nums.push_back(std::stod(it->str()));
            at = size_t(it->position() + it->length());
        }
        text.push_back(s.substr(at));
    };
    if (a == b)
        return true;
    std::vector<std::string> ta, tb;
    std::vector<double> na, nb;
    split(a, ta, na);
    split(b, tb, nb);
    if (ta != tb || na.size() != nb.size())
        return false;
    if (anyNumbers)
        return true;
    for (size_t i = 0; i < na.size(); ++i)
        if (std::abs(na[i] - nb[i]) > 1e-6 * (1.0 + std::abs(nb[i])))
            return false;
    return true;
}

// V2-21: the beaver's pixel art (1.x app/beaver/art.py) — every pixel of poses × rotations × sizes × mirrored
void compareBeaverArt(const Value &data, Report &r) {
    Comparison c;
    c.what = "The beaver's pixel art (poses, rotations, sizes, mirrored)";
    using namespace flowy::beaver;
    auto mood = [](const std::string &m) {
        return m == "closed" ? Mood::Closed : m == "happy" ? Mood::Happy : m == "worried" ? Mood::Worried
               : m == "dizzy" ? Mood::Dizzy : Mood::Open;
    };
    int pixels = 0;
    for (const Value &f : arr(data, "frames")) {
        const std::string k = f.find("kind")->text;
        const Kind kind = k == "front" ? Kind::Front : k == "side" ? Kind::Side : k == "swim" ? Kind::Swim : Kind::Perch;
        const Value &pv = *f.find("pose");
        Pose pose;
        if (const Value *v = pv.find("mood"))
            pose.mood = mood(v->text);
        if (const Value *v = pv.find("f"))
            pose.f = int(v->number);
        if (const Value *v = pv.find("arm"))
            pose.armUp = v->text == "up";
        if (const Value *v = pv.find("tap"))
            pose.tap = v->b;
        if (const Value *v = pv.find("step"))
            pose.step = int(v->number);
        if (const Value *v = pv.find("phase"))
            pose.phase = int(v->number);
        const std::string got = rasterize(kind, pose, roundRotation(f.find("rot")->number),
                                          roundShrink(f.find("shrink")->number), f.find("flip")->b);
        std::string want;
        for (const Value &row : arr(f, "pixels"))
            want += row.text;
        ++c.checked;
        int differ = 0;
        for (size_t i = 0; i < std::min(got.size(), want.size()); ++i)
            differ += got[i] != want[i] ? 1 : 0;
        pixels += int(want.size());
        if (got.size() != want.size() || differ)
            fail(c, k + " frame " + std::to_string(c.checked) + ": " + std::to_string(differ) + " pixels differ");
    }
    c.note = std::to_string(pixels) + " pixels";
    r.parts.push_back(c);
}

// V2-07: the colour maps' bands (1.x contours.py) — nice_step, speed_bands, cp_bands with both themes' colours
void compareMaps(const Value &data, Report &r) {
    Comparison c;
    c.what = "Colour maps: band edges and colours (|V|, Cp)";
    double worst = 0.0;
    for (const Value &st : arr(data, "steps")) {
        const double got = plot::niceStep(st.find("span")->number, int(st.find("count")->number));
        const double want = st.find("step")->number;
        ++c.checked;
        const double d = std::abs(got - want) / std::max(std::abs(want), 1e-300);
        worst = std::max(worst, d);
        if (!(d <= 1e-12))
            fail(c, "nice_step(" + sci(st.find("span")->number) + ") = " + sci(got) + ", 1.x " + sci(want));
    }
    auto number = [](const Value &v) -> double {
        if (v.kind == Value::Kind::String)
            return v.text == "inf" ? double(INFINITY) : v.text == "-inf" ? -double(INFINITY) : double(NAN);
        return v.number;
    };
    for (const Value &cs : arr(data, "cases")) {
        const std::string theme = cs.find("theme")->text;
        std::vector<double> speed;
        for (const Value &v : arr(cs, "speed"))
            speed.push_back(number(v));
        const double vref = cs.find("vref")->number;
        std::vector<double> cp;
        for (double sp : speed)
            cp.push_back(1.0 - (sp / vref) * (sp / vref));
        // the colours from the C++ theme (generated from 1.x's app/theme.py: "map_speed.0" …)
        const Theme &th = theme == "dark" ? Theme::dark() : Theme::light();
        auto stop = [&](const char *key, int i) {
            const QColor q = th.color(QStringLiteral("%1.%2").arg(QLatin1String(key)).arg(i));
            return plot::Rgb{q.red(), q.green(), q.blue()};
        };
        std::vector<plot::Rgb> speedStops;
        for (int i = 0; i < 5; ++i)
            speedStops.push_back(stop("map_speed", i));
        const std::array<plot::Rgb, 3> cpColours{stop("map_cp", 0), stop("map_cp", 1), stop("map_cp", 2)};
        for (int kind = 0; kind < 2; ++kind) {
            const plot::Bands b = kind == 0 ? plot::speedBands(speed, speedStops) : plot::cpBands(cp, cpColours);
            const auto &we = arr(cs, kind == 0 ? "speed_edges" : "cp_edges");
            const auto &wc = arr(cs, kind == 0 ? "speed_colors" : "cp_colors");
            ++c.checked;
            bool same = b.edges.size() == we.size() && b.colours.size() == wc.size();
            for (size_t k = 0; same && k < we.size(); ++k) {
                const double d = std::abs(b.edges[k] - we[k].number) / std::max(1.0, std::abs(we[k].number));
                worst = std::max(worst, d);
                same = d <= 1e-12;
            }
            for (size_t k = 0; same && k < wc.size(); ++k)
                for (size_t i = 0; i < 3; ++i)
                    same = same && b.colours[k][i] == int((*wc[k].array)[i].number);
            if (!same)
                fail(c, theme + (kind == 0 ? " |V|" : " Cp") + " bands of " + std::to_string(speed.size()) + " values: "
                            + std::to_string(b.edges.size()) + " edges, 1.x " + std::to_string(we.size()));
        }
    }
    c.note = "largest difference " + sci(worst);
    r.parts.push_back(c);
}

void compareImages(const Value &data, Report &r) {
    Comparison sys;
    sys.what = "Wall images: the image system (terms, closed, rows, messages)";
    Comparison vals;
    vals.what = "Wall images: velocity w and potential F at fluid points (80 scenes)";
    double worst = 0.0;
    for (const Value &c : arr(data, "cases")) {
        const std::string name = c.find("name")->text;
        Scene scene;
        for (const Value &e : arr(c, "elements"))
            scene.push_back(elementOf(e));
        const ImageSystem s = buildImageSystem(scene);
        const Value &want = *c.find("system");
        ++sys.checked;
        bool same = int(s.flows.size()) == int(want.find("flows")->number) && s.nImages == int(want.find("images")->number)
                    && s.closed == want.find("closed")->b && s.periodic == want.find("periodic")->b
                    && s.issues.size() == arr(want, "issues").size();
        for (size_t k = 0; same && k < s.issues.size(); ++k)
            same = s.issues[k].message == arr(want, "issues")[k].find("message")->text
                   && severityName(s.issues[k].severity) == arr(want, "issues")[k].find("severity")->text;
        if (!same)
            fail(sys, name + ": " + std::to_string(s.flows.size()) + " terms, " + std::to_string(s.nImages)
                          + " images" + (s.issues.empty() ? std::string() : ", \"" + s.issues[0].message + "\""));
        const auto &pts = arr(c, "points");
        for (size_t k = 0; k < pts.size(); ++k) {
            const cplx z = cplxOf(pts[k]);
            const double tw = arr(c, "w_terms")[k].number + 1e-300, tf = arr(c, "F_terms")[k].number + 1e-300;
            const double dw = std::abs(complexVelocity(s, z) - cplxOf(arr(c, "w")[k])) / tw;
            const double df = std::abs(complexPotential(s, z) - cplxOf(arr(c, "F")[k])) / tf;
            worst = std::max({worst, dw, df});
            vals.checked += 2;
            if (!(dw <= 1e-11))
                fail(vals, name + ": w at point " + std::to_string(k) + " differs by " + sci(dw));
            if (!(df <= 1e-11))
                fail(vals, name + ": F at point " + std::to_string(k) + " differs by " + sci(df));
        }
    }
    vals.note = "largest difference " + sci(worst) + " of the terms' size";
    r.parts.push_back(sys);
    r.parts.push_back(vals);
}

}  // namespace

std::string repoDir() {
    return FLOWY_REPO_DIR;
}

bool Report::ok() const {
    if (!error.empty() || parts.empty())
        return false;
    for (const auto &p : parts)
        if (!p.ok())
            return false;
    return true;
}

std::string Report::text() const {
    if (!error.empty())
        return error;
    std::string out;
    for (const auto &p : parts) {
        out += (p.ok() ? "OK    " : "FAIL  ") + p.what + ": " + std::to_string(p.checked - p.failed) + " / "
               + std::to_string(p.checked) + (p.note.empty() ? "" : "  (" + p.note + ")") + "\n";
        for (const auto &f : p.failures)
            out += "        " + f + "\n";
    }
    return out;
}

std::string Report::oneLine() const {
    if (!error.empty())
        return error;
    int checked = 0, failed = 0;
    for (const auto &p : parts) {
        checked += p.checked;
        failed += p.failed;
    }
    return failed == 0 ? std::to_string(checked) + " results compared: all match 1.x"
                       : std::to_string(failed) + " of " + std::to_string(checked) + " results DIFFER from 1.x";
}

Report compareWith1x() {
    Report r;
    Value phys, files;
    if (!readJson("v203_physics.json", phys, r.error) || !readJson("v203_files.json", files, r.error))
        return r;

    // ---- velocity / potential / fluid region / |V∞| / singular points / summaries
    Comparison fields;
    fields.what = "Velocity w and potential F at sample points (71 scenes)";
    Comparison extras;
    extras.what = "Fluid region, |V∞|, singular points, element summaries";
    double worst = 0.0;
    for (const Value &c : arr(phys, "fields")) {
        const std::string name = c.find("name")->text;
        Scene scene;
        for (const Value &e : arr(c, "elements"))
            scene.push_back(elementOf(e));
        const auto &pts = arr(c, "points");
        for (size_t k = 0; k < pts.size(); ++k) {
            const cplx z = cplxOf(pts[k]);
            const double tw = arr(c, "w_terms")[k].number + 1e-300, tf = arr(c, "F_terms")[k].number + 1e-300;
            const double dw = std::abs(complexVelocity(scene, z) - cplxOf(arr(c, "w")[k])) / tw;
            const double df = std::abs(complexPotential(scene, z) - cplxOf(arr(c, "F")[k])) / tf;
            worst = std::max({worst, dw, df});
            fields.checked += 2;
            if (dw > 1e-12)
                fail(fields, name + ": w at point " + std::to_string(k) + " differs by " + sci(dw));
            if (df > 1e-12)
                fail(fields, name + ": F at point " + std::to_string(k) + " differs by " + sci(df));
            ++extras.checked;
            if (inFluid(scene, z) != arr(c, "fluid")[k].b)
                fail(extras, name + ": fluid region at point " + std::to_string(k));
        }
        const Value *vref = c.find("v_ref");
        const auto mine = referenceSpeed(scene);
        ++extras.checked;
        if (mine.has_value() != (vref->kind != Value::Kind::Null)
            || (mine && std::abs(*mine - vref->number) > 1e-14 * (1 + vref->number)))
            fail(extras, name + ": |V∞|");
        const auto sing = singularPoints(scene);
        ++extras.checked;
        bool same = sing.size() == arr(c, "singular").size();
        for (size_t k = 0; same && k < sing.size(); ++k)
            same = sing[k] == cplxOf(arr(c, "singular")[k]);
        if (!same)
            fail(extras, name + ": singular points");
        const auto &sums = arr(c, "summaries");
        for (size_t k = 0; k < sums.size(); ++k) {
            ++extras.checked;
            if (summary(scene[k]) != sums[k].text)
                fail(extras, name + ": summary \"" + summary(scene[k]) + "\" vs \"" + sums[k].text + "\"");
        }
    }
    fields.note = "largest difference " + sci(worst) + " of the terms' size";
    r.parts.push_back(fields);
    r.parts.push_back(extras);

    // ---- scene check
    Comparison checks;
    checks.what = "Scene check messages (102 scenes)";
    for (const Value &c : arr(phys, "checks")) {
        const std::string name = c.find("name")->text;
        Scene scene;
        for (const Value &e : arr(c, "elements"))
            scene.push_back(elementOf(e));
        const auto got = checkScene(scene);
        const auto &want = arr(c, "issues");
        // an invalid scene (an error, e.g. a sector of β > 180° with other elements): a doublet's "flow at it" is then
        // round-off of its own terms in both programs (1.x 126°, 2.0 −153°), only the words are compared
        const bool invalid = std::any_of(got.begin(), got.end(), [](const SceneIssue &x) { return x.isError(); });
        checks.checked += int(std::max(got.size(), want.size()));
        for (size_t k = 0; k < std::max(got.size(), want.size()); ++k) {
            if (k >= got.size() || k >= want.size()) {
                fail(checks, name + ": a message too many / missing");
                continue;
            }
            const Value *idx = want[k].find("index");
            const bool sameIndex = got[k].index.has_value() == (idx->kind != Value::Kind::Null)
                                   && (!got[k].index || *got[k].index == int(idx->number));
            if (!sameIndex || severityName(got[k].issue.severity) != want[k].find("severity")->text
                || !sameMessage(got[k].issue.message, want[k].find("message")->text, invalid))
                fail(checks, name + ": \"" + got[k].issue.message + "\"");
        }
    }
    r.parts.push_back(checks);

    // ---- scene files
    const std::string savedWith = files.find("saved_with")->text;
    Comparison presets;
    presets.what = "Presets opened and written back byte for byte";
    for (const Value &c : arr(files, "presets")) {
        const std::string rel = c.find("path")->text;
        ++presets.checked;
        try {
            const auto doc = model::loadScene(repoPath() / std::filesystem::path(std::u8string(
                                                              reinterpret_cast<const char8_t *>(rel.c_str()))));
            if (model::dumps(doc, savedWith) != c.find("dumps")->text || !doc.warnings.empty())
                fail(presets, rel);
        } catch (const std::exception &e) {
            fail(presets, rel + ": " + e.what());
        }
    }
    r.parts.push_back(presets);
    Comparison bad;
    bad.what = "Damaged / unusual files: messages and warnings";
    for (const Value &c : arr(files, "cases")) {
        const std::string name = c.find("name")->text, text = c.find("text")->text;
        ++bad.checked;
        try {
            const auto doc = model::loads(text, name);
            if (c.find("error")) {
                fail(bad, name + ": opened, 1.x refuses it");
                continue;
            }
            bool same = doc.warnings.size() == arr(c, "warnings").size()
                        && model::dumps(doc, savedWith) == c.find("dumps")->text;
            for (size_t k = 0; same && k < doc.warnings.size(); ++k)
                same = doc.warnings[k] == arr(c, "warnings")[k].text;
            if (!same)
                fail(bad, name + ": warnings / text differ");
        } catch (const model::SceneFileError &e) {
            const Value *want = c.find("error");
            if (!want || want->text != e.what())
                fail(bad, name + ": \"" + e.what() + "\"");
        }
    }
    r.parts.push_back(bad);

    // ---- V2-04: the plot's axes, Fit / zoom limits, wall drawing geometry
    Value view;
    if (!readJson("v204_view.json", view, r.error))
        return r;
    compareView(view, r);

    // ---- V2-06: the method of images
    Value images;
    if (!readJson("v206_images.json", images, r.error))
        return r;
    compareImages(images, r);

    // ---- V2-07: the colour maps' bands
    Value maps;
    if (!readJson("v207_maps.json", maps, r.error))
        return r;
    compareMaps(maps, r);

    // ---- V2-08: stagnation points and dividing streamlines
    Value stag;
    if (!readJson("v208_stagnation.json", stag, r.error))
        return r;
    compareStagnation(stag, r);

    // ---- V2-10: the Solid bodies
    Value bodies;
    if (!readJson("v210_bodies.json", bodies, r.error))
        return r;
    compareBodies(bodies, r);

    // ---- V2-11: surfaces and particles
    Value surface;
    if (!readJson("v211_surface.json", surface, r.error))
        return r;
    compareSurface(surface, r);

    // ---- V2-12: the verification report
    Value verification;
    if (!readJson("v212_verification.json", verification, r.error))
        return r;
    compareVerification(verification, r);
    Value art;
    if (!readJson("v221_beaver_art.json", art, r.error))
        return r;
    compareBeaverArt(art, r);
    return r;
}

}  // namespace flowy::dev
