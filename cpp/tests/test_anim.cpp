// test_anim.cpp — V2-17: the animations. The processor's picture (plot/anim_raster: pieces, fading, carrying over a
// pan), the Pulses' lines (plot/pulse_lines: on the drawn ψ lines, every drawn line followed once, the phases go on
// when the lines are worked out again), the plot's Particles and Pulses (time, pause, sliders, bodies, a Freeze drag)
// and the window (the bar's buttons, View menu, Space, the sliders). The GPU's pictures against these: test_gpu.
#include "app_settings.h"
#include "dev/compare_1x.h"
#include "model/scene_file.h"
#include "physics/field.h"
#include "physics/images.h"
#include "plot/anim_raster.h"
#include "plot/drawn_lines.h"
#include "plot/plot_widget.h"
#include "plot/pulse_lines.h"
#include "theme/theme.h"
#include "window/main_window.h"
#include "window/panels.h"
#include "window/plot_card.h"

#include <QSettings>
#include <QToolButton>
#include <QtTest>

#include <cmath>
#include <cstdio>
#include <set>

using namespace flowy;
using namespace flowy::plot;
using physics::cplx;
using physics::Element;
using physics::ElementType;
using physics::Scene;

namespace {
Scene preset(const char *relative) {
    return model::loadScene(dev::repoDir() + "/presets/" + relative).elements;
}
const char *LIFTING = "1 Verification cases (assignment)/08_lifting_cylinder.pflow";
const char *GROUND = "2 Bodies/03_cylinder_above_ground.pflow";
const char *CORNER = "3 Sector flows/01_corner_90.pflow";

double ink(const AnimPicture &p) {
    double s = 0;
    for (size_t i = 3; i < p.px.size(); i += 4)
        s += p.px[i];
    return s;
}

void setUp(PlotWidget &w, const Scene &s) {
    w.resize(900, 600);
    w.applyTheme(Theme::light());
    w.setElements(s);
    w.fitView();
    w.prepareFrame();
}
}  // namespace

class TestAnim : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QVERIFY(settingsName() == QLatin1String("Flowy 2 (tests)"));
        QSettings(QStringLiteral("IZTECH"), settingsName()).clear();
    }
    void cleanupTestCase() { QSettings(QStringLiteral("IZTECH"), settingsName()).clear(); }

    // ------------------------------------------------------------------------------------------------ the picture
    void pictureSteps() {
        AnimPalette pal;
        pal.rgba.fill({1.0f, 0.5f, 0.25f, 1.0f});
        AnimPicture p;
        p.resize(40, 20);
        // a horizontal piece of half-width 1 through pixel centres: full on its row, half a pixel beyond its ends
        animSegments(p, {10.5f, 10.5f, 20.5f, 10.5f, 0.0f, 1.0f, -1.0f, 0.0f}, pal, 1.0f, PieceMap{}, false);
        const auto at = [&](int i, int j, int c) { return p.px[(size_t(j) * 40 + size_t(i)) * 4 + size_t(c)]; };
        QCOMPARE(at(15, 10, 3), 1.0f);
        QCOMPARE(at(15, 10, 0), 1.0f);                        // (premultiplied: r · a)
        QCOMPARE(at(15, 10, 1), 0.5f);
        QCOMPARE(at(15, 11, 3), 0.5f);                        // (1 px off the axis: r + 0.5 − 1)
        QCOMPARE(at(15, 13, 3), 0.0f);
        QCOMPARE(at(22, 10, 3), 0.0f);
        QCOMPARE(at(21, 10, 3), 0.5f);                        // (1 px past its end: round, half covered)
        // band < 0: nothing; alpha scales it; MAX keeps the brighter
        AnimPicture q;
        q.resize(40, 20);
        animSegments(q, {5.5f, 5.5f, 9.5f, 5.5f, -1.0f, 1.0f, -1.0f, 0.0f}, pal, 1.0f, PieceMap{}, false);
        QCOMPARE(ink(q), 0.0);
        animSegments(q, {5.5f, 5.5f, 9.5f, 5.5f, 0.0f, 0.25f, -1.0f, 0.0f}, pal, 1.0f, PieceMap{}, true);
        QCOMPARE(q.px[(size_t(5) * 40 + 7) * 4 + 3], 0.25f);
        animSegments(q, {5.5f, 5.5f, 9.5f, 5.5f, 0.0f, 0.5f, -1.0f, 0.0f}, pal, 1.0f, PieceMap{}, true);
        QCOMPARE(q.px[(size_t(5) * 40 + 7) * 4 + 3], 0.5f);
        animSegments(q, {5.5f, 5.5f, 9.5f, 5.5f, 0.0f, 0.25f, -1.0f, 0.0f}, pal, 1.0f, PieceMap{}, true);
        QCOMPARE(q.px[(size_t(5) * 40 + 7) * 4 + 3], 0.5f);
        // fading: × keep − eps, never below 0
        animFade(q, 0.5f, 0.1f);
        QCOMPARE(q.px[(size_t(5) * 40 + 7) * 4 + 3], 0.15f);
        animFade(q, 0.5f, 0.1f);
        QCOMPARE(q.px[(size_t(5) * 40 + 7) * 4 + 3], 0.0f);
        // the same fading at any frame rate: 1 s at 60 fps = 1 s at 144 fps (keep^n · and the eps per second)
        double a60 = 1.0, a144 = 1.0;
        for (int i = 0; i < 60; ++i)
            a60 = std::max(a60 * trailKeep(1 / 60.0, 0.4) - trailEps(1 / 60.0), 0.0);
        for (int i = 0; i < 144; ++i)
            a144 = std::max(a144 * trailKeep(1 / 144.0, 0.4) - trailEps(1 / 144.0), 0.0);
        QVERIFY2(std::abs(a60 - a144) < 0.01, qPrintable(QStringLiteral("%1 vs %2").arg(a60).arg(a144)));
        // pulses: lit right behind the head, fading to the tail, off for the rest of the period
        QCOMPARE(pulseAlpha(0.30f, 0.30f, 0.4f), 1.0f);
        QVERIFY(std::abs(pulseAlpha(0.50f, 0.30f, 0.4f) - 0.5f) < 1e-6f);
        QCOMPARE(pulseAlpha(0.75f, 0.30f, 0.4f), 0.0f);
        QVERIFY(std::abs(pulseAlpha(0.10f, 0.90f, 0.4f) - 0.5f) < 1e-5f);   // (over the period's end)
    }

    void carryingOverAPan() {
        // a pan by 3.4 px: the picture moves by 3 whole pixels (no blur); the rest is remembered, so 10 such pans
        // move it by 34 px, not 30
        const Rect a{0, 100, 0, 50};
        float rx, ry, ox, oy;
        Rect shows;
        QVERIFY(carryMap(a, 100, 50, {3.4, 103.4, 0, 50}, 100, 50, rx, ry, ox, oy, shows));
        QCOMPARE(rx, 1.0f);
        QCOMPARE(ox, 3.0f);
        QCOMPARE(oy, 0.0f);
        Rect now = a;
        double moved = 0;
        for (int i = 1; i <= 10; ++i) {
            const Rect next{3.4 * i, 100 + 3.4 * i, 0, 50};
            QVERIFY(carryMap(now, 100, 50, next, 100, 50, rx, ry, ox, oy, shows));
            moved += ox;
            now = shows;
        }
        QCOMPARE(moved, 34.0);
        // a zoom by 1.5: stretched; by 3: starts again
        QVERIFY(carryMap(a, 100, 50, {0, 100 / 1.5, 0, 50 / 1.5}, 100, 50, rx, ry, ox, oy, shows));
        QVERIFY(std::abs(rx - 1 / 1.5f) < 1e-6f);
        QVERIFY(!carryMap(a, 100, 50, {0, 30, 0, 15}, 100, 50, rx, ry, ox, oy, shows));
        // the twin carries a pan exactly
        AnimPicture old, now2;
        old.resize(20, 10);
        old.px[(size_t(4) * 20 + 7) * 4 + 3] = 0.75f;
        now2.resize(20, 10);
        animCarry(now2, old, 1.0f, 1.0f, 3.0f, -1.0f);
        QCOMPARE(now2.px[(size_t(5) * 20 + 4) * 4 + 3], 0.75f);
        QCOMPARE(ink(now2), 0.75);
    }

    // ------------------------------------------------------------------------------------------------ the pulses' lines
    void pulsesRunOnTheDrawnLines_data() {
        QTest::addColumn<QString>("scene");
        QTest::newRow("lifting cylinder") << QString::fromLatin1(LIFTING);
        QTest::newRow("cylinder above the ground") << QString::fromLatin1(GROUND);
        QTest::newRow("corner 90") << QString::fromLatin1(CORNER);
    }
    void pulsesRunOnTheDrawnLines() {
        QFETCH(QString, scene);
        const Scene els = preset(scene.toUtf8().constData());
        View v;
        v.setPixelSize(800, 520);
        v.setTarget(fitRange(els));
        const Rect view = v.shown();
        const StreamSettings settings;
        const auto lines = pulseLines(els, view, 800, settings);
        QVERIFY(lines);
        QVERIFY2(lines->value.size() >= 15, qPrintable(QString::number(lines->value.size())));
        QVERIFY(lines->pieces() > 1000);
        QVERIFY(lines->sep > 0);
        // every piece the pulses show lies on its drawn line: |ψ(middle) − ψ_line| / (|V| upp) in pixels
        const physics::ImageSystem sys = physics::buildImageSystem(physics::activeElements(els));
        int checked = 0, off = 0;
        double worst = 0;
        for (size_t k = 0; k < lines->pieces(); ++k) {
            const cplx m = lines->ref + cplx(0.5 * (lines->a[2 * k] + lines->b[2 * k]),
                                             0.5 * (lines->a[2 * k + 1] + lines->b[2 * k + 1]));
            if (m.real() < view.x0 || m.real() > view.x1 || m.imag() < view.y0 ||
                m.imag() > view.y1)
                continue;
            const double psi = physics::complexPotential(sys, m).imag();
            const double speed = std::abs(physics::complexVelocity(sys, m));
            const double px = std::abs(psi - lines->value[size_t(lines->line[k])]) / (speed * lines->upp);
            ++checked;
            worst = std::max(worst, px);
            off += px > 0.35 ? 1 : 0;
        }
        std::fprintf(stderr, "test_anim: %s: %zu lines, %zu pieces, %d checked, worst %.3g px, %d over 0.35 px\n",
                     qPrintable(scene), lines->value.size(), lines->pieces(), checked, worst, off);
        QVERIFY(checked > 500);
        QVERIFY2(off <= checked / 100, qPrintable(QStringLiteral("%1 of %2 off").arg(off).arg(checked)));
        // every drawn line is followed: (almost) every drawn point has a piece within 2.5 px
        const DrawnLines dl = drawnLines(els, view, settings, 800, PULSE_EVERY_PX, 4.0);
        int near = 0, all = 0;
        for (const DrawnPoint &d : dl.points) {
            ++all;
            double best = 1e300;
            for (size_t k = 0; k < lines->pieces() && best > 2.5 * lines->upp; ++k) {
                const cplx a = lines->ref + cplx(lines->a[2 * k], lines->a[2 * k + 1]);
                best = std::min(best, std::abs(a - d.z));
            }
            near += best <= 2.5 * lines->upp ? 1 : 0;
            if (all >= 600)
                break;
        }
        QVERIFY2(near >= all * 97 / 100, qPrintable(QStringLiteral("%1 of %2").arg(near).arg(all)));
    }

    void pulsesGoOnWhenTheLinesAreWorkedOutAgain() {
        const Scene els = preset(LIFTING);
        View v;
        v.setPixelSize(800, 520);
        v.setTarget(fitRange(els));
        const Rect a = v.shown();
        const auto first = pulseLines(els, a, 800, {});
        const double T = 0.8;
        const double dx = 0.4 * a.width();
        const Rect b{a.x0 + dx, a.x1 + dx, a.y0, a.y1};
        const auto second = pulseLines(els, b, 800, {}, first.get(), T);
        // the new pieces in the overlap show the same phase as the old ones they lie on
        int same = 0, compared = 0;
        for (size_t k = 0; k < second->pieces(); k += 7) {
            const cplx m = second->ref + cplx(0.5 * (second->a[2 * k] + second->b[2 * k]),
                                              0.5 * (second->a[2 * k + 1] + second->b[2 * k + 1]));
            if (m.real() < b.x0 || m.real() > a.x1 || m.imag() < a.y0 || m.imag() > a.y1)
                continue;
            double best = 0.6 * first->upp;
            long found = -1;
            for (size_t q = 0; q < first->pieces(); ++q) {
                const cplx o = first->ref + cplx(0.5 * (first->a[2 * q] + first->b[2 * q]),
                                                 0.5 * (first->a[2 * q + 1] + first->b[2 * q + 1]));
                if (std::abs(o - m) < best) {
                    best = std::abs(o - m);
                    found = long(q);
                }
            }
            if (found < 0)
                continue;
            ++compared;
            // the old phase at this very point (its piece's middle moved along by the travel time)
            const size_t q = size_t(found);
            const cplx od(first->b[2 * q] - first->a[2 * q], first->b[2 * q + 1] - first->a[2 * q + 1]);
            const cplx om = first->ref + cplx(0.5 * (first->a[2 * q] + first->b[2 * q]),
                                              0.5 * (first->a[2 * q + 1] + first->b[2 * q + 1]));
            const double along = ((m - om) * std::conj(od)).real() / std::abs(od);
            const double was = first->phase(q, T) + along / double(first->speed[q]) / T;
            double d = std::abs(second->phase(k, T) - (was - std::floor(was)));
            d = std::min(d, 1.0 - d);
            same += d < 0.02 ? 1 : 0;
        }
        std::fprintf(stderr, "test_anim: phases: %d of %d the same\n", same, compared);
        QVERIFY(compared > 200);
        QVERIFY2(same >= compared * 95 / 100, qPrintable(QStringLiteral("%1 of %2").arg(same).arg(compared)));
    }

    void theLevelRuleShowsTheLinesDrawnNow() {
        // V2-17a: of the traced lines (the view's and one level finer), the pieces the rule shows lie on lines the view
        // draws, the ones it hides do not (finer lines between them, faded odd lines)
        const Scene els = preset(LIFTING);
        for (const double zoom : {1.0, 1.3, 0.8}) {
            View v;
            v.setPixelSize(800, 520);
            v.setTarget(fitRange(els));
            const Rect fit = v.shown();
            const double cx = fit.cx(), cy = fit.cy(), w = 0.5 * fit.width() / zoom, h = 0.5 * fit.height() / zoom;
            const auto lines = pulseLines(els, fit, 800, {});
            v.setTarget({cx - w, cx + w, cy - h, cy + h});      // (the view now: zoomed after the lines were made)
            const Rect r = v.shown();
            const StreamFrame f = prepareStream(els, v, {});
            LevelRule rule;
            rule.on = true;
            rule.smin = f.sminPx;
            rule.upp = f.upp;
            rule.q = f.q;
            rule.base = f.base;
            rule.invN = float(1.0 / f.norm);
            rule.floor = f.pulseFloor;
            rule.shift0 = lines->levelExp - (f.kN + int(f.base));
            // "drawn there": the plot's own twin draws a line through the piece's middle (its coverage)
            auto onDrawn = [&](cplx z) {
                const StreamProbe p = streamProbe(f, float(z.real() - f.cx), float(z.imag() - f.cy), 1.0f);
                return p.coverage >= 0.35f;
            };
            int shown = 0, shownOn = 0, hidden = 0, hiddenOn = 0;
            for (size_t k = 0; k < lines->pieces(); ++k) {
                const cplx m = lines->ref + cplx(0.5 * (lines->a[2 * k] + lines->b[2 * k]),
                                                 0.5 * (lines->a[2 * k + 1] + lines->b[2 * k + 1]));
                if (m.real() < r.x0 + 4 * f.upp || m.real() > r.x1 - 4 * f.upp || m.imag() < r.y0 + 4 * f.upp ||
                    m.imag() > r.y1 - 4 * f.upp)
                    continue;
                const float wgt = levelWeight(rule, lines->xLine[size_t(lines->line[k])], lines->speed[k]);
                if (wgt > 0.5f) {
                    ++shown;
                    shownOn += onDrawn(m) ? 1 : 0;
                } else if (wgt == 0.0f) {
                    ++hidden;
                    hiddenOn += onDrawn(m) ? 1 : 0;
                }
            }
            std::fprintf(stderr, "test_anim: zoom %.1f: shown %d (%d on drawn lines), hidden %d (%d on drawn lines)\n",
                         zoom, shown, shownOn, hidden, hiddenOn);
            QVERIFY(shown > 1000 && hidden > 1000);
            QVERIFY2(shownOn >= shown * 97 / 100, qPrintable(QStringLiteral("%1 of %2").arg(shownOn).arg(shown)));
            QVERIFY2(hiddenOn <= hidden * 5 / 100, qPrintable(QStringLiteral("%1 of %2").arg(hiddenOn).arg(hidden)));
        }
    }

    void panAndZoomFindTheirLinesTraced_data() {
        QTest::addColumn<QString>("scene");
        QTest::newRow("lifting cylinder") << QString::fromLatin1(LIFTING);
        QTest::newRow("cylinder above the ground") << QString::fromLatin1(GROUND);
    }
    void panAndZoomFindTheirLinesTraced() {
        // V2-17a: a pan by a fifth of the view or a zoom by 1.35× (in or out) — before the lines are worked out again
        // — finds a piece on (almost) every line it draws: no empty places until the next lines come
        QFETCH(QString, scene);
        const Scene els = preset(scene.toUtf8().constData());
        View v;
        v.setPixelSize(800, 520);
        v.setTarget(fitRange(els));
        const Rect a = v.shown();
        const auto lines = pulseLines(els, a, 800, {});
        const double W = a.width(), H = a.height();
        const double cx = a.cx(), cy = a.cy();
        const std::pair<const char *, Rect> moved[] = {
            {"pan right", {a.x0 + 0.2 * W, a.x1 + 0.2 * W, a.y0, a.y1}},
            {"pan up", {a.x0, a.x1, a.y0 + 0.2 * H, a.y1 + 0.2 * H}},
            {"zoom out", {cx - 0.675 * W, cx + 0.675 * W, cy - 0.675 * H, cy + 0.675 * H}},
            {"zoom in", {cx - 0.37 * W, cx + 0.37 * W, cy - 0.37 * H, cy + 0.37 * H}}};
        // a grid of the pieces' starts (cells of 2.5 px of the old view)
        const double cell = 2.5 * lines->upp;
        std::set<std::pair<long, long>> have;
        for (size_t k = 0; k < lines->pieces(); ++k) {
            const cplx z = lines->ref + cplx(lines->a[2 * k], lines->a[2 * k + 1]);
            have.insert({long(std::floor(z.real() / cell)), long(std::floor(z.imag() / cell))});
        }
        for (const auto &[what, r] : moved) {
            const DrawnLines dl = drawnLines(els, r, {}, 800, 4, 4.0);
            int near = 0, all = 0;
            for (const DrawnPoint &d : dl.points) {
                const long i = long(std::floor(d.z.real() / cell)), j = long(std::floor(d.z.imag() / cell));
                bool found = false;
                for (long dj = -1; dj <= 1 && !found; ++dj)
                    for (long di = -1; di <= 1 && !found; ++di)
                        found = have.count({i + di, j + dj}) > 0;
                ++all;
                near += found ? 1 : 0;
            }
            std::fprintf(stderr, "test_anim: %s, %s: %d of %d drawn points have a piece\n", qPrintable(scene), what,
                         near, all);
            QVERIFY2(near >= all * 97 / 100, qPrintable(QStringLiteral("%1: %2 of %3").arg(what).arg(near).arg(all)));
        }
    }

    // ------------------------------------------------------------------------------------------------ the plot
    void particlesMoveFadeAndPause() {
        PlotWidget w;
        setUp(w, preset(LIFTING));
        QVERIFY(!w.animated());
        w.setAnimMode(PlotWidget::AnimMode::Particles);
        QVERIFY(w.animated());
        QCOMPARE(int(w.particles().pos.size()), 1500);
        const std::vector<cplx> start = w.particles().pos;
        for (int i = 0; i < 30; ++i)
            w.advanceAnimation(1.0 / 60.0);
        double moved = 0;
        for (size_t i = 0; i < start.size(); ++i)
            moved += std::abs(w.particles().pos[i] - start[i]);
        QVERIFY(moved > 0.1 * start.size() * 0.01);
        QVERIFY(w.animationPicture().valid());
        const double inked = ink(w.animationPicture());
        QVERIFY(inked > 100);
        // the legend's scale: a round value ≈ twice the typical speed
        QCOMPARE(w.animTop(), physics::niceTop(2.0 * w.particles().vTyp));
        // paused: nothing moves, the trails stay as they are
        w.setPaused(true);
        const std::vector<cplx> held = w.particles().pos;
        for (int i = 0; i < 10; ++i)
            w.advanceAnimation(1.0 / 60.0);
        QVERIFY(w.particles().pos == held);
        QVERIFY(std::abs(ink(w.animationPicture()) - inked) < 1e-6 * inked);
        w.setPaused(false);
        // no trails (Trail length 0): dots only, the picture starts again every frame
        PlotWidget::AnimSettings s = w.animSettings();
        s.trail = 0;
        s.particles = 400;
        w.setAnimSettings(s);
        QCOMPARE(int(w.particles().pos.size()), 400);
        for (int i = 0; i < 5; ++i)
            w.advanceAnimation(1.0 / 60.0);
        QVERIFY(ink(w.animationPicture()) < 0.25 * inked);
        // back to Static: no animation, not paused
        w.setPaused(true);
        w.setAnimMode(PlotWidget::AnimMode::Static);
        QVERIFY(!w.animated());
        QVERIFY(!w.paused());
        QCOMPARE(PlotWidget::speedFactor(5), 1.0);
        QCOMPARE(PlotWidget::speedFactor(7), 2.0);
        QCOMPARE(PlotWidget::trailSeconds(0), 0.0);
    }

    void noParticlesInsideTheBodies() {
        PlotWidget w;
        setUp(w, preset(LIFTING));
        w.setBodiesShown(true);
        QTRY_VERIFY_WITH_TIMEOUT(!w.featuresPending() && w.bodies() && w.bodies()->count > 0, 60000);
        w.setAnimMode(PlotWidget::AnimMode::Particles);
        for (int i = 0; i < 60; ++i)
            w.advanceAnimation(1.0 / 60.0);
        const double R = std::sqrt(1.0 / (2.0 * M_PI));       // (μ = 1, V∞ = 1)
        int inside = 0;
        for (const cplx &z : w.particles().pos)
            inside += std::abs(z) < 0.95 * R ? 1 : 0;
        QCOMPARE(inside, 0);
    }

    void pulsesRunWithTheirSliders() {
        PlotWidget w;
        setUp(w, preset(LIFTING));
        w.setAnimMode(PlotWidget::AnimMode::Pulses);
        QTRY_VERIFY_WITH_TIMEOUT(!w.pulsesPending() && w.pulseLines() && w.pulseLines()->pieces() > 0, 60000);
        QVERIFY(w.pulsePeriod() > 0);
        w.advanceAnimation(0.0);
        const double c0 = w.pulseClock();
        w.advanceAnimation(0.05);
        const double d5 = w.pulseClock() - c0;
        QVERIFY(d5 > 0);
        QVERIFY(ink(w.animationPicture()) > 10);
        PlotWidget::AnimSettings s = w.animSettings();
        s.pulseSpeed = 7;                                     // twice as fast
        w.setAnimSettings(s);
        const double c1 = w.pulseClock();
        w.advanceAnimation(0.05);
        QVERIFY(std::abs((w.pulseClock() - c1) / d5 - 2.0) < 1e-6);
        // Spacing: the period follows (the lines stay)
        const auto lines = w.pulseLines();
        const double T = w.pulsePeriod();
        s.pulseSpacing = 8;
        w.setAnimSettings(s);
        QCOMPARE(w.pulseLines(), lines);
        QVERIFY(std::abs(w.pulsePeriod() / T - pulseSpacing(8) / pulseSpacing(4)) < 1e-9);
        // a pan within the lines' region keeps them; a far one (or a new scene) works them out again
        w.panByPixels(-100, 0);
        w.advanceAnimation(0.01);
        QCOMPARE(w.pulseLines(), lines);
        w.panByPixels(-2000, 0);
        w.advanceAnimation(0.01);
        QTRY_VERIFY_WITH_TIMEOUT(w.pulseLines() != lines && !w.pulsesPending(), 60000);
    }

    void freezeDragStopsTheAnimation() {
        PlotWidget w;
        setUp(w, preset(LIFTING));
        w.setAnimMode(PlotWidget::AnimMode::Particles);
        w.advanceAnimation(1.0 / 60.0);
        w.setMouseMode(PlotWidget::MouseMode::Move);
        w.setDragMode(PlotWidget::DragMode::Freeze);
        const QPointF at = w.widgetPoint(cplx(0, 0));
        QVERIFY(w.beginDragAt(at));
        w.dragTo(at + QPointF(30, 0));
        const std::vector<cplx> held = w.particles().pos;
        for (int i = 0; i < 5; ++i)
            w.advanceAnimation(1.0 / 60.0);
        QVERIFY(w.particles().pos == held);
        w.endDrag();
        // Hide stagnation & bodies (and Live): the particles go on while dragging
        w.setDragMode(PlotWidget::DragMode::HideFeatures);
        const QPointF at2 = w.widgetPoint(cplx(w.elements()[1].get("x0"), w.elements()[1].get("y0")));
        QVERIFY(w.beginDragAt(at2));
        w.dragTo(at2 + QPointF(20, 0));
        const std::vector<cplx> before = w.particles().pos;
        w.advanceAnimation(1.0 / 60.0);
        QVERIFY(!(w.particles().pos == before));
        w.endDrag();
    }

    // ------------------------------------------------------------------------------------------------ the window
    void windowButtonsMenuAndSpace() {
        MainWindow win;
        win.resize(1536, 830);
        win.show();
        QVERIFY(QTest::qWaitForWindowExposed(&win));
        win.questions.saveChanges = [] { return QStringLiteral("discard"); };
        QVERIFY(win.loadPreset(QString::fromStdString(dev::repoDir() + "/presets/" + LIFTING)));
        QToolButton *particles = win.findChild<CanvasBar *>()->viewButton(QStringLiteral("particles"));
        QVERIFY(particles->isEnabled());
        QVERIFY(!win.pauseAction()->isEnabled());
        particles->click();
        QCOMPARE(win.plot()->animMode(), PlotWidget::AnimMode::Particles);
        QCOMPARE(win.viewMode(), QStringLiteral("particles"));
        QVERIFY(win.pauseAction()->isEnabled());
        win.togglePause();
        QVERIFY(win.plot()->paused());
        QVERIFY(win.pauseAction()->isChecked());
        win.togglePause();
        QVERIFY(!win.plot()->paused());
        // the sliders
        win.settingsPanel()->setSliderValue(QStringLiteral("particles"), 800);
        QCOMPARE(win.plot()->animSettings().particles, 800);
        win.settingsPanel()->setSliderValue(QStringLiteral("pulse_spacing"), 6);
        QCOMPARE(win.plot()->animSettings().pulseSpacing, 6);
        QVERIFY(win.settingsPanel()->slider(QStringLiteral("trail"))->isEnabled());
        win.setViewMode(QStringLiteral("pulses"));
        QCOMPARE(win.plot()->animMode(), PlotWidget::AnimMode::Pulses);
        QVERIFY(win.findChild<CanvasBar *>()->viewButton(QStringLiteral("pulses"))->isChecked());
        win.setViewMode(QStringLiteral("static"));
        QVERIFY(!win.pauseAction()->isEnabled());
        win.togglePause();                                    // (nothing to pause)
        QVERIFY(!win.plot()->paused());
    }
};

int main(int argc, char **argv) {
    std::fprintf(stderr, "test_anim: start\n");
    std::fflush(stderr);
    qputenv("FLOWY_NO_1X_COMPARE", "1");
    if (qEnvironmentVariableIsEmpty("FLOWY_SETTINGS_NAME"))
        qputenv("FLOWY_SETTINGS_NAME", "Flowy 2 (tests)");
    QApplication app(argc, argv);
    loadBundledFonts();
    TestAnim t;
    return QTest::qExec(&t, argc, argv);
}

#include "test_anim.moc"
