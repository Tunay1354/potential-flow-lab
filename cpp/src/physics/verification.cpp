#include "physics/verification.h"

#include "physics/numpy_sum.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <numbers>

namespace flowy::physics {

namespace {

constexpr double PI = std::numbers::pi;

Element el(ElementType t, std::initializer_list<std::pair<const char *, double>> values) {
    Element e = Element::make(t);
    for (const auto &[k, v] : values)
        e.set(k, v);
    return e;
}

std::string fmt(const char *f, double x) {
    char buf[64];
    std::snprintf(buf, sizeof buf, f, x);
    return buf;
}

// numpy.linspace(a, b, n)
std::vector<double> linspace(double a, double b, int n) {
    std::vector<double> out(static_cast<size_t>(n));
    const double step = (b - a) / double(n - 1);
    for (int i = 0; i < n; ++i)
        out[size_t(i)] = double(i) * step + a;
    out.back() = b;
    return out;
}

std::pair<double, double> uv(const Scene &s, double x, double y) {
    const cplx w = complexVelocity(s, cplx(x, y));
    return {w.real(), -w.imag()};
}

// largest |V·n| at the points for the unit normal (0 on a wall)
double largestVn(const Scene &s, const std::vector<cplx> &z, cplx normal) {
    const ImageSystem sys = buildImageSystem(s);
    double worst = 0.0;
    for (const cplx &p : z) {
        const cplx w = complexVelocity(sys, p);
        const cplx vel(w.real(), -w.imag());
        worst = std::max(worst, std::abs((vel * std::conj(normal)).real()));
    }
    return worst;
}

// largest normal velocity at n points along a wall, |t| ≤ half from its point (should be 0)
double maxVn(const Scene &s, const Element &wall, double half = 8.0, int n = 801) {
    std::vector<cplx> z;
    for (double t : linspace(-half, half, n))
        z.push_back(wallPoint(wall) + t * wallDirection(wall));
    return largestVn(s, z, wallNormal(wall));
}

// How each comparison is made (under a check in the report): "Theory:", "Program:", "Tolerance:" lines
const std::string SAME_CODE = "The velocity comes from the program's physics code (physics/field: complexVelocity): "
                              "every element's own formula, the images of the walls added (physics/images: "
                              "buildImageSystem), all summed (superposition).";
const std::map<std::string, std::string> &howTexts() {
    static const std::map<std::string, std::string> h{
        {"uniform", "Theory: uniform flow at the angle α: F(z) = V∞ e^(−iα) z, so w = dF/dz = u − iv = V∞ e^(−iα): "
                    "u = V∞ cos α, v = V∞ sin α, the same everywhere.\n"
                    "Program: the velocity at the sample point (1.234, −0.567). " + SAME_CODE},
        {"flux", "Theory: a source of strength m: V_r = m/(2πr), V_θ = 0. The volume flow (per unit span) out of any "
                 "circle around it is ∮ V·n ds = V_r · 2πr = m (a sink: m < 0, the flow goes in).\n"
                 "Program: 4096 points on the circle r = 1 around the source; at each the velocity is split into the "
                 "radial component V_r; flux = mean(V_r) × 2πr (the trapezoid rule — for a periodic integrand exact up "
                 "to round-off). " + SAME_CODE},
        {"V_r", "Theory: V_r = m/(2πr) → m/(2π) on r = 1.\n"
                "Program: the velocity at a point of the circle r = 1, split into radial and tangential components "
                "(physics/verification: polarComponents). " + SAME_CODE},
        {"circulation", "Theory: a point vortex: V_θ = Γ/(2πr), V_r = 0. The circulation on any circle around it is "
                        "∮ V·ds = V_θ · 2πr = Γ (Γ > 0: counter-clockwise).\n"
                        "Program: 4096 points on r = 1, the tangential component V_θ at each; Γ = mean(V_θ) × 2πr. "
                        + SAME_CODE},
        {"V_θ vortex", "Theory: V_θ = Γ/(2πr) → Γ/(2π) on r = 1.\n"
                       "Program: the velocity at a point of the circle r = 1, split into polar components. " + SAME_CODE},
        {"cylinder", "Theory: uniform flow + doublet μ = V∞a² (a = 1): V_r = V∞(1 − a²/r²) cos θ, V_θ = −V∞(1 + a²/r²) "
                     "sin θ. On r = a: V_r = 0 (the circle is a streamline: the body surface) and V_θ = −2V∞ sin θ, so "
                     "Cp = 1 − (V/V∞)² = 1 − 4 sin²θ: −3 at θ = 90°, and the stagnation points are at θ = 0° and 180°.\n"
                     "Program: the velocity at that point of the circle r = a from the uniform-flow and doublet "
                     "elements; Cp = 1 − |V|²/V∞². " + SAME_CODE},
        {"dalembert", "Theory: d'Alembert's paradox — in steady inviscid flow without circulation the force on a "
                      "closed body is zero: no lift, no drag.\n"
                      "Program: the pressure from Bernoulli, p − p∞ = ½ρ(V∞² − V²), at 4096 points of the circle r = a "
                      "(velocity from the elements); force F = −∮ (p − p∞) n ds summed around the circle; L′ is its "
                      "component across the free stream, D′ along it (ρ = 1.225 kg/m³)."},
        {"lifting stag", "Theory: uniform + doublet + a vortex Γ at the center: on r = a, V_r = 0 and V_θ = −2V∞ sin θ "
                         "+ Γ/(2πa). V_θ = 0 where sin θ = Γ/(4πV∞a) = −Γ_cw/(4πV∞a) (Γ counter-clockwise > 0; here "
                         "Γ_cw = 2 clockwise, Γ = −2: the stagnation points move down).\n"
                         "Program: |V| at that point from the elements — zero if the formula and the program agree. "
                         + SAME_CODE},
        {"kutta", "Theory: Kutta–Joukowski: the lift per unit span on any closed body with circulation is L′ = −ρ V∞ Γ "
                  "= ρ V∞ Γ_cw (Γ counter-clockwise > 0; a clockwise circulation Γ_cw = −Γ > 0 gives lift up); the "
                  "drag is still zero.\n"
                  "Program: the same pressure integral as for d'Alembert — Bernoulli at 4096 points of r = a, "
                  "F = −∮ (p − p∞) n ds — now with the vortex in the scene (ρ = 1.225 kg/m³, V∞ = 1, Γ_cw = 2: "
                  "L′ = 2.45 N/m)."},
        {"wall", "Theory: a symmetry wall is a streamline: no flow through it, V·n = 0. The method of images puts a "
                 "mirror image of every element behind the wall (source → same m, vortex → opposite Γ, doublet → "
                 "mirrored axis, uniform flow along the wall → itself); on the wall the normal components cancel.\n"
                 "Program: the images are made by physics/images (buildImageSystem: repeated reflection); the velocity "
                 "is evaluated at points all along the wall and the largest |V·n| is shown."},
        {"vortex wall", "Theory: the image of a vortex Γ at height h is a vortex −Γ at depth h. At the wall point under "
                        "the vortex both give Γ/(2πh) in the same direction: u = Γ/(πh).\n"
                        "Program: the velocity at (0, 0) with the wall y = 0 (image added by the program). " + SAME_CODE},
        {"source wall", "Theory: the image of a source m at height h is the same source at depth h. At (h, 0) each is "
                        "h√2 away: speed m/(2π h√2) at ±45°; the vertical parts cancel, the horizontal ones add: "
                        "u = m/(2πh).\n"
                        "Program: the velocity at (h, 0) with the wall y = 0 (image added by the program). " + SAME_CODE},
        {"corner", "Theory: two walls at 90° (π/k with k = 2): the reflections close after 2k − 1 = 3 images (mirror "
                   "in each wall and in both), and then both walls are streamlines.\n"
                   "Program: physics/images reflects until no new image appears (here 3), the velocity is evaluated at "
                   "801 points along each wall; the largest |V·n| is shown."},
        {"channel", "Theory: two parallel walls H apart: the images repeat without end with the period 2H along the "
                    "normal. The infinite rows are summed in closed form, Σ 1/(z − a − 2nH) = (π/2H) cot(π(z − a)/2H), "
                    "so the channel is exact too. Far from the source all of its flow m goes along the channel, half "
                    "each way: u = (m/2)/H = 0.25 for m = 1, H = 2.\n"
                    "Program: max |V·n| at 801 points along each wall (|x| ≤ 30), and u at x = 80 in the middle of the "
                    "channel."},
        {"sector", "Theory: flow in a corner (sector, wedge) of angle β: F = V z^n with n = π/β. For β = 90°, n = 2: "
                   "F = V z², w = 2Vz → u = 2Vx, v = −2Vy.\n"
                   "Program: the velocity of the Sector flow element at (1.5, 0.5). " + SAME_CODE},
        {"sector psi", "Theory: F = V (z e^(−iθ₁))^n with n = π/β; on the second side θ = θ₁ + β the power is "
                       "r^n e^(iπ), a real number → ψ = Im F = 0: both sides of the sector are streamlines for any β.\n"
                       "Program: F at 200 points along the second side; the largest |ψ| relative to the largest |F|."},
        {"plate tip", "Theory: β = 360° (flow around the tip of a flat plate): n = 1/2, |w| = V n r^(n−1) = (V/2) "
                      "r^(−1/2) → 1/√0.81 for V = 2, r = 0.81 (infinite at the tip).\n"
                      "Program: |V| of the Sector flow element at r = 0.81. " + SAME_CODE},
        {"sector source", "Theory: a source inside a 90° sector flow: the sides of the sector are walls for the "
                          "source, so it gets the 3 corner images; the sector flow already satisfies its walls.\n"
                          "Program: max |V·n| at 400 points along each side (sector flow + source + images)."},
    };
    return h;
}

}  // namespace

std::vector<cplx> circlePoints(cplx center, double radius, int n, std::vector<double> *theta) {
    std::vector<cplx> z(static_cast<size_t>(n));
    if (theta)
        theta->resize(size_t(n));
    const double step = 2.0 * PI / n;                      // numpy.linspace(0, 2π, n, endpoint=False)
    for (int i = 0; i < n; ++i) {
        const double t = double(i) * step;
        z[size_t(i)] = center + radius * std::exp(cplx(0, t));
        if (theta)
            (*theta)[size_t(i)] = t;
    }
    return z;
}

std::pair<double, double> polarComponents(const Scene &elements, cplx z, cplx center) {
    const double theta = std::arg(z - center);
    const cplx q = complexVelocity(elements, z) * std::exp(cplx(0, theta));
    return {q.real(), -q.imag()};
}

namespace {
double meanComponent(const Scene &elements, cplx center, double radius, int n, bool radial) {
    const ImageSystem sys = buildImageSystem(elements);
    std::vector<double> v;
    for (const cplx &z : circlePoints(center, radius, n)) {
        const cplx q = complexVelocity(sys, z) * std::exp(cplx(0, std::arg(z - center)));
        v.push_back(radial ? q.real() : -q.imag());
    }
    return npSum(v) / double(n) * 2.0 * PI * radius;
}
}  // namespace

double fluxThroughCircle(const Scene &elements, cplx center, double radius, int n) {
    return meanComponent(elements, center, radius, n, true);
}

double circulationAroundCircle(const Scene &elements, cplx center, double radius, int n) {
    return meanComponent(elements, center, radius, n, false);
}

std::pair<double, double> surfaceForces(const Scene &elements, cplx center, double radius, double rho, int n) {
    std::vector<double> theta;
    const std::vector<cplx> z = circlePoints(center, radius, n, &theta);
    const ImageSystem sys = buildImageSystem(elements);
    const double vInf = referenceSpeed(elements).value_or(NAN);
    std::vector<double> ax(static_cast<size_t>(n)), ay(static_cast<size_t>(n));
    for (int i = 0; i < n; ++i) {
        const double w = std::abs(complexVelocity(sys, z[size_t(i)]));
        const double dp = 0.5 * rho * (vInf * vInf - w * w);
        ax[size_t(i)] = dp * std::cos(theta[size_t(i)]);
        ay[size_t(i)] = dp * std::sin(theta[size_t(i)]);
    }
    const double ds = 2.0 * PI * radius / n;
    const double fx = -npSum(ax) * ds, fy = -npSum(ay) * ds;
    cplx fs{};
    for (const Element &e : elements)
        if (e.enabled)
            if (const auto v = freestreamVelocity(e))
                fs += *v;
    const cplx ed = fs / std::abs(fs), elift = cplx(0, 1) * ed, force(fx, fy);
    return {(force * std::conj(elift)).real(), (force * std::conj(ed)).real()};
}

std::vector<Check> verificationChecks() {
    std::vector<Check> rows;
    auto add = [&](const std::string &c, const std::string &q, double analytic, double numeric, const char *how) {
        Check k;
        k.caseName = c;
        k.quantity = q;
        k.analytic = analytic;
        k.numerical = numeric;
        k.how = howTexts().at(how);
        rows.push_back(std::move(k));
    };
    using T = ElementType;
    // 1) uniform flow
    for (double alpha : {0.0, 45.0}) {
        const auto [u, v] = uv({el(T::Uniform, {{"V", 1.0}, {"alpha", alpha}})}, 1.234, -0.567);
        const double a = alpha * PI / 180.0;
        const std::string c = "Uniform, α = " + fmt("%.0f", alpha) + "°";
        add(c, "u", std::cos(a), u, "uniform");
        add(c, "v", std::sin(a), v, "uniform");
    }
    // 2) source, sink, vortex
    const cplx c0(0.5, 0.5);
    for (double m : {2.0, -2.0}) {
        const std::string name = std::string(m > 0 ? "Source" : "Sink") + ", m = " + fmt("%g", m);
        const Scene s{el(T::Source, {{"m", m}, {"x0", c0.real()}, {"y0", c0.imag()}})};
        add(name, "flux ∮V·n ds", m, fluxThroughCircle(s, c0, 1.0), "flux");
        const cplx z = circlePoints(c0, 1.0, 8)[0];
        add(name, "V_r at r = 1", m / (2 * PI), polarComponents(s, z, c0).first, "V_r");
    }
    for (double g : {1.5, -1.5}) {
        const std::string name = "Vortex, Γ = " + fmt("%g", g);
        const Scene s{el(T::Vortex, {{"Gamma", g}, {"x0", c0.real()}, {"y0", c0.imag()}})};
        add(name, "circulation ∮V·ds", g, circulationAroundCircle(s, c0, 1.0), "circulation");
        const cplx z = circlePoints(c0, 1.0, 8)[0];
        add(name, "V_θ at r = 1", g / (2 * PI), polarComponents(s, z, c0).second, "V_θ vortex");
    }
    // 3) cylinder
    const double V = 1.0, A = 1.0, rho = 1.225;
    const Scene cyl{el(T::Uniform, {{"V", V}}), el(T::Doublet, {{"mu", V * A * A}})};
    const cplx z90 = A * std::exp(cplx(0, 90.0 * PI / 180.0));
    const auto [vr, vt] = polarComponents(cyl, z90);
    const std::string cn = "Cylinder (uniform + doublet)";
    add(cn, "V_r on r = a", 0.0, vr, "cylinder");
    add(cn, "V_θ at θ = 90°", -2 * V, vt, "cylinder");
    {
        const auto [u, v] = uv(cyl, z90.real(), z90.imag());
        add(cn, "Cp at θ = 90°", -3.0, 1 - (u * u + v * v) / (V * V), "cylinder");
    }
    {
        const auto [u, v] = uv(cyl, A, 0.0);
        add(cn, "|V| at θ = 0 (stag.)", 0.0, std::hypot(u, v), "cylinder");
    }
    {
        const auto [L, D] = surfaceForces(cyl, {}, A, rho);
        add(cn, "L′ (d'Alembert)", 0.0, L, "dalembert");
        add(cn, "D′ (d'Alembert)", 0.0, D, "dalembert");
    }
    const double gammaCw = 2.0;
    Scene lcyl = cyl;
    lcyl.push_back(el(T::Vortex, {{"Gamma", -gammaCw}}));
    const double ts = std::asin(-gammaCw / (4 * PI * V * A));
    const std::string ln = "Lifting cylinder, Γ_cw = 2";
    {
        const auto [u, v] = uv(lcyl, A * std::cos(ts), A * std::sin(ts));
        add(ln, "|V| at sin θ = −Γ_cw/(4πV∞a)", 0.0, std::hypot(u, v), "lifting stag");
        const auto [L, D] = surfaceForces(lcyl, {}, A, rho);
        add(ln, "L′ = ρ V∞ Γ_cw", rho * V * gammaCw, L, "kutta");
        add(ln, "D′", 0.0, D, "kutta");
    }
    // 4) symmetry walls (method of images)
    {
        const Element wall = el(T::Wall, {{"xw", 0.0}, {"yw", -1.0}, {"theta_w", 0.0}});
        const Scene s{wall, el(T::Uniform, {{"V", 1.0}}), el(T::Source, {{"m", 1.0}, {"x0", -1.0}, {"y0", 0.5}}),
                      el(T::Vortex, {{"Gamma", 1.5}, {"x0", 1.0}}),
                      el(T::Doublet, {{"mu", 0.5}, {"x0", 0.0}, {"y0", 1.0}, {"delta", 30.0}})};
        add("Wall y = −1, mixed scene", "max |V·n| on wall (801 pts)", 0.0, maxVn(s, wall), "wall");
        const Element tilted = el(T::Wall, {{"xw", 0.5}, {"yw", -0.5}, {"theta_w", 35.0}});
        const Scene t{tilted, el(T::Uniform, {{"V", 1.0}, {"alpha", 35.0}}), el(T::Source, {{"m", 1.0}, {"x0", 0.0}, {"y0", 1.0}}),
                      el(T::Vortex, {{"Gamma", -1.0}, {"x0", 1.0}, {"y0", 2.0}})};
        add("Wall θ_w = 35°, mixed scene", "max |V·n| on wall", 0.0, maxVn(t, tilted), "wall");
        const double gamma = 1.0, h = 0.8;
        const auto [u1, v1] = uv({el(T::Wall, {{"yw", 0.0}}), el(T::Vortex, {{"Gamma", gamma}, {"y0", h}})}, 0.0, 0.0);
        (void)v1;
        add("Vortex Γ = 1 at h = 0.8 above wall", "u on wall below vortex", gamma / (PI * h), u1, "vortex wall");
        const double m = 1.0;
        const auto [u2, v2] = uv({el(T::Wall, {{"yw", 0.0}}), el(T::Source, {{"m", m}, {"y0", h}})}, h, 0.0);
        (void)v2;
        add("Source m = 1 at h = 0.8 above wall", "u on wall at x = h", m / (2 * PI * h), u2, "source wall");
        const Element floor = el(T::Wall, {{"yw", 0.0}, {"side", 0}}), upright = el(T::Wall, {{"theta_w", 90.0}, {"side", 1}});
        const Scene corner{floor, upright, el(T::Source, {{"m", 1.0}, {"x0", 1.0}, {"y0", 1.0}})};
        add("90° corner + source (3 images)", "max |V·n| on both walls", 0.0,
            std::max(maxVn(corner, floor), maxVn(corner, upright)), "corner");
        const Element lower = el(T::Wall, {{"yw", 0.0}, {"side", 0}}), upper = el(T::Wall, {{"yw", 2.0}, {"side", 1}});
        const Scene channel{lower, upper, el(T::Source, {{"m", 1.0}, {"y0", 0.7}})};
        add("Channel H = 2 + source (∞ images)", "max |V·n| on both walls", 0.0,
            std::max(maxVn(channel, lower, 30), maxVn(channel, upper, 30)), "channel");
        const auto [u3, v3] = uv(channel, 80.0, 1.0);
        (void)v3;
        add("Channel H = 2 + source (∞ images)", "u far downstream = m/(2H)", 0.25, u3, "channel");
    }
    // 5) sector (wedge) flow
    {
        const Scene sec{el(T::Sector, {{"V", 1.0}, {"theta1", 0.0}, {"theta2", 90.0}})};
        const auto [u, v] = uv(sec, 1.5, 0.5);
        add("Sector β = 90° (n = 2), V = 1", "u = 2Vx at (1.5, 0.5)", 3.0, u, "sector");
        add("Sector β = 90° (n = 2), V = 1", "v = −2Vy at (1.5, 0.5)", -1.0, v, "sector");
        for (double beta : {30.0, 270.0}) {
            const Element sector = el(T::Sector, {{"V", 1.0}, {"x0", 0.5}, {"y0", -0.5}, {"theta1", 20.0}, {"theta2", 20.0 + beta}});
            const cplx dir = std::exp(cplx(0, (20.0 + beta) * PI / 180.0));
            double psiMax = 0, fMax = 0;
            for (double r : linspace(0.05, 4.0, 200)) {
                const cplx F = complexPotential(Scene{sector}, sector.z0() + r * dir);
                psiMax = std::max(psiMax, std::abs(F.imag()));
                fMax = std::max(fMax, std::abs(F));
            }
            add("Sector β = " + fmt("%.0f", beta) + "° (n = " + shortNumber(180 / beta) + ")",
                "max |ψ| / max |F| on 2nd wall", 0.0, psiMax / fMax, "sector psi");
        }
        const double r = 0.81;
        const auto [up, vp] = uv({el(T::Sector, {{"V", 2.0}, {"theta1", 0.0}, {"theta2", 360.0}})}, r * std::cos(1.0),
                                 r * std::sin(1.0));
        add("Plate tip β = 360° (n = 1/2), V = 2", "|V| = (V/2) r^(−1/2), r = 0.81", 1.0 / std::sqrt(r),
            std::hypot(up, vp), "plate tip");
        const Scene both{el(T::Sector, {{"V", 1.0}}), el(T::Source, {{"m", 1.0}, {"x0", 1.0}, {"y0", 1.0}})};
        double worst = 0.0;
        for (double ang : {0.0, 90.0}) {                     // the two sides; the normal is 90° from each side
            const cplx side = std::exp(cplx(0, ang * PI / 180.0));
            std::vector<cplx> z;
            for (double t : linspace(0.05, 6.0, 400))
                z.push_back(t * side);
            worst = std::max(worst, largestVn(both, z, cplx(0, 1) * side));
        }
        add("Sector β = 90° + source (3 images)", "max |V·n| on both walls", 0.0, worst, "sector source");
    }
    return rows;
}

}  // namespace flowy::physics
