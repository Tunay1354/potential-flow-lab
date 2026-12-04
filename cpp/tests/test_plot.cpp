// test_plot.cpp — V2-04, the plot engine: the view in double (pixels ↔ data far away and far zoomed in), pan and the
// zoom limits (1.x's rules), Fit, the axes' ticks, the grid, the frame meter, the wall geometry, the widget's hand
// (pan / zoom / limits) and what it paints; everything checked against 1.x's golden data (dev::compareWith1x).
#include "dev/compare_1x.h"
#include "model/scene_file.h"
#include "plot/frame_meter.h"
#include "plot/grid.h"
#include "plot/plot_widget.h"
#include "plot/ticks.h"
#include "plot/view.h"
#include "plot/wall_geometry.h"
#include "theme/theme.h"
#include "verify/report.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QImage>
#include <QPainter>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>
#include <cstdio>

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

physics::Scene liftingCylinder() {
    return {make(ElementType::Uniform, {{"V", 1.0}}), make(ElementType::Doublet, {{"mu", 1.0}}),
            make(ElementType::Vortex, {{"Gamma", 2.0}})};
}
}  // namespace

class TestPlot : public QObject {
    Q_OBJECT
private slots:
    void viewKeepsAspectAndMapsBothWays() {
        View v;
        v.setPixelSize(800, 400);
        v.setTarget({-4, 4, -2.6, 2.6});                 // taller than the area's aspect → x widened
        const Rect s = v.shown();
        QCOMPARE(s.height(), 5.2);
        QVERIFY(std::abs(s.width() - 10.4) < 1e-12);
        QVERIFY(std::abs(v.toPx(s.x0)) < 1e-9 && std::abs(v.toPx(s.x1) - 800) < 1e-9);
        QVERIFY(std::abs(v.toPy(s.y1)) < 1e-9 && std::abs(v.toPy(s.y0) - 400) < 1e-9);   // y up
        QVERIFY(std::abs(v.fromPx(v.toPx(1.234)) - 1.234) < 1e-12);
        QVERIFY(std::abs(v.fromPy(v.toPy(-0.75)) + 0.75) < 1e-12);
    }

    void viewIsExactFarAwayAndFarZoomedIn() {
        // 10 000× closer than a Fit of ~10 units, a million units from the origin: one pixel is still one pixel
        View v;
        v.setPixelSize(1000, 600);
        const double c = 1.0e6, w = 1e-3;
        v.setTarget({c - w / 2, c + w / 2, -7e5 - 0.3e-3, -7e5 + 0.3e-3});
        const double upp = v.unitsPerPixel();
        QVERIFY(std::abs(upp - 1e-6) < 1e-12);           // (c ± w/2 is only exact to ~1e-10 at 1e6)
        for (double px : {0.0, 0.5, 1.0, 333.25, 999.0}) {
            QVERIFY(std::abs(v.toPx(v.fromPx(px)) - px) < 1e-3);
            QVERIFY(std::abs(v.toPy(v.fromPy(px)) - px) < 1e-3);
        }
        const double before = v.fromPx(500);
        v.panPixels(-1, 0);                             // content follows the mouse: the view goes right
        QVERIFY(std::abs(v.fromPx(500) - before - upp) < 1e-6 * upp + 1e-10);
    }

    void zoomStopsAtTheLimitsLikeOneX() {
        // 1.x PlotViewBox.scaleBy: the factor is cut so the view reaches the limit; at the limit nothing happens
        QCOMPARE(clampZoomFactor(0.5, 2.0, 1.0, 0.1, 100.0), 0.5);
        const double k = clampZoomFactor(0.01, 2.0, 1.0, 0.1, 100.0);       // the narrow side reaches 0.1
        QVERIFY(std::abs(k * 1.0 - 0.1 * (1 + 1e-9)) < 1e-15);
        QCOMPARE(clampZoomFactor(0.5, 0.1 * (1 + 1e-9), 0.2, 0.1, 100.0), 1.0);   // at the limit: nothing
        QCOMPARE(clampZoomFactor(std::nan(""), 1, 1, 0.1, 10), 1.0);
        QCOMPARE(clampZoomFactor(-2, 1, 1, 0.1, 10), 1.0);
        View v;
        v.setPixelSize(500, 500);
        v.setTarget({-1, 1, -1, 1});
        v.setLimits(0.2, 20.0);
        int steps = 0;
        while (v.zoomBy(0.743, 0.3, -0.2) && steps < 100)
            ++steps;
        QVERIFY(steps > 3 && steps < 100);
        QVERIFY(std::abs(v.shown().width() - 0.2) < 1e-6);
        QVERIFY(!v.zoomBy(0.743, 0.0, 0.0));            // a further notch does nothing
        while (v.zoomBy(1.346, 0, 0))
            ;
        QVERIFY(std::abs(v.shown().width() - 20.0) < 1e-6);
        QCOMPARE(zoomLimitSide(v.shown(), {0.2, 20.0}), ZoomLimit::Out);
        QCOMPARE(zoomLimitSide(Rect{0, 0.205, 0, 0.3}, {0.2, 20.0}), ZoomLimit::In);
        QCOMPARE(zoomLimitSide(Rect{0, 1, 0, 1}, {0.2, 20.0}), ZoomLimit::None);
    }

    void fitAndLimitsFollowTheScene() {
        QCOMPARE(fitRange({}), initialRange());
        QCOMPARE(initialRange(), (Rect{-4.0, 4.0, -2.6, 2.6}));
        const Rect f = fitRange(liftingCylinder());      // one point (0, 0): pad 2.5
        QCOMPARE(f, (Rect{-2.5, 2.5, -2.5, 2.5}));
        const auto [lo, hi] = sceneZoomLimits(liftingCylinder());
        QCOMPARE(lo, 5.0 / ZOOM_RANGE);
        QCOMPARE(hi, 5.0 * ZOOM_RANGE);
        const auto [wlo, whi] = widenedLimits({1.0, 2.0}, Rect{0, 0.5, 0, 3}, nullptr);
        QCOMPARE(wlo, 0.5);
        QCOMPARE(whi, 3.0);
        const Rect inc{0, 100, 0, 1};
        QCOMPARE(widenedLimits({1.0, 2.0}, Rect{0, 1, 0, 1}, &inc).second, 400.0);   // room 4 round a set view
    }

    void ticksLikePyqtgraph() {
        const auto lv = tickValues(-4.0, 4.0, 978.0);
        QVERIFY(lv.size() >= 2);
        QCOMPARE(lv[0].spacing, 1.0);
        QCOMPARE(tickStrings(lv[0].values, lv[0].spacing).front(), std::string("-4"));
        QCOMPARE(tickStrings({0.5, -2.5}, 0.5), (std::vector<std::string>{"0.5", "-2.5"}));
        QCOMPARE(tickStrings({20000.0, 0.0001}, 0.1), (std::vector<std::string>{"20000", "0.0001"}));
        QCOMPARE(tickStrings({1e-5}, 1e-5), (std::vector<std::string>{"1e-05"}));
        QVERIFY(tickValues(1, 1, 500).empty());
    }

    void gridLinesAndFading() {
        View v;
        v.setPixelSize(976, 544);
        v.setTarget({-4, 4, -2.6, 2.6});
        const GridSpec g = gridSpec(v, 1033, 586);
        for (int i = 0; i < 2; ++i)
            for (int ax = 0; ax < 2; ++ax) {
                const GridAxis &a = g[size_t(i)][size_t(ax)];
                const double lg = std::log10(a.spacing);
                QVERIFY(std::abs(lg - std::round(lg)) < 1e-12);          // a power of ten
                QVERIFY(a.alpha >= 0 && a.alpha <= 50.0 / 255 + 1e-12);
                QVERIFY(a.firstPx >= 0 && a.firstPx < a.stepPx);
            }
        QCOMPARE(g[0][0].spacing, 10.0);                 // coarse: the view's size rounded to a decade
        QCOMPARE(g[1][0].spacing, 1.0);                  // fine: a tenth of it
        QVERIFY(g[1][0].alpha > 0.15);                   // ~93 px apart: fully visible
        // a line at x = 0 lies at firstPx + k · stepPx
        const double x0px = v.toPx(0.0);
        const double k = (x0px - g[1][0].firstPx) / g[1][0].stepPx;
        QVERIFY(std::abs(k - std::round(k)) < 1e-9);
    }

    void frameMeterLikeOneX() {
        FrameMeter m;
        double t = 0;
        for (int k = 0; k < 200; ++k) {                  // 200 frames at 100 fps, one slow frame of 100 ms
            t += (k == 100) ? 0.1 : 0.01;
            m.add(t - 0.002, t);
        }
        const FrameSummary s = m.summary(0, t);
        QCOMPARE(s.frames, 200);
        QVERIFY(std::abs(*s.worstMs - 100.0) < 1e-6);
        QVERIFY(std::abs(*s.low1 - 1.0 / ((0.1 + 0.01) / 2)) < 1e-6);   // slowest 1 % of 199 gaps = 2 gaps
        QVERIFY(std::abs(*s.below45 - 100.0 * 0.1 / (198 * 0.01 + 0.1)) < 1e-9);
        QVERIFY(std::abs(m.fps(t) - 100.0) <= 1.0);
        QVERIFY(std::abs(*m.paintMedianMs() - 2.0) < 1e-9);
        const FrameSummary idle = m.summary(0, t, 0.05);  // the 100 ms gap does not count as a frame
        QVERIFY(*idle.worstMs < 10.5);
        QVERIFY(!m.summary(10, 20).fps);
    }

    void wallGeometry() {
        // a floor (fluid above) and a wall on the right (fluid on the left): an L
        const Element floor = make(ElementType::Wall, {{"xw", 0.0}, {"yw", -1.0}, {"theta_w", 0.0}, {"side", 0}});
        const Element right = make(ElementType::Wall, {{"xw", 2.0}, {"yw", 0.0}, {"theta_w", 90.0}, {"side", 0}});
        const Rect r{-4, 4, -3, 3};
        QVERIFY(physics::signedDistance(floor, {0, 0}) > 0);
        const Polygon fluid = fluidPolygon({floor, right}, r);
        QCOMPARE(int(fluid.size()), 4);
        for (const auto &z : fluid)
            QVERIFY(z.real() <= 2.0 + 1e-12 && z.imag() >= -1.0 - 1e-12);
        const auto seg = visibleWallSegment(floor, {right}, r);
        QVERIFY(seg);
        QVERIFY(std::abs(std::max(seg->first.real(), seg->second.real()) - 2.0) < 1e-12);   // stops at the corner
        QVERIFY(!rayInRect({0, 0}, {1, 0}, Rect{-4, -1, -1, 1}));      // the ray points away from the rect
        QCOMPARE(pointSegmentDistance({0, 1}, {-1, 0}, {1, 0}), 1.0);
    }

    void sameAsOneX() {
        const dev::Report r = dev::compareWith1x();
        QVERIFY2(r.ok(), r.text().c_str());
        bool ticks = false, fits = false, walls = false;
        for (const auto &p : r.parts) {
            ticks |= p.what.rfind("Axis ticks", 0) == 0 && p.checked > 1000;
            fits |= p.what.rfind("Fit view", 0) == 0 && p.checked > 100;
            walls |= p.what.rfind("Wall drawing", 0) == 0 && p.checked > 200;
        }
        QVERIFY(ticks && fits && walls);
    }

    void widgetPansZoomsAndStopsAtTheLimits() {
        PlotWidget w;
        w.resize(1000, 600);
        w.applyTheme(Theme::light());
        w.setElements(liftingCylinder());
        w.fitView();
        const QRectF d = w.dataRect();
        QVERIFY(d.left() > 40 && d.bottom() < 600 - 25 && d.width() > 800);
        QCOMPARE(w.view().height(), 5.0);                // Fit (5 × 5) in a wide area: the height decides
        QVERIFY(std::abs(w.zoomVsFit() - 1.0) < 1e-12);
        const Rect before = w.view();
        w.panByPixels(100, 0);                            // drag right by 100 px: the view moves left
        QVERIFY(std::abs((before.x0 - w.view().x0) - 100 * w.viewModel().unitsPerPixel()) < 1e-12);
        QSignalSpy limit(&w, &PlotWidget::zoomLimitReached);
        const QPointF mid = d.center();
        for (int k = 0; k < 200; ++k)
            w.zoomAt(std::pow(WHEEL_STEP, 120 * WHEEL_SCALE), mid);   // 200 notches in
        QCOMPARE(limit.count(), 1);                       // said once, on arrival
        QCOMPARE(limit.at(0).at(0).toBool(), true);
        QVERIFY(std::abs(std::min(w.view().width(), w.view().height()) - 5.0 / ZOOM_RANGE) < 1e-9);
        QVERIFY(std::abs(w.zoomVsFit() - ZOOM_RANGE) / ZOOM_RANGE < 1e-6);
        for (int k = 0; k < 400; ++k)
            w.zoomAt(std::pow(WHEEL_STEP, -120 * WHEEL_SCALE), mid);  // all the way out
        QCOMPARE(limit.count(), 2);
        QCOMPARE(limit.at(1).at(0).toBool(), false);
        QVERIFY(std::abs(std::max(w.view().width(), w.view().height()) - 5.0 * ZOOM_RANGE) / (5.0 * ZOOM_RANGE)
                < 1e-6);
        w.fitView();
        QCOMPARE(w.view().height(), 5.0);
    }

    void handOnThePlot() {
        // the mouse as a user moves it: left drag pans, right drag zooms about the press point, the wheel zooms
        PlotWidget w;
        w.resize(1000, 600);
        w.applyTheme(Theme::light());
        w.setElements(liftingCylinder());
        w.fitView();
        const QPoint mid = w.dataRect().center().toPoint();
        const double upp = w.viewModel().unitsPerPixel();
        const Rect v0 = w.view();
        QTest::mousePress(&w, Qt::LeftButton, {}, mid);
        QTest::mouseMove(&w, mid + QPoint(40, -30));
        QTest::mouseRelease(&w, Qt::LeftButton, {}, mid + QPoint(40, -30));
        QVERIFY(std::abs((v0.x0 - w.view().x0) - 40 * upp) < 1e-9);   // dragged right → the view went left
        QVERIFY(std::abs((v0.y0 - w.view().y0) - 30 * upp) < 1e-9);   // dragged up → the view went down
        // the wheel: one notch in about the mouse; the point under the mouse stays put
        const QPointF at = QPointF(mid) + QPointF(-120, 50);
        const double xBefore = w.viewModel().fromPx(at.x() - w.dataRect().left());
        QWheelEvent wheel(at, w.mapToGlobal(at), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
                          Qt::NoScrollPhase, false);
        QApplication::sendEvent(&w, &wheel);
        QVERIFY(std::abs(w.viewModel().unitsPerPixel() / upp - std::pow(1.02, -15.0)) < 1e-12);
        QVERIFY(std::abs(w.viewModel().fromPx(at.x() - w.dataRect().left()) - xBefore) < 1e-9);
        // right drag down by 10 px: 1.02^10 out
        const double before = w.viewModel().unitsPerPixel();
        QTest::mousePress(&w, Qt::RightButton, {}, mid);
        QTest::mouseMove(&w, mid + QPoint(0, 10));
        QTest::mouseRelease(&w, Qt::RightButton, {}, mid + QPoint(0, 10));
        QVERIFY(std::abs(w.viewModel().unitsPerPixel() / before - std::pow(1.02, 10.0)) < 1e-9);
    }

    void paintsSymbolsWallsAndAxes() {
        PlotWidget w;
        w.resize(900, 560);
        const Theme &t = Theme::light();
        w.applyTheme(t);
        const Element src = make(ElementType::Source, {{"m", 1.0}, {"x0", -1.0}, {"y0", 0.5}});
        const Element floor = make(ElementType::Wall, {{"xw", 0.0}, {"yw", -1.5}, {"theta_w", 0.0}, {"side", 0}});
        w.setElements({make(ElementType::Uniform, {{"V", 1.0}}), src, floor});
        w.setView({-4, 4, -2.6, 2.6});
        QImage img(w.size(), QImage::Format_ARGB32_Premultiplied);
        img.fill(t.color("plot_bg"));
        {
            QPainter p(&img);
            w.prepareFrame();
            w.paintOverlay(p);
        }
        const QRectF d = w.dataRect();
        auto at = [&](double x, double y) {
            const auto &v = w.viewModel();
            return img.pixelColor(int(d.left() + v.toPx(x)), int(d.top() + v.toPy(y)));
        };
        QCOMPARE(at(-1.0, 0.5), t.color("el_source"));   // the source's dot
        const QColor wall = at(0.37, -1.5);              // the wall line (3 px)
        QVERIFY2(std::abs(wall.red() - t.color("el_wall").red()) < 30, qPrintable(wall.name()));
        const QColor solid = at(0.3, -2.3);              // below the floor: shaded
        QVERIFY(solid != t.color("plot_bg"));
        QCOMPARE(at(1.3, 1.7), t.color("plot_bg"));      // fluid: nothing (the grid is the GPU's)
        // the axis lines: one column left of the data area, one row below it
        QCOMPARE(img.pixelColor(int(d.left()) - 1, int(d.center().y())), t.color("plot_axis"));
        QCOMPARE(img.pixelColor(int(d.center().x()), int(d.bottom()) + 1), t.color("plot_axis"));
        // a sink is drawn in its own colour
        w.setElements({make(ElementType::Source, {{"m", -1.0}})});
        img.fill(t.color("plot_bg"));
        {
            QPainter p(&img);
            w.prepareFrame();
            w.paintOverlay(p);
        }
        QCOMPARE(at(0.0, 0.0), t.color("el_sink"));
    }

    void stagnationPointsOnThePlot() {
        // V2-08: worked out in the background for 3 × the view; a click selects a point (its dividing lines, its box),
        // a click elsewhere deselects; panning inside the region keeps them, a zoom in of 3 × searches again
        PlotWidget w;
        w.resize(1000, 600);
        const Theme &t = Theme::light();
        w.applyTheme(t);
        QElapsedTimer clock;
        clock.start();
        w.setElements(liftingCylinder());
        w.fitView();
        QTRY_VERIFY_WITH_TIMEOUT(!w.featuresPending(), 20000);
        std::fprintf(stderr, "test_plot: lifting cylinder's stagnation points in %lld ms\n",
                     static_cast<long long>(clock.elapsed()));
        const auto &f = w.features();
        QCOMPARE(int(f.points.size()), 2);
        for (const auto &p : f.points)
            QCOMPARE(int(p.kind), int(physics::StagnationKind::Body));
        QVERIFY(!f.dividing.empty());
        // a click on the first point selects it, a click on empty fluid deselects
        const auto &v = w.viewModel();
        const QRectF d = w.dataRect();
        const QPoint at(int(std::lround(d.left() + v.toPx(f.points[0].z.real()))),
                        int(std::lround(d.top() + v.toPy(f.points[0].z.imag()))));
        QTest::mouseClick(&w, Qt::LeftButton, {}, at + QPoint(3, -2));
        QVERIFY(w.selectedStagnation() && *w.selectedStagnation() == 0);
        QImage img(w.size(), QImage::Format_ARGB32_Premultiplied);
        img.fill(t.color("plot_bg"));
        {
            QPainter p(&img);
            w.prepareFrame();
            w.paintOverlay(p);
        }
        QCOMPARE(img.pixelColor(at), t.color("stagnation"));          // the marker: a ring with a cross (its centre)
        int ink = 0;                                                  // its dividing lines and its box are drawn
        for (int y = 0; y < img.height(); ++y)
            for (int x = 0; x < img.width(); ++x)
                ink += img.pixelColor(x, y) == t.color("dividing_streamline") ? 1 : 0;
        QVERIFY2(ink > 200, qPrintable(QString::number(ink)));
        QTest::mouseClick(&w, Qt::LeftButton, {}, QPoint(int(d.left()) + 30, int(d.top()) + 30));
        QVERIFY(!w.selectedStagnation());
        // a pan inside the searched region: nothing to do; a zoom in of 3 ×: searched again at the finer scale
        w.setView({-3.5, 3.5, -2.0, 2.0});
        QVERIFY(!w.featuresPending());
        const Rect r = w.view();
        w.setView({r.x0 / 3, r.x1 / 3, r.y0 / 3, r.y1 / 3});
        QVERIFY(w.featuresPending());
        QTRY_VERIFY_WITH_TIMEOUT(!w.featuresPending(), 20000);
        QCOMPARE(int(w.features().points.size()), 2);
        // a new scene: the old points go at once
        w.setElements({make(ElementType::Uniform, {{"V", 1.0}}), make(ElementType::Source, {{"m", 1.0}})});
        QVERIFY(w.features().points.empty());
        QTRY_VERIFY_WITH_TIMEOUT(!w.featuresPending(), 20000);
        QCOMPARE(int(w.features().points.size()), 1);
    }

    void dividingLinesFromOutsideTheView() {
        // V2-08a (his screenshots, 09_source_near_wall / 02_source_in_corner): zoomed in where the dividing streamline
        // runs but its stagnation point (on the wall) is outside the searched region, the line is still there (the
        // whole scene's points, also without a free stream); a zoom out beyond the region draws the other levels'
        // lines at once while the view's own are worked out
        PlotWidget w;
        w.resize(1000, 600);
        const Theme &t = Theme::light();
        w.applyTheme(t);
        w.setAllDividingShown(true);
        w.setElements({make(ElementType::Wall, {{"xw", 0.0}, {"yw", 0.0}, {"theta_w", 0.0}, {"side", 0}}),
                       make(ElementType::Source, {{"m", 2.0}, {"x0", 0.0}, {"y0", 1.0}})});
        w.setView({-0.25, 0.25, 0.80, 1.03});
        QTRY_VERIFY_WITH_TIMEOUT(!w.featuresPending(), 20000);
        const physics::FlowFeatures &f = w.features();
        QVERIFY(f.region.y0 > 0.0);                                   // the wall's point is outside the region …
        int along = 0;                                                // … its line x = 0 runs through the view
        for (const auto &ln : f.dividing)
            for (const auto &z : ln)
                along += std::abs(z.real()) < 1e-6 && z.imag() > 0.8 && z.imag() < 0.99 ? 1 : 0;
        QVERIFY2(along > 10, qPrintable(QString::number(along)));
        auto ink = [&]() {
            QImage img(w.size(), QImage::Format_ARGB32_Premultiplied);
            img.fill(t.color("plot_bg"));
            {
                QPainter p(&img);
                w.prepareFrame();
                w.paintOverlay(p);
            }
            int n = 0;
            for (int y = 0; y < img.height(); ++y)
                for (int x = 0; x < img.width(); ++x)
                    n += img.pixelColor(x, y) == t.color("dividing_streamline") ? 1 : 0;
            return n;
        };
        QVERIFY(ink() > 200);
        // much deeper, then back out 8 ×: not worked out for this view yet, drawn from the levels already there
        w.setView({-0.01, 0.01, 0.90, 0.91});
        QTRY_VERIFY_WITH_TIMEOUT(!w.featuresPending(), 20000);
        w.setView({-0.08, 0.08, 0.86, 0.94});
        QVERIFY(w.featuresPending());
        QVERIFY2(ink() > 200, "nothing drawn while the view's own lines are worked out");
        QTRY_VERIFY_WITH_TIMEOUT(!w.featuresPending(), 20000);
    }

    void solidBodiesOnThePlot() {
        // V2-10: the Solid bodies layer (off by default, as 1.x): switched on after the stagnation points are there, the
        // view's bodies are worked out in the background; the inside is filled (and hatched), the outside is not; a
        // scene without a free stream has none
        PlotWidget w;
        w.resize(1000, 600);
        const Theme &t = Theme::light();
        w.applyTheme(t);
        w.setElements({make(ElementType::Uniform, {{"V", 1.0}}), make(ElementType::Source, {{"m", 2.0}, {"x0", -1.0}}),
                       make(ElementType::Source, {{"m", -2.0}, {"x0", 1.0}})});      // a Rankine oval
        w.fitView();
        QTRY_VERIFY_WITH_TIMEOUT(!w.featuresPending(), 20000);
        QVERIFY(!w.bodiesShown() && !w.bodies());
        w.setBodiesShown(true);
        QVERIFY(w.featuresPending());
        QTRY_VERIFY_WITH_TIMEOUT(!w.featuresPending(), 20000);
        QVERIFY(w.bodies());
        QCOMPARE(w.bodies()->count, 1);
        QVERIFY(!w.bodies()->fill.empty() && !w.bodies()->edge.empty());
        QImage img(w.size(), QImage::Format_ARGB32_Premultiplied);
        img.fill(t.color("plot_bg"));
        {
            QPainter p(&img);
            w.prepareFrame();
            w.paintOverlay(p);
        }
        const auto &v = w.viewModel();
        const QRectF d = w.dataRect();
        auto px = [&](double x, double y) {
            return img.pixelColor(int(std::lround(d.left() + v.toPx(x))), int(std::lround(d.top() + v.toPy(y))));
        };
        const QColor body = t.color("body_fill"), bg = t.color("plot_bg");
        int inside = 0, outside = 0;
        for (double x = -0.6; x <= 0.6; x += 0.1) {
            inside += px(x, 0.3) != bg ? 1 : 0;                  // in the oval (half height ≈ 0.85)
            outside += px(x, 1.6) != bg ? 1 : 0;                 // above it
        }
        QCOMPARE(inside, 13);
        QCOMPARE(outside, 0);
        QVERIFY(px(0.0, 0.4) == body || px(0.05, 0.4) == body);
        // no free stream: no bodies
        w.setElements({make(ElementType::Source, {{"m", 2.0}})});
        QTRY_VERIFY_WITH_TIMEOUT(!w.featuresPending(), 20000);
        QVERIFY(!w.bodies() || w.bodies()->count == 0);
    }

    void presetsOpenOnThePlot() {
        // every preset: elements on the plot, its saved view (or Fit) shown, limits round it
        const QDir root(QString::fromUtf8(dev::repoDir().c_str()) + QStringLiteral("/presets"));
        int n = 0;
        PlotWidget w;
        w.resize(1000, 600);
        w.applyTheme(Theme::dark());
        for (const QString &folder : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
            const QDir dir(root.filePath(folder));
            for (const QString &fn : dir.entryList({QStringLiteral("*.pflow")}, QDir::Files)) {
                const auto doc = model::loadScene(std::filesystem::path(dir.filePath(fn).toStdU16String()));
                w.setElements(doc.elements);
                if (doc.view)
                    w.setView({doc.view->x0, doc.view->x1, doc.view->y0, doc.view->y1});
                else
                    w.fitView();
                const Rect v = w.view();
                if (doc.view) {                           // the saved view is inside what is shown
                    QVERIFY(v.x0 <= doc.view->x0 + 1e-9 && v.x1 >= doc.view->x1 - 1e-9);
                    QVERIFY(v.y0 <= doc.view->y0 + 1e-9 && v.y1 >= doc.view->y1 - 1e-9);
                }
                const auto [lo, hi] = w.viewModel().limits();
                QVERIFY(lo <= std::min(v.width(), v.height()) && hi >= std::max(v.width(), v.height()));
                QImage img(w.size(), QImage::Format_ARGB32_Premultiplied);
                QPainter p(&img);
                w.prepareFrame();
                w.paintOverlay(p);                        // (draws without trouble)
                ++n;
            }
        }
        QVERIFY(n >= 20);
    }

    void verificationReport() {
        // V2-12: `Flowy --verify` — the 108 checks of 1.x's report hold, the files are written, a figure is the plot
        const verify::Report rep = verify::collect(QString(), [](const std::string &) {});
        QCOMPARE(int(rep.checks.size()), 108);
        for (const physics::Check &c : rep.checks)
            QVERIFY2(c.ok(), (c.caseName + ": " + c.quantity + " = " + verify::num(c.numerical)).c_str());
        QCOMPARE(int(rep.scenes.size()), 10);
        QTemporaryDir dir;
        const auto paths = verify::write(rep, dir.path());
        QFile html(paths[0]);
        QVERIFY(html.open(QIODevice::ReadOnly));
        QVERIFY(html.readAll().contains("108 of 108 checks OK"));
        QFile csv(paths[2]);
        QVERIFY(csv.open(QIODevice::ReadOnly));
        QCOMPARE(csv.readAll().count('\n'), 109);
        const QImage fig = verify::sceneFigure(rep.scenes[7]);          // the lifting cylinder
        QVERIFY(fig.width() > 1800 && fig.height() > 1300);
        // the body is filled: its centre is not the paper's colour (the hatching), the free stream is lines + paper
        const QColor paper = Theme::light().color("plot_bg");
        QVERIFY(fig.pixelColor(fig.width() / 2 + 20, fig.height() / 2 - 60) != paper);
    }
};

int main(int argc, char **argv) {
    std::fprintf(stderr, "test_plot: start\n");
    std::fflush(stderr);
    QApplication app(argc, argv);
    loadBundledFonts();
    TestPlot tc;
    const int rc = QTest::qExec(&tc, argc, argv);
    std::fprintf(stderr, "test_plot: done (%d)\n", rc);
    std::fflush(stderr);
    return rc;
}
#include "test_plot.moc"
