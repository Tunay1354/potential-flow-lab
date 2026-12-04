#include "verify/program_checks.h"

#include "physics/numpy_sum.h"
#include "physics/origin.h"
#include "physics/stagnation.h"
#include "physics/surface.h"
#include "plot/drawn_lines.h"
#include "plot/stream_truth.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include <map>
#include <numbers>

namespace flowy::verify {

using physics::Check;
using physics::cplx;
using physics::Element;
using physics::ElementType;
using physics::Scene;

namespace {

constexpr double PI = std::numbers::pi;
constexpr double INF = std::numeric_limits<double>::infinity();

std::string fmt(const char *f, double x) {
    char buf[64];
    std::snprintf(buf, sizeof buf, f, x);
    return buf;
}

Element el(ElementType t, std::initializer_list<std::pair<const char *, double>> values) {
    Element e = Element::make(t);
    for (const auto &[k, v] : values)
        e.set(k, v);
    return e;
}

double degrees(double rad) { return rad * 180.0 / PI; }
double wrap180(double deg) { return std::fmod(std::fmod(deg + 90.0, 180.0) + 180.0, 180.0) - 90.0; }   // (−90, 90]

// How the program gets each number (under a check in the report)
const std::string LINES =
    "Program: the streamlines exactly as the plot draws them (plot/stream_field): every pixel evaluates the stream "
    "function ψ from the elements' formulas in float32 — the graphics card's shader; here its C++ twin, operation for "
    "operation — and is on a line where ψ is a multiple of the line spacing; nothing is traced. The drawn lines are "
    "read off a picture of the view 1200 px wide (plot/drawn_lines): along every second row and column, where ψ passes "
    "a line value between two pixel centres, the crossing is found by bisection — a point of the drawn line, with the "
    "ψ of its line.";
const std::string STAG =
    "Program: the stagnation point search of the plot (physics/stagnation: findStagnationPoints): Newton's method on "
    "w(z) = u − iv = 0 started from a grid over the region and from small rings around every source, vortex and "
    "doublet; z ← z − w/w′ until the step is below 1e-13 × the region size; repeated roots merged.";
const std::string SURF =
    "Program: the body surface as the Surface pressure layer finds it (physics/surface: bodySurfaces): the dividing "
    "streamlines are traced from the stagnation points, the parts with body on one side are joined into the outline, "
    "then resampled to evenly spaced points (240 per body size); at every point the velocity is computed exactly and "
    "Cp = 1 − |V|²/V∞².";
const std::string FLOAT32 =
    "Tolerance: the graphics card computes in float32 (about 7 digits): a drawn point's position is known to about "
    "1e-7 of the view (its pixel's position itself is a float32 number).";

const std::map<std::string, std::string> &howTexts() {
    static const std::map<std::string, std::string> h{
        {"uniform angle", "Theory: in uniform flow every streamline is a straight line at the angle α of the flow.\n" +
                              LINES + " For every drawn line, the direction from its most upstream point to each of "
                              "its points at least a quarter of the view away is compared with α (modulo 180°).\n" +
                              FLOAT32 + " Over a quarter of the view (2 m) that is an angle of ~1e-5°; 1e-4° allowed."},
        {"uniform dir", "Theory: the flow goes in the direction α: V·ê_α / |V| = cos(0) = 1.\n"
                        "Program: the velocity at every point of the drawn lines; the mean of cos(angle between V and "
                        "α)."},
        {"radial", "Theory: a source / sink alone: V = (m/2πr) ê_r, the streamlines are rays from its center.\n" + LINES +
                       " For every drawn line, the direction from its innermost point to each of its points at least a "
                       "quarter of the view away, against the direction from the center (modulo 180°).\n" + FLOAT32 +
                       " Over a quarter of the view that is an angle of ~1e-5°; 1e-4° allowed."},
        {"radial sign", "Theory: a source pushes the fluid out (V·r̂ = +|V|), a sink pulls it in (V·r̂ = −|V|).\n"
                        "Program: the velocity at every point of the drawn lines; the mean of V·r̂ / |V|."},
        {"circles", "Theory: a vortex alone: V = (Γ/2πr) ê_θ, the streamlines are circles around it.\n" + LINES +
                        " For each drawn line (r_max − r_min) / r_mean of its distance from the center (points closer "
                        "than 4 px to the center left out).\n" + FLOAT32 +
                        " On the smallest circles (r ≈ 0.03 m) that is ~1e-5 of r; 1e-4 allowed."},
        {"rotation", "Theory: Γ > 0 turns counter-clockwise (V_θ > 0), Γ < 0 clockwise.\n"
                     "Program: the velocity at every point of the drawn lines; the mean of V_θ / |V| (+1 or −1)."},
        {"cyl stag", "Theory: on the circle r = a the tangential velocity is V_θ = −2V∞ sin θ + Γ/(2πa) (θ measured from "
                     "the free-stream direction, Γ counter-clockwise > 0), so the stagnation points are at "
                     "sin θ = Γ/(4πV∞a): θ and 180° − θ.\n" + STAG + " The distance from each exact point to the "
                     "nearest point found.\nTolerance: Newton converges quadratically at a simple root — to round-off."},
        {"cyl r", "Theory: uniform flow + doublet μ = V∞a² (+ vortex at the center): the body surface is the circle "
                  "r = a = √(μ/V∞).\n" + SURF + " The largest | |z − z₀| − a | over the surface points.\n"
                  "Tolerance: the dividing streamline cannot start exactly at the stagnation point (w = 0 there): it "
                  "starts a small distance away, and it is traced and joined on a grid; 2 mm on a 1 m cylinder."},
        {"cyl cp", "Theory: Cp = 1 − (V/V∞)² with V_θ = −2V∞ sin θ + Γ/(2πa) on r = a: "
                   "Cp = 1 − (2 sin θ − Γ/(2πaV∞))².\n" + SURF + " At every surface point the exact formula (with the "
                   "point's own θ) minus the program's Cp; the largest difference.\n"
                   "Tolerance: Cp changes with the radius (∂Cp/∂r ≈ 8 sin²θ / a): a point off the circle by δr shows "
                   "up as up to 8 δr in Cp — so the 2e-3 position tolerance allows about 5e-3 here."},
        {"cyl lift", "Theory: Kutta–Joukowski: L′ = ρ V∞ Γ_cw (Γ_cw = −Γ, clockwise circulation gives lift up).\n" + SURF +
                         " Force per unit span from the pressure: F′ = −∮ p n ds = ½ ρ V∞² ∮ Cp i dz (n = outward "
                         "normal, the surface counter-clockwise; Cp at the middle of each segment); L′ = component "
                         "across the free stream (ρ = 1.225 kg/m³).\n"
                         "Tolerance: the integral runs over the traced polygon, so its error follows the surface "
                         "error: 0.1 % of the lift."},
        {"cyl drag", "Theory: d'Alembert's paradox: no drag in steady inviscid flow, with or without circulation.\n" +
                         SURF + " The same pressure integral; D′ = component along the free stream.\n"
                         "Tolerance: as for the lift (0.1 % of ρV∞Γ, at least 1e-3 N/m)."},
        {"wall vn", "Theory: the wall is a streamline: V·n = 0 on it. The program puts an image source behind the wall "
                    "(method of images).\nProgram: the velocity of the scene (source + its image) at 2001 points along "
                    "the wall, |x| ≤ 20; the largest |V·n|.\nTolerance: the image is exact — only round-off."},
        {"wall stag", "Theory: on the wall under the source the source and its image push in opposite directions along "
                      "the wall: V = 0 at the foot of the source.\n" + STAG + " The distance from the foot to the "
                      "nearest point found."},
        {"sector walls", "Theory: sector flow F = V ζⁿ with ζ = (z − z₀) e^(−iθ₁) and n = π/β: on both walls (θ = θ₁ "
                         "and θ = θ₂) ψ = Im F = V rⁿ sin(n(θ − θ₁)) = 0, so the walls are streamlines: V·n = 0.\n"
                         "Program: the velocity of the scene at 2001 points along each wall, from the vertex to the "
                         "edge of the view; the largest |V·n| divided by the largest |V| on the walls.\n"
                         "Tolerance: the formula is exact — only round-off."},
        {"sector psi", "Theory: the streamlines of sector flow are the curves ψ = V rⁿ sin(n(θ − θ₁)) = const (r, θ "
                       "from the vertex), e.g. the hyperbolas xy = const in a 90° corner.\n" + LINES + " This "
                       "closed-form ψ at every point of every drawn line minus the ψ of its line, in units of Δψ (the "
                       "ψ between two neighbouring drawn lines there); the largest.\n"
                       "Tolerance: as for ψ along the lines in the accuracy section: 1 % of the gap to the next line."},
        {"sector speed", "Theory: |V| = |dF/dz| = nV rⁿ⁻¹ (r = distance from the vertex).\n"
                         "Program: the velocity of the scene at every point of the drawn lines; the largest relative "
                         "difference from nV rⁿ⁻¹.\nTolerance: the formula is exact — only round-off."},
        {"psi", "Theory: the stream function ψ = Im F is constant along a streamline; neighbouring drawn lines differ by "
                "Δψ (the line spacing).\n" + LINES + " ψ computed exactly (from the elements, in double-double) at "
                "every point of every drawn line minus the ψ of its line, in units of Δψ (the ψ between two "
                "neighbouring drawn lines there); the largest.\n"
                "Tolerance: 1 % of the gap to the next line means a line never moves visibly towards its neighbour. "
                "The float32 arithmetic gives ~1e-5."},
        {"stag closed", "Theory: closed-form stagnation points — half-body nose x = −m/(2πV∞); Rankine oval "
                        "x = ±a√(1 + m/(πaV∞)).\n" + STAG + "\nTolerance: simple roots — Newton converges to "
                        "round-off."},
        {"stag double", "Theory: at Γ = −4πV∞a the two stagnation points of the lifting cylinder meet at the bottom "
                        "(0, −a): a double root of w.\n" + STAG + "\nTolerance: near a double root |w| ∝ |z − z₀|², so "
                        "round-off in w (1e-16) fixes the position only to about √1e-16 = 1e-8; 1e-6 allowed."},
        {"stag corner", "Theory: a source m at (1, 1) in a 90° corner with its 3 images: F = (m/2π) ln(z⁴ + 4), "
                        "w = (m/2π) 4z³/(z⁴ + 4) — a TRIPLE zero at the corner (0, 0).\n" + STAG + "\nTolerance: "
                        "|w| ∝ |z|³ there, so a round-off sized w (1e-16) means |z| ≈ (1e-16)^(1/3) ≈ 5e-6: the "
                        "position cannot be found more precisely than that; 1e-5 allowed."},
        {"stag sector", "Theory: a stagnation point is where V = 0.\n" + STAG + " |V| at the point found (the source's "
                        "corner images come from the sector's sides)."},
        {"area", "Theory: the cylinder of radius a = 1 encloses the area πa² = π.\n" + SURF + " Area of the traced "
                 "polygon by the shoelace formula ½ Σ (x_k y_(k+1) − x_(k+1) y_k).\n"
                 "Tolerance: as the surface position (2e-3 m on a 1 m body)."},
        {"half body", "Theory: Rankine half-body (m = 2, V∞ = 1): ψ = V∞ r sin θ + (m/2π) θ = m/2 on the surface → "
                      "|y| = (m/2V∞)(1 − θ/π).\n" + SURF + " For each surface point its exact |y| from its θ.\n"
                      "Tolerance: as the surface position."},
        {"oval", "Theory: Rankine oval, source / sink ±m at x = ∓a in V∞: the ends are the stagnation points "
                 "x = ±a√(1 + m/(πaV∞)) = ±√3 for m = 2π, a = 1.\n" + SURF + " The largest |x| of the traced "
                 "outline.\nTolerance: as the surface position."},
        {"lift gamma", "Theory: Kutta–Joukowski: L′/ρ = V∞ Γ_cw = −V∞Γ, for any Γ — also for |Γ| > 4πV∞a, where the "
                       "stagnation point leaves the cylinder and a ring of fluid turns with it (the body is then the "
                       "cylinder plus that ring).\n" + SURF + " L′/ρ = ½ V∞² ∮ Cp i dz across the free stream.\n"
                       "Tolerance: 0.1 % of V∞|Γ|."},
    };
    return h;
}

struct Rows {
    std::vector<Check> rows;
    std::string section;
    void add(const std::string &c, const std::string &q, double analytic, double numerical, double tol,
             const char *how) {
        Check k;
        k.section = section;
        k.caseName = c;
        k.quantity = q;
        k.analytic = analytic;
        k.numerical = numerical;
        k.tolerance = tol;
        k.how = howTexts().at(how);
        rows.push_back(std::move(k));
    }
};

cplx velocityAt(const physics::ImageSystem &sys, cplx z) {      // u + i v
    return std::conj(physics::complexVelocity(sys, z));
}

plot::DrawnLines lines(const Scene &elements, const plot::Rect &view) {
    return plot::drawnLines(elements, view, {}, LINES_PX, LINES_EVERY);
}

std::vector<cplx> allPoints(const plot::DrawnLines &d) {
    std::vector<cplx> z;
    for (const plot::DrawnPoint &p : d.points)
        z.push_back(p.z);
    return z;
}

double mean(const std::vector<double> &v) { return physics::npSum(v) / double(v.size()); }

// the stagnation points as the plot finds them for a view: 3 × the view at its scale, with the whole scene's context
std::vector<physics::StagnationPoint> stagnationOfView(const Scene &elements, const plot::Rect &v) {
    const double W = v.width(), H = v.height();
    const physics::Box region{v.x0 - W, v.x1 + W, v.y0 - H, v.y1 + H};
    std::optional<physics::FlowFeatures> context;
    if (const auto box = physics::bodiesBox(elements); box && !region.contains(*box))
        context = physics::flowFeatures(elements, *box, true, box->size());
    return physics::featuresWithContext(elements, region, std::max(W, H), context).points;
}

// the largest |ψ_exact − ψ_line| / Δψ over the drawn points; psi(z) = the exact ψ
template <class F>
double psiError(const plot::DrawnLines &d, F psi) {
    double worst = 0.0;
    for (const plot::DrawnPoint &p : d.points)
        worst = std::max(worst, std::abs(psi(p.z) - p.value) / p.spacing);
    return d.points.empty() ? INF : worst;
}

void sectorRows(Rows &r, const std::string &title, const Element &sec, const Scene &els, const plot::Rect &view) {
    const physics::ImageSystem sys = physics::buildImageSystem(els);
    const cplx z0 = sec.z0();
    double reach = 0.0;
    for (double x : {view.x0, view.x1})
        for (double y : {view.y0, view.y1})
            reach = std::max(reach, std::abs(cplx(x, y) - z0));
    double worst = 0.0, vmax = 0.0;
    const double t1 = sec.v[physics::P::SEC_T1], t2 = sec.v[physics::P::SEC_T2];
    for (double theta : {t1, t2}) {
        const cplx dir = physics::unitDeg(theta);
        const double step = reach / 2001.0;                 // numpy.linspace(0, reach, 2002)[1:]
        for (int i = 1; i <= 2001; ++i) {
            const double rr = i == 2001 ? reach : double(i) * step;
            const cplx vel = velocityAt(sys, z0 + rr * dir);
            worst = std::max(worst, std::abs((vel * std::conj(cplx(0, 1) * dir)).real()));
            vmax = std::max(vmax, std::abs(vel));
        }
    }
    r.add(title, "no flow through the walls θ₁ = " + fmt("%g", t1) + "°, θ₂ = " + fmt("%g", t2) +
                     "°: max |V·n| / max |V| (2 × 2001 points)",
          0.0, worst / vmax, 1e-12, "sector walls");
    const plot::DrawnLines d = lines(els, view);
    const double n = physics::sectorN(sec), V = sec.v[physics::P::SEC_V];
    r.add(title, "drawn streamlines on ψ = V rⁿ sin(n(θ − θ₁)) = const (n = " + fmt("%g", n) +
                     "): max |ψ − ψ_line| / Δψ",
          0.0,
          psiError(d, [&](cplx z) { return V * std::pow(std::abs(z - z0), n) * std::sin(n * physics::sectorLocalAngle(sec, z)); }),
          1e-2, "sector psi");
    double rel = 0.0;
    for (const cplx &z : allPoints(d)) {
        const double rr = std::abs(z - z0), exact = n * V * std::pow(rr, n - 1.0);
        if (exact > 0)
            rel = std::max(rel, std::abs(std::abs(velocityAt(sys, z)) - exact) / exact);
    }
    r.add(title, "speed on the drawn lines vs nV rⁿ⁻¹: max relative error", 0.0, d.points.empty() ? INF : rel, 1e-9,
          "sector speed");
}

void cylinderRows(Rows &r, const std::string &title, const Scene &els, const plot::Rect &view) {
    const Element *u = nullptr, *d = nullptr, *vx = nullptr;
    for (const Element &e : els)
        (e.type == ElementType::Uniform ? u : e.type == ElementType::Doublet ? d : vx) = &e;
    const double gamma = vx ? vx->v[physics::P::VX_GAMMA] : 0.0;
    const double alphaDeg = u->v[physics::P::U_ALPHA], V = u->v[physics::P::U_V], mu = d->v[physics::P::D_MU];
    const double turned = std::fmod(std::fmod(d->v[physics::P::D_DELTA] - alphaDeg + 180.0, 360.0) + 360.0, 360.0) - 180.0;
    if ((vx && std::abs(vx->z0() - d->z0()) > 1e-12) || std::abs(turned) > 1e-9 || mu <= 0 || V <= 0)
        return;                                           // not a (lifting) cylinder
    const double a = std::sqrt(mu / V), alpha = alphaDeg * PI / 180.0;
    const double s = gamma / (4.0 * PI * V * a);
    if (std::abs(s) <= 1.0) {
        const double th = std::asin(s);
        const cplx exact[2] = {d->z0() + a * std::exp(cplx(0, alpha + th)), d->z0() + a * std::exp(cplx(0, alpha + PI - th))};
        const auto found = stagnationOfView(els, view);
        double err = found.empty() ? INF : 0.0;
        for (const cplx &p : exact) {
            double best = INF;
            for (const auto &q : found)
                best = std::min(best, std::abs(p - q.z));
            err = std::max(err, best);
        }
        r.add(title, "stagnation points found at sin θ = Γ/(4πV∞a) = " + fmt("%.4f", s) + ": largest distance [m]", 0.0,
              err, 1e-8, "cyl stag");
    }
    std::vector<physics::Surface> closed;
    for (physics::Surface &b : physics::bodySurfaces(els))
        if (b.closed)
            closed.push_back(std::move(b));
    if (closed.size() != 1)
        return;
    const physics::Surface &surf = closed[0];
    if (std::abs(gamma) <= 4.0 * PI * V * a) {
        double dr = 0.0;
        for (const cplx &z : surf.z)
            dr = std::max(dr, std::abs(std::abs(z - d->z0()) - a));
        r.add(title, "body surface traced by the program is r = a: max |r − a| [m]", 0.0, dr, 2e-3, "cyl r");
        const auto exact = physics::cylinderCp(els, surf);
        const auto cp = surf.cp(V);
        double e = exact ? 0.0 : INF;
        if (exact)
            for (size_t i = 0; i < cp.size(); ++i)
                e = std::max(e, std::abs((*exact)[i] - cp[i]));
        r.add(title, "Cp on that surface vs 1 − (2 sin θ − Γ/(2πaV∞))²: max |error|", 0.0, e, 5e-3, "cyl cp");
    }
    const auto f = physics::pressureForce(surf, els, V);
    const double kj = -RHO * V * gamma;
    r.add(title, "lift L′ = −∮ p n ds vs Kutta–Joukowski ρV∞Γ_cw [N/m, ρ = 1.225]", kj,
          f && f->lift ? RHO * *f->lift : NAN, 1e-3 * std::max(1.0, std::abs(kj)), "cyl lift");
    r.add(title, "drag D′ = −∮ p n ds vs d'Alembert 0 [N/m]", 0.0, f && f->drag ? RHO * *f->drag : NAN,
          1e-3 * std::max(1.0, std::abs(kj)), "cyl drag");
}

}  // namespace

std::vector<Check> sceneChecks(const std::string &title, const Scene &elements, const plot::Rect &view) {
    Scene els;
    for (const Element &e : elements)
        if (e.enabled)
            els.push_back(e);
    std::vector<std::string> kinds;
    for (const Element &e : els)
        kinds.emplace_back(e.info().key);
    std::sort(kinds.begin(), kinds.end());
    using K = std::vector<std::string>;
    Rows r{{}, SCENES};
    const physics::ImageSystem sys = physics::buildImageSystem(els);
    const double quarter = 0.25 * view.width();
    if (kinds == K{"uniform"}) {
        const double alpha = els[0].v[physics::P::U_ALPHA];
        const cplx dir = physics::unitDeg(alpha);
        const plot::DrawnLines d = lines(els, view);
        double worst = d.lines.empty() ? INF : 0.0;
        for (const auto &[value, z] : d.lines) {
            const cplx first = *std::min_element(z.begin(), z.end(), [&](cplx p, cplx q) {
                return (p * std::conj(dir)).real() < (q * std::conj(dir)).real();
            });
            for (const cplx &p : z)
                if (std::abs(p - first) >= quarter)
                    worst = std::max(worst, std::abs(wrap180(degrees(std::arg(p - first)) - alpha)));
        }
        r.add(title, "drawn streamlines: largest angle to α = " + fmt("%g", alpha) + "° [°]", 0.0, worst, 1e-4,
              "uniform angle");
        std::vector<double> c;
        for (const cplx &z : allPoints(d)) {
            const cplx vel = velocityAt(sys, z);
            c.push_back((vel * std::conj(dir)).real() / std::abs(vel));
        }
        r.add(title, "flow direction along them: mean cos(angle to α)", 1.0, c.empty() ? INF : mean(c), 1e-9,
              "uniform dir");
    } else if (kinds == K{"source"}) {
        const cplx z0 = els[0].z0();
        const double m = els[0].v[physics::P::S_M];
        const plot::DrawnLines d = lines(els, view);
        double worst = d.lines.empty() ? INF : 0.0;
        for (const auto &[value, z] : d.lines) {
            const cplx inner = *std::min_element(z.begin(), z.end(),
                                                 [&](cplx p, cplx q) { return std::abs(p - z0) < std::abs(q - z0); });
            for (const cplx &p : z)
                if (std::abs(p - inner) >= quarter)
                    worst = std::max(worst, std::abs(wrap180(degrees(std::arg((p - inner) / (p - z0))))));
        }
        r.add(title, "drawn streamlines: largest angle to the radial direction [°]", 0.0, worst, 1e-4, "radial");
        std::vector<double> radial;
        for (const cplx &z : allPoints(d)) {
            const cplx vel = velocityAt(sys, z);
            radial.push_back((vel * std::conj(z - z0)).real() / (std::abs(vel) * std::abs(z - z0)));
        }
        r.add(title, std::string("flow ") + (m > 0 ? "out of the source" : "into the sink") + ": V·r̂ / |V| on the lines",
              m > 0 ? 1.0 : -1.0, radial.empty() ? INF : mean(radial), 1e-9, "radial sign");
    } else if (kinds == K{"vortex"}) {
        const cplx z0 = els[0].z0();
        const double g = els[0].v[physics::P::VX_GAMMA];
        const plot::DrawnLines d = lines(els, view);
        double dev = d.lines.empty() ? INF : 0.0;
        for (const auto &[value, z] : d.lines) {
            if (z.size() < 3)
                continue;
            std::vector<double> rr;
            for (const cplx &p : z)
                rr.push_back(std::abs(p - z0));
            const auto [lo, hi] = std::minmax_element(rr.begin(), rr.end());
            dev = std::max(dev, (*hi - *lo) / mean(rr));
        }
        r.add(title, "drawn streamlines are circles: largest (r_max − r_min)/r", 0.0, dev, 1e-4, "circles");
        std::vector<double> tang;
        for (const cplx &z : allPoints(d)) {
            const cplx vel = velocityAt(sys, z);
            tang.push_back((vel * std::conj(cplx(0, 1) * (z - z0))).real() / (std::abs(vel) * std::abs(z - z0)));
        }
        r.add(title,
              std::string("sense of rotation: V_θ / |V| (") + (g > 0 ? "counter-clockwise = +1)" : "clockwise = −1)"),
              g > 0 ? 1.0 : (g < 0 ? -1.0 : 0.0), tang.empty() ? INF : mean(tang), 1e-9, "rotation");
    } else if (kinds == K{"doublet", "uniform"} || kinds == K{"doublet", "uniform", "vortex"}) {
        cylinderRows(r, title, els, view);
    } else if (kinds == K{"source", "wall"}) {
        const Element &w = els[0].type == ElementType::Wall ? els[0] : els[1];
        const Element &s = els[0].type == ElementType::Wall ? els[1] : els[0];
        const cplx P = physics::wallPoint(w), D = physics::wallDirection(w), Nn = physics::wallNormal(w);
        double vn = 0.0;
        const double step = 40.0 / 2000.0;                  // numpy.linspace(−20, 20, 2001)
        for (int i = 0; i <= 2000; ++i) {
            const double t = i == 2000 ? 20.0 : double(i) * step - 20.0;
            vn = std::max(vn, std::abs((velocityAt(sys, P + t * D) * std::conj(Nn)).real()));
        }
        r.add(title, "no flow through the wall: max |V·n| on the wall (2001 points)", 0.0, vn, 1e-9, "wall vn");
        const cplx foot = P + ((s.z0() - P) * std::conj(D)).real() * D;
        double best = INF;
        for (const auto &p : stagnationOfView(els, view))
            best = std::min(best, std::abs(p.z - foot));
        r.add(title, "stagnation point on the wall under the source: distance to it [m]", 0.0, best, 1e-8, "wall stag");
    } else if (kinds == K{"sector"}) {
        sectorRows(r, title, els[0], els, view);
    }
    return r.rows;
}

std::vector<Check> accuracyChecks() {
    Rows r{{}, ACCURACY};
    using T = ElementType;
    // ψ along the drawn streamlines: the line's value, in units of the ψ between two drawn lines
    const plot::Rect view{-4.0, 4.0, -3.0, 3.0}, high{-4.0, 4.0, -0.5, 4.5};
    const std::vector<std::tuple<std::string, Scene, plot::Rect>> psiScenes{
        {"Cylinder", {el(T::Uniform, {}), el(T::Doublet, {{"mu", 1.0}})}, view},
        {"Lifting cylinder, Γ = −2", {el(T::Uniform, {}), el(T::Doublet, {{"mu", 1.0}}), el(T::Vortex, {{"Gamma", -2.0}})}, view},
        {"Two cylinders in a row",
         {el(T::Uniform, {}), el(T::Doublet, {{"mu", 0.5}, {"x0", -1.5}}), el(T::Doublet, {{"mu", 0.5}, {"x0", 1.5}})}, view},
        {"Cylinder above the ground", {el(T::Wall, {{"yw", 0.0}}), el(T::Uniform, {}), el(T::Doublet, {{"mu", 1.0}, {"y0", 1.5}})}, high},
        {"Vortex near a wall", {el(T::Wall, {{"yw", 0.0}}), el(T::Vortex, {{"Gamma", 2.0}, {"y0", 1.0}})}, high}};
    for (const auto &[name, els, v] : psiScenes) {
        const plot::DrawnLines d = lines(els, v);
        const plot::StreamTruth truth(els);
        r.add(name, "ψ along each drawn line: max |ψ − ψ_line| / Δψ between lines (≤ 1 %)", 0.0,
              psiError(d, [&](cplx z) { return truth.psi(z, 1.0).value(); }), 1e-2, "psi");
    }

    // the stagnation point search (Newton) against closed-form positions
    const physics::Box box{-4.0, 4.0, -3.0, 3.0};
    double m = 2.0;
    {
        const auto pts = physics::findStagnationPoints({el(T::Uniform, {}), el(T::Source, {{"m", m}})}, box);
        double x = INF;
        for (const auto &p : pts)
            if (std::abs(p.z.real() + m / (2 * PI)) < std::abs(x + m / (2 * PI)))
                x = p.z.real();
        r.add("Rankine half-body, m = 2", "nose x = −m/(2πV∞) [m]", -m / (2 * PI), x, 1e-9, "stag closed");
    }
    m = 2 * PI;
    {
        const auto pts = physics::findStagnationPoints(
            {el(T::Uniform, {}), el(T::Source, {{"m", m}, {"x0", -1.0}}), el(T::Source, {{"m", -m}, {"x0", 1.0}})}, box);
        double x = pts.empty() ? INF : 0.0;
        for (const auto &p : pts)
            x = std::max(x, std::abs(p.z.real()));
        r.add("Rankine oval, m = 2π, a = 1", "stagnation points x = ±a√(1 + m/(πaV∞)) [m]",
              std::sqrt(1.0 + m / (PI * 1.0 * 1.0)), x, 1e-9, "stag closed");
    }
    {
        const auto pts = physics::findStagnationPoints(
            {el(T::Uniform, {}), el(T::Doublet, {{"mu", 1.0}}), el(T::Vortex, {{"Gamma", -4.0 * PI}})}, box);
        double dmin = INF;
        for (const auto &p : pts)
            dmin = std::min(dmin, std::abs(p.z + cplx(0, 1)));
        r.add("Lifting cylinder, Γ = −4πV∞a", "the two points meet at the bottom (0, −a): distance [m]", 0.0, dmin, 1e-6,
              "stag double");
    }
    const physics::Box cornerBox{-0.5, 4.0, -0.5, 4.0};
    {
        const auto pts = physics::findStagnationPoints({el(T::Wall, {{"yw", 0.0}, {"side", 0}}),
                                                        el(T::Wall, {{"theta_w", 90.0}, {"side", 1}}),
                                                        el(T::Source, {{"m", 2.0}, {"x0", 1.0}, {"y0", 1.0}})},
                                                       cornerBox);
        double dmin = INF;
        for (const auto &p : pts)
            dmin = std::min(dmin, std::abs(p.z));
        r.add("Source in a 90° corner (walls)", "stagnation point in the corner (a triple zero of w): distance [m]", 0.0,
              dmin, 1e-5, "stag corner");
    }
    {
        const Scene s{el(T::Sector, {{"V", 1.0}}), el(T::Source, {{"m", 2.0}, {"x0", 1.0}, {"y0", 1.0}})};
        const auto pts = physics::findStagnationPoints(s, cornerBox);
        double vmin = INF;
        for (const auto &p : pts)
            if (p.kind != physics::StagnationKind::Vertex)
                vmin = std::min(vmin, std::abs(physics::complexVelocity(s, p.z)));
        r.add("Source in a 90° corner flow", "|V| at the stagnation point found", 0.0, vmin, 1e-9, "stag sector");
    }

    // body shapes traced by the program
    {
        const auto bodies = physics::bodySurfaces({el(T::Uniform, {}), el(T::Doublet, {{"mu", 1.0}})});
        double area = NAN;
        if (bodies.size() == 1) {
            const std::vector<cplx> &z = bodies[0].z;
            std::vector<double> t(z.size());
            for (size_t i = 0; i < z.size(); ++i) {
                const cplx &n = z[(i + 1) % z.size()];
                t[i] = z[i].real() * n.imag() - n.real() * z[i].imag();
            }
            area = 0.5 * physics::npSum(t);
        }
        r.add("Cylinder, a = 1", "area inside the traced surface = πa² [m²]", PI, area, 2e-3, "area");
    }
    {
        const auto bodies = physics::bodySurfaces({el(T::Uniform, {}), el(T::Source, {{"m", 2.0}})});
        double worst = bodies.size() == 1 ? 0.0 : NAN;
        if (bodies.size() == 1)
            for (const cplx &z : bodies[0].z) {
                if (!(std::abs(z.imag()) > 1e-3))
                    continue;
                double th = std::fmod(std::arg(z), 2 * PI);             // numpy.mod: into [0, 2π)
                if (th < 0)
                    th += 2 * PI;
                if (!(z.imag() > 0))
                    th = 2 * PI - th;
                worst = std::max(worst, std::abs(std::abs(z.imag()) - 1.0 * (1.0 - th / PI)));
            }
        r.add("Rankine half-body, m = 2", "surface |y| = (m/2V∞)(1 − θ/π): max |error| [m]", 0.0, worst, 2e-3,
              "half body");
    }
    {
        const auto bodies = physics::bodySurfaces(
            {el(T::Uniform, {}), el(T::Source, {{"m", 2 * PI}, {"x0", -1.0}}), el(T::Source, {{"m", -2 * PI}, {"x0", 1.0}})});
        double x = bodies.size() == 1 ? 0.0 : NAN;
        if (bodies.size() == 1)
            for (const cplx &z : bodies[0].z)
                x = std::max(x, std::abs(z.real()));
        r.add("Rankine oval, m = 2π, a = 1", "half-length of the traced surface = √3 [m]", std::sqrt(3.0), x, 2e-3, "oval");
    }

    // lift from the pressure integral for several Γ (also Γ > 4πV∞a: the body with its turning ring)
    for (double g : {-2.0, -6.0, -15.0, 3.0}) {
        const Scene els{el(T::Uniform, {}), el(T::Doublet, {{"mu", 1.0}}), el(T::Vortex, {{"Gamma", g}})};
        std::optional<double> lift;
        int closed = 0;
        for (const physics::Surface &b : physics::bodySurfaces(els))
            if (b.closed) {
                ++closed;
                if (const auto f = physics::pressureForce(b, els, 1.0))
                    lift = f->lift;
            }
        r.add("Lifting cylinder, Γ = " + fmt("%g", g), "L′/ρ from −∮ p n ds vs −V∞Γ [m³/s²]", -g,
              closed == 1 && lift ? *lift : NAN, 1e-3 * std::max(1.0, std::abs(g)), "lift gamma");
    }
    return r.rows;
}

}  // namespace flowy::verify
