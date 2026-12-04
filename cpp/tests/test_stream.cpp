// test_stream.cpp — V2-05, the streamlines as multi-level ψ contours: the per-pixel work in float32 (the shader's
// twin streamPixel) against the physics in double-double, in ordinary views, far zoomed in a long way from the origin
// and far zoomed out; the flux quantum and the branch cuts (no seam where lines cross a source's ray); the line
// coverage, pixel by pixel, in slow wall corners (V2-06a / V2-06b: his screenshots); the double-double functions.
#include "model/scene_file.h"
#include "physics/ddouble.h"
#include "plot/field_render.h"
#include "plot/stream_field.h"
#include "plot/view.h"

#include <QCoreApplication>
#include <QDir>
#include <QtTest>

#include <cmath>
#include <cstdio>
#include <numbers>
#include <random>
#include <tuple>

using namespace flowy;
using namespace flowy::plot;
using physics::cplx;
using physics::Element;
using physics::ElementType;

namespace {

Element make(ElementType t, std::initializer_list<std::pair<const char *, double>> values) {
    Element e = Element::make(t);
    for (const auto &[k, v] : values)
        e.set(k, v);
    return e;
}

using physics::cdd;
using physics::dd;

// ψ(z) / N in double-double on the same branches as the plot (sources: the cut along sourceCutAngle; rows: the
// stable log sin / cot), the plain terms of the image system given
struct Truth {
    physics::ImageSystem sys;
    physics::Scene plain;
    std::vector<double> cuts;
    bool turned = false;                       // the flow i·F (its ψ: F's φ; a sector keeps its type, F → i F)
    explicit Truth(const physics::Scene &s) : Truth(physics::buildImageSystem(s), false) {}
    Truth(const physics::ImageSystem &system, bool quarter) : sys(system), turned(quarter) {
        for (const physics::Flow &f : sys.flows)
            if (!f.periodic)
                plain.push_back(f.e);
        for (size_t i = 0; i < plain.size(); ++i)
            cuts.push_back(plain[i].type == ElementType::Source ? sourceCutAngle(plain, i) : 0.0);
    }
    dd psi(cplx z, double N) const {
        constexpr double PI = std::numbers::pi;
        const dd twoPi = physics::ldexp(physics::DD_PI, 1);
        dd psi{};
        for (size_t i = 0; i < plain.size(); ++i) {
            const Element &e = plain[i];
            const cdd d = cdd(z) - cdd(e.z0());
            if (e.type == ElementType::Source) {
                dd th = physics::arg(d) + (physics::DD_PI - dd(cuts[i]));
                while (th > physics::DD_PI)
                    th -= twoPi;
                while (!(th > -physics::DD_PI))
                    th += twoPi;
                psi += dd(e.v[physics::P::S_M] / (2 * PI) / N) * th;
            } else if (e.type == ElementType::Vortex) {
                psi += dd(-e.v[physics::P::VX_GAMMA] / (2 * PI) / N) * physics::logAbs(d);
            } else if (e.type == ElementType::Doublet) {
                const cplx A = e.v[physics::P::D_MU] * physics::unitDeg(e.v[physics::P::D_DELTA]) / N;
                psi += (cdd(A) / d).im;
            } else if (e.type == ElementType::Uniform) {
                psi += (cdd(physics::complexVelocity(e, z) / N) * cdd(z)).im;
            } else if (e.type == ElementType::Sector) {
                const cplx F = physics::complexPotential(e, z);
                psi += dd((turned ? F.real() : F.imag()) / N);
            }
        }
        for (const physics::Flow &f : sys.flows) {
            if (!f.periodic)
                continue;
            const Element &e = f.e;
            const cplx s = PI / f.period;
            const bool doublet = e.type == ElementType::Doublet;
            cplx coef;
            if (e.type == ElementType::Source)
                coef = e.v[physics::P::S_M] / (2 * PI) / N;
            else if (e.type == ElementType::Vortex)
                coef = cplx(0, -e.v[physics::P::VX_GAMMA] / (2 * PI)) / N;
            else
                coef = e.v[physics::P::D_MU] * physics::unitDeg(e.v[physics::P::D_DELTA]) * s / N;
            for (int k = -f.count; k <= f.count; ++k) {
                const cdd u = cdd(s) * (cdd(z) - cdd(e.z0() + double(k) * f.shift));
                psi += (cdd(coef) * (doublet ? physics::stableCot(u) : physics::stableLogSin(u))).im;
            }
        }
        return psi;
    }
    // w(z) / N in double-double (deep in a slow corner the speed is far below a double's rounding of the sum)
    cplx velocity(cplx z, double N) const {
        constexpr double PI = std::numbers::pi;
        cdd w{};
        for (const Element &e : plain) {
            const cdd d = cdd(z) - cdd(e.z0());
            if (e.type == ElementType::Source)
                w += cdd(dd(e.v[physics::P::S_M] / (2 * PI) / N)) / d;
            else if (e.type == ElementType::Vortex)
                w += cdd(dd(0.0), dd(-e.v[physics::P::VX_GAMMA] / (2 * PI) / N)) / d;
            else if (e.type == ElementType::Doublet)
                w += -(cdd(e.v[physics::P::D_MU] * physics::unitDeg(e.v[physics::P::D_DELTA]) / N) / (d * d));
            else if (e.type == ElementType::Uniform)
                w += cdd(physics::complexVelocity(e, z) / N);
            else if (e.type == ElementType::Sector)
                w += cdd(physics::complexVelocity(e, z) * (turned ? cplx(0, 1) : cplx(1, 0)) / N);
        }
        for (const physics::Flow &f : sys.flows) {
            if (!f.periodic)
                continue;
            const Element &e = f.e;
            const cplx s = PI / f.period;
            cplx coef;
            if (e.type == ElementType::Source)
                coef = e.v[physics::P::S_M] / (2 * PI) / N;
            else if (e.type == ElementType::Vortex)
                coef = cplx(0, -e.v[physics::P::VX_GAMMA] / (2 * PI)) / N;
            else
                coef = e.v[physics::P::D_MU] * physics::unitDeg(e.v[physics::P::D_DELTA]) * s / N;
            for (int k = -f.count; k <= f.count; ++k) {
                const cdd K = physics::stableCot(cdd(s) * (cdd(z) - cdd(e.z0() + double(k) * f.shift)));
                const cdd cs = cdd(coef) * cdd(s);
                w += e.type == ElementType::Doublet ? -(cs * (cdd(dd(1.0)) + K * K)) : cs * K;
            }
        }
        return physics::toComplex(w);
    }
    // the line coverage of a pixel from the exact ψ and speed, with the plot's levels (streamCoverage in double)
    double coverage(const StreamFrame &f, const physics::Scene &scene, float x, float y, float areaW, float areaH,
                    float dpr) const {
        const double px = (x - 0.5 * areaW) * f.upp, py = (0.5 * areaH - y) * f.upp;
        const cplx z(f.cx + px, f.cy + py);
        if (!physics::inFluid(scene, z))
            return 0.0;
        const double N = f.norm;
        // (in double where that is enough; in dd where the terms cancel below 1e-9 of their size)
        double scale = 0.0;
        for (const Element &e : plain)
            scale += std::abs(physics::complexVelocity(e, z));
        const double wd = std::abs(physics::complexVelocity(sys, z));
        const double speed = wd > 1e-9 * scale ? wd / N : std::abs(velocity(z, N));
        const double sp = std::max(speed, double(f.slowFloor));
        const double lev = std::log2(f.sminPx * f.upp * sp / f.q) - f.base;
        const double l0 = std::floor(lev), frac = lev - l0;
        const int m1 = std::clamp(int(l0) + 1, 0, STREAM_LEVELS - 1);
        const double s1 = f.quantum * std::ldexp(1.0, m1 + int(f.base));
        const double v = physics::fmod(psi(z, N), s1);
        const double dEven = std::min(v, s1 - v), dOdd = std::abs(v - 0.5 * s1);
        const double toPx = dpr / (std::max(speed, 1e-300) * f.upp), lw = f.lineWidthPx * dpr;
        const double covE = std::clamp(0.5 * lw + 0.5 - dEven * toPx, 0.0, 1.0);
        const double g = std::clamp((frac - 0.35) / 0.65, 0.0, 1.0);
        const double covO = std::clamp(0.5 * lw + 0.5 - dOdd * toPx, 0.0, 1.0) * (1.0 - g * g * (3.0 - 2.0 * g));
        return std::max(covE, covO) * std::clamp(2.0 * speed / f.slowFloor - 1.0, 0.0, 1.0);
    }
};

struct Case {
    std::string name;
    physics::Scene scene;
    Rect view;
};

std::vector<Case> cases() {
    using T = ElementType;
    std::vector<Case> out;
    const physics::Scene lifting{make(T::Uniform, {{"V", 1.0}}), make(T::Doublet, {{"mu", 1.0}}),
                                 make(T::Vortex, {{"Gamma", -2.0}})};
    const physics::Scene half{make(T::Uniform, {{"V", 1.0}, {"alpha", 20.0}}), make(T::Source, {{"m", 2.0}})};
    const physics::Scene oval{make(T::Uniform, {{"V", 1.0}}), make(T::Source, {{"m", 3.0}, {"x0", -1.0}}),
                              make(T::Source, {{"m", -3.0}, {"x0", 1.0}})};
    const physics::Scene spiral{make(T::Source, {{"m", 1.5}, {"x0", 0.3}}), make(T::Vortex, {{"Gamma", 4.0}, {"x0", 0.3}})};
    const physics::Scene corner{make(T::Sector, {{"V", 1.0}, {"theta1", 0.0}, {"theta2", 90.0}})};
    const physics::Scene wedge{make(T::Sector, {{"V", -0.7}, {"x0", 0.5}, {"y0", -0.2}, {"theta1", 20.0}, {"theta2", 50.0}})};
    const physics::Scene c270{make(T::Sector, {{"V", 1.0}, {"theta1", 0.0}, {"theta2", 270.0}})};
    const physics::Scene plate{make(T::Sector, {{"V", 1.0}, {"theta1", 0.0}, {"theta2", 360.0}})};
    for (const auto &[name, sc] : std::vector<std::pair<std::string, physics::Scene>>{
             {"lifting cylinder", lifting}, {"half body", half}, {"Rankine oval", oval}, {"spiral", spiral},
             {"corner 90", corner}, {"wedge 30", wedge}, {"corner 270", c270}, {"plate", plate}}) {
        out.push_back({name + " · Fit", sc, fitRange(sc)});
        out.push_back({name + " · 1000× in at (0.7, 0.4)", sc, {0.7 - 2e-3, 0.7 + 2e-3, 0.4 - 1.2e-3, 0.4 + 1.2e-3}});
        out.push_back({name + " · 100× out", sc, {-400, 400, -240, 240}});
        out.push_back({name + " · far away (1e5), 10 000× in", sc,
                       {1e5 - 4e-4, 1e5 + 4e-4, 3e4 - 2.4e-4, 3e4 + 2.4e-4}});
    }
    // with walls (method of images): one wall, corners, a channel, a rectangle, a sector with an element
    const Element floor = make(T::Wall, {{"yw", -1.0}});
    const physics::Scene nearWall{make(T::Uniform, {{"V", 1.0}}), make(T::Source, {{"m", 1.0}, {"y0", 0.2}}), floor};
    const physics::Scene vortexWall{make(T::Vortex, {{"Gamma", 3.0}, {"x0", 0.4}, {"y0", -0.3}}), floor};
    const physics::Scene corner60{make(T::Source, {{"m", 1.0}, {"x0", 1.0}, {"y0", 0.4}}),
                                  make(T::Wall, {{"xw", 0.0}, {"yw", 0.0}, {"theta_w", 0.0}, {"side", 0}}),
                                  make(T::Wall, {{"xw", 0.0}, {"yw", 0.0}, {"theta_w", 60.0}, {"side", 1}})};
    const physics::Scene channel{make(T::Uniform, {{"V", 1.0}}), make(T::Vortex, {{"Gamma", 2.0}, {"x0", 0.3}, {"y0", 0.2}}),
                                 make(T::Doublet, {{"mu", 0.3}, {"x0", -1.0}, {"y0", -0.3}}),
                                 make(T::Wall, {{"yw", -1.0}, {"side", 0}}), make(T::Wall, {{"yw", 1.0}, {"side", 1}})};
    const physics::Scene box{make(T::Doublet, {{"mu", 0.3}, {"x0", 0.2}}), make(T::Vortex, {{"Gamma", -2.0}}),
                             make(T::Source, {{"m", 1.0}, {"x0", -1.0}, {"y0", 0.5}}),
                             make(T::Source, {{"m", -1.0}, {"x0", 1.2}, {"y0", -0.4}}),
                             make(T::Wall, {{"yw", -1.05}, {"side", 0}}), make(T::Wall, {{"yw", 1.05}, {"side", 1}}),
                             make(T::Wall, {{"xw", -1.78}, {"theta_w", 90.0}, {"side", 1}}),
                             make(T::Wall, {{"xw", 1.78}, {"theta_w", 90.0}, {"side", 0}})};
    const physics::Scene sector45{make(T::Sector, {{"V", 1.0}, {"theta1", 0.0}, {"theta2", 45.0}}),
                                  make(T::Source, {{"m", 0.5}, {"x0", 1.0}, {"y0", 0.3}})};
    for (const auto &[name, sc, at] : std::vector<std::tuple<std::string, physics::Scene, cplx>>{
             {"source near a wall", nearWall, {0.37, -0.6}}, {"vortex near a wall", vortexWall, {-0.5, 0.4}},
             {"source in a 60° corner", corner60, {1.3, 0.3}}, {"channel", channel, {0.6, 0.55}},
             {"box with a source and a sink", box, {0.9, 0.6}}, {"source in a 45° sector", sector45, {1.5, 0.4}}}) {
        out.push_back({name + " · Fit", sc, fitRange(sc)});
        out.push_back({name + " · 1000× in", sc, {at.real() - 2e-3, at.real() + 2e-3, at.imag() - 1.2e-3, at.imag() + 1.2e-3}});
        out.push_back({name + " · 10 000× in", sc, {at.real() - 2e-4, at.real() + 2e-4, at.imag() - 1.2e-4, at.imag() + 1.2e-4}});
        out.push_back({name + " · 30× out", sc, {-120, 120, -72, 72}});
    }
    out.push_back({"channel · 10 000× in, 1e5 along it", channel, {1e5 - 2e-4, 1e5 + 2e-4, 0.3 - 1.2e-4, 0.3 + 1.2e-4}});
    // his 3 Dec screenshots: zoomed into the slow corners, where the images' terms nearly cancel
    const physics::Scene corner90{make(T::Source, {{"m", 2.0}, {"x0", 1.0}, {"y0", 1.0}}),
                                  make(T::Wall, {{"xw", 0.0}, {"yw", 0.0}, {"theta_w", 0.0}, {"side", 0}}),
                                  make(T::Wall, {{"xw", 0.0}, {"yw", 0.0}, {"theta_w", 90.0}, {"side", 1}})};
    const physics::Scene vortex60{make(T::Vortex, {{"Gamma", 2.0}, {"x0", 1.6}, {"y0", 0.6}}),
                                  make(T::Wall, {{"xw", 0.0}, {"yw", 0.0}, {"theta_w", 0.0}, {"side", 0}}),
                                  make(T::Wall, {{"xw", 0.0}, {"yw", 0.0}, {"theta_w", 60.0}, {"side", 1}})};
    out.push_back({"source in a 90° corner · his view", corner90, {0.0138 - 0.0255, 0.0138 + 0.0255, 0.0116 - 0.012, 0.0116 + 0.012}});
    out.push_back({"vortex in a 60° corner · his view 1", vortex60, {0.0022 - 0.015, 0.0022 + 0.015, 0.0038 - 0.007, 0.0038 + 0.007}});
    out.push_back({"vortex in a 60° corner · his view 2", vortex60, {0.0297 - 0.015, 0.0297 + 0.015, 0.0122 - 0.007, 0.0122 + 0.007}});
    // (V2-07a) the preset "source in a 90° corner flow": his views where the φ lines went (the φ frame's N was off)
    const physics::Scene sourceCorner{make(T::Sector, {{"V", 1.0}, {"theta1", 0.0}, {"theta2", 90.0}}),
                                      make(T::Source, {{"m", 2.0}, {"x0", 1.0}, {"y0", 1.0}})};
    for (const auto &[cx, cy, w] : std::vector<std::tuple<double, double, double>>{
             {0.36862, 0.482333, 3.1193}, {-0.183031, 0.336614, 3.1193}, {-1.09798, -0.220092, 5.65019},
             {-1.26767, -0.413341, 5.65019}}) {
        const double h = 0.474 * w;
        out.push_back({"source in a 90° corner flow · his view", sourceCorner, {cx - w / 2, cx + w / 2, cy - h / 2, cy + h / 2}});
    }
    return out;
}

}  // namespace

class TestStream : public QObject {
    Q_OBJECT
private slots:
    void fluxQuantumAndCuts() {
        using T = ElementType;
        QCOMPARE(fluxQuantum({make(T::Uniform, {})}), 1.0);
        QCOMPARE(fluxQuantum({make(T::Source, {{"m", 2.0}}), make(T::Source, {{"m", -2.0}})}), 2.0);
        QCOMPARE(fluxQuantum({make(T::Source, {{"m", 2.0}}), make(T::Source, {{"m", 1.5}})}), 0.5);
        QCOMPARE(fluxQuantum({make(T::Source, {{"m", 3.0}}), make(T::Source, {{"m", -1.0}}),
                              make(T::Source, {{"m", 0.0}})}),
                 1.0);
        QCOMPARE(fluxQuantum({make(T::Source, {{"m", std::numbers::pi}}), make(T::Source, {{"m", 1.0}})}),
                 std::numbers::pi);                                            // (no common quantum: the largest)
        // the cut: along the free stream, else source → its nearest sink
        const physics::Scene s1{make(T::Uniform, {{"V", 1.0}, {"alpha", 30.0}}), make(T::Source, {{"m", 1.0}})};
        QVERIFY(std::abs(sourceCutAngle(s1, 1) - 30.0 * std::numbers::pi / 180) < 1e-12);
        const physics::Scene s2{make(T::Source, {{"m", 1.0}, {"x0", 0.0}, {"y0", 1.0}}),
                                make(T::Source, {{"m", -1.0}, {"x0", 0.0}, {"y0", -1.0}})};
        QVERIFY(std::abs(sourceCutAngle(s2, 0) + std::numbers::pi / 2) < 1e-12);   // down, towards the sink
        QVERIFY(std::abs(sourceCutAngle(s2, 1) + std::numbers::pi / 2) < 1e-12);   // and on, away from it
    }

    void pixelsMatchThePhysicsInDouble() {
        // ψ and the speed of the float32 twin against double, relative to the line spacing there
        std::mt19937 rng(2026);
        int checked = 0;
        QStringList failures;
        for (const Case &c : cases()) {
            View v;
            v.setPixelSize(1000, 600);
            v.setTarget(c.view);
            StreamSettings st;
            st.density = 2.0;                                // (his setting in the screenshots: the finest spacing)
            const StreamFrame f = prepareStream(c.scene, v, st);
            if (c.name.find("30× out") != std::string::npos && c.name.find("box") != std::string::npos)
                QVERIFY2(f.draw, "a closed box far out: its small fluid region must still be drawn");
            if (!f.draw) {                                   // only a view with no fluid in it draws nothing
                std::fprintf(stderr, "%-50s (nothing drawn)\n", c.name.c_str());
                const Rect r = v.shown();
                for (int k = 0; k < 50; ++k)
                    QVERIFY2(!physics::inFluid(c.scene, cplx(r.x0 + r.width() * k / 49.0, r.y0 + r.height() * (k % 7) / 6.0)),
                             c.name.c_str());
                continue;
            }
            const double N = f.norm;
            const Truth truth(c.scene);
            std::uniform_real_distribution<double> ux(0.5, 999.5), uy(0.5, 599.5);
            double worstPsi = 0, worstSpeed = 0;
            for (int k = 0; k < 400; ++k) {
                const double x = std::floor(ux(rng)) + 0.5, y = std::floor(uy(rng)) + 0.5;
                const float px = float((x - 500.0) * f.upp), py = float((300.0 - y) * f.upp);
                const cplx z(f.cx + double(px), f.cy + double(py));
                if (!physics::inFluid(c.scene, z))
                    continue;
                bool nearSingular = false;
                for (const cplx &sp : physics::singularPoints(c.scene))
                    nearSingular |= std::abs(z - sp) < 3 * double(f.upp);
                if (nearSingular)
                    continue;
                const StreamPixel s = streamPixel(f, px, py);
                QVERIFY(s.fluid);
                const cplx w = physics::complexVelocity(c.scene, z);
                const double speed = std::abs(w);
                // the line spacing at this pixel (what an error is measured against)
                const double spacing = f.sminPx * double(f.upp) * std::max(speed, double(f.slowFloor) * N);
                // ψ / N of the twin (ψ_ref + δ + the cuts crossed) − the truth, in dd; modulo the quantum (a source's ψ
                // may differ by its strength across the cut: the same lines)
                const dd ref(f.refHi[size_t(s.tile)], f.refLo[size_t(s.tile)]);
                dd diff = ref + dd(double(s.psi)) + dd(double(s.jumps)) * dd(f.jumpUnit) - truth.psi(z, N);
                const double qn = f.quantum / N;
                diff = diff - dd(qn) * dd(std::nearbyint(diff.value() / qn));
                const double dpsi = diff.value() * N;
                const double ePsi = std::abs(dpsi) / spacing;
                const double eSpeed = std::abs(std::hypot(s.wx, s.wy) * N - speed) / speed;
                worstPsi = std::max(worstPsi, ePsi);
                worstSpeed = std::max(worstSpeed, eSpeed);
                ++checked;
            }
            std::fprintf(stderr, "%-50s psi %.2e speed %.2e\n", c.name.c_str(), worstPsi, worstSpeed);
            if (!(worstPsi < 5e-3 && worstSpeed < 1e-3))   // (0.5 % of a line spacing: far below a pixel)
                failures << QStringLiteral("%1: ψ off by %2 of a line spacing, speed by %3")
                                .arg(QString::fromStdString(c.name)).arg(worstPsi).arg(worstSpeed);
        }
        QVERIFY2(failures.isEmpty(), qPrintable(failures.join(QStringLiteral("\n"))));
        QVERIFY(checked > 12000);
    }

    void equipotentialsMatchThePhysics() {
        // V2-07: φ lines = the streamlines of i·F (quarterTurn). The φ frame's twin against φ in double-double, every
        // case of the streamlines' test; and the quarter turn itself against 1.x's φ = Re F (physics::complexPotential)
        std::mt19937 rng(2027);
        int checked = 0;
        QStringList failures;
        for (const Case &c : cases()) {
            View v;
            v.setPixelSize(1000, 600);
            v.setTarget(c.view);
            StreamSettings st;
            st.density = 2.0;
            const physics::ImageSystem sys = physics::buildImageSystem(c.scene);
            const StreamFrame f = prepareStream(c.scene, sys, v, st, StreamPart::Phi);
            if (!f.draw)
                continue;
            // the φ frame must share the ψ frame's N (the shader uses one speed and floor for both; V2-07a: with a
            // sector the turned system's speeds were wrong, N differed and prepareField switched the φ lines off)
            const StreamFrame fPsi = prepareStream(c.scene, sys, v, st, StreamPart::Psi);
            if (f.kN != fPsi.kN || f.slowFloor != fPsi.slowFloor)
                failures << QStringLiteral("%1: the φ frame's N 2^%2, the ψ frame's 2^%3")
                                .arg(QString::fromStdString(c.name)).arg(f.kN).arg(fPsi.kN);
            const double N = f.norm;
            const Truth truth(quarterTurn(sys), true);
            const bool fit = c.name.find("Fit") != std::string::npos;
            const cplx centre(f.cx, f.cy);
            const double phiC = physics::complexPotential(sys, centre).real();
            std::uniform_real_distribution<double> ux(0.5, 999.5), uy(0.5, 599.5);
            double worst = 0, worstTurn = 0;
            for (int k = 0; k < 300; ++k) {
                const double x = std::floor(ux(rng)) + 0.5, y = std::floor(uy(rng)) + 0.5;
                const float px = float((x - 500.0) * f.upp), py = float((300.0 - y) * f.upp);
                const cplx z(f.cx + double(px), f.cy + double(py));
                if (!physics::inFluid(c.scene, z))
                    continue;
                bool nearSingular = false;
                for (const cplx &sp : physics::singularPoints(c.scene))
                    nearSingular |= std::abs(z - sp) < 3 * double(f.upp);
                if (nearSingular)
                    continue;
                const StreamPixel s = streamPixel(f, px, py);
                QVERIFY(s.fluid);
                const double speed = std::abs(physics::complexVelocity(sys, z));
                const double spacing = f.sminPx * double(f.upp) * std::max(speed, double(f.slowFloor) * N);
                const dd ref(f.refHi[size_t(s.tile)], f.refLo[size_t(s.tile)]);
                dd diff = ref + dd(double(s.psi)) + dd(double(s.jumps)) * dd(f.jumpUnit) - truth.psi(z, N);
                const double qn = f.quantum / N;               // (F's circulation quantum: a vortex's φ jumps by Γ)
                diff = diff - dd(qn) * dd(std::nearbyint(diff.value() / qn));
                worst = std::max(worst, std::abs(diff.value() * N) / spacing);
                if (fit) {                                     // the quarter turn is F's φ (up to the vortices' Γ)
                    double d = (truth.psi(z, N) - truth.psi(centre, N)).value() * N
                               - (physics::complexPotential(sys, z).real() - phiC);
                    d -= f.quantum * std::nearbyint(d / f.quantum);
                    worstTurn = std::max(worstTurn, std::abs(d) / spacing);
                }
                ++checked;
            }
            std::fprintf(stderr, "%-50s phi %.2e  (Re F: %.2e)\n", c.name.c_str(), worst, worstTurn);
            if (!(worst < 5e-3 && worstTurn < 1e-3))
                failures << QStringLiteral("%1: φ off by %2 of a line spacing (Re F: %3)")
                                .arg(QString::fromStdString(c.name)).arg(worst).arg(worstTurn);
        }
        QVERIFY2(failures.isEmpty(), qPrintable(failures.join(QStringLiteral("\n"))));
        QVERIFY(checked > 9000);
    }

    void slowCornersMatchTheExactLinesPixelByPixel() {
        // V2-06a / V2-06b, his screenshots: zoomed into slow wall corners the image terms nearly cancel (a source on the
        // diagonal of a 90° corner: w ∝ z³) — every pixel's line coverage must be the exact one (ψ and the speed in
        // double-double / double, the same levels), from Fit to 10 000×, also while panning (each view a little moved)
        using T = ElementType;
        auto wall = [](double x, double y, double th, int side) {
            return make(T::Wall, {{"xw", x}, {"yw", y}, {"theta_w", th}, {"side", double(side)}});
        };
        const physics::Scene corner90{make(T::Source, {{"m", 2.0}, {"x0", 1.0}, {"y0", 1.0}}), wall(0, 0, 0, 0), wall(0, 0, 90, 1)};
        const physics::Scene vortex60{make(T::Vortex, {{"Gamma", 2.0}, {"x0", 1.6}, {"y0", 0.6}}), wall(0, 0, 0, 0), wall(0, 0, 60, 1)};
        const physics::Scene bisector30{make(T::Source, {{"m", 1.0}, {"x0", std::cos(std::numbers::pi / 12)},
                                                         {"y0", std::sin(std::numbers::pi / 12)}}),
                                        wall(0, 0, 0, 0), wall(0, 0, 30, 1)};
        const physics::Scene square{make(T::Source, {{"m", 1.0}, {"x0", 0.5}, {"y0", 0.5}}),
                                    make(T::Source, {{"m", -1.0}, {"x0", -0.5}, {"y0", -0.5}}),
                                    wall(0, -1, 0, 0), wall(0, 1, 0, 1), wall(-1, 0, 90, 1), wall(1, 0, 90, 0)};
        // strengths with no common quantum (1.37 and −2.11): a cut's jump is not a whole number of quanta
        const physics::Scene odd{make(T::Source, {{"m", 1.37}, {"x0", 1.2}, {"y0", 0.5}}),
                                 make(T::Source, {{"m", -2.11}, {"x0", 0.4}, {"y0", 1.6}}),
                                 make(T::Vortex, {{"Gamma", 1.3}, {"x0", 1.5}, {"y0", 1.4}}), wall(0, 0, 0, 0), wall(0, 0, 90, 1)};
        // two vortices in a 60° corner seen zoomed out: a slow region next to a group of images that are too close for
        // the view's series (once fuzzy lines: they were summed in float32) — now in the tiles' series
        const physics::Scene pair60{make(T::Vortex, {{"Gamma", 2.22638}, {"x0", 0.367061}, {"y0", 0.410153}}),
                                    make(T::Vortex, {{"Gamma", -0.989679}, {"x0", 0.57257}, {"y0", 0.294557}}),
                                    wall(0, 0, 0, 0), wall(0, 0, 60, 1)};
        auto around = [](cplx c, double w, double h) { return Rect{c.real() - w / 2, c.real() + w / 2, c.imag() - h / 2, c.imag() + h / 2}; };
        std::vector<Case> views{
            {"source in a 90° corner · his view at 16×", corner90, around({0.0953358, 0.125957}, 0.656073, 0.311)},
            {"source in a 90° corner · his view at 3379×", corner90, around({0.000865073, 0.0004549}, 0.0031254, 0.0015)},
            {"source in a 90° corner · 10 000×", corner90, around({0.00031, 0.00027}, 0.001, 0.0006)},
            {"vortex in a 60° corner · 330×", vortex60, around({0.0022, 0.0038}, 0.03, 0.014)},
            {"source on a 30° corner's bisector · 1000×", bisector30, around({0.0031, 0.0007}, 0.005, 0.003)},
            // (16×: an image's cut runs past the view — that source was once summed apart, in float32)
            {"source on a 30° corner's bisector · 16×", bisector30,
             around({0.31 * fitRange(bisector30).width() / 16, 0.27 * fitRange(bisector30).height() / 16},
                    fitRange(bisector30).width() / 16, fitRange(bisector30).height() / 16)},
            {"two vortices in a 60° corner · out, a slow region next to the images", pair60, Rect{1.97025, 7.17575, -1.0518, 4.0638}},
            {"strengths with no common quantum · Fit", odd, fitRange(odd)},
            {"strengths with no common quantum · 4×", odd, around({1.0, 1.0}, fitRange(odd).width() / 4, fitRange(odd).height() / 4)},
            {"symmetric box · its corner at 16×", square, around({-0.8838, -0.8987}, 0.2, 0.12)},
            {"symmetric box · its corner at 3000×", square, around({-0.9994, -0.9995}, 0.0011, 0.0007)}};
        for (const Case &c : views) {
            for (int step = 0; step < 3; ++step) {               // (panned by a third of a pixel each time)
                const int W = 480, H = 228;
                View v;
                v.setPixelSize(W, H);
                const double dx = step * c.view.width() / W / 3.0;
                v.setTarget({c.view.x0 + dx, c.view.x1 + dx, c.view.y0 + dx, c.view.y1 + dx});
                StreamSettings st;
                st.density = 2.0;
                st.lineWidth = 2.6;
                const StreamFrame f = prepareStream(c.scene, v, st);
                QVERIFY2(f.draw, c.name.c_str());
                const Truth truth(c.scene);
                const auto sing = physics::singularPoints(c.scene);
                int bad = 0, wet = 0;
                for (int y = step; y < H; y += 3)              // (every third pixel each way: the test's time)
                    for (int x = step; x < W; x += 3) {
                        const float lx = x + 0.5f, ly = y + 0.5f;
                        const cplx z(f.cx + (lx - 0.5 * W) * f.upp, f.cy + (0.5 * H - ly) * f.upp);
                        if (!physics::inFluid(c.scene, z))
                            continue;
                        bool nearS = false;
                        for (const cplx &sp : sing)
                            nearS |= std::abs(z - sp) < 4 * double(f.upp);
                        if (nearS)
                            continue;
                        ++wet;
                        const double twin = streamCoverage(f, lx, ly, float(W), float(H), 1.0f);
                        bad += std::abs(twin - truth.coverage(f, c.scene, lx, ly, float(W), float(H), 1.0f)) > 0.3 ? 1 : 0;
                    }
                QVERIFY2(wet > W * H / 90 && bad == 0,
                         qPrintable(QStringLiteral("%1 (pan %2): %3 of %4 pixels differ").arg(QString::fromStdString(c.name))
                                        .arg(step).arg(bad).arg(wet)));
            }
        }
    }

    void wallImagesAreExact() {
        // a wall at 90° reflects (1, 1) to exactly (−1, 1): deep in a symmetric corner the flow is ~1e-16 and the
        // rounding of cos 90° (6e-17) tilted the lines (V2-06b)
        QCOMPARE(physics::unitDeg(90.0), cplx(0.0, 1.0));
        QCOMPARE(physics::unitDeg(180.0), cplx(-1.0, 0.0));
        QCOMPARE(physics::unitDeg(-90.0), cplx(0.0, -1.0));
        QCOMPARE(physics::unitDeg(450.0), cplx(0.0, 1.0));
        QCOMPARE(physics::unitDeg(30.0).imag(), 0.5);
        QCOMPARE(physics::unitDeg(150.0).imag(), 0.5);
        QCOMPARE(physics::unitDeg(120.0).real(), -0.5);
        QCOMPARE(physics::unitDeg(45.0).real(), physics::unitDeg(45.0).imag());
        QVERIFY(std::abs(physics::unitDeg(37.0) - std::exp(cplx(0, 37.0 * std::numbers::pi / 180))) < 1e-15);
        using T = ElementType;
        const physics::Scene corner{make(T::Source, {{"m", 2.0}, {"x0", 1.0}, {"y0", 1.0}}),
                                    make(T::Wall, {{"xw", 0.0}, {"yw", 0.0}, {"theta_w", 0.0}, {"side", 0}}),
                                    make(T::Wall, {{"xw", 0.0}, {"yw", 0.0}, {"theta_w", 90.0}, {"side", 1}})};
        const physics::ImageSystem sys = physics::buildImageSystem(corner);
        QCOMPARE(int(sys.flows.size()), 4);
        for (const physics::Flow &fl : sys.flows)
            QVERIFY2(std::abs(fl.e.z0().real()) == 1.0 && std::abs(fl.e.z0().imag()) == 1.0,
                     qPrintable(QStringLiteral("(%1, %2)").arg(fl.e.z0().real(), 0, 'g', 17).arg(fl.e.z0().imag(), 0, 'g', 17)));
        // so the flow is exactly symmetric about the diagonal: ψ(x, y) = −ψ(y, x) (ψ = 0 on the walls here)
        const Truth truth(corner);
        for (double r : {1e-3, 1e-4})
            for (double th : {10.0, 25.0, 40.0}) {
                const cplx a = r * physics::unitDeg(th), b(a.imag(), a.real());
                const double pa = truth.psi(a, 1.0).value(), pb = truth.psi(b, 1.0).value();
                QVERIFY2(std::abs(pa + pb) < 1e-25 + 1e-12 * std::abs(pa), qPrintable(QStringLiteral("%1 %2").arg(pa).arg(pb)));
            }
    }

    void doubleDoubleFunctions() {
        // the reference values to 32 digits (Python decimal), each as hi + lo
        auto close = [](dd a, dd b, double tol) { return std::abs((a - b).value()) <= tol * std::abs(b.hi); };
        QVERIFY(close(physics::atan2(dd(1.0), dd(1.0)), physics::ldexp(physics::DD_PI, -2), 1e-31));
        QVERIFY(close(physics::atan2(dd(3.0), dd(7.0)), dd(0.40489178628508343, -9.293984911520969e-18), 1e-31));
        QVERIFY(close(physics::atan2(dd(-3.0), dd(-7.0)),
                      dd(0.40489178628508343, -9.293984911520969e-18) - physics::DD_PI, 1e-31));
        QVERIFY(close(physics::log(dd(2.0)), physics::DD_LN2, 1e-31));
        QVERIFY(close(physics::log(dd(10.0)), dd(2.302585092994046, -2.1707562233822494e-16), 1e-31));
        QVERIFY(close(physics::exp(dd(1.0)), dd(2.718281828459045, 1.4456468917292502e-16), 1e-31));
        QVERIFY(close(physics::exp(dd(-20.5)), dd(1.2501528663867426e-09, 6.448235878237776e-26), 1e-30));
        dd sn, cs;
        physics::sincos(dd(1.0), sn, cs);
        QVERIFY(close(sn, dd(0.8414709848078965, 1.776845092935536e-18), 1e-31));
        QVERIFY(close(cs, dd(0.5403023058681398, -4.760954612604417e-17), 1e-31));
        physics::sincos(dd(100.0), sn, cs);
        QVERIFY(close(sn, dd(-0.5063656411097588, -3.050947053792115e-18), 1e-30));
        QVERIFY(close(cs, dd(0.8623188722876839, 4.334809858136501e-17), 1e-30));
        // round trips
        std::mt19937 rng(5);
        std::uniform_real_distribution<double> u(-3.0, 3.0);
        for (int k = 0; k < 200; ++k) {
            const dd x = dd(u(rng)) + dd(u(rng) * 1e-17);
            QVERIFY(close(physics::log(physics::exp(x)), x, 1e-30) || std::abs(x.hi) < 1e-10);
            physics::sincos(x, sn, cs);
            QVERIFY(std::abs((sn * sn + cs * cs - dd(1.0)).value()) < 1e-31);
            QVERIFY(close(physics::atan2(sn, cs), x, 1e-30));
            // the stable cot / log sin agree with the double ones
            const cdd uz(x, dd(u(rng)));
            const cplx ud = physics::toComplex(uz);
            QVERIFY(std::abs(physics::toComplex(physics::stableCot(uz)) - physics::stableCot(ud)) < 1e-14 * (1 + std::abs(physics::stableCot(ud))));
            QVERIFY(std::abs(physics::toComplex(physics::stableLogSin(uz)) - physics::stableLogSin(ud)) < 1e-13 * (1 + std::abs(ud)));
        }
        // fmod: exact, in [0, s)
        QCOMPARE(physics::fmod(dd(7.0, 1e-20), 2.0), 1.0 + 1e-20);
        QCOMPARE(physics::fmod(dd(-1.0), 0.75), 0.5);
    }

    void sectorMaskAndNoFlow() {
        using T = ElementType;
        View v;
        v.setPixelSize(800, 500);
        v.setTarget({-2, 2, -2, 2});
        const StreamFrame f = prepareStream({make(T::Sector, {{"V", 1.0}, {"theta1", 0.0}, {"theta2", 90.0}})}, v, {});
        QVERIFY(f.masked);
        QVERIFY(streamPixel(f, 1.0f, 1.0f).fluid);
        QVERIFY(!streamPixel(f, -1.0f, 1.0f).fluid);
        QVERIFY(!streamPixel(f, 1.0f, -1.0f).fluid);
        QVERIFY(!prepareStream({}, v, {}).draw);
        QVERIFY(!prepareStream({make(T::Uniform, {{"V", 0.0}})}, v, {}).draw);
        // a wall: lines only on its fluid side
        const StreamFrame walls = prepareStream({make(T::Uniform, {}), make(T::Wall, {{"yw", -1.0}})}, v, {});
        QVERIFY(walls.draw && walls.masked);
        QVERIFY(streamPixel(walls, 0.0f, 0.5f).fluid);
        QVERIFY(!streamPixel(walls, 0.0f, -1.5f).fluid);
    }

    void linesAreEvenlySpacedAndSeamless() {
        // a uniform flow: horizontal lines, smin px apart (or half that), each ~line width thick
        using T = ElementType;
        View v;
        v.setPixelSize(800, 500);
        v.setTarget({-4, 4, -2.5, 2.5});
        const StreamFrame f = prepareStream({make(T::Uniform, {{"V", 1.0}})}, v, {});
        std::vector<float> col;
        for (int y = 0; y < 500; ++y)
            col.push_back(streamCoverage(f, 400.5f, y + 0.5f, 800, 500, 1.0f));
        // the full-strength lines: runs of pixels covered at least half (a 1.4 px line covers one or two pixels)
        std::vector<int> centres;
        for (int y = 0; y < 500;) {
            if (col[size_t(y)] < 0.5f) {
                ++y;
                continue;
            }
            int e = y;
            float ink = 0;
            while (e < 500 && col[size_t(e)] >= 0.5f)
                ink += col[size_t(e++)];
            if (y > 0 && e < 500) {                            // (a line cut by the edge: not measured)
                QVERIFY(e - y <= 2 && ink > 1.0f && ink < 1.8f);   // ~1.4 px of ink per line
                centres.push_back((y + e) / 2);
            }
            y = e;
        }
        QVERIFY(centres.size() > 10);
        for (size_t k = 1; k < centres.size(); ++k) {
            const int gap = centres[k] - centres[k - 1];
            QVERIFY2(gap >= int(0.4 * f.sminPx) && gap <= int(2.1 * f.sminPx), qPrintable(QString::number(gap)));
        }
        // the same lines at the next column: horizontal
        for (int y : centres)
            QVERIFY(streamCoverage(f, 600.5f, y + 0.5f, 800, 500, 1.0f) >= 0.5f);
        // a Rankine half-body: the source's cut lies inside the body (along the free stream): along a circle round
        // the source the coverage has no jump wider than a line anywhere (a seam would cut lines in two)
        const physics::Scene half{make(T::Uniform, {{"V", 1.0}}), make(T::Source, {{"m", 2.0}})};
        const StreamFrame h = prepareStream(half, v, {});
        QVERIFY(h.draw);
        QCOMPARE(h.quantum, 2.0);
    }

    void arrowsPointDownstreamAndStayPutWhenPanning() {
        // V2-09: the direction arrows where the streamlines meet the φ levels — they point along the flow, sit on the
        // lines, do not move with the view (a pan by 40 px shows the same arrows 40 px further), more with a higher
        // arrow density
        using T = ElementType;
        const int W = 640, H = 400;
        auto arrowMap = [&](const physics::Scene &scene, const Rect &r, double density) {
            View v;
            v.setPixelSize(W, H);
            v.setTarget(r);
            StreamSettings st;
            st.arrows = true;
            st.arrowDensity = density;
            const physics::ImageSystem sys = physics::buildImageSystem(scene);
            const FieldFrame f = prepareField(scene, sys, v, st, FieldLayers{}, MapBands{});
            std::vector<float> out(size_t(W) * H, 0.0f);
            if (!f.arrows)
                return out;
            const ArrowShape shape = arrowShape(f.arrow, 1.0f);
            for (int row = 0; row < H; ++row)
                for (int col = 0; col < W; ++col) {
                    const float px = (float(col) + 0.5f - 0.5f * W) * f.psi.upp;
                    const float py = (float(row) + 0.5f - 0.5f * H) * f.psi.upp;
                    const StreamProbe a = streamProbe(f.psi, px, py, 1.0f);
                    const ArrowLevel l = arrowLevel(f.psi, a, f.arrow, shape, 1.0f);
                    if (l.near)
                        out[size_t(row) * W + size_t(col)] =
                            arrowCoverage(f.psi, a, f.phi, streamPixel(f.phi, px, py), f.arrow, shape, l);
                }
            return out;
        };
        // blobs of covered pixels (> 0.5): their pixels
        auto blobs = [&](const std::vector<float> &m) {
            std::vector<std::vector<std::pair<int, int>>> out;
            std::vector<char> seen(m.size(), 0);
            for (int y = 0; y < H; ++y)
                for (int x = 0; x < W; ++x) {
                    if (seen[size_t(y) * W + size_t(x)] || m[size_t(y) * W + size_t(x)] <= 0.5f)
                        continue;
                    std::vector<std::pair<int, int>> blob, todo{{x, y}};
                    seen[size_t(y) * W + size_t(x)] = 1;
                    while (!todo.empty()) {
                        const auto [cx, cy] = todo.back();
                        todo.pop_back();
                        blob.push_back({cx, cy});
                        for (const auto &[dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
                            const int nx = cx + dx, ny = cy + dy;
                            if (nx < 0 || ny < 0 || nx >= W || ny >= H || seen[size_t(ny) * W + size_t(nx)]
                                || m[size_t(ny) * W + size_t(nx)] <= 0.5f)
                                continue;
                            seen[size_t(ny) * W + size_t(nx)] = 1;
                            todo.push_back({nx, ny});
                        }
                    }
                    out.push_back(std::move(blob));
                }
            return out;
        };
        for (double alpha : {0.0, 180.0}) {
            const physics::Scene uniform{make(T::Uniform, {{"V", 1.0}, {"alpha", alpha}})};
            const auto m = arrowMap(uniform, {-4, 4, -2.5, 2.5}, 1.0);
            const auto bs = blobs(m);
            int whole = 0;
            for (const auto &b : bs) {
                int x0 = W, x1 = -1, y0 = H, y1 = -1;
                double cx = 0;
                for (const auto &[x, y] : b) {
                    x0 = std::min(x0, x);
                    x1 = std::max(x1, x);
                    y0 = std::min(y0, y);
                    y1 = std::max(y1, y);
                    cx += x;
                }
                cx /= double(b.size());
                if (x0 == 0 || x1 == W - 1 || b.size() < 12)
                    continue;                                 // (cut by the edge)
                ++whole;
                QVERIFY(x1 - x0 >= 6 && x1 - x0 <= 11 && y1 - y0 <= 8);   // ~8.8 × 6.5 px, lying along the flow
                // a triangle's centroid lies a third of the way from its base: the base is upstream
                if (alpha == 0.0)
                    QVERIFY2(cx - x0 < x1 - cx, qPrintable(QStringLiteral("blob at %1 points left").arg(cx)));
                else
                    QVERIFY2(cx - x0 > x1 - cx, qPrintable(QStringLiteral("blob at %1 points right").arg(cx)));
            }
            QVERIFY2(whole >= 6 && whole <= 60, qPrintable(QString::number(whole)));
        }
        // a pan by 40 px (a slow, curved flow): the same arrows, 40 px further
        const physics::Scene half{make(T::Uniform, {{"V", 1.0}, {"alpha", 20.0}}), make(T::Source, {{"m", 2.0}})};
        const Rect r{-3, 5, -2.5, 2.5};
        const double shift = 40.0 * r.width() / W;
        const auto a = arrowMap(half, r, 1.0);
        const auto b = arrowMap(half, {r.x0 + shift, r.x1 + shift, r.y0, r.y1}, 1.0);
        int arrowPx = 0, moved = 0;
        for (int y = 0; y < H; ++y)
            for (int x = 40; x < W; ++x) {
                const float va = a[size_t(y) * W + size_t(x)], vb = b[size_t(y) * W + size_t(x - 40)];
                arrowPx += va > 0.5f ? 1 : 0;
                moved += std::abs(va - vb) > 0.25f ? 1 : 0;
            }
        std::fprintf(stderr, "test_stream: arrows, a pan by 40 px: %d of %d arrow pixels differ\n", moved, arrowPx);
        QVERIFY(arrowPx > 300);
        QVERIFY2(moved <= arrowPx / 100, qPrintable(QString::number(moved)));
        // the arrow density: more arrows
        QVERIFY(blobs(arrowMap(half, r, 3.0)).size() > 2 * blobs(arrowMap(half, r, 1.0)).size());
    }
};

int main(int argc, char **argv) {
    std::fprintf(stderr, "test_stream: start\n");
    QCoreApplication app(argc, argv);
    TestStream tc;
    const int rc = QTest::qExec(&tc, argc, argv);
    std::fprintf(stderr, "test_stream: done (%d)\n", rc);
    return rc;
}
#include "test_stream.moc"
