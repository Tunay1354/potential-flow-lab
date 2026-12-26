// test_gpu.cpp — the GPU's streamline picture against the shader's C++ twin (plot/stream_field.cpp), pixel by pixel:
// the two must stay in step (a slip in the shader — a wrong texel, a sign — shows here at once). Needs an OpenGL 3.3
// context: on Windows the test runs on the real graphics card; where there is none (the offscreen test platform on
// Linux) it is skipped. (On the server: DISPLAY=:99 QT_QPA_PLATFORM=xcb test_gpu, llvmpipe.)
#include "plot/anim_gl.h"
#include "plot/anim_raster.h"
#include "plot/field_maps.h"
#include "plot/field_render.h"
#include "plot/stream_field.h"
#include "plot/stream_gl.h"
#include "plot/view.h"
#include "plot/plot_widget.h"
#include "dev/compare_1x.h"
#include "model/scene_file.h"
#include "theme/theme.h"

#include <QApplication>
#include <QResizeEvent>
#include <QOffscreenSurface>
#include <QOpenGLContext>
#include <QOpenGLExtraFunctions>
#include <QOpenGLFramebufferObject>
#include <QtTest>

#include <cmath>
#include <cstdio>
#include <random>
#include <tuple>

using namespace flowy;
using namespace flowy::plot;
using physics::Element;
using physics::ElementType;

namespace {
Element make(ElementType t, std::initializer_list<std::pair<const char *, double>> values) {
    Element e = Element::make(t);
    for (const auto &[k, v] : values)
        e.set(k, v);
    return e;
}
}  // namespace

class TestGpu : public QObject {
    Q_OBJECT
private:
    QOpenGLContext ctx_;
    QOffscreenSurface surface_;
    bool ready_ = false;

private slots:
    void initTestCase() {
        QSurfaceFormat fmt;
        fmt.setVersion(3, 3);
        fmt.setProfile(QSurfaceFormat::CoreProfile);
        ctx_.setFormat(fmt);
        surface_.setFormat(fmt);
        surface_.create();
        ready_ = ctx_.create() && ctx_.format().majorVersion() * 10 + ctx_.format().minorVersion() >= 33
                 && ctx_.makeCurrent(&surface_);
        if (ready_)
            std::fprintf(stderr, "test_gpu: %s\n", reinterpret_cast<const char *>(
                                                       ctx_.functions()->glGetString(GL_RENDERER)));
    }

    void gpuDrawsWhatTheTwinComputes() {
        if (!ready_)
            QSKIP("no OpenGL 3.3 here (offscreen test platform)");
        using T = ElementType;
        const physics::Scene lifting{make(T::Uniform, {{"V", 1.0}}), make(T::Doublet, {{"mu", 1.0}}),
                                     make(T::Vortex, {{"Gamma", -2.0}})};
        const physics::Scene half{make(T::Uniform, {{"V", 1.0}, {"alpha", 20.0}}), make(T::Source, {{"m", 2.0}})};
        const physics::Scene spiral{make(T::Source, {{"m", 1.5}, {"x0", 0.3}}),
                                    make(T::Vortex, {{"Gamma", 4.0}, {"x0", 0.3}})};
        const physics::Scene wedge{make(T::Sector, {{"V", -0.7}, {"x0", 0.5}, {"theta1", 20.0}, {"theta2", 50.0}})};
        const physics::Scene c270{make(T::Sector, {{"V", 1.0}, {"theta1", 0.0}, {"theta2", 270.0}})};
        const physics::Scene plate{make(T::Sector, {{"V", 1.0}, {"theta1", 0.0}, {"theta2", 360.0}})};
        const physics::Scene corner60{make(T::Source, {{"m", 1.0}, {"x0", 1.0}, {"y0", 0.4}}),
                                      make(T::Wall, {{"theta_w", 0.0}, {"side", 0}}),
                                      make(T::Wall, {{"theta_w", 60.0}, {"side", 1}})};
        const physics::Scene channel{make(T::Uniform, {{"V", 1.0}}), make(T::Vortex, {{"Gamma", 2.0}, {"x0", 0.3}, {"y0", 0.2}}),
                                     make(T::Doublet, {{"mu", 0.3}, {"x0", -1.0}, {"y0", -0.3}}),
                                     make(T::Wall, {{"yw", -1.0}, {"side", 0}}), make(T::Wall, {{"yw", 1.0}, {"side", 1}})};
        const physics::Scene box{make(T::Doublet, {{"mu", 0.3}, {"x0", 0.2}}), make(T::Vortex, {{"Gamma", -2.0}}),
                                 make(T::Source, {{"m", 1.0}, {"x0", -1.0}, {"y0", 0.5}}),
                                 make(T::Source, {{"m", -1.0}, {"x0", 1.2}, {"y0", -0.4}}),
                                 make(T::Wall, {{"yw", -1.05}, {"side", 0}}), make(T::Wall, {{"yw", 1.05}, {"side", 1}}),
                                 make(T::Wall, {{"xw", -1.78}, {"theta_w", 90.0}, {"side", 1}}),
                                 make(T::Wall, {{"xw", 1.78}, {"theta_w", 90.0}, {"side", 0}})};
        // his 3 Dec screenshots (V2-06a): zoomed into slow wall corners, where the images' terms nearly cancel
        const physics::Scene corner90{make(T::Source, {{"m", 2.0}, {"x0", 1.0}, {"y0", 1.0}}),
                                      make(T::Wall, {{"xw", 0.0}, {"yw", 0.0}, {"theta_w", 0.0}, {"side", 0}}),
                                      make(T::Wall, {{"xw", 0.0}, {"yw", 0.0}, {"theta_w", 90.0}, {"side", 1}})};
        const physics::Scene vortex60{make(T::Vortex, {{"Gamma", 2.0}, {"x0", 1.6}, {"y0", 0.6}}),
                                      make(T::Wall, {{"xw", 0.0}, {"yw", 0.0}, {"theta_w", 0.0}, {"side", 0}}),
                                      make(T::Wall, {{"xw", 0.0}, {"yw", 0.0}, {"theta_w", 60.0}, {"side", 1}})};
        // V2-22a, his screenshots: a source and a sink in a channel, no free stream (the rows split per tile)
        const physics::Scene sink{make(T::Source, {{"m", 1.0}, {"x0", -1.663}, {"y0", 0.092}}),
                                  make(T::Source, {{"m", -1.0}, {"x0", 1.08}, {"y0", 0.102}}),
                                  make(T::Wall, {{"xw", -0.444}, {"yw", -0.495}, {"theta_w", 0.0}, {"side", 0}}),
                                  make(T::Wall, {{"xw", -0.473}, {"yw", 0.985}, {"theta_w", 180.0}, {"side", 0}})};
        const std::vector<std::tuple<const char *, physics::Scene, Rect>> extra{
            {"source and sink in a channel · his view", sink, Rect{-10.73, 12.42, -6.0, 6.22}},
            {"source and sink in a channel · far out", sink, Rect{3.0, 16.0, -3.0, 4.0}},
            {"source in a 90° corner · his view", corner90, Rect{-0.0117, 0.0393, -0.0004, 0.0236}},
            {"vortex in a 60° corner · his view 1", vortex60, Rect{-0.0128, 0.0172, -0.0032, 0.0108}},
            {"vortex in a 60° corner · his view 2", vortex60, Rect{0.0147, 0.0447, 0.0052, 0.0192}},
            {"box · 30× out", box, Rect{-120, 120, -72, 72}}};
        const std::vector<std::pair<const char *, physics::Scene>> scenes{
            {"lifting cylinder", lifting}, {"half body", half}, {"spiral", spiral},
            {"wedge 30", wedge},           {"corner 270", c270}, {"plate", plate},
            {"source in a 60° corner", corner60}, {"channel", channel}, {"box", box}};
        const int W = 360, H = 220;
        StreamRenderer renderer;
        QString error;
        QVERIFY2(renderer.init(error), qPrintable(error));
        QOpenGLFramebufferObjectFormat ff;
        ff.setInternalTextureFormat(GL_RGBA32F);
        QOpenGLFramebufferObject fbo(W, H, ff);
        QOpenGLExtraFunctions *gl = ctx_.extraFunctions();
        std::vector<std::tuple<const char *, physics::Scene, Rect>> runs;
        for (const auto &[name, scene] : scenes)
            for (const Rect &view : {fitRange(scene), Rect{0.6, 0.62, 0.35, 0.362}, Rect{-300, 300, -180, 180},
                                     Rect{1e5 - 4e-4, 1e5 + 4e-4, 3e4 - 2.4e-4, 3e4 + 2.4e-4},
                                     Rect{0.9 - 2e-4, 0.9 + 2e-4, 0.6 - 1.2e-4, 0.6 + 1.2e-4},
                                     Rect{1e5 - 2e-4, 1e5 + 2e-4, 0.3 - 1.2e-4, 0.3 + 1.2e-4}})
                runs.emplace_back(name, scene, view);
        runs.insert(runs.end(), extra.begin(), extra.end());
        int worstBad = 0;
        double worstMean = 0.0;
        for (const auto &[name, scene, view] : runs) {
            {
                View v;
                v.setPixelSize(W, H);
                v.setTarget(view);
                StreamSettings st;
                st.density = 2.0;                             // (the finest spacing: his setting)
                const StreamFrame f = prepareStream(scene, v, st);
                if (!f.draw)
                    continue;
                fbo.bind();
                gl->glViewport(0, 0, W, H);
                gl->glClearColor(0, 0, 0, 0);
                gl->glClear(GL_COLOR_BUFFER_BIT);
                renderer.draw(f, 0, 0, float(W), float(H), 1.0f, QColor(255, 255, 255));
                std::vector<float> rgba(size_t(W) * H * 4);
                gl->glReadPixels(0, 0, W, H, GL_RGBA, GL_FLOAT, rgba.data());
                fbo.release();
                int bad = 0;
                double sum = 0;
                for (int row = 0; row < H; ++row)
                    for (int x = 0; x < W; ++x) {
                        const float gpu = rgba[(size_t(row) * W + x) * 4 + 3];
                        const float cpu = streamCoverage(f, x + 0.5f, float(H - 1 - row) + 0.5f, float(W), float(H), 1.0f);
                        const float d = std::abs(gpu - cpu);
                        sum += d;
                        bad += d > 0.25f ? 1 : 0;
                    }
                const double mean = sum / (W * H);
                worstBad = std::max(worstBad, bad);
                worstMean = std::max(worstMean, mean);
                // (the shader and the twin do the same arithmetic — V2-06b: no built-in atan / log / sin — so only an
                // ulp here and there may differ, e.g. a card fusing a × b + c)
                QVERIFY2(bad <= W * H / 2000 && mean < 1e-3,
                         qPrintable(QStringLiteral("%1 [%2, %3]: %4 pixels differ, mean %5")
                                        .arg(QString::fromLatin1(name)).arg(view.x0).arg(view.x1).arg(bad).arg(mean)));
            }
        }
        std::fprintf(stderr, "test_gpu: worst view %d pixels differ by > 0.25, mean difference %.2e\n", worstBad, worstMean);
        renderer.release();
    }

    void firstRecordWithATileMask() {
        // (V2-06f) his GPU reports (4 Dec, RTX 3050): when the FIRST record of the loop was a source / vortex with a
        // tile mask, his card's compiler dropped it (ψ / w = the frame without record 0, in exactly that record's
        // tiles: seams at the tiles' edges). Mesa never did. His seven views, at his data area's size: on Windows this
        // runs on his card.
        if (!ready_)
            QSKIP("no OpenGL 3.3 here (offscreen test platform)");
        using T = ElementType;
        const physics::Scene vortex60{make(T::Wall, {{"theta_w", 0.0}, {"side", 0}}),
                                      make(T::Wall, {{"theta_w", 60.0}, {"side", 1}}),
                                      make(T::Vortex, {{"Gamma", 2.0}, {"x0", 1.6}, {"y0", 0.6}})};
        const physics::Scene corner90{make(T::Wall, {{"theta_w", 0.0}, {"side", 0}}),
                                      make(T::Wall, {{"theta_w", 90.0}, {"side", 1}}),
                                      make(T::Source, {{"m", 2.0}, {"x0", 1.0}, {"y0", 1.0}})};
        const physics::Scene nearWall{make(T::Wall, {{"theta_w", 0.0}, {"side", 0}}),
                                      make(T::Vortex, {{"Gamma", 2.0}, {"y0", 1.0}})};
        const std::vector<std::pair<physics::Scene, Rect>> views{
            {vortex60, Rect{-1.1017187853753152, 3.6699247572616311, -0.26806544699848722, 1.9402181089211599}},
            {vortex60, Rect{-1.6114723463012599, 3.1601711963356847, -0.47819286905956315, 1.7300906868600829}},
            {corner90, Rect{-6.0335903083700435, 3.6899779735682783, -1.8400881057268725, 2.6599118942731259}},
            {corner90, Rect{-1.4718529360368877, 1.4917182430018001, -0.21325735114309308, 1.1582628479227217}},
            {corner90, Rect{0.13096456441398874, 1.0342085051741763, 0.59806854593991221, 1.0160835807055852}},
            {nearWall, Rect{-5.6679410430018073, 3.9650649057039709, -0.42331146896983074, 4.0347769109612832}},
            {nearWall, Rect{-5.4019823788546262, 5.4019823788546262, -1.5, 3.5}}};
        const int W = 981, H = 454;
        StreamRenderer renderer;
        QString error;
        QVERIFY2(renderer.init(error), qPrintable(error));
        QOpenGLFramebufferObjectFormat ff;
        ff.setInternalTextureFormat(GL_RGBA32F);
        QOpenGLFramebufferObject fbo(W, H, ff);
        QOpenGLExtraFunctions *gl = ctx_.extraFunctions();
        int masked = 0, n = 0;
        for (const auto &[scene, rect] : views) {
            View v;
            v.setPixelSize(W, H);
            v.setTarget(rect);
            StreamSettings st;
            st.density = 2.0;
            st.lineWidth = 1.8;
            const StreamFrame f = prepareStream(scene, v, st);
            QVERIFY(f.draw);
            const int type0 = int(f.elements[0]);
            if ((type0 == ST_SOURCE || type0 == ST_VORTEX || type0 == ST_DOUBLET || type0 == ST_CUT)
                && int(f.elements[9]) != (1 << (STREAM_TILES * STREAM_TILES)) - 1)
                ++masked;
            fbo.bind();
            gl->glViewport(0, 0, W, H);
            gl->glClearColor(0, 0, 0, 0);
            gl->glClear(GL_COLOR_BUFFER_BIT);
            renderer.draw(f, 0, 0, float(W), float(H), 1.0f, QColor(255, 255, 255));
            std::vector<float> rgba(size_t(W) * H * 4);
            gl->glReadPixels(0, 0, W, H, GL_RGBA, GL_FLOAT, rgba.data());
            fbo.release();
            int bad = 0;
            for (int row = 0; row < H; ++row)
                for (int x = 0; x < W; ++x) {
                    const float gpu = rgba[(size_t(row) * W + x) * 4 + 3];
                    const float cpu = streamCoverage(f, x + 0.5f, float(H - 1 - row) + 0.5f, float(W), float(H), 1.0f);
                    bad += std::abs(gpu - cpu) > 0.25f ? 1 : 0;
                }
            QVERIFY2(bad <= W * H / 2000, qPrintable(QStringLiteral("his view %1: %2 pixels differ").arg(n).arg(bad)));
            ++n;
        }
        QVERIFY2(masked >= 4, "the views no longer start with a masked record: the test checks nothing");
        renderer.release();
    }

    void leftoverUnpackStateChangesNothing() {
        // (V2-06d) in the program, Qt's own drawing (text, icons) may leave a pixel-unpack state in the context — a row
        // length, skipped rows / pixels, alignment 1: the streamline pass's uploads must not depend on it (the tiles'
        // level tables came out shifted: seams at the tiles' edges on his PC)
        if (!ready_)
            QSKIP("no OpenGL 3.3 here (offscreen test platform)");
        using T = ElementType;
        const physics::Scene scene{make(T::Vortex, {{"Gamma", 2.0}, {"y0", 1.0}}),
                                   make(T::Wall, {{"xw", 0.0}, {"yw", 0.0}, {"theta_w", 0.0}, {"side", 0}})};
        const int W = 360, H = 220;
        StreamRenderer renderer;
        QString error;
        QVERIFY2(renderer.init(error), qPrintable(error));
        QOpenGLFramebufferObjectFormat ff;
        ff.setInternalTextureFormat(GL_RGBA32F);
        QOpenGLFramebufferObject fbo(W, H, ff);
        QOpenGLExtraFunctions *gl = ctx_.extraFunctions();
        View v;
        v.setPixelSize(W, H);
        v.setTarget(Rect{-16.5, 14.4, -2.4, 12.2});            // (his screenshot: zoomed out, all 16 tiles differ)
        StreamSettings st;
        st.density = 2.0;
        const StreamFrame f = prepareStream(scene, v, st);
        QVERIFY(f.draw);
        gl->glPixelStorei(GL_UNPACK_ROW_LENGTH, 37);
        gl->glPixelStorei(GL_UNPACK_SKIP_ROWS, 3);
        gl->glPixelStorei(GL_UNPACK_SKIP_PIXELS, 5);
        gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
        fbo.bind();
        gl->glViewport(0, 0, W, H);
        gl->glClearColor(0, 0, 0, 0);
        gl->glClear(GL_COLOR_BUFFER_BIT);
        renderer.draw(f, 0, 0, float(W), float(H), 1.0f, QColor(255, 255, 255));
        std::vector<float> rgba(size_t(W) * H * 4);
        gl->glReadPixels(0, 0, W, H, GL_RGBA, GL_FLOAT, rgba.data());
        fbo.release();
        GLint rowLength = 0;
        gl->glGetIntegerv(GL_UNPACK_ROW_LENGTH, &rowLength);
        gl->glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
        gl->glPixelStorei(GL_UNPACK_SKIP_ROWS, 0);
        gl->glPixelStorei(GL_UNPACK_SKIP_PIXELS, 0);
        gl->glPixelStorei(GL_UNPACK_ALIGNMENT, 4);
        QCOMPARE(rowLength, 37);                                  // (and the state is put back as it was)
        int bad = 0;
        for (int row = 0; row < H; ++row)
            for (int x = 0; x < W; ++x) {
                const float g = rgba[(size_t(row) * W + x) * 4 + 3];
                const float c = streamCoverage(f, x + 0.5f, float(H - 1 - row) + 0.5f, float(W), float(H), 1.0f);
                bad += std::abs(g - c) > 0.25f ? 1 : 0;
            }
        QVERIFY2(bad <= W * H / 2000, qPrintable(QStringLiteral("%1 pixels differ").arg(bad)));
        renderer.release();
    }

    void fieldLayersMatchTheCpuRenderer() {
        // V2-07: the equipotential lines (frame B), the |V| / Cp bands and their edge lines — the GPU's picture against
        // the CPU renderer (plot/field_render: the shader's C++ twin), every pixel's colour, at 100 % and 125 %
        if (!ready_)
            QSKIP("no OpenGL 3.3 here (offscreen test platform)");
        using T = ElementType;
        const physics::Scene lifting{make(T::Uniform, {{"V", 1.0}}), make(T::Doublet, {{"mu", 1.0}}),
                                     make(T::Vortex, {{"Gamma", -2.0}})};
        const physics::Scene half{make(T::Uniform, {{"V", 1.0}, {"alpha", 20.0}}), make(T::Source, {{"m", 2.0}})};
        const physics::Scene corner90{make(T::Source, {{"m", 2.0}, {"x0", 1.0}, {"y0", 1.0}}),
                                      make(T::Wall, {{"theta_w", 0.0}, {"side", 0}}),
                                      make(T::Wall, {{"theta_w", 90.0}, {"side", 1}})};
        const physics::Scene channel{make(T::Uniform, {{"V", 1.0}}), make(T::Vortex, {{"Gamma", 2.0}, {"x0", 0.3}, {"y0", 0.2}}),
                                     make(T::Source, {{"m", 0.5}, {"x0", -1.0}, {"y0", -0.3}}),
                                     make(T::Wall, {{"yw", -1.0}, {"side", 0}}), make(T::Wall, {{"yw", 1.0}, {"side", 1}})};
        const physics::Scene wedge{make(T::Sector, {{"V", -0.7}, {"x0", 0.5}, {"theta1", 20.0}, {"theta2", 50.0}})};
        const physics::Scene vortexWall{make(T::Vortex, {{"Gamma", 2.0}, {"y0", 1.0}}), make(T::Wall, {{"side", 0}})};
        const std::vector<std::pair<physics::Scene, Rect>> views{
            {lifting, fitRange(lifting)}, {lifting, Rect{0.6, 0.62, 0.35, 0.362}}, {half, fitRange(half)},
            {corner90, fitRange(corner90)}, {corner90, Rect{-0.0117, 0.0393, -0.0004, 0.0236}},
            {channel, fitRange(channel)}, {wedge, fitRange(wedge)}, {vortexWall, Rect{-5.4, 5.4, -1.5, 3.5}}};
        const std::vector<FieldLayers> layerSets{{false, true, MapKind::None}, {true, true, MapKind::Speed},
                                                 {true, false, MapKind::Cp}, {false, false, MapKind::Speed},
                                                 {true, false, MapKind::None}};   // (V2-09: with the arrows)
        const std::vector<Rgb> speedStops{parseHex("#F6F0E2"), parseHex("#E9D5B0"), parseHex("#D9A877"),
                                          parseHex("#B9714A"), parseHex("#8A4530")};
        const std::array<Rgb, 3> cpColours{parseHex("#4E7FA8"), parseHex("#F6F0E2"), parseHex("#B8432F")};
        FieldStyle style;
        style.streamline = {0.2f, 0.25f, 0.4f};
        style.equipotential = {0.55f, 0.42f, 0.27f};
        style.mapLine = {0.3f, 0.25f, 0.2f};
        StreamRenderer renderer;
        QString error;
        QVERIFY2(renderer.init(error), qPrintable(error));
        QOpenGLExtraFunctions *gl = ctx_.extraFunctions();
        int runs = 0, worst = 0;
        for (float dpr : {1.0f, 1.25f}) {
            const int W = int(std::lround(360 * dpr)), H = int(std::lround(220 * dpr));
            QOpenGLFramebufferObjectFormat ff;
            ff.setInternalTextureFormat(GL_RGBA32F);
            QOpenGLFramebufferObject fbo(W, H, ff);
            for (const auto &[scene, rect] : views)
                for (const FieldLayers &layers : layerSets) {
                    View v;
                    v.setPixelSize(360, 220);
                    v.setTarget(rect);
                    StreamSettings st;
                    st.density = 2.0;
                    st.arrows = layers.streamlines;
                    st.arrowDensity = 3.0;
                    const physics::ImageSystem sys = physics::buildImageSystem(scene);
                    const MapBands bands = mapBands(layers.map, scene, sys, v, speedStops, cpColours);
                    const FieldFrame f = prepareField(scene, sys, v, st, layers, bands);
                    if (!f.any())
                        continue;
                    fbo.bind();
                    gl->glViewport(0, 0, W, H);
                    gl->glClearColor(0, 0, 0, 0);
                    gl->glClear(GL_COLOR_BUFFER_BIT);
                    renderer.draw(f, style, 0, 0, 360.0f, 220.0f, dpr);
                    std::vector<float> gpu(size_t(W) * H * 4);
                    gl->glReadPixels(0, 0, W, H, GL_RGBA, GL_FLOAT, gpu.data());
                    fbo.release();
                    const std::vector<float> cpu = renderField(f, style, W, H, 360.0f, 220.0f, dpr, 2);
                    int bad = 0;
                    for (size_t k = 0; k < size_t(W) * H; ++k) {
                        float d = 0;
                        for (int c = 0; c < 4; ++c)
                            d = std::max(d, std::abs(gpu[k * 4 + size_t(c)] - cpu[k * 4 + size_t(c)]));
                        bad += d > 0.25f ? 1 : 0;
                    }
                    worst = std::max(worst, bad);
                    ++runs;
                    QVERIFY2(bad <= W * H / 1000,
                             qPrintable(QStringLiteral("view [%1, %2] layers %3%4%5 at %6: %7 pixels differ")
                                            .arg(rect.x0).arg(rect.x1).arg(layers.streamlines).arg(layers.equipotentials)
                                            .arg(int(layers.map)).arg(dpr).arg(bad)));
                }
        }
        std::fprintf(stderr, "test_gpu: field layers: %d pictures, worst %d pixels differ\n", runs, worst);
        QVERIFY(runs >= 50);
        renderer.release();
    }

    void dynamicResolutionDrawsTheSameLines() {
        // half the resolution, stretched: the same lines, a little softer (compared with the sharp twin, loosely)
        if (!ready_)
            QSKIP("no OpenGL 3.3 here (offscreen test platform)");
        using T = ElementType;
        const physics::Scene half{make(T::Uniform, {{"V", 1.0}, {"alpha", 20.0}}), make(T::Source, {{"m", 2.0}})};
        const int W = 360, H = 220;
        StreamRenderer renderer;
        QString error;
        QVERIFY2(renderer.init(error), qPrintable(error));
        QOpenGLFramebufferObjectFormat ff;
        ff.setInternalTextureFormat(GL_RGBA32F);
        QOpenGLFramebufferObject fbo(W, H, ff);
        QOpenGLExtraFunctions *gl = ctx_.extraFunctions();
        View v;
        v.setPixelSize(W, H);
        v.setTarget(fitRange(half));
        StreamSettings st;
        st.lineWidth = 2.6;                                   // (wide lines: softening matters less)
        const StreamFrame f = prepareStream(half, v, st);
        fbo.bind();
        gl->glClearColor(0, 0, 0, 0);
        gl->glClear(GL_COLOR_BUFFER_BIT);
        FieldFrame lines;
        lines.psi = f;
        FieldStyle white;
        white.streamline = {1.0f, 1.0f, 1.0f};
        renderer.drawScaled(lines, white, 0, 0, W, H, float(W), float(H), 1.0f, 0.5f, fbo.handle());
        std::vector<float> rgba(size_t(W) * H * 4);
        gl->glReadPixels(0, 0, W, H, GL_RGBA, GL_FLOAT, rgba.data());
        fbo.release();
        double gpuInk = 0, cpuInk = 0, overlap = 0;
        for (int row = 0; row < H; ++row)
            for (int x = 0; x < W; ++x) {
                const float g = rgba[(size_t(row) * W + x) * 4 + 3];
                const float c = streamCoverage(f, x + 0.5f, float(H - 1 - row) + 0.5f, float(W), float(H), 1.0f);
                gpuInk += g;
                cpuInk += c;
                overlap += std::min(g, c);
            }
        QVERIFY2(std::abs(gpuInk - cpuInk) < 0.25 * cpuInk && overlap > 0.5 * cpuInk,
                 qPrintable(QStringLiteral("ink %1 vs %2, overlap %3").arg(gpuInk).arg(cpuInk).arg(overlap)));
        renderer.release();
    }

    void animationPicturesMatchTheTwin() {
        // V2-17: the Particles' trails (fade, carry over a pan by a fraction of a pixel and a zoom, pieces OVER the
        // picture) and the Pulses' pieces (phase, MAX) on the GPU against plot/anim_raster, frame after frame
        if (!ready_)
            QSKIP("no OpenGL 3.3 here (offscreen test platform)");
        AnimRenderer gl;
        QString error;
        QVERIFY2(gl.init(error), qPrintable(error));
        AnimPalette pal;
        for (int k = 0; k < ANIM_BINS; ++k)
            pal.rgba[size_t(k)] = {0.1f + 0.1f * k, 0.8f - 0.08f * k, 0.3f + 0.05f * k, 235.0f / 255.0f};
        std::mt19937 rng(7);
        std::uniform_real_distribution<float> U(0.0f, 1.0f);
        const int W = 301, H = 203;
        auto pieces = [&](int n, bool phase) {
            std::vector<float> v;
            for (int i = 0; i < n; ++i) {
                const float ax = U(rng) * W, ay = U(rng) * H;
                const float ang = U(rng) * 6.2832f, len = 1.0f + 12.0f * U(rng);
                v.insert(v.end(), {ax, ay, ax + len * std::cos(ang), ay + len * std::sin(ang),
                                   float(int(U(rng) * 9.0f) - 1), phase ? U(rng) : 1.0f,
                                   phase ? float(int(U(rng) * 64.0f)) : -1.0f, phase ? 0.2f + 3.0f * U(rng) : 0.0f});
            }
            return v;
        };
        auto compare = [&](const AnimPicture &cpu, AnimRenderer::Kind kind, const char *what) {
            AnimPicture gpu;
            QVERIFY(gl.read(kind, gpu));
            QCOMPARE(gpu.w, cpu.w);
            QCOMPARE(gpu.h, cpu.h);
            double worst = 0.0, sum = 0.0, ink = 0.0;
            for (size_t i = 0; i < cpu.px.size(); ++i) {
                const double d = std::abs(double(gpu.px[i]) - double(cpu.px[i]));
                worst = std::max(worst, d);
                sum += d;
                ink += cpu.px[i];
            }
            std::fprintf(stderr, "test_gpu: %s worst %.3g, mean diff %.3g (ink %.4g)\n", what, worst,
                         sum / double(cpu.px.size()), ink);
            // (RGBA16F on the card: ~3 decimal digits per frame, a pixel's edge may round the other way)
            QVERIFY2(sum < 2e-3 * std::max(ink, 1.0) && worst < 0.06,
                     qPrintable(QStringLiteral("%1: worst %2, mean diff %3 of ink %4")
                                    .arg(QLatin1String(what)).arg(worst).arg(sum / double(cpu.px.size())).arg(ink)));
        };
        // Particles: 12 frames — the same view, a pan by 3.4 px (carried by whole pixels), a 1.3× zoom (stretched)
        AnimPicture cpu, old;
        Rect view{0.0, 3.0, 0.0, 3.0 * H / W}, cpuView = view;
        bool fresh = true;
        for (int frame = 0; frame < 12; ++frame) {
            Rect next = view;
            if (frame == 5) {
                const double dx = 3.4 * view.width() / W;
                next = {view.x0 + dx, view.x1 + dx, view.y0, view.y1};
            } else if (frame == 9) {
                const double c = view.cx(), r = 0.5 * view.width() / 1.3, cy = view.cy(), ry = 0.5 * view.height() / 1.3;
                next = {c - r, c + r, cy - ry, cy + ry};
            }
            view = next;
            const float keep = trailKeep(1.0 / 60.0, 0.22), eps = trailEps(1.0 / 60.0);
            // the twin
            std::swap(cpu, old);
            cpu.resize(W, H);
            float rx = 1, ry = 1, ox = 0, oy = 0;
            Rect shows = view;
            if (!fresh && cpuView == view) {
                cpu = old;
                shows = cpuView;
                animFade(cpu, keep, eps);
            } else if (!fresh && carryMap(cpuView, old.w, old.h, view, W, H, rx, ry, ox, oy, shows)) {
                animCarry(cpu, old, rx, ry, ox, oy);
                animFade(cpu, keep, eps);
            }
            cpuView = shows;
            const std::vector<float> segs = pieces(400, false);
            animSegments(cpu, segs, pal, 0.85f, PieceMap{}, false);
            // the card
            if (fresh)
                gl.clearTrails();
            gl.trails(W, H, view, keep, eps);
            gl.particles(segs, pal, 0.85f);
            fresh = false;
        }
        compare(cpu, AnimRenderer::Kind::Trails, "trails");
        // Pulses: the pieces once, two times
        const std::vector<float> segs = pieces(3000, true);
        gl.setPieces(segs);
        PieceMap map{1.5f, -2.0f, 0.97f, 1.03f};
        LevelRule rule;                                       // (levels: some lines shown, some faded, some not)
        rule.on = true;
        rule.smin = 20.0f;
        rule.upp = 0.01f;
        rule.q = 1.0f;
        rule.base = -7.0f;
        rule.invN = 1.0f;
        rule.floor = 0.01f;
        rule.shift0 = 2;
        for (const float t : {0.31f, 0.87f}) {
            AnimPicture p;
            p.resize(W, H);
            animSegments(p, segs, pal, 1.5f, map, true, t, 0.316f, rule);
            gl.pulses(W, H, map, pal, 1.5f, t, 0.316f, rule);
            compare(p, AnimRenderer::Kind::Pulses, "pulses");
        }
        gl.release();
    }

    void exportPictureMatchesTheTwin() {
        // V2-18: File → Export's per-pixel picture (streamlines, φ lines, the |V| map) at 2× drawn by the card in the
        // plot's own context against the same picture by the processor (a plot without a context: the twin)
        if (!ready_)
            QSKIP("no OpenGL 3.3 here (offscreen test platform)");
        const physics::Scene scene =
            model::loadScene(dev::repoDir() + "/presets/1 Verification cases (assignment)/08_lifting_cylinder.pflow").elements;
        auto setUp = [&](PlotWidget &w) {
            w.applyTheme(Theme::light());
            w.setElements(scene);
            w.setEquipotentialsShown(true);
            w.setMap(MapKind::Speed);
            const QSize old = w.size();
            w.resize(720, 520);
            QResizeEvent e(w.size(), old);       // (a hidden widget gets it only when shown)
            QApplication::sendEvent(&w, &e);
            w.setView({-4, 4, -3, 3});
            w.prepareFrame();
        };
        PlotWidget shown, hidden;
        hidden.setAttribute(Qt::WA_DontShowOnScreen, true);
        setUp(shown);
        setUp(hidden);
        shown.show();
        QVERIFY(QTest::qWaitForWindowExposed(&shown));
        QElapsedTimer t;
        t.start();
        while ((shown.bandsPending() || hidden.bandsPending() || !shown.isValid()) && t.elapsed() < 10000)
            QTest::qWait(20);
        QTest::qWait(100);
        QCOMPARE(shown.dataRect(), hidden.dataRect());
        hidden.setExportOnCard(false);           // (the processor: the shader's twin)
        const QImage gpu = shown.fieldPicture(2.0), cpu = hidden.fieldPicture(2.0);
        ctx_.makeCurrent(&surface_);              // (the plot made its own context current)
        QCOMPARE(gpu.size(), cpu.size());
        int differ = 0;
        double sum = 0;
        for (int y = 0; y < gpu.height(); ++y) {
            const uchar *a = gpu.constScanLine(y), *b = cpu.constScanLine(y);
            for (int x = 0; x < gpu.width(); ++x) {
                int worst = 0;
                for (int c = 0; c < 4; ++c)
                    worst = std::max(worst, std::abs(int(a[4 * x + c]) - int(b[4 * x + c])));
                differ += worst > 2 ? 1 : 0;
                sum += worst / 255.0;
            }
        }
        const int pixels = gpu.width() * gpu.height();
        std::fprintf(stderr, "test_gpu: export picture %dx%d, %d pixels differ, mean %.3g\n", gpu.width(), gpu.height(),
                     differ, sum / pixels);
        QVERIFY(differ <= pixels / 2000 && sum / pixels < 1e-3);
    }

    void warmUpPutsThePlotBack() {
        // V2-20: the warm-up draws its own scene with every kind of drawing, then the plot is exactly as before
        if (!ready_)
            QSKIP("no OpenGL 3.3 here (offscreen test platform)");
        const physics::Scene scene =
            model::loadScene(dev::repoDir() + "/presets/2 Bodies/02_rankine_oval.pflow").elements;
        PlotWidget w;
        w.applyTheme(Theme::light());
        w.resize(720, 520);
        w.setElements(scene);
        w.setView({-3, 3, -2, 2});
        w.setStagnationShown(false);
        StreamSettings st = w.streamSettings();
        st.density = 1.7;
        st.arrows = false;
        w.setStreamSettings(st);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        const int generation = w.sceneGeneration();
        double ms = -1;
        connect(&w, &PlotWidget::warmedUp, this, [&ms](double t) { ms = t; });
        w.warmUp();
        QVERIFY(w.warmingUp());
        QVERIFY(QTest::qWaitFor([&] { return ms >= 0; }, 30000));
        ctx_.makeCurrent(&surface_);
        std::fprintf(stderr, "test_gpu: warm-up %.0f ms\n", ms);
        QVERIFY(!w.warmingUp());
        QCOMPARE(w.elements().size(), scene.size());
        for (size_t k = 0; k < scene.size(); ++k)
            QVERIFY(w.elements()[k] == scene[k]);
        QVERIFY(w.sceneGeneration() > generation);
        QVERIFY(!w.stagnationShown() && w.streamlinesShown() && !w.equipotentialsShown());
        QCOMPARE(w.map(), MapKind::None);
        QCOMPARE(w.streamSettings().density, 1.7);
        QVERIFY(!w.streamSettings().arrows);
        QCOMPARE(w.animMode(), PlotWidget::AnimMode::Static);
        const Rect v = w.view();
        QVERIFY(std::abs(v.cx()) < 1e-12 && std::abs(v.cy()) < 1e-12);
    }

    void processorDrawsWhatTheCardDraws() {
        // V2-20: the GPU box unticked — the same plot by the processor (grid, streamlines, arrows, φ, bands)
        if (!ready_)
            QSKIP("no OpenGL 3.3 here (offscreen test platform)");
        const physics::Scene scene =
            model::loadScene(dev::repoDir() + "/presets/1 Verification cases (assignment)/08_lifting_cylinder.pflow").elements;
        const QByteArray scaleBefore = qgetenv("FLOWY_RES_SCALE");
        qputenv("FLOWY_RES_SCALE", "1");          // (the card at full resolution: dynamic resolution would blur it)
        PlotWidget w;
        if (scaleBefore.isEmpty())
            qunsetenv("FLOWY_RES_SCALE");
        else
            qputenv("FLOWY_RES_SCALE", scaleBefore);
        w.applyTheme(Theme::light());
        w.resize(720, 520);
        w.setElements(scene);
        StreamSettings st = w.streamSettings();
        st.arrows = true;
        w.setStreamSettings(st);
        w.setEquipotentialsShown(true);
        w.setMap(MapKind::Speed);
        w.setStagnationShown(false);
        w.setView({-4, 4, -3, 3});
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QVERIFY(QTest::qWaitFor([&] { return w.isValid() && !w.bandsPending(); }, 10000));
        QTest::qWait(100);
        QVERIFY(w.cardDraws());
        const QImage card = w.grabFramebuffer();
        w.setDrawOnCard(false);
        QVERIFY(!w.cardDraws());
        const QImage cpu = w.grabFramebuffer();
        w.setDrawOnCard(true);
        ctx_.makeCurrent(&surface_);
        QCOMPARE(card.size(), cpu.size());
        const QRect d = w.dataRect().toRect().adjusted(1, 1, -1, -1);
        int differ = 0, n = 0;
        for (int y = d.top(); y < d.bottom(); ++y)
            for (int x = d.left(); x < d.right(); ++x) {
                const QColor a = card.pixelColor(x, y), b = cpu.pixelColor(x, y);
                ++n;
                differ += std::max({std::abs(a.red() - b.red()), std::abs(a.green() - b.green()),
                                    std::abs(a.blue() - b.blue())}) > 8 ? 1 : 0;
            }
        std::fprintf(stderr, "test_gpu: processor vs card %d of %d pixels differ\n", differ, n);
        QVERIFY(differ <= n / 200);
    }
};

int main(int argc, char **argv) {
    std::fprintf(stderr, "test_gpu: start\n");
    QApplication app(argc, argv);             // (V2-18: a PlotWidget in a window)
    TestGpu tc;
    const int rc = QTest::qExec(&tc, argc, argv);
    std::fprintf(stderr, "test_gpu: done (%d)\n", rc);
    return rc;
}
#include "test_gpu.moc"
