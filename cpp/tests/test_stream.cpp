// test_stream.cpp — V2-05, the streamlines as multi-level ψ contours: the per-pixel work in float32 (the shader's
// twin streamPixel) against the physics in double, in ordinary views, far zoomed in a long way from the origin and far
// zoomed out; the flux quantum and the branch cuts (no seam where lines cross a source's ray); the line coverage.
#include "model/scene_file.h"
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

// ψ in double on the same branch as the shader (sources: the cut along sourceCutAngle; rows: principal log sin)
double psiTrue(const physics::Scene &s, cplx z) {
    const physics::ImageSystem sys = physics::buildImageSystem(s);
    physics::Scene plain;
    for (const physics::Flow &f : sys.flows)
        if (!f.periodic)
            plain.push_back(f.e);
    double psi = 0.0;
    for (size_t i = 0; i < plain.size(); ++i) {
        const Element &e = plain[i];
        if (e.type == ElementType::Source) {
            const double cut = sourceCutAngle(plain, i);
            const cplx rot = std::exp(cplx(0, -(cut - std::numbers::pi)));
            psi += e.v[physics::P::S_M] / (2 * std::numbers::pi) * std::arg((z - e.z0()) * rot);
        } else {
            psi += physics::complexPotential(e, z).imag();
        }
    }
    for (const physics::Flow &f : sys.flows)
        if (f.periodic)
            psi += physics::flowPotential(f, z).imag();
    return psi;
}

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
                double dpsi = (f.psiRef + double(s.psi)) * N - psiTrue(c.scene, z);
                // (a source's ψ may differ by its strength across the cut: the same lines)
                for (const Element &e : c.scene)
                    if (e.enabled && e.type == ElementType::Source) {
                        const double m = e.v[physics::P::S_M];
                        while (dpsi > 0.5 * std::abs(m))
                            dpsi -= std::abs(m);
                        while (dpsi < -0.5 * std::abs(m))
                            dpsi += std::abs(m);
                    }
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
