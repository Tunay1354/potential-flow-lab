"""Golden data for Flowy 2.0's C++ tests, computed by 1.x (the Python program is the oracle while it is ported).

    python cpp/tools/make_golden.py          (from the repository root; rewrites cpp/tests/golden/*.json)

v203_physics.json — V2-03: for the presets and seeded random scenes without wall images: w(z) and F(z) at sample
                     points (with the size of the terms, for the tolerance), the fluid region, |V∞|, singular
                     points, coincident pairs, every element's summary; the scene check (without the image-system
                     and doublet-alignment parts, which come in V2-06 / V2-10).
v203_files.json   — V2-03: every preset written back by 1.x (byte for byte), and malformed files with 1.x's
                     error message or warnings.
v206_images.json  — V2-06: the method of images: w(z) and F(z) at fluid points of scenes with walls (one wall,
                     corners π/k, channels with 0 / 1 / 2 walls across, sectors with other elements, three walls
                     at random), with the image system's summary (images, closed, rows) and its messages.
                     (v203_physics' scene checks include the image-system messages since V2-06.)
v204_view.json    — V2-04: the axes' ticks and numbers (pyqtgraph's AxisItem, as 1.x's plot shows them) for many
                     ranges / lengths; Fit and the zoom limits of presets and random scenes (canvas.fit_range,
                     scene_zoom_limits); the wall drawing geometry (app/geometry.py: fluid polygon, visible wall
                     pieces, sector shading and sides) for presets and random wall / sector scenes in several views.
v208_stagnation.json — V2-08: stagnation points (kinds) and dividing streamlines (physics/stagnation.py:
                     flow_features as the 1.x plot calls it: 3× the view at the view's scale; features_with_context),
                     where the fluid comes from (origin.py: trace_origin, open_elements) for presets and random scenes.
v210_bodies.json  — V2-10: the Solid bodies (physics/bodies.py: body_map as the 1.x layer calls it — the view's
                     cells, the dividing streamlines and branches into bodies of 3× the view, the whole scene's
                     coarse map as the hint; surface_pieces) for presets and random scenes with a free stream.
v211_surface.json — V2-11: body surfaces (physics/surface.py: body_surfaces, pressure_force, cylinder_cp,
                     rotate_to_theta0), wall surfaces over the Fit view; particles (particles.py: typical_speed,
                     time_scale, travel_times along the dividing streamlines, nice_top) and one step of
                     kernel.advect_particles for particles that do not start again.
v212_verification.json — V2-12: every row of 1.x's verification report (app/cli/report.py check_jobs: the analytic
                     formulas, the assignment's scenes with save → reopen, the accuracy checks): section, case,
                     quantity, analytic, numerical, tolerance.
v207_maps.json    — V2-07: the colour maps' bands (app/canvas/contours.py: nice_step, speed_bands, cp_bands with the
                     themes' colours) for random |V| / Cp samples and edge cases.
"""
from __future__ import annotations

import json
import math
import os
import random
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, ROOT)
os.environ.setdefault("QT_QPA_PLATFORM", "offscreen")

import numpy as np  # noqa: E402

from physics import ELEMENT_TYPES  # noqa: E402
from physics import field  # noqa: E402
from physics.images import build_image_system  # noqa: E402
from physics.validation import _doublet_alignment, check_scene  # noqa: E402
from model import scene_file  # noqa: E402

OUT = os.path.join(ROOT, "cpp", "tests", "golden")
SEED = 2026


def el(kind, enabled=True, **kw):
    return ELEMENT_TYPES[kind](enabled=enabled, **kw)


def el_json(e):
    return scene_file._element_to_data(e)


def needs_images(elements):
    act = [e for e in elements if e.enabled]
    flows = [e for e in act if not e.IS_BOUNDARY]
    return any(e.IS_BOUNDARY for e in act) or (any(e.TYPE == "sector" for e in act) and len(flows) > 1)


def cjson(c):
    c = complex(c)
    return [c.real, c.imag]


# ------------------------------------------------------------------------------------------------ physics
def random_flow_scene(rng):
    out = []
    for _ in range(rng.randint(1, 6)):
        k = rng.choice(["uniform", "source", "vortex", "doublet"])
        on = rng.random() > 0.1
        if k == "uniform":
            out.append(el(k, on, V=rng.uniform(0.2, 3.0), alpha=rng.uniform(-180, 180)))
        elif k == "source":
            out.append(el(k, on, m=rng.uniform(-5, 5), x0=rng.uniform(-3, 3), y0=rng.uniform(-2, 2)))
        elif k == "vortex":
            out.append(el(k, on, Gamma=rng.uniform(-8, 8), x0=rng.uniform(-3, 3), y0=rng.uniform(-2, 2)))
        else:
            out.append(el(k, on, mu=rng.uniform(-3, 3), x0=rng.uniform(-3, 3), y0=rng.uniform(-2, 2),
                          delta=rng.uniform(-360, 360)))
    return out


def random_sector(rng):
    t1 = rng.uniform(-360, 360)
    beta = rng.choice([rng.uniform(5, 175), 180.0, rng.uniform(185, 355), 360.0, 90.0, 270.0])
    return [el("sector", V=rng.uniform(-3, 3), x0=rng.uniform(-1, 1), y0=rng.uniform(-1, 1), theta1=t1,
               theta2=t1 + beta)]


def field_case(name, elements, view, rng, n=48):
    (x0, x1), (y0, y1) = view
    sing = field.singular_points(elements)
    scale = max(x1 - x0, y1 - y0)
    pts = []
    while len(pts) < n:
        z = complex(rng.uniform(x0, x1), rng.uniform(y0, y1))
        if all(abs(z - p) > 1e-3 * scale for p in sing):
            pts.append(z)
    z = np.array(pts)
    flows = [e for e in elements if e.enabled and not e.IS_BOUNDARY]
    w = field.complex_velocity(elements, z)
    F = field.complex_potential(elements, z)
    w_terms = sum(np.abs(e.complex_velocity(z)) for e in flows) if flows else np.zeros(len(pts))
    F_terms = sum(np.abs(e.complex_potential(z)) for e in flows) if flows else np.zeros(len(pts))
    fluid = field.fluid_mask(elements, z)
    vref = field.reference_speed(elements)
    return {
        "name": name,
        "elements": [el_json(e) for e in elements],
        "points": [cjson(p) for p in pts],
        "w": [cjson(c) for c in w],
        "F": [cjson(c) for c in F],
        "w_terms": [float(t) for t in w_terms],
        "F_terms": [float(t) for t in F_terms],
        "fluid": [bool(b) for b in fluid],
        "v_ref": vref,
        "singular": [cjson(p) for p in sing],
        "coincident": [list(p) for p in field.coincident_singularities(elements)],
        "summaries": [e.summary() for e in elements],
    }


def issues_without_later_parts(elements):
    """check_scene minus what is not ported yet: the doublet alignment (V2-10)."""
    got = [(i.index, i.severity, i.message) for i in check_scene(elements)]
    later = [(i.index, i.severity, i.message) for i in _doublet_alignment(elements)]
    for item in later:
        if item in got:
            got.remove(item)
    return [{"index": i, "severity": s, "message": m} for i, s, m in got]


def random_check_scene(rng):
    out = []
    for _ in range(rng.randint(1, 6)):
        k = rng.choice(["uniform", "source", "vortex", "doublet", "wall", "wall", "sector"])
        on = rng.random() > 0.15
        zero = rng.random() < 0.12
        if k == "uniform":
            out.append(el(k, on, V=0.0 if zero else rng.uniform(0.2, 3), alpha=rng.choice([0.0, 30.0, 90.0])))
        elif k in ("source", "vortex", "doublet"):
            key = {"source": "m", "vortex": "Gamma", "doublet": "mu"}[k]
            pos = rng.choice([(0.0, 0.0), (1.0, 0.0), (0.0, -1.5), (rng.uniform(-3, 3), rng.uniform(-3, 3))])
            out.append(el(k, on, **{key: 0.0 if zero else rng.uniform(-3, 3)}, x0=pos[0], y0=pos[1]))
        elif k == "wall":
            out.append(el(k, on, xw=rng.choice([0.0, 1.0, -2.0]), yw=rng.choice([-1.5, 0.0, 1.5]),
                          theta_w=rng.choice([0.0, 90.0, 45.0, 180.0, rng.uniform(-360, 360)]), side=rng.randint(0, 1)))
        else:
            t1 = rng.choice([0.0, 30.0, 90.0])
            out.append(el(k, on, V=0.0 if zero else 1.0, x0=rng.choice([0.0, 1.0]), y0=0.0, theta1=t1,
                          theta2=t1 + rng.choice([90.0, 45.0, 180.0, 270.0])))
    return out


def physics_golden():
    rng = random.Random(SEED)
    fields, checks = [], []
    for folder in sorted(os.listdir(os.path.join(ROOT, "presets"))):
        for fn in sorted(os.listdir(os.path.join(ROOT, "presets", folder))):
            doc = scene_file.load_scene(os.path.join(ROOT, "presets", folder, fn))
            name = f"{folder}/{fn}"
            checks.append({"name": name, "elements": [el_json(e) for e in doc.elements],
                           "issues": issues_without_later_parts(doc.elements)})
            if not needs_images(doc.elements):
                fields.append(field_case(name, doc.elements, doc.view or ((-4, 4), (-3, 3)), rng))
    for k in range(40):
        fields.append(field_case(f"random flow {k}", random_flow_scene(rng), ((-4, 4), (-3, 3)), rng))
    for k in range(16):
        fields.append(field_case(f"random sector {k}", random_sector(rng), ((-3, 3), (-3, 3)), rng))
    for k in range(80):
        els = random_check_scene(rng)
        checks.append({"name": f"random check {k}", "elements": [el_json(e) for e in els],
                       "issues": issues_without_later_parts(els)})
    return {"fields": fields, "checks": checks}


# ------------------------------------------------------------------------------------------------ files
BASE = {"format": "pflow-scene", "version": 1, "saved_with": "Flowy 1.0.0", "title": "t",
        "elements": [{"type": "uniform", "enabled": True, "V": 1.0, "alpha": 0.0}]}


def variant(**changes):
    d = json.loads(json.dumps(BASE))
    for k, v in changes.items():
        if v is DELETE:
            d.pop(k, None)
        else:
            d[k] = v
    return json.dumps(d, ensure_ascii=False)


DELETE = object()


def file_cases():
    texts = {
        "no format": variant(format=DELETE),
        "wrong format": variant(format="something-else"),
        "old format": variant(format="potential-flow-lab-scene"),
        "version string": variant(version="1"),
        "version float": variant(version=1.0),
        "version zero": variant(version=0),
        "version bool": variant(version=True),
        "version newer": variant(version=2),
        "version missing": variant(version=DELETE),
        "not an object": "[1, 2, 3]",
        "no elements": variant(elements=DELETE),
        "elements not a list": variant(elements={"a": 1}),
        "element not an object": variant(elements=[3]),
        "unknown type": variant(elements=[{"type": "magnet"}]),
        "type missing": variant(elements=[{"V": 1.0}]),
        "type number": variant(elements=[{"type": 5}]),
        "missing parameter": variant(elements=[{"type": "source", "m": 2.0, "x0": 1.0}]),
        "parameter string": variant(elements=[{"type": "source", "m": "two", "x0": 0, "y0": 0}]),
        "parameter list": variant(elements=[{"type": "source", "m": [1, 2], "x0": 0, "y0": 0}]),
        "parameter bool": variant(elements=[{"type": "source", "m": True, "x0": 0, "y0": 0}]),
        "parameter huge": '{"format": "pflow-scene", "version": 1, "elements": [{"type": "source", "m": 1e400, '
                          '"x0": 0, "y0": 0}]}',
        "NaN": '{"format": "pflow-scene", "version": 1, "elements": [{"type": "source", "m": NaN, "x0": 0, '
               '"y0": 0}]}',
        "-Infinity": '{"format": "pflow-scene", "version": 1, "elements": [{"type": "source", "m": -Infinity, '
                     '"x0": 0, "y0": 0}]}',
        "choice 2": variant(elements=[{"type": "wall", "xw": 0, "yw": 0, "theta_w": 0, "side": 2}]),
        "choice half": variant(elements=[{"type": "wall", "xw": 0, "yw": 0, "theta_w": 0, "side": 0.5}]),
        "choice float 1": variant(elements=[{"type": "wall", "xw": 0, "yw": 0, "theta_w": 0, "side": 1.0}]),
        "enabled text": variant(elements=[{"type": "vortex", "enabled": "yes", "Gamma": 1, "x0": 0, "y0": 0}]),
        "unknown parameters": variant(elements=[{"type": "vortex", "zeta": 1, "Gamma": 1, "x0": 0, "y0": 0,
                                                 "alpha": 2}]),
        "disabled": variant(elements=[{"type": "doublet", "enabled": False, "mu": 0.5, "x0": -1e-05, "y0": 1e16,
                                       "delta": 0.1}]),
        "view ok": variant(view={"x": [-1, 2.5], "y": [-0.0001, 0.3]}),
        "view reversed": variant(view={"x": [2, 1], "y": [0, 1]}),
        "view list": variant(view=[1, 2]),
        "view three": variant(view={"x": [0, 1, 2], "y": [0, 1]}),
        "view text": variant(view={"x": "ab", "y": [0, 1]}),
        "view missing y": variant(view={"x": [0, 1]}),
        "settings ok": variant(settings={"density": 2, "show_arrows": False, "trail": 0, "line_width": 1.4,
                                         "cp_reference": 2.5, "anim_style": 3}),
        "settings bad": variant(settings={"density": 0, "show_arrows": 1, "wobble": 2, "trail": -1,
                                          "particles": True, "pulse_length": 0.0}),
        "settings not object": variant(settings=[1]),
        "title not text": variant(title=5),
        "title unicode": variant(title="Kanal \"ç\" — α\n\t\\ \u0001 end"),
        "numbers": variant(elements=[{"type": "sector", "V": 0.1, "x0": 1.2345678901234568e+17, "y0": 5e-324,
                                      "theta1": -0.0, "theta2": 123456.789}, {"type": "uniform", "V": 1e16,
                                      "alpha": 0.0001}, {"type": "source", "m": 1.7976931348623157e+308,
                                      "x0": 1e-05, "y0": 100.0}]),
        "empty elements": variant(elements=[]),
        "syntax trailing comma": '{"format": "pflow-scene",\n "version": 1,\n}',
        "syntax missing colon": '{"format" "pflow-scene"}',
        "syntax missing comma": '{"format": "pflow-scene"\n\n "version": 1}',
        "syntax unterminated": '{"format": "pflow-scene", "title": "abc',
        "syntax empty": "",
        "syntax extra": '{"format": "pflow-scene"} x',
        "syntax bad escape": '{"title": "a\\qb"}',
        "syntax control": '{"title": "a\u0001b"}',
        "syntax property": "{format: 1}",
        "syntax leading zero": '{"version": 01}',
        "syntax array comma": '{"elements": [1, 2,]}',
    }
    out = []
    for name, text in texts.items():
        case = {"name": name, "text": text}
        try:
            doc = scene_file.loads(text, name)
            case["warnings"] = doc.warnings
            case["dumps"] = scene_file.dumps(doc)
        except scene_file.SceneFileError as exc:
            case["error"] = str(exc)
        out.append(case)
    presets = []
    for folder in sorted(os.listdir(os.path.join(ROOT, "presets"))):
        for fn in sorted(os.listdir(os.path.join(ROOT, "presets", folder))):
            path = os.path.join(ROOT, "presets", folder, fn)
            doc = scene_file.load_scene(path)
            presets.append({"path": f"presets/{folder}/{fn}", "warnings": doc.warnings,
                            "dumps": scene_file.dumps(doc)})
    return {"saved_with": "Flowy 1.0.0", "cases": out, "presets": presets}


# ------------------------------------------------------------------------------------------------ images (V2-06)
def image_case(name, elements, view, rng, n=48):
    from physics.images import resolve
    (x0, x1), (y0, y1) = view
    sing = field.singular_points(elements)
    scale = max(x1 - x0, y1 - y0)
    pts = []
    for _ in range(4000):
        if len(pts) >= n:
            break
        z = complex(rng.uniform(x0, x1), rng.uniform(y0, y1))
        if bool(field.fluid_mask(elements, np.array([z]))[0]) and all(abs(z - p) > 1e-3 * scale for p in sing):
            pts.append(z)
    flows = resolve(elements)
    system = flows.system
    z = np.array(pts, dtype=complex)
    with np.errstate(all="ignore"):
        w = field.complex_velocity(elements, z) if pts else np.zeros(0, complex)
        F = field.complex_potential(elements, z) if pts else np.zeros(0, complex)
        w_terms = sum((np.abs(f.complex_velocity(z)) for f in flows), np.zeros(len(pts)))
        F_terms = sum((np.abs(f.complex_potential(z)) for f in flows), np.zeros(len(pts)))
    return {
        "name": name,
        "elements": [el_json(e) for e in elements],
        "points": [cjson(p) for p in pts],
        "w": [cjson(c) for c in w],
        "F": [cjson(c) for c in F],
        "w_terms": [float(t) for t in w_terms],
        "F_terms": [float(t) for t in F_terms],
        "system": {"flows": len(system.flows), "images": system.n_images, "closed": system.closed,
                   "periodic": system.periodic,
                   "issues": [{"severity": i.severity, "message": i.message} for i in system.issues]},
    }


def random_inside(rng, kind, region):
    """A random source / vortex / doublet at a point where region(z) is True."""
    for _ in range(1000):
        z = complex(rng.uniform(-3, 3), rng.uniform(-2.5, 2.5))
        if region(z):
            break
    if kind == "source":
        return el(kind, m=rng.choice([1.0, -1.0, 2.0, -0.5, rng.uniform(-3, 3)]), x0=z.real, y0=z.imag)
    if kind == "vortex":
        return el(kind, Gamma=rng.uniform(-6, 6), x0=z.real, y0=z.imag)
    return el(kind, mu=rng.uniform(-2, 2), x0=z.real, y0=z.imag, delta=rng.uniform(-180, 180))


def random_image_scene(rng, k):
    """Wall arrangements the method of images handles, with random elements in the fluid."""
    W = lambda **kw: el("wall", **kw)  # noqa: E731
    shape = k % 6
    if shape == 0:                                     # one wall at a random angle
        t = rng.uniform(-180, 180)
        walls = [W(xw=rng.uniform(-1, 1), yw=rng.uniform(-1, 1), theta_w=t, side=rng.randint(0, 1))]
    elif shape == 1:                                   # a corner of 180°/k at a random place and angle
        kk = rng.choice([2, 3, 4, 6])
        t = rng.uniform(-90, 90)
        x, y = rng.uniform(-1, 1), rng.uniform(-1, 1)
        walls = [W(xw=x, yw=y, theta_w=t, side=0), W(xw=x, yw=y, theta_w=t + 180.0 / kk, side=1)]
    elif shape == 2:                                   # a channel
        t = rng.choice([0.0, 90.0, rng.uniform(-90, 90)])
        h = rng.uniform(1.0, 3.0)
        n = complex(-math.sin(math.radians(t)), math.cos(math.radians(t)))
        walls = [W(xw=(-h / 2 * n).real, yw=(-h / 2 * n).imag, theta_w=t, side=0),
                 W(xw=(h / 2 * n).real, yw=(h / 2 * n).imag, theta_w=t, side=1)]
    elif shape in (3, 4):                              # a channel closed at one end / a rectangle
        h, L = rng.uniform(1.0, 2.5), rng.uniform(1.5, 4.0)
        walls = [W(xw=0.0, yw=-h / 2, theta_w=0.0, side=0), W(xw=0.0, yw=h / 2, theta_w=0.0, side=1),
                 W(xw=-L / 2, yw=0.0, theta_w=90.0, side=1)]
        if shape == 4:
            walls.append(W(xw=L / 2, yw=0.0, theta_w=90.0, side=0))
    else:                                              # three walls at random: the truncated series
        walls = [W(xw=rng.uniform(-2, 2), yw=rng.uniform(-2, 2), theta_w=rng.uniform(-180, 180),
                   side=rng.randint(0, 1)) for _ in range(3)]
    region = lambda z: all(w.signed_distance(z) > 0.2 for w in walls)  # noqa: E731
    els = list(walls)
    kinds = [rng.choice(["source", "vortex", "doublet"]) for _ in range(rng.randint(1, 3))]
    if shape == 4 and "source" in kinds:              # a closed box: Σm = 0 (else an error, still computed)
        kinds.append("source")
    for kind in kinds:
        els.append(random_inside(rng, kind, region))
    if shape == 4:
        srcs = [e for e in els if e.TYPE == "source"]
        if srcs and rng.random() < 0.8:
            srcs[-1].m = -sum(e.m for e in srcs[:-1])
    if shape in (0, 2) and rng.random() < 0.6:        # a free stream along the wall(s) (sometimes not: an error)
        a = walls[0].theta_w + (0.0 if rng.random() < 0.85 else 30.0)
        els.append(el("uniform", V=rng.uniform(0.3, 2.0), alpha=a))
    return els


def images_golden():
    rng = random.Random(SEED + 6)
    cases = []
    for folder in sorted(os.listdir(os.path.join(ROOT, "presets"))):
        for fn in sorted(os.listdir(os.path.join(ROOT, "presets", folder))):
            doc = scene_file.load_scene(os.path.join(ROOT, "presets", folder, fn))
            if needs_images(doc.elements):
                cases.append(image_case(f"{folder}/{fn}", doc.elements, doc.view or ((-4, 4), (-3, 3)), rng))
    for k in range(60):
        cases.append(image_case(f"random walls {k}", random_image_scene(rng, k), ((-4, 4), (-3, 3)), rng))
    for k in range(12):                                # a sector of 180°/k with other elements
        beta = rng.choice([90.0, 60.0, 45.0, 180.0, 30.0])
        t1 = rng.uniform(-90, 90)
        sec = el("sector", V=rng.uniform(0.3, 2), x0=0.0, y0=0.0, theta1=t1, theta2=t1 + beta)
        mid = math.radians(t1 + beta / 2)
        z = 1.3 * complex(math.cos(mid), math.sin(mid))
        other = el(rng.choice(["source", "vortex"]), x0=z.real, y0=z.imag)
        cases.append(image_case(f"sector + element {k}", [sec, other], ((-3, 3), (-3, 3)), rng))
    boxed = [el("doublet", mu=0.3, x0=0.2, y0=0.0, delta=0.0), el("vortex", Gamma=-2.0, x0=0.0, y0=0.0),
             el("wall", xw=0.0, yw=-1.05, theta_w=0.0, side=0), el("wall", xw=0.0, yw=1.05, theta_w=0.0, side=1),
             el("wall", xw=-1.78, yw=0.0, theta_w=90.0, side=1), el("wall", xw=1.78, yw=0.0, theta_w=90.0, side=0)]
    cases.append(image_case("lifting cylinder boxed in by 4 walls", boxed, ((-2.2, 2.2), (-1.4, 1.4)), rng))
    return {"cases": cases}


# ------------------------------------------------------------------------------------------------ view (V2-04)
def _qt_app():
    from PySide6.QtWidgets import QApplication
    return QApplication.instance() or QApplication([])


def tick_cases(rng):
    import pyqtgraph as pg
    _qt_app()
    axis = pg.AxisItem("bottom")
    ranges = [(-4.0, 4.0, 976.0), (-2.6, 2.6, 546.0), (-4.485294117647059, 4.485294117647059, 978.0),
              (-2.5, 2.5, 546.0), (0.0, 1.0, 300.0), (-1e-4, 1e-4, 900.0), (1e6, 1e6 + 1e-3, 1200.0),
              (-123456.7, 98765.4, 640.0), (-0.0012, 0.0013, 410.0), (9999.0, 10001.0, 700.0),
              (-3e-7, 5e-7, 1500.0), (2.5, 2.5000001, 800.0), (-1e9, 1e9, 1900.0), (17.3, 17.9, 120.0)]
    for _ in range(140):
        centre = rng.choice([0.0, rng.uniform(-10, 10), 10 ** rng.uniform(-3, 6) * rng.choice([-1, 1])])
        width = 10 ** rng.uniform(-4.5, 5.5)
        ranges.append((centre - width * rng.uniform(0.2, 0.8), centre + width * rng.uniform(0.2, 0.8),
                       float(rng.randint(80, 2200))))
    out = []
    for lo, hi, size in ranges:
        levels = []
        for spacing, values in axis.tickValues(lo, hi, size):
            levels.append({"spacing": spacing, "values": list(values),
                           "strings": axis.tickStrings(values, 1.0, spacing)})
        out.append({"min": lo, "max": hi, "size": size, "levels": levels})
    return out


def fit_cases(rng):
    from types import SimpleNamespace
    from app.canvas.canvas import PlotCanvas
    scenes = []
    for folder in sorted(os.listdir(os.path.join(ROOT, "presets"))):
        for fn in sorted(os.listdir(os.path.join(ROOT, "presets", folder))):
            doc = scene_file.load_scene(os.path.join(ROOT, "presets", folder, fn))
            scenes.append((f"{folder}/{fn}", doc.elements))
    scenes.append(("empty", []))
    scenes.append(("all disabled", [el("source", False, m=1.0, x0=3.0, y0=1.0)]))
    scenes.append(("far away", [el("vortex", Gamma=1.0, x0=1e6, y0=-2e5), el("source", m=1.0, x0=1e6 + 3, y0=-2e5)]))
    for k in range(30):
        scenes.append((f"random {k}", random_check_scene(rng)))
    out = []
    for name, els in scenes:
        ns = SimpleNamespace(elements=els)
        ns.fit_range = lambda ns=ns: PlotCanvas.fit_range(ns)
        (x0, x1), (y0, y1) = PlotCanvas.fit_range(ns)
        lo, hi = PlotCanvas.scene_zoom_limits(ns)
        out.append({"name": name, "elements": [el_json(e) for e in els], "fit": [x0, x1, y0, y1],
                    "limits": [lo, hi]})
    return out


def wall_cases(rng):
    from app import geometry as g
    scenes = []
    for folder in sorted(os.listdir(os.path.join(ROOT, "presets"))):
        for fn in sorted(os.listdir(os.path.join(ROOT, "presets", folder))):
            doc = scene_file.load_scene(os.path.join(ROOT, "presets", folder, fn))
            if any(e.IS_BOUNDARY or e.TYPE == "sector" for e in doc.elements):
                scenes.append((f"{folder}/{fn}", doc.elements, doc.view or ((-4, 4), (-3, 3))))
    for k in range(60):
        els = []
        for _ in range(rng.randint(1, 4)):
            if rng.random() < 0.65:
                els.append(el("wall", rng.random() > 0.1, xw=rng.uniform(-2, 2), yw=rng.uniform(-2, 2),
                              theta_w=rng.choice([0.0, 90.0, 45.0, 180.0, rng.uniform(-360, 360)]),
                              side=rng.randint(0, 1)))
            else:
                els += [e for e in random_sector(rng)]
        scenes.append((f"random walls {k}", els, ((-4, 4), (-3, 3))))
    out = []
    for name, els, (xr, yr) in scenes:
        cx, cy, w, h = (xr[0] + xr[1]) / 2, (yr[0] + yr[1]) / 2, xr[1] - xr[0], yr[1] - yr[0]
        views = [(xr, yr), ((cx - 4 * w, cx + 4 * w), (cy - 4 * h, cy + 4 * h)),
                 ((cx - w / 50 + 0.3, cx + w / 50 + 0.3), (cy - h / 50, cy + h / 50)),
                 ((cx + 0.7 * w, cx + 1.9 * w), (cy - 0.4 * h, cy + 0.9 * h))]
        walls = [e for e in els if e.enabled and e.IS_BOUNDARY]
        sectors = [e for e in els if e.enabled and e.TYPE == "sector"]
        for vx, vy in views:
            seg = lambda s: None if s is None else [cjson(s[0]), cjson(s[1])]
            case = {"name": name, "elements": [el_json(e) for e in els], "view": [vx[0], vx[1], vy[0], vy[1]],
                    "fluid": [cjson(z) for z in g.fluid_polygon(walls, vx, vy)] if walls else [],
                    "segments": [seg(g.visible_wall_segment(w, [o for o in walls if o is not w], vx, vy))
                                 for w in walls],
                    "shading": [], "sides": []}
            for sec in sectors:
                mode, poly = g.sector_shading(sec, vx, vy)
                case["shading"].append({"mode": mode, "polygon": [cjson(z) for z in poly]})
                case["sides"].append([{"segment": seg(sg), "normal": cjson(nm)} for sg, nm in g.sector_sides(sec, vx, vy)])
            out.append(case)
    return out


def view_golden():
    rng = random.Random(SEED + 4)
    return {"ticks": tick_cases(rng), "fits": fit_cases(rng), "walls": wall_cases(rng)}


def maps_golden():
    _qt_app()
    from app.canvas.contours import cp_bands, nice_step, speed_bands
    from app.theme import DARK, LIGHT
    rng = np.random.default_rng(SEED + 7)
    steps = [{"span": float(sp), "count": int(n), "step": nice_step(float(sp), int(n))}
             for sp, n in [(1.0, 12), (0.37, 12), (123.4, 12), (2.5e-7, 12), (7.0, 5), (0.0, 12), (-1.0, 12),
                           (1e9, 12), (3.0, 1)] + [(float(10 ** rng.uniform(-8, 8)), int(rng.integers(1, 20)))
                                                   for _ in range(60)]]
    samples = []
    for k in range(24):
        n = int(rng.integers(1, 400))
        scale = float(10 ** rng.uniform(-6, 6))
        speed = scale * rng.lognormal(0.0, float(rng.uniform(0.1, 1.5)), n)
        if k % 5 == 0:
            speed[: max(1, n // 50)] = np.inf             # next to singular points
        if k % 7 == 0:
            speed[: max(1, n // 60)] = np.nan
        samples.append(speed)
    samples += [np.zeros(10), np.array([3.0]), np.array([np.inf, np.nan])]
    cases = []
    for theme in (LIGHT, DARK):
        for speed in samples:
            ref = float(np.nanmedian(speed[np.isfinite(speed)])) if np.isfinite(speed).any() else 1.0
            vref = ref * float(rng.uniform(0.5, 2.0))
            with np.errstate(all="ignore"):
                cp = 1.0 - (speed / vref) ** 2           # (the C++ side works it out the same way: x · x)
            se, sc = speed_bands(speed, theme["map_speed"])
            ce, cc = cp_bands(cp, theme["map_cp"])
            clean = lambda a: [float(x) if np.isfinite(x) else ("inf" if x > 0 else "-inf" if x < 0 else "nan")
                               for x in a]
            cases.append({"theme": theme["name"], "speed": clean(speed), "vref": vref,
                          "speed_edges": [float(e) for e in se], "speed_colors": [list(c) for c in sc],
                          "cp_edges": [float(e) for e in ce], "cp_colors": [list(c) for c in cc]})
    return {"steps": steps, "cases": cases}


def _line_samples(ln, every=8):
    """A dividing streamline in the golden data: every 8th point and the last (the C++ side checks that each lies on
    its line), with the number of points."""
    idx = list(range(0, len(ln), every))
    if idx[-1] != len(ln) - 1:
        idx.append(len(ln) - 1)
    return {"n": int(len(ln)), "pts": [[float(ln[i, 0]), float(ln[i, 1])] for i in idx]}


def _features_json(f):
    return {"points": [{"z": cjson(p.z), "kind": p.kind} for p in f.points],
            "dividing": [_line_samples(ln) for ln in f.dividing], "owners": list(map(int, f.owners)),
            "inner": [_line_samples(ln) for ln in f.inner], "inner_owners": list(map(int, f.inner_owners))}


def stagnation_golden():
    from types import SimpleNamespace
    from app.canvas.canvas import PlotCanvas
    from physics.field import active
    from physics.origin import bodies_box, open_elements, trace_origin
    from physics.stagnation import features_with_context, flow_features
    rng = random.Random(SEED + 8)
    scenes = []
    for folder in sorted(os.listdir(os.path.join(ROOT, "presets"))):
        for fn in sorted(os.listdir(os.path.join(ROOT, "presets", folder))):
            doc = scene_file.load_scene(os.path.join(ROOT, "presets", folder, fn))
            scenes.append((f"{folder}/{fn}", doc.elements))
    for k in range(16):
        scenes.append((f"random {k}", random_check_scene(rng)))
    cases = []
    for name, els in scenes:
        ns = SimpleNamespace(elements=els)
        (x0, x1), (y0, y1) = PlotCanvas.fit_range(ns)
        views = [(x0, x1, y0, y1)]
        sing = [complex(p) for p in field.singular_points(els)]
        for _ in range(2):                                     # zoomed in 3 … 30× near a singular point
            c = rng.choice(sing) if sing and rng.random() < 0.7 else complex(rng.uniform(x0, x1), rng.uniform(y0, y1))
            f = 10 ** rng.uniform(0.5, 1.5)
            hw, hh = 0.5 * (x1 - x0) / f, 0.5 * (y1 - y0) / f
            c += complex(rng.uniform(-hw, hw), rng.uniform(-hh, hh))
            views.append((c.real - hw, c.real + hw, c.imag - hh, c.imag + hh))
        for vx0, vx1, vy0, vy1 in views:
            W, H = vx1 - vx0, vy1 - vy0
            region = (vx0 - W, vx1 + W, vy0 - H, vy1 + H)          # as the 1.x plot (streamlines/cache.py)
            scale = max(W, H)
            feats = flow_features(els, region, scale=scale)
            case = {"name": name, "elements": [el_json(e) for e in els], "region": list(region), "scale": scale}
            case.update(_features_json(feats))
            cases.append(case)
    # with the whole scene's features as context (zoomed into a body's surface: its points are outside the view)
    context_cases = []
    for name, els in scenes[:40]:
        box = bodies_box(active(els))
        if box is None:
            continue
        ctx = flow_features(els, box, scale=max(box[1] - box[0], box[3] - box[2]))
        if not ctx.dividing:
            continue
        ln = ctx.dividing[rng.randrange(len(ctx.dividing))]
        c = complex(*ln[len(ln) // 2])
        h = 0.05 * max(box[1] - box[0], box[3] - box[2])
        region = (c.real - 3 * h, c.real + 3 * h, c.imag - 3 * h, c.imag + 3 * h)
        feats = features_with_context(els, region, 2 * h, ctx)
        case = {"name": name, "elements": [el_json(e) for e in els], "region": list(region), "scale": 2 * h,
                "box": list(box)}
        case.update(_features_json(feats))
        context_cases.append(case)
    # where the fluid comes from: random points of the Fit view, and the open sources / doublets
    origins = []
    for name, els in scenes:
        ns = SimpleNamespace(elements=els)
        (x0, x1), (y0, y1) = PlotCanvas.fit_range(ns)
        z = np.array([complex(rng.uniform(x0, x1), rng.uniform(y0, y1)) for _ in range(24)])
        kinds = trace_origin(els, z, (x0, x1, y0, y1))
        origins.append({"name": name, "elements": [el_json(e) for e in els], "region": [x0, x1, y0, y1],
                        "z": [cjson(v) for v in z], "kinds": list(map(int, kinds)),
                        "open": sorted(map(int, open_elements(els)))})
    return {"cases": cases, "context": context_cases, "origins": origins}


def random_body_scene(rng):
    """A free stream and one to three sources / sinks / doublets / vortices (bodies, open ones, vortices beside them),
    sometimes a wall."""
    a = rng.choice([0.0, 0.0, 20.0, rng.uniform(-180, 180)])
    out = [el("uniform", V=rng.uniform(0.5, 2.0), alpha=a)]
    for _ in range(rng.randint(1, 3)):
        k = rng.choice(["source", "source", "doublet", "doublet", "vortex"])
        x0, y0 = rng.uniform(-2, 2), rng.uniform(-1.5, 1.5)
        if k == "source":
            out.append(el(k, m=rng.choice([-1, 1]) * rng.uniform(0.5, 4), x0=x0, y0=y0))
        elif k == "doublet":
            out.append(el(k, mu=rng.uniform(0.3, 3), x0=x0, y0=y0, delta=a if rng.random() < 0.7 else rng.uniform(-180, 180)))
        else:
            out.append(el(k, Gamma=rng.uniform(-6, 6), x0=x0, y0=y0))
    if rng.random() < 0.25:
        out.append(el("wall", xw=0.0, yw=rng.choice([-3.0, -2.5]), theta_w=0.0, side=0))
    return out


def _rle(mask):
    """Run lengths of the flattened mask (row by row from the bottom), starting with a run of 0 (maybe empty)."""
    flat = mask.ravel().astype(np.int8)
    out, cur, n = [], 0, 0
    for v in flat:
        if v == cur:
            n += 1
        else:
            out.append(n)
            cur, n = int(v), 1
    out.append(n)
    return out


def bodies_golden():
    from types import SimpleNamespace
    from app.canvas.canvas import PlotCanvas
    from physics.bodies import body_map, scene_map, surface_pieces
    from physics.field import active
    from physics.origin import bodies_box, has_free_stream
    from physics.stagnation import features_with_context, flow_features
    from physics.streamlines.common import StreamlineSet
    rng = random.Random(SEED + 10)
    scenes = []
    for folder in sorted(os.listdir(os.path.join(ROOT, "presets"))):
        for fn in sorted(os.listdir(os.path.join(ROOT, "presets", folder))):
            doc = scene_file.load_scene(os.path.join(ROOT, "presets", folder, fn))
            if has_free_stream(active(doc.elements)):
                scenes.append((f"{folder}/{fn}", doc.elements))
    for k in range(30):
        scenes.append((f"random {k}", random_body_scene(rng)))
    cases = []
    for name, els in scenes:
        ns = SimpleNamespace(elements=els)
        (x0, x1), (y0, y1) = PlotCanvas.fit_range(ns)
        views = [(x0, x1, y0, y1)]
        sing = [complex(p) for p in field.singular_points(els)]
        for _ in range(2):                                     # zoomed in 2 … 20× near a singular point
            c = rng.choice(sing) if sing and rng.random() < 0.8 else complex(rng.uniform(x0, x1), rng.uniform(y0, y1))
            f = 10 ** rng.uniform(0.3, 1.3)
            hw, hh = 0.5 * (x1 - x0) / f, 0.5 * (y1 - y0) / f
            c += complex(rng.uniform(-hw, hw), rng.uniform(-hh, hh))
            views.append((c.real - hw, c.real + hw, c.imag - hh, c.imag + hh))
        box = bodies_box(active(els))
        for vx0, vx1, vy0, vy1 in views:
            W, H = vx1 - vx0, vy1 - vy0
            region = (vx0 - W, vx1 + W, vy0 - H, vy1 + H)          # as the 1.x plot (streamlines/cache.py)
            scale = max(W, H)
            context = None
            if box is not None and not (region[0] <= box[0] and box[1] <= region[1] and region[2] <= box[2]
                                        and box[3] <= region[3]):
                context = flow_features(els, box, scale=max(box[1] - box[0], box[3] - box[2]))
            feats = features_with_context(els, region, scale, context)
            hint = None
            if context is not None and context.dividing:
                res = StreamlineSet()
                res.scene_dividing, res.scene_region, res.scene_inner = context.dividing, context.region, context.inner
                hint = scene_map(els, res)
            cols = 160
            rows = max(8, int(round(cols * H / W)))
            lines = list(feats.dividing) + list(feats.inner)
            bmap = body_map(els, (vx0, vx1, vy0, vy1), (rows, cols), lines, hint=hint)
            case = {"name": name, "elements": [el_json(e) for e in els], "view": [vx0, vx1, vy0, vy1],
                    "region": list(region), "scale": scale, "rows": rows, "cols": cols,
                    "context": None if context is None else list(box)}
            if bmap is None:
                case.update({"none": True})
            else:
                pieces = surface_pieces(bmap, feats.dividing)
                case.update({"count": int(bmap.count), "mask": _rle(bmap.mask),
                             "pieces": [{"body": int(b), "n": int(len(xy)),
                                         "length": float(np.sum(np.hypot(*np.diff(xy, axis=0).T)))}
                                        for b, xy in pieces]})
            cases.append(case)
    return {"cases": cases}


def _cl(z):
    return [float(np.real(z)), float(np.imag(z))]


def surface_golden():
    from types import SimpleNamespace
    from app.canvas.canvas import PlotCanvas
    from physics import kernel
    from physics.field import active, reference_speed
    from physics.origin import has_free_stream
    from physics.particles import nice_top, time_scale, travel_times, typical_speed
    from physics.stagnation import flow_features
    from physics.surface import (body_surfaces, cylinder_cp, free_stream_angle, pressure_force, rotate_to_theta0,
                                 wall_surfaces)
    rng = random.Random(SEED + 11)
    scenes = []
    for folder in sorted(os.listdir(os.path.join(ROOT, "presets"))):
        for fn in sorted(os.listdir(os.path.join(ROOT, "presets", folder))):
            doc = scene_file.load_scene(os.path.join(ROOT, "presets", folder, fn))
            scenes.append((f"{folder}/{fn}", doc.elements))
    for k in range(40):
        scenes.append((f"random body {k}", random_body_scene(rng)))
    for k in range(10):
        scenes.append((f"random walls {k}", random_check_scene(rng)))
    bodies, walls, parts = [], [], []
    for name, els in scenes:
        act = active(els)
        ns = SimpleNamespace(elements=els)
        (x0, x1), (y0, y1) = PlotCanvas.fit_range(ns)
        base = {"name": name, "elements": [el_json(e) for e in els]}
        vref = reference_speed(act)
        alpha = free_stream_angle(act)
        if has_free_stream(act):
            out = []
            from physics.surface import _groups
            stag, reach = [], 0.0                      # (the stagnation points: where two copies of a surface differ)
            for gbox, gsizes in _groups(act):
                gL = max(gbox[1] - gbox[0], gbox[3] - gbox[2])
                gscale = min(gL, 8.0 * max(gsizes))
                stag += [_cl(p.z) for p in flow_features(act, gbox, scale=gscale).points]
                reach = max(reach, 0.015 * gscale)
            for srf in body_surfaces(act):
                # where the outline starts is 1.x's choice between two pieces of the same length (a symmetric body):
                # the C++ side is checked against the curve itself (every 4th point), not point by point
                n = srf.z.size
                item = {"name": srf.name, "closed": bool(srf.closed), "n": int(n), "length": float(srf.s[-1]),
                        "center": _cl(srf.center), "gamma": float(srf.gamma), "alone": bool(srf.alone),
                        "note": srf.note, "inside": len(srf.inside),
                        "pts": [_cl(z) for z in srf.z[::4]] + [_cl(srf.z[-1])]}
                if vref:
                    cp = srf.cp(vref)
                    item["cp_range"] = [float(np.nanmin(cp)), float(np.nanmax(cp))]
                f = pressure_force(srf, act, vref)
                if f is not None:
                    item["force"] = [f.fx, f.fy, f.lift, f.drag, f.kj_lift]
                item["cylinder"] = cylinder_cp(act, srf) is not None
                if srf.closed:
                    r = rotate_to_theta0(srf, alpha)
                    item["theta0"] = _cl(r.z[0])
                out.append(item)
            bodies.append(dict(base, vref=vref, alpha=alpha, surfaces=out, stag=stag, reach=reach))
        if any(e.TYPE in ("wall", "sector") for e in act):
            out = []
            for srf in wall_surfaces(act, ((x0, x1), (y0, y1))):
                n = srf.z.size
                idx = [0, n // 2, n - 1]
                out.append({"name": srf.name, "n": int(n), "s": [float(srf.s[0]), float(srf.s[-1])],
                            "idx": idx, "z": [_cl(srf.z[i]) for i in idx], "vel": [_cl(srf.vel[i]) for i in idx]})
            walls.append(dict(base, view=[x0, x1, y0, y1], surfaces=out))
        # particles: the typical speed, the time scale, travel times along the dividing streamlines, one step
        from physics.images import resolve
        flows = resolve(act)
        box = (x0, x1, y0, y1)
        v_typ = typical_speed(act, flows, box)
        item = dict(base, box=list(box), v_typ=v_typ, time_scale=time_scale(box, v_typ, 1.7),
                    nice_top=[nice_top(v) for v in (v_typ, 0.0, 3.2e-4, 7.77, 251.0)])
        if flows:
            feats = flow_features(act, (x0 - (x1 - x0), x1 + (x1 - x0), y0 - (y1 - y0), y1 + (y1 - y0)),
                                  scale=max(x1 - x0, y1 - y0))
            lines = [ln[::6] for ln in feats.dividing[:4]]           # (every 6th point: the golden file stays small)
            step = (x1 - x0) / 200.0
            a, b, tau, sp = travel_times(lines, act, step, 1e-3 * max(v_typ, 1e-9))
            item["lines"] = [[_cl(complex(*p)) for p in ln] for ln in lines]
            item["travel"] = {"step": step, "floor": 1e-3 * max(v_typ, 1e-9), "count": int(a.size),
                              "idx": [int(i) for i in np.linspace(0, max(a.size - 1, 0), 7).astype(int)] if a.size else [],
                              }
            item["travel"]["tau"] = [float(tau[i]) for i in item["travel"]["idx"]]
            item["travel"]["speed"] = [float(sp[i]) for i in item["travel"]["idx"]]
            item["travel"]["a"] = [_cl(a[i]) for i in item["travel"]["idx"]]
            compiled = kernel.compile_scene(act, flows)
            if compiled is not None:
                F, R, W = compiled
                prng = np.random.default_rng(rng.randrange(1 << 30))
                pos = prng.uniform(x0, x1, 60) + 1j * prng.uniform(y0, y1, 60)
                age = prng.uniform(0.0, 6.0, 60)
                start, age0 = pos.copy(), age.copy()
                speed = np.zeros(60)
                fresh = np.zeros(60, bool)
                sing = np.array(field.singular_points(act), dtype=complex)
                width = x1 - x0
                dt = 0.02 * time_scale(box, v_typ, 1.0) if v_typ > 0 else 0.0
                kernel.advect_particles(pos, age, speed, fresh, F, R, W, sing, width / 150, dt, 0.02, width / 300,
                                        16, x0, x1, y0, y1, 6.0)
                item["advect"] = {"dt": dt, "start": [_cl(z) for z in start], "age": [float(v) for v in age0],
                                  "fresh": [bool(f) for f in fresh], "end": [_cl(z) for z in pos],
                                  "speed": [float(v) for v in speed]}
        parts.append(item)
    def finite(x):                                        # (NaN / inf → null: a point on a singular point …)
        if isinstance(x, float):
            return x if math.isfinite(x) else None
        if isinstance(x, list):
            return [finite(v) for v in x]
        if isinstance(x, dict):
            return {k: finite(v) for k, v in x.items()}
        return x
    return finite({"bodies": bodies, "walls": walls, "particles": parts})


def verification_golden():
    from app.cli.report import check_jobs, scenes
    rows = []
    for _label, job in check_jobs(scenes()):
        for c in job():
            rows.append({"section": c.section, "case": c.case, "quantity": c.quantity, "analytic": c.analytic,
                         "numerical": c.numerical if math.isfinite(c.numerical) else None, "tolerance": c.tolerance,
                         "ok": bool(c.ok)})
    return {"rows": rows}


def render() -> dict:
    """{file name: text} of every golden file."""
    out = {}
    for fname, data in (("v203_physics.json", physics_golden()), ("v203_files.json", file_cases()),
                        ("v204_view.json", view_golden()), ("v206_images.json", images_golden()),
                        ("v207_maps.json", maps_golden()), ("v208_stagnation.json", stagnation_golden()),
                        ("v210_bodies.json", bodies_golden()), ("v211_surface.json", surface_golden()),
                        ("v212_verification.json", verification_golden())):
        out[fname] = json.dumps(data, ensure_ascii=False, indent=0, allow_nan=False) + "\n"
    return out


def main():
    import app_info
    assert app_info.APP_VERSION == "1.0.0", "the file golden data expect saved_with 'Flowy 1.0.0'"
    files = render()
    if "--check" in sys.argv:            # the 1.x code still gives exactly these numbers (tests/test_cpp_skeleton.py)
        stale = []
        for fname, text in files.items():
            with open(os.path.join(OUT, fname), encoding="utf-8") as f:
                if f.read() != text:
                    stale.append(fname)
        print("golden data up to date" if not stale else "OUT OF DATE: " + ", ".join(stale))
        sys.exit(1 if stale else 0)
    os.makedirs(OUT, exist_ok=True)
    for fname, text in files.items():
        with open(os.path.join(OUT, fname), "w", encoding="utf-8", newline="\n") as f:
            f.write(text)
        print("written:", os.path.relpath(os.path.join(OUT, fname), ROOT))


if __name__ == "__main__":
    main()
