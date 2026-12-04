#include "window/element_specs.h"

namespace flowy {

using physics::ElementType;

namespace {

ParamView number(const char *key, const char *symbol, const char *name, const char *unit, double def,
                 double lo = -1e9, double hi = 1e9, int decimals = 3, double step = 0.1, const char *tip = "") {
    ParamView p;
    p.key = QString::fromLatin1(key);
    p.symbol = QString::fromUtf8(symbol);
    p.name = QString::fromUtf8(name);
    p.unit = QString::fromUtf8(unit);
    p.defaultValue = def;
    p.minimum = lo;
    p.maximum = hi;
    p.decimals = decimals;
    p.step = step;
    p.tooltip = QString::fromUtf8(tip);
    return p;
}

ParamView angle(const char *key, const char *symbol, const char *name, double def, const char *tip = "") {
    return number(key, symbol, name, "°", def, -360, 360, 1, 5, tip);
}

ParamView signedNumber(ParamView p, const char *pos, const char *neg, const char *title) {
    p.signLabels = {QString::fromUtf8(pos), QString::fromUtf8(neg)};
    p.signTitle = QString::fromUtf8(title);
    return p;
}

}  // namespace

const std::vector<ElementView> &elementViews() {
    static const std::vector<ElementView> views{
        {ElementType::Uniform, QStringLiteral("uniform"), QStringLiteral("Uniform flow"), QStringLiteral("Uniform"),
         QStringLiteral("Freestream of speed V∞ at angle α measured from the +x axis. α = 90° gives a vertical flow."),
         QStringLiteral("F(z) = V∞ e<sup>−iα</sup> z"),
         {number("V", "V∞", "Speed", "m/s", 1.0, 0.0, 1e9, 3, 0.1, "Freestream speed (≥ 0)"),
          angle("alpha", "α", "Angle", 0.0, "Flow direction measured from +x axis, counter-clockwise")}},
        {ElementType::Source, QStringLiteral("source"), QStringLiteral("Source / sink"), QStringLiteral("Source"),
         QStringLiteral("Strength |m| = volume flow rate per unit depth. A source pushes fluid out (m > 0), a sink "
                        "pulls it in (m < 0)."),
         QStringLiteral("F(z) = (m / 2π) log(z − z<sub>0</sub>)"),
         {signedNumber(number("m", "|m|", "Strength", "m²/s", 1.0, 0.0, 1e9, 3, 0.1,
                              "Magnitude of the strength; choose source or sink below"),
                       "Source", "Sink", "Type"),
          number("x0", "x<sub>0</sub>", "Position x", "m", 0.0), number("y0", "y<sub>0</sub>", "Position y", "m", 0.0)}},
        {ElementType::Vortex, QStringLiteral("vortex"), QStringLiteral("Vortex"), QStringLiteral("Vortex"),
         QStringLiteral("Point vortex with circulation |Γ|. Counter-clockwise rotation is Γ > 0, clockwise is Γ < 0 "
                        "(course convention)."),
         QStringLiteral("F(z) = −i (Γ / 2π) log(z − z<sub>0</sub>)"),
         {signedNumber(number("Gamma", "|Γ|", "Circulation", "m²/s", 1.0, 0.0, 1e9, 3, 0.1,
                              "Magnitude of the circulation; choose the rotation below"),
                       "Counter-clockwise", "Clockwise", "Rotation"),
          number("x0", "x<sub>0</sub>", "Position x", "m", 0.0), number("y0", "y<sub>0</sub>", "Position y", "m", 0.0)}},
        {ElementType::Doublet, QStringLiteral("doublet"), QStringLiteral("Doublet"), QStringLiteral("Doublet"),
         QStringLiteral("Doublet of strength μ (μ = mε/π). δ rotates the doublet axis; δ = 0 is the orientation used "
                        "in the course notes."),
         QStringLiteral("F(z) = μ e<sup>iδ</sup> / (z − z<sub>0</sub>)"),
         {number("mu", "μ", "Strength", "m³/s", 1.0), number("x0", "x<sub>0</sub>", "Position x", "m", 0.0),
          number("y0", "y<sub>0</sub>", "Position y", "m", 0.0), angle("delta", "δ", "Orientation", 0.0)}},
        {ElementType::Sector, QStringLiteral("sector"), QStringLiteral("Sector (wedge) flow"), QStringLiteral("Sector"),
         QStringLiteral("Flow inside a wedge with vertex z₀; the walls are at θ₁ and θ₂ and the opening angle "
                        "β = θ₂ − θ₁ is measured counter-clockwise (0° < β ≤ 360°). Only defined inside the wedge."),
         QStringLiteral("F(z) = V [(z − z<sub>0</sub>) e<sup>−iθ₁</sup>]<sup>n</sup>,  n = π/β"),
         {signedNumber(number("V", "|V|", "Strength constant", "", 1.0, 0.0, 1e9, 3, 0.1,
                              "Magnitude of V; choose the flow direction below"),
                       "θ₂ wall → θ₁ wall", "θ₁ wall → θ₂ wall", "Direction"),
          number("x0", "x<sub>0</sub>", "Vertex x", "m", 0.0), number("y0", "y<sub>0</sub>", "Vertex y", "m", 0.0),
          angle("theta1", "θ<sub>1</sub>", "First wall angle", 0.0),
          angle("theta2", "θ<sub>2</sub>", "Second wall angle", 90.0)}},
        {ElementType::Wall, QStringLiteral("wall"), QStringLiteral("Symmetry wall"), QStringLiteral("Wall"),
         QStringLiteral("Straight impermeable wall (V·n = 0) enforced with the method of images. Fluid exists only "
                        "on the chosen side."),
         QStringLiteral("F<sub>total</sub>(z) = F(z) + conj F(z*)"),
         {number("xw", "x<sub>w</sub>", "Point on wall x", "m", 0.0),
          number("yw", "y<sub>w</sub>", "Point on wall y", "m", -1.5),
          angle("theta_w", "θ<sub>w</sub>", "Wall angle", 0.0, "Direction of the wall line, measured from the +x axis"),
          [] {
              ParamView p = number("side", "", "Fluid side", "", 0.0, 0, 1, 0, 1);
              p.choices = {QStringLiteral("Left of wall direction"), QStringLiteral("Right of wall direction")};
              return p;
          }()}},
    };
    return views;
}

const ElementView &elementView(ElementType t) {
    for (const ElementView &v : elementViews())
        if (v.type == t)
            return v;
    return elementViews().front();
}

const ElementView *elementView(const QString &key) {
    for (const ElementView &v : elementViews())
        if (v.key == key)
            return &v;
    return nullptr;
}

}  // namespace flowy
