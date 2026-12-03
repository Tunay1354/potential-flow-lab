#include "physics/element.h"

#include <cmath>
#include <cstdio>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace flowy::physics {

namespace {
constexpr double INF = std::numeric_limits<double>::infinity();
constexpr double PI = std::numbers::pi;
constexpr double ANGLE_TOL = 1e-9;        // rad: points this close to a sector wall count as inside
}  // namespace

const std::vector<TypeInfo> &allTypes() {
    static const std::vector<TypeInfo> types = {
        {ElementType::Uniform, "uniform", "Uniform flow", false, -1, -1,
         {{"V", "V∞", "Speed", "m/s", 1.0, 0.0, INF, false, {}},
          {"alpha", "α", "Angle", "°", 0.0, -360.0, 360.0, true, {}}}},
        {ElementType::Source, "source", "Source / sink", false, 1, 2,
         {{"m", "m", "Strength", "m²/s", 1.0, -INF, INF, false, {}},
          {"x0", "x₀", "Position x", "m", 0.0, -INF, INF, false, {}},
          {"y0", "y₀", "Position y", "m", 0.0, -INF, INF, false, {}}}},
        {ElementType::Vortex, "vortex", "Vortex", false, 1, 2,
         {{"Gamma", "Γ", "Circulation", "m²/s", 1.0, -INF, INF, false, {}},
          {"x0", "x₀", "Position x", "m", 0.0, -INF, INF, false, {}},
          {"y0", "y₀", "Position y", "m", 0.0, -INF, INF, false, {}}}},
        {ElementType::Doublet, "doublet", "Doublet", false, 1, 2,
         {{"mu", "μ", "Strength", "m³/s", 1.0, -INF, INF, false, {}},
          {"x0", "x₀", "Position x", "m", 0.0, -INF, INF, false, {}},
          {"y0", "y₀", "Position y", "m", 0.0, -INF, INF, false, {}},
          {"delta", "δ", "Orientation", "°", 0.0, -360.0, 360.0, true, {}}}},
        {ElementType::Sector, "sector", "Sector (wedge) flow", false, 1, 2,
         {{"V", "V", "Strength constant", "", 1.0, -INF, INF, false, {}},
          {"x0", "x₀", "Vertex x", "m", 0.0, -INF, INF, false, {}},
          {"y0", "y₀", "Vertex y", "m", 0.0, -INF, INF, false, {}},
          {"theta1", "θ₁", "First wall angle", "°", 0.0, -360.0, 360.0, true, {}},
          {"theta2", "θ₂", "Second wall angle", "°", 90.0, -360.0, 360.0, true, {}}}},
        {ElementType::Wall, "wall", "Symmetry wall", true, 0, 1,
         {{"xw", "x_w", "Point on wall x", "m", 0.0, -INF, INF, false, {}},
          {"yw", "y_w", "Point on wall y", "m", -1.5, -INF, INF, false, {}},
          {"theta_w", "θ_w", "Wall angle", "°", 0.0, -360.0, 360.0, true, {}},
          {"side", "", "Fluid side", "", 0.0, 0.0, 1.0, false,
           {"left of wall direction", "right of wall direction"}}}},
    };
    return types;
}

const TypeInfo &typeInfo(ElementType t) {
    return allTypes()[static_cast<size_t>(t)];
}

const TypeInfo *typeByKey(std::string_view key) {
    for (const auto &t : allTypes())
        if (key == t.key)
            return &t;
    return nullptr;
}

const char *severityName(Severity s) {
    switch (s) {
    case Severity::Error: return "error";
    case Severity::Warning: return "warning";
    case Severity::Info: return "info";
    }
    return "?";
}

Element Element::make(ElementType t) {
    Element e;
    e.type = t;
    const auto &ps = typeInfo(t).params;
    for (size_t i = 0; i < ps.size(); ++i)
        e.v[i] = ps[i].defaultValue;
    return e;
}

double Element::get(std::string_view key) const {
    const auto &ps = info().params;
    for (size_t i = 0; i < ps.size(); ++i)
        if (key == ps[i].key)
            return v[i];
    throw std::out_of_range("unknown parameter " + std::string(key));
}

void Element::set(std::string_view key, double value) {
    const auto &ps = info().params;
    for (size_t i = 0; i < ps.size(); ++i)
        if (key == ps[i].key) {
            v[i] = value;
            return;
        }
    throw std::out_of_range("unknown parameter " + std::string(key));
}

// ------------------------------------------------------------------------------------------------ text
static std::string fmt(const char *f, double x) {
    char buf[64];
    std::snprintf(buf, sizeof buf, f, x);
    return buf;
}

std::string shortNumber(double x) {
    return fmt("%.4g", x);
}

double radians(double deg) {
    return deg * (PI / 180.0);             // as math.radians
}

cplx unitDeg(double deg) {
    // e^{i deg°} with the symmetries of the circle kept exactly: multiples of 90° give exactly 0 / ±1 (a wall at 90°
    // reflects (1, 1) to exactly (−1, 1): deep in a symmetric corner the flow is ~1e-16 and that rounding tilted the
    // lines, V2-06b); 30° gives sin = 0.5 exactly; other angles come from the 0 … 45° part so mirrored angles match
    double r = std::fmod(deg, 360.0);
    if (r < 0)
        r += 360.0;
    if (r >= 360.0)
        r = 0.0;
    const int quadrant = int(r / 90.0);
    const double rem = r - 90.0 * quadrant;               // [0, 90), exact
    double c, s;
    const bool upper = rem > 45.0;
    const double a = upper ? 90.0 - rem : rem;            // [0, 45], exact
    if (a == 0.0) {
        c = 1.0;
        s = 0.0;
    } else if (a == 30.0) {
        c = std::sqrt(3.0) / 2.0;
        s = 0.5;
    } else if (a == 45.0) {
        c = s = std::sqrt(0.5);
    } else {
        c = std::cos(a * (PI / 180.0));
        s = std::sin(a * (PI / 180.0));
    }
    if (upper)
        std::swap(c, s);
    switch (quadrant) {                                   // × i^quadrant
    case 1: return {-s, c};
    case 2: return {-c, -s};
    case 3: return {s, -c};
    default: return {c, s};
    }
}

double normalizeAngle(double deg) {
    double a = std::fmod(deg, 360.0);
    if (a <= -180.0)
        a += 360.0;
    else if (a > 180.0)
        a -= 360.0;
    return a;
}

std::vector<Issue> check(const Element &e) {
    std::vector<Issue> out;
    const auto &ps = e.info().params;
    for (size_t i = 0; i < ps.size(); ++i) {
        const ParamSpec &p = ps[i];
        const double val = e.v[i];
        if (!p.choices.empty()) {
            if (!std::isfinite(val) || val != std::floor(val) || val < 0 || val >= double(p.choices.size()))
                out.push_back({Severity::Error, std::string(p.name) + ": invalid choice " + fmt("%.17g", val) + "."});
            continue;
        }
        if (!std::isfinite(val)) {
            out.push_back({Severity::Error, std::string(p.name) + " (" + p.symbol + ") must be a finite number."});
        } else if (val < p.minimum || val > p.maximum) {
            std::string rule;
            if (std::isinf(p.maximum))
                rule = "≥ " + fmt("%g", p.minimum);
            else if (std::isinf(p.minimum))
                rule = "≤ " + fmt("%g", p.maximum);
            else
                rule = "between " + fmt("%g", p.minimum) + " and " + fmt("%g", p.maximum);
            out.push_back({Severity::Error, std::string(p.name) + " (" + p.symbol + ") must be " + rule + "."});
        }
    }
    auto zero = [&](int idx, const char *what) {
        if (e.v[idx] == 0)
            out.push_back({Severity::Warning, std::string(what) + " = 0: this element has no effect."});
    };
    switch (e.type) {
    case ElementType::Uniform: zero(P::U_V, "V∞"); break;
    case ElementType::Source: zero(P::S_M, "m"); break;
    case ElementType::Vortex: zero(P::VX_GAMMA, "Γ"); break;
    case ElementType::Doublet: zero(P::D_MU, "μ"); break;
    case ElementType::Sector: zero(P::SEC_V, "V"); break;
    case ElementType::Wall: break;
    }
    return out;
}

std::string summary(const Element &e) {
    if (e.type == ElementType::Wall) {
        static const char *SIDES[] = {"left", "right"};
        const int side = (e.v[P::W_SIDE] >= 0 && e.v[P::W_SIDE] <= 1) ? int(e.v[P::W_SIDE]) : 0;
        return "through (" + shortNumber(e.v[P::W_X]) + ", " + shortNumber(e.v[P::W_Y]) + "),  θ_w = "
               + shortNumber(e.v[P::W_THETA]) + "°,  fluid: " + SIDES[side];
    }
    if (e.type == ElementType::Sector) {
        return "V = " + shortNumber(e.v[P::SEC_V]) + ",  vertex (" + shortNumber(e.v[1]) + ", " + shortNumber(e.v[2])
               + "),  θ₁ = " + shortNumber(e.v[P::SEC_T1]) + "°,  θ₂ = " + shortNumber(e.v[P::SEC_T2]) + "°  (β = "
               + shortNumber(sectorBetaDeg(e)) + "°, n = " + shortNumber(sectorN(e)) + ")";
    }
    std::string out;
    const auto &ps = e.info().params;
    const bool hasXY = e.info().posX >= 0 && std::string_view(ps[e.info().posX].key) == "x0";
    for (size_t i = 0; i < ps.size(); ++i) {
        const std::string_view key = ps[i].key;
        std::string part;
        if (key == "x0" && hasXY)
            part = "at (" + shortNumber(e.v[i]) + ", " + shortNumber(e.get("y0")) + ")";
        else if (key == "y0" && hasXY)
            continue;
        else
            part = std::string(ps[i].symbol) + " = " + shortNumber(e.v[i]) + (ps[i].isAngle ? "°" : "");
        if (!out.empty())
            out += ",  ";
        out += part;
    }
    return out;
}

// ------------------------------------------------------------------------------------------------ walls
cplx wallPoint(const Element &w) {
    return {w.v[P::W_X], w.v[P::W_Y]};
}

cplx wallDirection(const Element &w) {
    return unitDeg(w.v[P::W_THETA]);
}

cplx wallNormal(const Element &w) {
    return wallDirection(w) * (w.v[P::W_SIDE] == 0 ? cplx(0, 1) : cplx(0, -1));
}

cplx reflect(const Element &w, cplx z) {
    const cplx d = wallDirection(w);
    return wallPoint(w) + d * d * std::conj(z - wallPoint(w));
}

// ------------------------------------------------------------------------------------------------ sector
double sectorBetaDeg(const Element &s) {
    double b = std::fmod(s.v[P::SEC_T2] - s.v[P::SEC_T1], 360.0);
    if (b < 0)
        b += 360.0;
    if (b <= 1e-9)
        b += 360.0;
    return b;
}

double sectorBeta(const Element &s) {
    return radians(sectorBetaDeg(s));
}

double sectorN(const Element &s) {
    return PI / sectorBeta(s);
}

cplx sectorRot(const Element &s) {
    const double t = radians(s.v[P::SEC_T1]);
    return {std::cos(t), -std::sin(t)};
}

double sectorLocalAngle(const Element &s, cplx z) {
    const cplx zeta = (z - s.z0()) * sectorRot(s);
    const double half = 0.5 * sectorBeta(s);
    return std::arg(zeta * cplx(std::cos(half), -std::sin(half))) + half;
}

double signedDistance(const Element &e, cplx z) {
    if (e.type == ElementType::Wall)
        return ((z - wallPoint(e)) * std::conj(wallNormal(e))).real();
    if (e.type == ElementType::Sector) {
        const cplx rel = z - e.z0();
        double dist = 0;
        bool first = true;
        for (double ang : {e.v[P::SEC_T1], e.v[P::SEC_T2]}) {
            const cplx d = unitDeg(ang);
            const cplx q = rel * std::conj(d);
            const double dk = q.real() >= 0 ? std::abs(q.imag()) : std::abs(rel);
            dist = first ? dk : std::min(dist, dk);
            first = false;
        }
        const double th = sectorLocalAngle(e, z);
        const bool inside = th >= -ANGLE_TOL && th <= sectorBeta(e) + ANGLE_TOL;
        return inside ? dist : -dist;
    }
    return INF;
}

std::optional<bool> fluidRegion(const Element &e, cplx z) {
    if (e.type == ElementType::Wall)
        return signedDistance(e, z) >= 0.0;          // points ON the wall count as fluid
    if (e.type == ElementType::Sector) {
        const double th = sectorLocalAngle(e, z);
        return th >= -ANGLE_TOL && th <= sectorBeta(e) + ANGLE_TOL;
    }
    return std::nullopt;
}

std::optional<std::vector<Element>> impliedWalls(const Element &e) {
    if (e.type != ElementType::Sector)
        return std::nullopt;
    const double b = sectorBetaDeg(e);
    if (b > 180.0 + 1e-9)
        return std::vector<Element>{};
    Element w1 = Element::make(ElementType::Wall);
    w1.v = {e.v[1], e.v[2], e.v[P::SEC_T1], 0.0, 0.0};
    if (std::abs(b - 180.0) <= 1e-9)
        return std::vector<Element>{w1};
    Element w2 = Element::make(ElementType::Wall);
    w2.v = {e.v[1], e.v[2], e.v[P::SEC_T2], 1.0, 0.0};
    return std::vector<Element>{w1, w2};
}

// ------------------------------------------------------------------------------------------------ physics
cplx complexVelocity(const Element &e, cplx z) {
    switch (e.type) {
    case ElementType::Uniform:
        return e.v[P::U_V] * std::exp(cplx(0, -radians(e.v[P::U_ALPHA])));
    case ElementType::Source:
        return (e.v[P::S_M] / (2.0 * PI)) / (z - e.z0());
    case ElementType::Vortex:
        return cplx(0, -e.v[P::VX_GAMMA] / (2.0 * PI)) / (z - e.z0());
    case ElementType::Doublet: {
        const cplx c = e.v[P::D_MU] * unitDeg(e.v[P::D_DELTA]);
        const cplx d = z - e.z0();
        return -c / (d * d);
    }
    case ElementType::Sector: {
        const cplx rot = sectorRot(e);
        const double r = std::abs((z - e.z0()) * rot);
        const double th = sectorLocalAngle(e, z);
        const double n = sectorN(e);
        return n * e.v[P::SEC_V] * rot * std::pow(r, n - 1.0) * std::exp(cplx(0, (n - 1.0) * th));
    }
    case ElementType::Wall:
        return 0.0;
    }
    return 0.0;
}

cplx complexPotential(const Element &e, cplx z) {
    switch (e.type) {
    case ElementType::Uniform:
        return e.v[P::U_V] * std::exp(cplx(0, -radians(e.v[P::U_ALPHA]))) * z;
    case ElementType::Source:
        return (e.v[P::S_M] / (2.0 * PI)) * std::log(z - e.z0());
    case ElementType::Vortex:
        return cplx(0, -e.v[P::VX_GAMMA] / (2.0 * PI)) * std::log(z - e.z0());
    case ElementType::Doublet:
        return e.v[P::D_MU] * unitDeg(e.v[P::D_DELTA]) / (z - e.z0());
    case ElementType::Sector: {
        const double r = std::abs((z - e.z0()) * sectorRot(e));
        const double th = sectorLocalAngle(e, z);
        const double n = sectorN(e);
        return e.v[P::SEC_V] * std::pow(r, n) * std::exp(cplx(0, n * th));
    }
    case ElementType::Wall:
        return 0.0;
    }
    return 0.0;
}

std::vector<cplx> singularPoints(const Element &e) {
    switch (e.type) {
    case ElementType::Source:
    case ElementType::Vortex:
    case ElementType::Doublet:
        return {e.z0()};
    case ElementType::Sector:
        return sectorN(e) < 1.0 - 1e-12 ? std::vector<cplx>{e.z0()} : std::vector<cplx>{};
    default:
        return {};
    }
}

std::vector<cplx> markerPoints(const Element &e) {
    if (e.type == ElementType::Sector)
        return {e.z0()};
    return singularPoints(e);
}

std::optional<cplx> freestreamVelocity(const Element &e) {
    if (e.type != ElementType::Uniform)
        return std::nullopt;
    // (V as a complex number, as NumPy multiplies: the sign of a zero imaginary part matches 1.x, e.g. "α = -0°")
    return std::conj(cplx(e.v[P::U_V], 0.0) * std::exp(cplx(0, -radians(e.v[P::U_ALPHA]))));
}

}  // namespace flowy::physics
