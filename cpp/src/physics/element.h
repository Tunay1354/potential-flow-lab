// element.h — the flow elements (port of 1.x physics/elements/*.py + base.py). No Qt here.
//
// Notation (course notes):  z = x + i y,  F(z) = φ + i ψ (complex potential),  w = dF/dz = u − i v.
// Every element is a type + its parameters (the same names and order as in 1.x, so scene files are shared).
#pragma once

#include <array>
#include <complex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace flowy::physics {

using cplx = std::complex<double>;

enum class ElementType { Uniform, Source, Vortex, Doublet, Sector, Wall };

struct ParamSpec {
    const char *key;             // name in the scene file, e.g. "m", "Gamma"
    const char *symbol;          // symbol in the notes, e.g. "m", "Γ"
    const char *name;            // long name, e.g. "Strength"
    const char *unit;
    double defaultValue;
    double minimum;
    double maximum;
    bool isAngle;                // degrees
    std::vector<const char *> choices;   // non-empty: the value is an index into these
};

struct TypeInfo {
    ElementType type;
    const char *key;             // TYPE in 1.x ("uniform", "source" …)
    const char *name;            // NAME ("Uniform flow" …)
    bool isBoundary;             // walls: no velocity of their own
    int posX, posY;              // indices of the position parameters (−1: no position)
    std::vector<ParamSpec> params;
};

const std::vector<TypeInfo> &allTypes();
const TypeInfo &typeInfo(ElementType t);
const TypeInfo *typeByKey(std::string_view key);     // nullptr if unknown

enum class Severity { Error, Warning, Info };
const char *severityName(Severity s);                 // "error", "warning", "info"

struct Issue {
    Severity severity;
    std::string message;
    bool isError() const { return severity == Severity::Error; }
    bool operator==(const Issue &) const = default;
};

constexpr int MAX_PARAMS = 5;

struct Element {
    ElementType type = ElementType::Uniform;
    bool enabled = true;
    std::array<double, MAX_PARAMS> v{};             // parameters in the order of TypeInfo::params

    static Element make(ElementType t);              // with the default parameters
    const TypeInfo &info() const { return typeInfo(type); }
    double get(std::string_view key) const;          // by parameter key (throws on an unknown key)
    void set(std::string_view key, double value);
    bool isBoundary() const { return info().isBoundary; }
    bool operator==(const Element &) const = default;

    // parameters by name (valid only for the matching type)
    cplx z0() const { return {v[1], v[2]}; }          // source, vortex, doublet, sector (x0, y0)
};

// ---- per-type parameter indices
namespace P {
inline constexpr int U_V = 0, U_ALPHA = 1;
inline constexpr int S_M = 0;
inline constexpr int VX_GAMMA = 0;
inline constexpr int D_MU = 0, D_DELTA = 3;
inline constexpr int SEC_V = 0, SEC_T1 = 3, SEC_T2 = 4;
inline constexpr int W_X = 0, W_Y = 1, W_THETA = 2, W_SIDE = 3;
}  // namespace P

// generic checks from the parameter table + the type's own (strength 0 → "no effect")
std::vector<Issue> check(const Element &e);
// short text for the element list, e.g. "m = 1,  at (0, 0)" (1.x FlowElement.summary)
std::string summary(const Element &e);
std::string shortNumber(double x);                   // f"{x:.4g}"
double normalizeAngle(double deg);                   // into (−180°, 180°]
double radians(double deg);                          // math.radians
cplx unitDeg(double deg);                            // e^{i deg°}, exact at multiples of 90° (and sin 30° = 0.5)

// ---- physics of one element
cplx complexVelocity(const Element &e, cplx z);      // w(z); walls: 0
cplx complexPotential(const Element &e, cplx z);     // F(z); walls: 0
std::vector<cplx> singularPoints(const Element &e);
std::vector<cplx> markerPoints(const Element &e);
std::optional<cplx> freestreamVelocity(const Element &e);   // u + i v at infinity (uniform flow only)

// walls
cplx wallPoint(const Element &w);
cplx wallDirection(const Element &w);
cplx wallNormal(const Element &w);                   // into the fluid
double signedDistance(const Element &e, cplx z);     // walls and sectors: > 0 in the fluid
cplx reflect(const Element &w, cplx z);

// sector (wedge) flow
double sectorBetaDeg(const Element &s);
double sectorBeta(const Element &s);
double sectorN(const Element &s);
cplx sectorRot(const Element &s);                    // e^{−iθ1}
double sectorLocalAngle(const Element &s, cplx z);   // θ' in (β/2 − π, β/2 + π]

// fluid region of one element: nullopt = no restriction
std::optional<bool> fluidRegion(const Element &e, cplx z);
// walls of the element's own geometry (sector sides): nullopt = none; empty = not half-planes (β > 180°)
std::optional<std::vector<Element>> impliedWalls(const Element &e);

}  // namespace flowy::physics
