// test_tour.cpp — V2-22: the beaver's guided tour (1.x app/beaver/tour.py): the whole tour from the first-start question
// to the empty plot at the end, every action step done the way the user does it (palette, dialog, list, Move, drag,
// slider, Particles), the lock (only what a step asks for gets the mouse / keys), Back (what was done is taken back), the
// doublet dialog's hint, ending early, the questions before a tour on a full plot, the first start, and the doublet
// alignment warning of the scene check (ported here: the hint explains it).
#include "app_settings.h"
#include "beaver/beaver.h"
#include "beaver/bubble.h"
#include "beaver/spotlight.h"
#include "beaver/tour.h"
#include "chrome/header.h"
#include "chrome/palette.h"
#include "model/scene_model.h"
#include "physics/validation.h"
#include "plot/plot_widget.h"
#include "window/element_dialog.h"
#include "window/main_window.h"
#include "window/panels.h"
#include "window/plot_card.h"

#include <QDoubleSpinBox>
#include <QMouseEvent>
#include <QSettings>
#include <QSlider>
#include <QToolButton>
#include <QtTest>

using namespace flowy;
using beaver::Beaver;
using physics::Element;
using physics::ElementType;

namespace {

Element uniform(double alpha = 0.0) {
    Element e = Element::make(ElementType::Uniform);
    e.set("alpha", alpha);
    return e;
}
Element doublet(double delta = 0.0, double mu = 1.0) {
    Element e = Element::make(ElementType::Doublet);
    e.set("mu", mu);
    e.set("delta", delta);
    return e;
}

struct Window {
    MainWindow w{QStringLiteral("light")};
    Beaver *b = nullptr;
    beaver::Tour *tour = nullptr;
    Window() {
        w.resize(1536, 830);
        w.show();
        if (!QTest::qWaitForWindowExposed(&w))
            qWarning("the window was not exposed");
        b = w.beaver();
        b->setEnabled(true);
        tour = b->tour();
        w.questions.saveChanges = [] { return QStringLiteral("discard"); };
        b->advance(0.0);
    }
    void run(double s) {
        for (double t = 0; t < s; t += 1.0 / 30)
            b->advance(1.0 / 30);
    }
    void next() {                                    // Enter (the typing first, then on)
        b->bubble()->finishTyping();
        tour->next();
    }
    int doubletRow() const {
        const auto &els = const_cast<MainWindow &>(w).sceneModel().elements();
        for (size_t i = 0; i < els.size(); ++i)
            if (els[i].type == ElementType::Doublet)
                return int(i);
        return -1;
    }
    bool press(QWidget *target, Qt::MouseButton button = Qt::LeftButton) {   // would the lock let it through?
        QMouseEvent ev(QEvent::MouseButtonPress, QPointF(2, 2), target->mapToGlobal(QPointF(2, 2)), button, button,
                       Qt::NoModifier);
        return tour->allows(target, &ev);
    }
};

}  // namespace

class TestTour : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QVERIFY(settingsName() == QLatin1String("Flowy 2 (tests)"));
        QSettings(QStringLiteral("IZTECH"), settingsName()).clear();
        qputenv("FLOWY_NO_1X_COMPARE", "1");
    }
    void cleanupTestCase() { QSettings(QStringLiteral("IZTECH"), settingsName()).clear(); }

    void stepsAsIn1x() {
        const auto &s = beaver::tourSteps();
        QCOMPARE(s.size(), size_t(19));
        int actions = 0;
        for (const beaver::Step &st : s)
            actions += st.waitEvent.isEmpty() ? 0 : 1;
        QCOMPARE(actions, 7);                         // uniform, doublet, edit, Move, move, density, Particles
        QCOMPARE(s[3].waitValue, QStringLiteral("uniform"));
        QCOMPARE(s[18].where, QStringLiteral("perch"));
        QCOMPARE(beaver::tourDeg(1.03e-7), QStringLiteral("0"));
        QCOMPARE(beaver::tourDeg(-45.0), QString(QChar(0x2212)) + QStringLiteral("45"));
        QCOMPARE(beaver::tourDeg(12.54), QStringLiteral("12.5"));
    }

    void theWholeTour() {
        Window x;
        QSlider *density = x.w.settingsPanel()->slider(QStringLiteral("density"));
        const int density0 = density->value();
        x.b->startTour();
        QVERIFY(x.tour->active());
        QCOMPARE(x.b->state(), Beaver::State::Tour);
        QCOMPARE(x.tour->index(), 0);
        QVERIFY(x.b->spotlight()->isVisible());
        QVERIFY(x.b->bubble()->isDialog());
        QVERIFY(x.b->bubble()->buttons().contains(beaver::END_BUTTON));
        QVERIFY(!x.b->bubble()->buttons().contains(beaver::BACK_BUTTON));    // (nothing before step 1)
        x.next();                                     // 2: the plot (zoom, pan allowed)
        QCOMPARE(x.tour->index(), 1);
        QVERIFY(x.press(x.w.plot()));
        QVERIFY(!x.press(x.w.plot(), Qt::RightButton));
        QVERIFY(!x.press(x.w.card()->bar()->exportButton()));
        x.next();                                     // 3: the palette (reading)
        x.next();                                     // 4: add a uniform flow
        QCOMPARE(x.tour->index(), 3);
        QVERIFY(x.tour->tag().startsWith(QStringLiteral("your turn")));
        QVERIFY(x.b->bubble()->buttons().contains(beaver::SKIP_BUTTON));
        QVERIFY(x.press(x.tour->paletteButton(QStringLiteral("uniform"))));
        QVERIFY(!x.press(x.tour->paletteButton(QStringLiteral("doublet"))));
        QVERIFY(!x.b->tourAllowsAdd(QStringLiteral("doublet")));
        x.w.addElementDialog(QStringLiteral("doublet"));          // (the lock's second line: no dialog)
        QCOMPARE(x.w.sceneModel().elements().size(), size_t(0));
        QString during;
        x.w.dialogHook = [&](ElementDialog &) {
            during = x.tour->sub();
            return true;
        };
        x.w.addElementDialog(QStringLiteral("uniform"));
        QCOMPARE(during, QStringLiteral("dialog"));     // the beaver explained the dialog meanwhile
        QCOMPARE(x.w.sceneModel().elements().size(), size_t(1));
        QVERIFY(x.tour->waitingAfterDone());           // "Nice!" …
        x.run(1.2);                                    // … then on by itself
        QCOMPARE(x.tour->index(), 4);
        // Back: the uniform flow added in step 4 is taken back, the step asks for it again
        x.tour->back();
        QCOMPARE(x.tour->index(), 3);
        QCOMPARE(x.w.sceneModel().elements().size(), size_t(0));
        QVERIFY(!x.tour->isDone());
        x.w.addElementDialog(QStringLiteral("uniform"));
        x.run(1.2);
        QCOMPARE(x.tour->index(), 4);
        x.next();                                      // 6: a doublet
        QCOMPARE(x.tour->index(), 5);
        x.w.addElementDialog(QStringLiteral("doublet"));
        QCOMPARE(x.w.sceneModel().elements().size(), size_t(2));
        x.run(1.2);
        x.next();                                      // 8: edit the doublet (its row; not the uniform's)
        QCOMPARE(x.tour->index(), 7);
        QVERIFY(x.b->tourAllowsEdit(QStringLiteral("doublet")));
        QVERIFY(!x.b->tourAllowsEdit(QStringLiteral("uniform")));
        x.w.dialogHook = [](ElementDialog &d) {
            qobject_cast<QDoubleSpinBox *>(d.field(QStringLiteral("mu")))->setValue(2.0);
            return true;
        };
        x.w.editElement(x.doubletRow());
        QCOMPARE(x.w.sceneModel().elements()[size_t(x.doubletRow())].get("mu"), 2.0);
        x.run(1.2);
        QCOMPARE(x.tour->index(), 8);                  // 9: Move (M allowed, other keys not)
        QVERIFY(x.tour->allowsKey(Qt::Key_M));
        QVERIFY(!x.tour->allowsKey(Qt::Key_H));
        x.w.setMouseMode(QStringLiteral("move"));
        x.run(1.2);
        QCOMPARE(x.tour->index(), 9);                  // 10: drag the doublet
        Element moved = x.w.sceneModel().elements()[size_t(x.doubletRow())];
        moved.set("x0", 0.7);
        x.w.moveElement(x.doubletRow(), moved);
        x.run(1.2);
        QCOMPARE(x.tour->index(), 10);                 // 11: Plot settings
        x.next();                                      // 12: the density slider
        QCOMPARE(x.tour->index(), 11);
        QVERIFY(x.press(density));
        density->setSliderDown(true);                  // dragged: only when it is let go
        density->setValue(density0 + 3);
        x.run(0.3);
        QVERIFY(!x.tour->waitingAfterDone());
        density->setSliderDown(false);
        x.run(0.1);
        QVERIFY(x.tour->waitingAfterDone());
        x.run(1.2);
        QCOMPARE(x.tour->index(), 12);                 // 13: Particles
        QVERIFY(x.press(x.w.card()->bar()->viewButton(QStringLiteral("particles"))));
        x.w.setViewMode(QStringLiteral("particles"));
        x.run(1.2);
        QCOMPARE(x.tour->index(), 13);
        // the reading steps: Export, File, Help, GPU, him
        for (int k = 13; k < 18; ++k) {
            QVERIFY2(x.tour->targetRect().has_value() || k == 18, qPrintable(QString::number(k)));
            x.next();
        }
        QCOMPARE(x.tour->index(), 18);
        QVERIFY(!x.b->tourFeet().has_value());          // the last step: on his shelf
        x.next();                                      // the end: an empty plot, Static, Select, the slider back
        QVERIFY(!x.tour->active());
        QVERIFY(!x.b->spotlight()->isVisible());
        QCOMPARE(x.w.sceneModel().elements().size(), size_t(0));
        QCOMPARE(x.w.viewMode(), QStringLiteral("static"));
        QCOMPARE(x.w.mouseMode(), QStringLiteral("select"));
        QCOMPARE(density->value(), density0);
        QVERIFY(!x.w.sceneModel().isModified());
    }

    void keysAndEnding() {
        Window x;
        x.b->startTour();
        x.w.activateWindow();
        x.b->bubble()->finishTyping();
        QTest::keyClick(&x.w, Qt::Key_Return);         // Enter: next
        QCOMPARE(x.tour->index(), 1);
        x.b->bubble()->finishTyping();
        QTest::keyClick(&x.w, Qt::Key_Right);          // →: next
        QCOMPARE(x.tour->index(), 2);
        QTest::keyClick(&x.w, Qt::Key_Left);           // ←: back
        QCOMPARE(x.tour->index(), 1);
        const QString title = x.w.windowTitle();
        QTest::keyClick(&x.w, Qt::Key_N, Qt::ControlModifier);    // any other key: swallowed (no New scene)
        QCOMPARE(x.w.windowTitle(), title);
        QVERIFY(x.tour->active());
        x.b->bubble()->finishTyping();
        QTest::keyClick(&x.w, Qt::Key_Space);          // Space: next (not the pause)
        QCOMPARE(x.tour->index(), 2);
        QTest::keyClick(&x.w, Qt::Key_Escape);         // Esc: the end, he says so, back to his shelf
        QVERIFY(!x.tour->active());
        QVERIFY(x.b->bubble()->active());
        QVERIFY(!x.b->bubble()->isDialog());
        QVERIFY(x.b->state() == Beaver::State::Hop || x.b->state() == Beaver::State::Perch);
        x.run(5.0);
        QCOMPARE(x.b->state(), Beaver::State::Perch);
        // the End tour button does the same; a click on him: next in a reading step
        x.b->startTour();
        x.b->bubble()->finishTyping();
        x.b->click();
        QCOMPARE(x.tour->index(), 1);
        x.tour->button(int(x.b->bubble()->buttons().indexOf(beaver::END_BUTTON)));
        QVERIFY(!x.tour->active());
        // switched off: the tour ends
        x.b->startTour();
        x.w.setBeaverShown(false);
        QVERIFY(!x.tour->active());
        x.w.setBeaverShown(true);
    }

    void aFullPlotFirst() {
        Window x;
        x.w.sceneModel().load({uniform(), doublet()});   // (unsaved)
        x.b->startTour();                                // he asks: save first / clear / cancel
        QVERIFY(!x.tour->active());
        QCOMPARE(x.b->dialog(), QStringLiteral("tour_clear"));
        QCOMPARE(x.b->bubble()->buttons().size(), 3);
        x.b->bubble()->finishTyping();
        QTest::keyClick(&x.w, Qt::Key_Escape);           // Esc = Cancel: "later"
        QVERIFY(x.b->dialog().isEmpty() && !x.tour->active());
        QCOMPARE(x.w.sceneModel().elements().size(), size_t(2));
        x.b->bubble()->clear();
        x.b->startTour();
        const int clear = int(x.b->bubble()->buttons().indexOf(QStringLiteral("Clear and start \u203a")));
        QVERIFY(clear >= 0);
        emit x.b->bubble()->buttonClicked(clear);
        QVERIFY(x.tour->active());
        QCOMPARE(x.w.sceneModel().elements().size(), size_t(0));   // an empty sheet (nothing asked again)
        x.tour->end(false);
        // saved scene: two buttons (Cancel, Clear and start)
        x.w.sceneModel().load({uniform()});
        x.w.sceneModel().markClean();
        x.b->bubble()->clear();
        x.b->startTour();
        QCOMPARE(x.b->bubble()->buttons().size(), 2);
        x.b->closeDialog();
    }

    void theMenuOffersIt() {
        Window x;
        x.b->openMenu();
        QCOMPARE(x.b->menuChoices().size(), 4);
        x.b->choose(1);                                  // Show me around (tour)
        QVERIFY(x.tour->active());
        x.tour->end(false);
        QTest::keyClick(&x.w, Qt::Key_P);                // (P does nothing during a tour; after it: the menu)
    }

    void firstStart() {
        Window x;
        QSettings st(QStringLiteral("IZTECH"), settingsName());
        st.remove(QStringLiteral("beaver"));
        x.w.startBeaverSession();
        QTRY_COMPARE_WITH_TIMEOUT(x.b->dialog(), QStringLiteral("ask_tour"), 3000);
        QVERIFY(QSettings(QStringLiteral("IZTECH"), settingsName()).value(QStringLiteral("beaver/tour_offered")).toBool());
        x.b->bubble()->finishTyping();
        x.w.activateWindow();
        QTest::keyClick(&x.w, Qt::Key_2);                // 2 / Esc: no thanks
        QVERIFY(x.b->dialog().isEmpty() && !x.tour->active());
        // the next start asks nothing; Help → Beaver → Next start as a first-time user: it asks again
        x.b->bubble()->clear();
        x.w.startBeaverSession();
        QTest::qWait(1500);
        QVERIFY(x.b->dialog() != QStringLiteral("ask_tour"));
        x.w.forgetFirstStart();
        x.b->bubble()->clear();
        x.w.startBeaverSession();
        QTRY_COMPARE_WITH_TIMEOUT(x.b->dialog(), QStringLiteral("ask_tour"), 3000);
        x.b->bubble()->finishTyping();
        QTest::keyClick(&x.w, Qt::Key_Return);           // Enter / 1: yes
        QVERIFY(x.tour->active());
        x.tour->end(false);
        // --first-run: always asked
        x.b->bubble()->clear();
        qApp->setProperty("first_run", true);
        x.w.startBeaverSession();
        QTRY_COMPARE_WITH_TIMEOUT(x.b->dialog(), QStringLiteral("ask_tour"), 3000);
        qApp->setProperty("first_run", QVariant());
        x.b->closeDialog();
    }

    void doubletHint() {
        // a uniform flow at 30°: the doublet dialog shows the warning, the beaver says δ = 30° fixes it
        Window x;
        x.b->startTour();
        while (x.tour->index() < 5)
            x.next();
        x.w.sceneModel().add(uniform(30.0));             // (as if added in step 4 at 30°)
        QString hint, fixed;
        x.w.dialogHook = [&](ElementDialog &d) {
            hint = x.tour->hint();
            qobject_cast<QDoubleSpinBox *>(d.field(QStringLiteral("delta")))->setValue(30.0);
            x.run(0.3);                                  // (checked every 0.25 s)
            fixed = x.tour->hint();
            return true;
        };
        x.w.addElementDialog(QStringLiteral("doublet"));
        QVERIFY2(hint.contains(QStringLiteral("30\u00b0")) && hint.contains(QStringLiteral("See the warning")),
                 qPrintable(hint));
        QVERIFY2(fixed.startsWith(hint) && fixed.endsWith(QStringLiteral("the warning is gone.")), qPrintable(fixed));
        x.tour->end(false);
    }

    void doubletAlignmentWarning() {
        // the scene check (1.x validation._doublet_alignment, ported with the tour)
        auto issues = physics::checkScene({uniform(30.0), doublet(0.0)});
        bool found = false;
        for (const auto &i : issues)
            if (i.index == 1 && i.issue.severity == physics::Severity::Warning &&
                i.issue.message.find("For a cylinder set δ = 30°.") != std::string::npos)
                found = true;
        QVERIFY(found);
        QVERIFY(physics::doubletMisalignment({uniform(30.0), doublet(30.0)}).empty());
        const auto m = physics::doubletMisalignment({uniform(0.0), doublet(0.0, -1.0)});   // (μ < 0: δ = 180° fixes it)
        QCOMPARE(m.size(), size_t(1));
        QVERIFY2(std::abs(std::abs(m[0].second.want) - 180.0) < 1e-6, qPrintable(QString::number(m[0].second.want, 'g', 17)));
        QVERIFY(m[0].second.onlyUniform);
    }
};

QTEST_MAIN(TestTour)
#include "test_tour.moc"
