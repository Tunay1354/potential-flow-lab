// test_beaver.cpp — V2-21: the beaver (1.x app/beaver). His pixel art pixel for pixel as 1.x draws it, his words (the
// file made from 1.x's lines.py), the speech bubble (typing, holding, dialogs), and the beaver in the window: on his
// perch right of Help, his menu and questions (click, P, keys), on the glass in Static, carried by the flow in
// Particles (out of the view, down a drain, dizzy round a vortex, stuck at a stagnation point), knocked along a line
// in Pulses, going home, asleep, remarks now and then, View → Beaver.
#include "app/loading_screen.h"
#include "app_settings.h"
#include "beaver/art.h"
#include "beaver/beaver.h"
#include "beaver/bubble.h"
#include "beaver/lines.h"
#include "chrome/header.h"
#include "dev/compare_1x.h"
#include "model/scene_model.h"
#include "plot/plot_widget.h"
#include "plot/pulse_lines.h"
#include "theme/theme.h"
#include "window/main_window.h"

#include <QAction>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenuBar>
#include <QSettings>
#include <QtTest>

#include <cmath>

using namespace flowy;
using beaver::Beaver;
using physics::cplx;
using physics::Element;
using physics::ElementType;
using State = Beaver::State;

namespace {

Element uniform(double V = 1.0, double alpha = 0.0) {
    Element e = Element::make(ElementType::Uniform);
    e.set("V", V);
    e.set("alpha", alpha);
    return e;
}
Element source(double m, double x, double y) {
    Element e = Element::make(ElementType::Source);
    e.set("m", m);
    e.set("x0", x);
    e.set("y0", y);
    return e;
}
Element vortex(double g, double x, double y) {
    Element e = Element::make(ElementType::Vortex);
    e.set("Gamma", g);
    e.set("x0", x);
    e.set("y0", y);
    return e;
}
Element doublet(double mu, double x, double y, double delta = 0.0) {
    Element e = Element::make(ElementType::Doublet);
    e.set("mu", mu);
    e.set("x0", x);
    e.set("y0", y);
    e.set("delta", delta);
    return e;
}

struct Window {
    MainWindow w{QStringLiteral("light")};
    Beaver *b = nullptr;
    Window() {
        w.resize(1400, 860);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w))
            qWarning("the window was not exposed");
        b = w.beaver();
        b->setEnabled(true);
        b->advance(0.0);
    }
    void scene(const physics::Scene &els, plot::Rect view) {
        w.sceneModel().reset(els);
        w.plot()->setView(view);
        b->advance(0.0);
    }
    // run the beaver (and the animation) for `seconds` in steps of dt; stop early when `until` says so
    bool run(double seconds, const std::function<bool()> &until = {}, double dt = 1.0 / 30) {
        for (double t = 0; t < seconds; t += dt) {
            if (w.plot()->animated())
                w.plot()->advanceAnimation(dt);
            b->advance(dt);
            if (until && until())
                return true;
        }
        return !until;
    }
    // picked up and let go with his centre over the data point z (Pulses: his feet)
    void dropAt(cplx z) {
        b->grab();
        b->drop(b->toWindow(z));
    }
    bool runUntil(State s, double seconds) {
        return run(seconds, [this, s] { return b->state() == s; });
    }
};

}  // namespace

class TestBeaver : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QVERIFY(settingsName() == QLatin1String("Flowy 2 (tests)"));
        QSettings(QStringLiteral("IZTECH"), settingsName()).clear();
        qputenv("FLOWY_NO_1X_COMPARE", "1");
    }
    void cleanupTestCase() { QSettings(QStringLiteral("IZTECH"), settingsName()).clear(); }

    // ------------------------------------------------------------------------------------------------ art
    void artIsThePixelsOf1x() {
        // the golden frames (cpp/tools/gen_beaver_lines.py: 1.x art.rasterize), pixel for pixel
        QFile f(QString::fromStdString(dev::repoDir()) + QStringLiteral("/cpp/tests/golden/v221_beaver_art.json"));
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QJsonArray frames = QJsonDocument::fromJson(f.readAll()).object().value(QStringLiteral("frames")).toArray();
        QVERIFY(frames.size() >= 20);
        for (const QJsonValue &fv : frames) {
            const QJsonObject o = fv.toObject();
            const QString k = o.value(QStringLiteral("kind")).toString();
            const beaver::Kind kind = k == QLatin1String("front")  ? beaver::Kind::Front
                                      : k == QLatin1String("side") ? beaver::Kind::Side
                                      : k == QLatin1String("swim") ? beaver::Kind::Swim
                                                                   : beaver::Kind::Perch;
            const QJsonObject po = o.value(QStringLiteral("pose")).toObject();
            beaver::Pose pose;
            const QString m = po.value(QStringLiteral("mood")).toString();
            pose.mood = m == QLatin1String("closed")    ? beaver::Mood::Closed
                        : m == QLatin1String("happy")   ? beaver::Mood::Happy
                        : m == QLatin1String("worried") ? beaver::Mood::Worried
                        : m == QLatin1String("dizzy")   ? beaver::Mood::Dizzy
                                                        : beaver::Mood::Open;
            pose.f = po.value(QStringLiteral("f")).toInt();
            pose.armUp = po.value(QStringLiteral("arm")).toString() == QLatin1String("up");
            pose.tap = po.value(QStringLiteral("tap")).toBool();
            pose.step = po.value(QStringLiteral("step")).toInt();
            pose.phase = po.value(QStringLiteral("phase")).toInt();
            const std::string got = beaver::rasterize(kind, pose, beaver::roundRotation(o.value("rot").toDouble()),
                                                      beaver::roundShrink(o.value("shrink").toDouble()),
                                                      o.value("flip").toBool());
            QString want;
            for (const QJsonValue &row : o.value(QStringLiteral("pixels")).toArray())
                want += row.toString();
            QCOMPARE(QString::fromStdString(got), want);
        }
        // the compare with 1.x has it too
        const dev::Report r = dev::compareWith1x();
        bool found = false;
        for (const dev::Comparison &c : r.parts)
            if (c.what.rfind("The beaver's pixel art", 0) == 0) {
                found = true;
                QVERIFY2(c.ok(), c.failures.empty() ? "" : c.failures.front().c_str());
            }
        QVERIFY(found);
    }

    void framesAreCrispAndCached() {
        using namespace beaver;
        QCOMPARE(artScale(1.0), 2);
        QCOMPARE(artScale(1.25), 3);                // (whole device pixels per art pixel at his 125 %)
        QCOMPARE(artScale(2.0), 4);
        const QImage a = frame(Kind::Front, 3, Pose{}, 0.0);
        QCOMPARE(a.size(), QSize(CANVAS * 3, CANVAS * 3));
        // an art pixel is a block of 3 × 3 device pixels of one colour
        for (int j = 0; j < a.height(); j += 3)
            for (int i = 0; i < a.width(); i += 3)
                QCOMPARE(a.pixel(i + 2, j + 1), a.pixel(i, j));
        QCOMPARE(roundRotation(-100.0), 260.0);
        QCOMPARE(roundRotation(2.4), 0.0);
        QCOMPARE(roundRotation(12.5), 10.0);        // (halves to even, as Python's round)
        QCOMPARE(roundShrink(0.01), 0.05);
        QCOMPARE(frame(Kind::Swim, 2, Pose{}, 33.0).cacheKey(), frame(Kind::Swim, 2, Pose{}, 35.0).cacheKey());
    }

    // ------------------------------------------------------------------------------------------------ words
    void wordsFrom1x() {
        const beaver::Words &w = beaver::words();
        QCOMPARE(w.lines.size(), 80);
        int n = 0;
        for (const QStringList &l : w.lines)
            n += int(l.size());
        QCOMPARE(n, 597);                         // 596 + the joke for his name ("Psi")
        QCOMPARE(w.faq.size(), size_t(10));
        QCOMPARE(w.menu.size(), 4);
        QCOMPARE(w.priority.value(QStringLiteral("glass_drop")), 2);
        QCOMPARE(w.priority.value(QStringLiteral("flow_fast")), 0);
        QCOMPARE(w.remarkChance.value(QStringLiteral("add_vortex")), 0.35);
        QCOMPARE(w.remarkGapS, 20.0);
        beaver::Picker p(7);
        // {name} and {n} filled; a key's last half never comes again soon
        for (int i = 0; i < 30; ++i) {
            const QString line = p.pick(QStringLiteral("verify_ok"), 108);
            QVERIFY(!line.contains(QLatin1Char('{')));
        }
        QStringList recent;
        const int count = int(w.lines.value(QStringLiteral("poked")).size());
        for (int i = 0; i < 200; ++i) {
            const QString line = p.pick(QStringLiteral("poked"));
            QVERIFY2(!recent.contains(line), qPrintable(line));
            recent.append(line);
            while (recent.size() > count / 2)
                recent.removeFirst();
        }
        bool named = false;
        for (int i = 0; i < 40; ++i)
            named = named || p.pick(QStringLiteral("hello")).contains(beaver::name());
        QVERIFY(named);
    }

    // ------------------------------------------------------------------------------------------------ bubble
    void bubbleTypesHoldsAndGoes() {
        QWidget host;
        host.resize(800, 600);
        beaver::SpeechBubble b(&host);
        host.show();
        b.say(QStringLiteral("Hello there, this is a fairly long line that has to wrap somewhere along the way."));
        QVERIFY(b.active() && b.typing() && b.busy() && !b.isDialog());
        b.place(QPointF(300, 300), QStringLiteral("down"), QRectF(host.rect()));
        QVERIFY(b.isVisible());
        QVERIFY(b.geometry().bottom() <= 300 + 20);             // (above the tail's tip)
        b.advance(0.5);
        QCOMPARE(b.shownText().size(), 19);                     // 38 characters per second
        b.advance(5.0);
        QVERIFY(!b.typing() && b.active());
        b.advance(5.0);
        QVERIFY(!b.active() && !b.isVisible());                 // a remark goes away by itself
        // a dialog stays, its choices and buttons take clicks
        beaver::SpeechBubble::Options o;
        o.choices = {QStringLiteral("One"), QStringLiteral("Two")};
        o.sticky = true;
        o.buttons = {QStringLiteral("Close"), QStringLiteral("More ›")};
        o.primary = 1;
        b.say(QStringLiteral("Pick one:"), o);
        b.place(QPointF(100, 100), QStringLiteral("left"), QRectF(host.rect()));
        b.advance(60.0);
        QVERIFY(b.active() && b.isDialog() && b.busy());
        int clicked = -9, button = -9;
        connect(&b, &beaver::SpeechBubble::clicked, this, [&](int k) { clicked = k; });
        connect(&b, &beaver::SpeechBubble::buttonClicked, this, [&](int k) { button = k; });
        QTest::mouseClick(&b, Qt::LeftButton, {}, b.choiceRect(1).center().toPoint());
        QCOMPARE(clicked, 1);
        QTest::mouseClick(&b, Qt::LeftButton, {}, b.buttonRect(0).center().toPoint());
        QCOMPARE(button, 0);
        // wrapping keeps the words
        const QStringList lines = beaver::wrapText(QStringLiteral("a bb ccc dddd"), QFontMetricsF(QFont()), 1.0);
        QCOMPARE(lines, (QStringList{QStringLiteral("a"), QStringLiteral("bb"), QStringLiteral("ccc"),
                                     QStringLiteral("dddd")}));
    }

    // ------------------------------------------------------------------------------------------------ the window
    void sitsOnTheRulerRightOfHelp() {
        Window x;
        QCOMPARE(x.b->state(), State::Perch);
        QVERIFY(x.b->sprite()->isVisible());
        const QWidget *perch = x.w.header()->ruler()->perch();
        const QRect perchRect(perch->mapTo(&x.w, QPoint(0, 0)), perch->size());
        QVERIFY(perchRect.contains(x.b->center().toPoint()) ||
                std::abs(x.b->center().x() - (perchRect.left() + 30)) < 1);
        // right of the Help menu
        QMenuBar *bar = x.w.header()->menuBar();
        const QRect help = bar->actionGeometry(bar->actions().last());
        QVERIFY(x.b->center().x() > bar->mapTo(&x.w, help.topRight()).x());
        // only his own pixels take clicks
        QVERIFY(!x.b->sprite()->mask().isEmpty());
        QVERIFY(x.b->sprite()->mask().boundingRect().width() < x.b->sprite()->width() + 1);
        // View → Beaver: off hides him (remembered), on brings him back
        x.w.setBeaverShown(false);
        QVERIFY(!x.b->enabled() && !x.b->sprite()->isVisible());
        QCOMPARE(appSettings().value(QStringLiteral("beaver/enabled")).toBool(), false);
        x.w.setBeaverShown(true);
        QVERIFY(x.b->enabled() && x.b->sprite()->isVisible());
    }

    void menuAndQuestions() {
        Window x;
        x.b->click();                                     // a click on him on his shelf: the menu
        QCOMPARE(x.b->dialog(), QStringLiteral("menu"));
        QCOMPARE(x.b->menuChoices().size(), 3);           // (the tour comes with V2-22)
        QVERIFY(x.b->bubble()->isVisible() && x.b->bubble()->isDialog());
        x.b->choose(0);                                   // Questions & answers
        QCOMPARE(x.b->dialog(), QStringLiteral("faq"));
        QCOMPARE(x.b->bubble()->choices().size(), 10);
        x.b->choose(4);                                   // "What are the crossed circles?"
        QCOMPARE(x.b->dialog(), QStringLiteral("answer"));
        QVERIFY(x.b->bubble()->text().contains(QStringLiteral("Stagnation points")));
        x.b->advance(10.0);
        QCOMPARE(x.b->dialog(), QStringLiteral("answer"));    // a dialog stays until answered
        // the keys: Enter = more questions, a digit picks, Esc closes
        QTest::keyClick(&x.w, Qt::Key_Return);
        QCOMPARE(x.b->dialog(), QStringLiteral("faq"));
        x.b->advance(5.0);
        QTest::keyClick(&x.w, Qt::Key_2);
        QCOMPARE(x.b->dialog(), QStringLiteral("answer"));
        QVERIFY(x.b->bubble()->text().contains(QStringLiteral("Delete")));
        QTest::keyClick(&x.w, Qt::Key_Escape);
        QVERIFY(x.b->dialog().isEmpty() && !x.b->bubble()->active());
        // P: his menu (and again: closed); Help → Beaver → Questions & answers
        x.w.activateWindow();
        QTest::keyClick(&x.w, Qt::Key_P);
        QCOMPARE(x.b->dialog(), QStringLiteral("menu"));
        QTest::keyClick(&x.w, Qt::Key_P);
        QVERIFY(x.b->dialog().isEmpty());
        x.b->openMenu();
        x.b->choose(1);                                   // a fun fact
        QVERIFY(x.b->dialog().isEmpty() && x.b->bubble()->text().startsWith(QStringLiteral("Fun fact")));
        // the menu brings him back when he was switched off
        x.w.setBeaverShown(false);
        for (QAction *a : x.w.findChildren<QAction *>())
            if (a->text() == QStringLiteral("Questions && answers"))
                a->trigger();
        QVERIFY(x.b->enabled());
        QCOMPARE(x.b->dialog(), QStringLiteral("faq"));
        x.b->closeDialog();
        // a click elsewhere on the plot does not count as a click on him; a click on him away from home: a remark
        x.b->grab();
        QCOMPARE(x.b->state(), State::Held);
        x.b->click();
        QVERIFY(x.b->dialog().isEmpty());
    }

    void heldAndCarriedHome() {
        Window x;
        x.b->grab();
        QCOMPARE(x.b->state(), State::Held);
        x.b->advance(0.03);
        QCOMPARE(x.b->kind(), beaver::Kind::Front);
        QCOMPARE(x.b->pose().mood, beaver::Mood::Worried);
        QVERIFY(x.b->pose().armUp);
        // let go over the ruler: he walks home; let go elsewhere (not the plot): he hops home
        x.b->release(QPointF(300, x.b->perchFeet().y()));
        QCOMPARE(x.b->state(), State::Walk);
        QVERIFY(x.runUntil(State::Perch, 10.0));
        x.b->grab();
        x.b->release(QPointF(5, x.w.height() - 5));
        QCOMPARE(x.b->state(), State::Hop);
        QVERIFY(x.runUntil(State::Perch, 10.0));
    }

    void onTheGlassInStatic() {
        Window x;
        x.scene({uniform()}, {-2, 2, -1.5, 1.5});
        x.w.setViewMode(QStringLiteral("static"));
        const QPointF c = x.b->plotRect().center();
        x.b->grab();
        x.b->release(c);                                  // let go over the plot (where he hangs: at the cursor)
        QCOMPARE(x.b->state(), State::Glass);
        // the glass: fixed to the screen, a pan moves the plot behind him
        x.run(0.5);
        const QPointF at = x.b->center();
        x.w.plot()->panByPixels(120, 40);
        x.b->advance(0.01);
        QVERIFY(std::abs(x.b->center().x() - at.x()) < 1 && std::abs(x.b->center().y() - at.y()) < 1);
        // bonk, a joke, tap tap, goodbye — every line readable — then home
        bool tapped = false;
        QStringList saidLines;
        x.run(25.0, [&] {
            tapped = tapped || x.b->pose().tap;
            if (x.b->bubble()->active() && !saidLines.contains(x.b->bubble()->text()))
                saidLines.append(x.b->bubble()->text());
            return x.b->state() == State::Perch;
        });
        QVERIFY(tapped);
        QVERIFY2(saidLines.size() >= 3, qPrintable(saidLines.join(QStringLiteral(" | "))));
        QCOMPARE(x.b->state(), State::Perch);
    }

    void carriedByTheFlow() {
        Window x;
        x.scene({uniform(1.0, 0.0)}, {-2, 2, -1.5, 1.5});
        x.w.setViewMode(QStringLiteral("particles"));
        x.dropAt(cplx(-1.0, 0.3));
        QCOMPARE(x.b->state(), State::Flow);
        x.b->advance(0.0);
        QCOMPARE(x.b->kind(), beaver::Kind::Swim);
        // a data point: he goes downstream along y = 0.3 at the particles' speed
        const cplx z0 = x.b->dataPoint();
        for (int i = 0; i < 15; ++i)
            x.b->advance(1.0 / 30);
        const cplx z1 = x.b->dataPoint();
        QVERIFY(z1.real() > z0.real());
        QVERIFY(std::abs(z1.imag() - 0.3) < 1e-6);
        const double expected = 0.5 * x.b->animDt(1.0) * 1.0;   // |V| = 1
        QVERIFY2(std::abs((z1.real() - z0.real()) - expected) < 0.05 * expected,
                 qPrintable(QStringLiteral("%1 vs %2").arg(z1.real() - z0.real()).arg(expected)));
        // a pan moves him with the plot (fixed to the data)
        const QPointF before = x.b->center();
        x.w.plot()->panByPixels(50, 0);
        x.b->advance(0.0);
        QVERIFY(std::abs(x.b->center().x() - before.x() - 50) < 1.5);
        // out of the view: gone, then he walks back along the ruler from the right
        QVERIFY(x.runUntil(State::Gone, 30.0));
        QVERIFY(!x.b->sprite()->isVisible());
        QVERIFY(x.runUntil(State::Walk, 3.0));
        QVERIFY(x.b->center().x() > x.w.width() - 100);
        QVERIFY(x.runUntil(State::Perch, 15.0));
        // paused: he says so, and leaves after a while
        x.dropAt(cplx(-1.5, 0.0));
        QCOMPARE(x.b->state(), State::Flow);
        x.w.plot()->setPaused(true);
        const cplx p0 = x.b->dataPoint();
        QVERIFY(x.runUntil(State::Hop, beaver::PAUSED_LEAVE_S + 1.0));
        QVERIFY(std::abs(x.b->dataPoint() - p0) < 1e-12);
        x.w.plot()->setPaused(false);
    }

    void physicsOnTheWay() {
        Window x;
        x.w.setViewMode(QStringLiteral("particles"));
        // a sink swallows him: spinning, shrinking, gone
        x.scene({uniform(1.0), source(-6.0, 0.0, 0.0)}, {-2, 2, -1.5, 1.5});
        x.dropAt(cplx(-0.6, 0.05));
        QCOMPARE(x.b->state(), State::Flow);
        bool shrank = false;
        QVERIFY(x.run(10.0, [&] {
            shrank = shrank || x.b->shrink() < 0.99;
            return x.b->state() == State::Vanish;
        }));
        QVERIFY(shrank);
        QVERIFY(x.runUntil(State::Gone, 2.0));
        QVERIFY(x.runUntil(State::Perch, 20.0));
        // a free vortex alone: round and round, dizzy, he jumps out
        x.scene({vortex(6.0, 0.0, 0.0)}, {-2, 2, -1.5, 1.5});
        x.dropAt(cplx(0.5, 0.0));
        QCOMPARE(x.b->state(), State::Flow);
        bool dizzy = false;
        QVERIFY(x.run(20.0, [&] {
            dizzy = dizzy || x.b->pose().mood == beaver::Mood::Dizzy;
            return x.b->state() == State::Hop;
        }));
        QVERIFY(dizzy);
        QVERIFY(x.runUntil(State::Perch, 20.0));
        // a stagnation point stops him (the front of a cylinder)
        x.scene({uniform(1.0), doublet(1.0, 0.0, 0.0)}, {-3, 3, -2, 2});
        x.dropAt(cplx(-1.0 - 1e-4, 0.0));
        QCOMPARE(x.b->state(), State::Flow);
        QVERIFY(x.runUntil(State::Hop, 6.0));
        QVERIFY(std::abs(x.b->dataPoint() - cplx(-1.0, 0.0)) < 0.05);
        QVERIFY(x.runUntil(State::Perch, 20.0));
        // no flow at all: bored, home
        x.scene({}, {-2, 2, -1.5, 1.5});
        x.b->grab();
        x.b->drop(x.b->plotRect().center());
        QCOMPARE(x.b->state(), State::Bored);
        QVERIFY(x.runUntil(State::Perch, 20.0));
    }

    void knockedAlongByPulses() {
        Window x;
        x.scene({uniform(1.0)}, {-2, 2, -1.5, 1.5});
        x.w.setViewMode(QStringLiteral("pulses"));
        QVERIFY(QTest::qWaitFor([&] { return !x.w.plot()->pulsesPending(); }, 30000));
        QVERIFY(x.w.plot()->pulseLines() && x.w.plot()->pulseLines()->pieces() > 0);
        x.dropAt(cplx(-1.5, 0.21));
        QCOMPARE(x.b->state(), State::Pulse);
        x.b->advance(0.0);
        QCOMPARE(x.b->kind(), beaver::Kind::Side);
        // he stands on a drawn line (a horizontal one: y fixed) near where he was let go
        const cplx z0 = x.b->dataPoint();
        QVERIFY(std::abs(z0.imag() - 0.21) < 0.12 * 4);
        bool knocked = false;
        x.run(6.0, [&] {
            knocked = knocked || x.b->pose().mood == beaver::Mood::Dizzy;
            return knocked && x.b->state() == State::Pulse && x.b->dataPoint().real() > z0.real() + 0.05;
        });
        QVERIFY(knocked);
        QVERIFY(x.b->dataPoint().real() > z0.real());
        QVERIFY(std::abs(x.b->dataPoint().imag() - z0.imag()) < 1e-6);   // along his line
        QVERIFY(x.runUntil(State::Perch, 40.0));
        // switching the mode while he is on the plot: into the flow, onto the glass
        x.dropAt(cplx(-1.5, 0.0));
        QCOMPARE(x.b->state(), State::Pulse);
        x.w.setViewMode(QStringLiteral("particles"));
        QCOMPARE(x.b->state(), State::Flow);
        x.w.setViewMode(QStringLiteral("static"));
        QCOMPARE(x.b->state(), State::Glass);
    }

    void cannotBeDroppedIntoASolidBodyOrBehindAWall() {
        Window x;
        x.w.setViewMode(QStringLiteral("particles"));
        Element wall = Element::make(ElementType::Wall);
        wall.set("xw", 0.0);
        wall.set("yw", -0.5);
        wall.set("theta_w", 0.0);
        x.scene({uniform(1.0), wall}, {-2, 2, -1.5, 1.5});
        const cplx inside = physics::inFluid(x.w.plot()->elements(), cplx(0, -1.0)) ? cplx(0, 0.0) : cplx(0, -1.0);
        x.dropAt(inside);
        QCOMPARE(x.b->state(), State::Hop);
        QVERIFY(x.runUntil(State::Perch, 20.0));
    }

    void asleepAndAwake() {
        Window x;
        x.b->setLastInputAgo(beaver::SLEEP_AFTER_S + 1);
        x.b->advance(0.1);
        QVERIFY(x.b->asleep());
        QCOMPARE(x.b->pose().mood, beaver::Mood::Closed);
        QVERIFY(x.b->bubble()->active());                  // Zzz (not typed)
        QVERIFY(!x.b->bubble()->typing());
        QTest::mouseMove(&x.w, QPoint(200, 200));
        QVERIFY(!x.b->asleep());
    }

    void remarksNowAndThen() {
        Window x;
        // never while he is talking, never more than one per remark_gap_s, only from his shelf
        int said = 0;
        for (int i = 0; i < 400; ++i) {
            x.b->advance(1.0);
            if (x.b->remark(QStringLiteral("add_vortex")))
                ++said;
        }
        QVERIFY(said > 0);
        QVERIFY(said <= 400 / int(beaver::words().remarkGapS) + 1);
        // the window tells him: a lifting cylinder appeared (chance 0.8: one of a few tries)
        int remarks = 0;
        for (int i = 0; i < 10; ++i) {
            x.b->advance(25.0);
            x.b->bubble()->clear();
            x.w.sceneModel().reset({});
            x.b->advance(25.0);
            x.b->bubble()->clear();
            x.w.sceneModel().load({uniform(), doublet(1.0, 0, 0), vortex(2.0, 0, 0)});
            remarks += x.b->bubble()->active() ? 1 : 0;
        }
        QVERIFY(remarks >= 3);
        QCOMPARE(beaver::sceneShape({uniform(), doublet(1.0, 0, 0)}), QStringLiteral("cylinder"));
        QCOMPARE(beaver::sceneShape({uniform(), doublet(1.0, 0, 0), vortex(2.0, 0, 0)}), QStringLiteral("lifting"));
        QVERIFY(beaver::sceneShape({uniform(), doublet(1.0, 0, 0, 30.0)}).isEmpty());   // (not along the flow)
        QVERIFY(beaver::sceneShape({uniform(), doublet(1.0, 0, 0), source(1, 2, 0)}).isEmpty());
        // a verification run: always told
        x.b->advance(30.0);
        x.b->bubble()->clear();
        x.b->onVerified(108, 108);
        QVERIFY(x.b->bubble()->active());
    }

    void waitsBehindTheLoadingScreen() {
        Window x;
        LoadingScreen splash(Theme::light(), false);
        auto *c = new LoadingCurtain(&x.w, Theme::light(), &splash);
        QTest::qWait(400);                                // (his timer ticks meanwhile)
        const QObjectList kids = x.w.children();
        QVERIFY(kids.indexOf(c) > kids.indexOf(x.b->sprite()));     // never raised over it
        QVERIFY(kids.indexOf(c) > kids.indexOf(x.b->bubble()));
        delete c;
        QTest::qWait(300);
        const QObjectList after = x.w.children();
        QVERIFY(after.indexOf(x.b->sprite()) == after.size() - 1 || after.indexOf(x.b->bubble()) == after.size() - 1);
    }

    void wheelOverHimZoomsThePlot() {
        Window x;
        x.scene({uniform()}, {-2, 2, -1.5, 1.5});
        x.w.setViewMode(QStringLiteral("static"));
        x.b->grab();
        x.b->drop(x.b->plotRect().center());
        x.b->advance(0.3);
        const double w0 = x.w.plot()->view().width();
        const QPoint at = x.b->sprite()->mask().boundingRect().center();
        QWheelEvent ev(QPointF(at), QPointF(x.b->sprite()->mapToGlobal(at)), QPoint(), QPoint(0, 120), Qt::NoButton,
                       Qt::NoModifier, Qt::NoScrollPhase, false);
        QApplication::sendEvent(x.b->sprite(), &ev);
        QTRY_VERIFY(x.w.plot()->view().width() < w0);
    }
};

QTEST_MAIN(TestBeaver)
#include "test_beaver.moc"
