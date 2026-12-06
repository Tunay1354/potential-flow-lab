// test_edit.cpp — V2-14: the scene model (undo / redo), the Add / Edit dialog, the keyboard shortcuts, the hand on the
// plot (picking, Move-mode dragging with live features, Shift snapping, Esc, smooth wheel) and the window's editing
// commands from start to end.
#include "chrome/palette.h"
#include "dev/compare_1x.h"
#include "model/scene_model.h"
#include "physics/validation.h"
#include "plot/plot_widget.h"
#include "theme/theme.h"
#include "window/element_dialog.h"
#include "window/element_specs.h"
#include "window/main_window.h"
#include "window/panels.h"
#include "window/plot_card.h"
#include "window/shortcuts.h"

#include <QAction>
#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QKeySequenceEdit>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QToolButton>
#include <QTreeWidget>
#include <QtTest>

#include <cmath>
#include <cstdio>

using namespace flowy;
using physics::cplx;
using physics::Element;
using physics::ElementType;
using physics::Scene;
using plot::PlotWidget;

namespace {
Element make(ElementType t, std::initializer_list<std::pair<const char *, double>> values = {}) {
    Element e = Element::make(t);
    for (const auto &[k, v] : values)
        e.set(k, v);
    return e;
}
Scene liftingCylinder() {
    return {make(ElementType::Uniform, {{"V", 1.0}}), make(ElementType::Doublet, {{"mu", 1.0}}),
            make(ElementType::Vortex, {{"Gamma", 2.0}})};
}
QPointF pixelOf(const PlotWidget &w, cplx z) {
    const plot::View &v = w.viewModel();
    const plot::Rect r = v.shown();
    const QRectF d = w.dataRect();
    return {d.left() + (z.real() - r.x0) / v.unitsPerPixel(), d.top() + (r.y1 - z.imag()) / v.unitsPerPixel()};
}
}  // namespace

class TestEdit : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        qputenv("FLOWY_SETTINGS_NAME", "Flowy 2 (tests)");   // (never the settings of the program he uses)
        QSettings s(QStringLiteral("IZTECH"), QStringLiteral("Flowy 2 (tests)"));
        s.clear();
    }

    void cleanupTestCase() {
        QSettings s(QStringLiteral("IZTECH"), QStringLiteral("Flowy 2 (tests)"));
        s.clear();
    }

    // ------------------------------------------------------------------------------------------------ the model
    void modelUndoRedoExactly() {
        model::SceneModel m;
        std::vector<model::Focus> focus;
        m.subscribe([&](model::Focus f) { focus.push_back(f); });
        QVERIFY(!m.isModified() && !m.canUndo());
        const Element src = make(ElementType::Source, {{"m", -1.234567891234}, {"x0", 0.1}, {"y0", -0.2}});
        m.add(make(ElementType::Uniform, {{"V", 2.0}}));
        m.add(src);
        QCOMPARE(int(m.elements().size()), 2);
        QCOMPARE(focus.back(), model::Focus(1));               // the new element is selected
        QCOMPARE(QString::fromStdString(m.undoText()), QStringLiteral("Add source / sink"));
        QVERIFY(m.isModified());
        m.markClean();
        QVERIFY(!m.isModified());
        // edit: the same values → no step
        QVERIFY(!m.replace(1, src));
        Element moved = src;
        moved.set("x0", 3.0);
        QVERIFY(m.replace(1, moved, "Move sink").has_value());
        QVERIFY(m.isModified());
        m.undo();
        QVERIFY(m.elements()[1] == src);                        // bit for bit
        QVERIFY(!m.isModified());                               // back at the saved state
        m.redo();
        QVERIFY(m.elements()[1] == moved);
        QVERIFY(m.isModified());
        // steps with the same merge key are one undo step
        for (int i = 0; i < 5; ++i) {
            Element e = moved;
            e.set("y0", 0.1 * i);
            m.replace(1, e, "Move sink", "drag-1");
        }
        QCOMPARE(m.elements()[1].get("y0"), 0.4);
        m.undo();
        QVERIFY(m.elements()[1] == moved);
        // hide, duplicate (shifted by (0.5, 0.5)), delete, clear, load — all undone exactly
        const Scene before = m.elements();
        m.setEnabled(0, false);
        QCOMPARE(QString::fromStdString(m.undoText()), QStringLiteral("Hide uniform flow"));
        m.duplicate(1);
        QCOMPARE(int(m.elements().size()), 3);
        QCOMPARE(m.elements()[2].get("x0"), 3.5);
        QCOMPARE(m.elements()[2].get("y0"), -0.2 + 0.5);
        m.remove(0);
        m.clear();
        QVERIFY(m.elements().empty());
        QVERIFY(!m.clear());                                    // nothing to clear: no step
        m.load(liftingCylinder(), "Load “Lifting cylinder”");
        for (int i = 0; i < 5; ++i)
            m.undo();
        QVERIFY(m.elements() == before);
        QVERIFY(m.canRedo());
        m.add(src);                                             // a new step drops the redo list
        QVERIFY(!m.canRedo());
        // a new document: no history, not modified, nothing selected
        m.reset(liftingCylinder());
        QVERIFY(!m.canUndo() && !m.isModified());
        QCOMPARE(focus.back(), model::Focus(-1));
        m.markModified();
        QVERIFY(m.isModified());
        // the history keeps the newest 200 steps
        model::SceneModel big;
        for (int i = 0; i < 230; ++i)
            big.add(make(ElementType::Source, {{"x0", double(i)}}));
        int steps = 0;
        while (big.canUndo()) {
            big.undo();
            ++steps;
        }
        QCOMPARE(steps, 200);
        QCOMPARE(int(big.elements().size()), 30);
    }

    void previewShowsWhatTheChangeWouldDo() {
        // adding a wall: the problems about the wall, and the ones the scene did not have before (a source behind it)
        const Scene scene = {make(ElementType::Uniform, {{"V", 1.0}}), make(ElementType::Source, {{"y0", 2.0}})};
        bool behind = false;
        for (double side : {0.0, 1.0}) {
            const Element wall = make(ElementType::Wall, {{"xw", 0.0}, {"yw", 0.0}, {"theta_w", 0.0}, {"side", side}});
            const auto [cand, issues] = model::previewChange(scene, wall, std::nullopt);
            QCOMPARE(int(cand.size()), 3);
            for (const auto &s : issues)
                behind = behind || (s.index == 1);
        }
        QVERIFY(behind);
        // editing an element: only the scene's own old problems are not repeated
        const auto before = physics::checkScene(scene);
        const auto [cand, issues] = model::previewChange(scene, scene[1], 1);
        QVERIFY(cand == scene);
        for (const auto &s : issues)
            QVERIFY(s.index == 1 || std::find(before.begin(), before.end(), s) == before.end());
    }

    // ------------------------------------------------------------------------------------------------ the dialog
    void specsMatchThePhysics() {
        QCOMPARE(int(elementViews().size()), int(physics::allTypes().size()));
        for (const ElementView &v : elementViews()) {
            const physics::TypeInfo &info = physics::typeInfo(v.type);
            QCOMPARE(v.key, QString::fromLatin1(info.key));
            QCOMPARE(int(v.params.size()), int(info.params.size()));
            for (size_t i = 0; i < v.params.size(); ++i) {
                QCOMPARE(v.params[i].key, QString::fromLatin1(info.params[i].key));
                QCOMPARE(v.params[i].defaultValue, info.params[i].defaultValue);
            }
            QCOMPARE(elementView(v.key), &v);
        }
    }

    void dialogKeepsExactValues() {
        const Theme &t = Theme::light();
        const Element src = make(ElementType::Source, {{"m", -1.234567891234}, {"x0", 0.333333333333}, {"y0", 2.0}});
        ElementDialog d(elementView(ElementType::Source), t, true, src, nullptr);
        QVERIFY(d.element() == src);                            // untouched fields: the exact values
        QCOMPARE(d.signGroup(QStringLiteral("m"))->checkedId(), 1);   // a sink
        QVERIFY(d.infoText().contains(QStringLiteral("sink")));
        d.signGroup(QStringLiteral("m"))->button(0)->setChecked(true);
        QVERIFY(d.element().get("m") > 0);
        QVERIFY(d.infoText().contains(QStringLiteral("source")));
        auto *x = qobject_cast<QDoubleSpinBox *>(d.field(QStringLiteral("x0")));
        QVERIFY(x);
        x->setValue(1.5);
        QCOMPARE(d.element().get("x0"), 1.5);
        QCOMPARE(d.element().get("y0"), 2.0);
        // problems from the validator; errors → "Apply anyway"
        ElementDialog bad(elementView(ElementType::Source), t, false, src, [](const Element &) {
            return std::vector<physics::SceneIssue>{{1, {physics::Severity::Error, "[2] broken"}}};
        });
        QVERIFY(bad.hasErrors());
        QCOMPARE(bad.applyButton()->text(), QStringLiteral("Apply anyway"));
        QVERIFY(bad.issuesText().contains(QStringLiteral("[2] broken")));
        ElementDialog fine(elementView(ElementType::Vortex), t, false, make(ElementType::Vortex), nullptr);
        QCOMPARE(fine.applyButton()->text(), QStringLiteral("Apply"));
    }

    // ------------------------------------------------------------------------------------------------ shortcuts
    void shortcutsChangeAndStay() {
        QAction a(QStringLiteral("A")), b(QStringLiteral("B")), c(QStringLiteral("C"));
        a.setShortcut(QKeySequence(QStringLiteral("Ctrl+D")));
        b.setShortcut(QKeySequence(QStringLiteral("F")));
        Shortcuts sc;
        sc.add(QStringLiteral("t.a"), &a, QStringLiteral("A"), QStringLiteral("G"));
        sc.add(QStringLiteral("t.b"), &b, QStringLiteral("B"), QStringLiteral("G"));
        sc.add(QStringLiteral("t.c"), &c, QStringLiteral("C"), QStringLiteral("G"), QStringList());
        QCOMPARE(sc.keys(QStringLiteral("t.b")), QStringList{QStringLiteral("F")});
        QVERIFY(sc.firstKey(QStringLiteral("t.c")).isEmpty());
        int heard = 0;
        sc.listeners.push_back([&] { ++heard; });
        // the dialog: a key used twice is refused (and named)
        ShortcutsDialog dlg(sc);
        QString warning;
        dlg.warn = [&](const QString &, const QString &text) { warning = text; };
        dlg.edit(QStringLiteral("t.c"))->setKeySequence(QKeySequence(QStringLiteral("F")));
        QVERIFY(!dlg.save());
        QVERIFY(warning.contains(QStringLiteral("B")) && warning.contains(QStringLiteral("C")));
        dlg.edit(QStringLiteral("t.c"))->setKeySequence(QKeySequence(QStringLiteral("Ctrl+K")));
        QVERIFY(dlg.save());
        QCOMPARE(c.shortcut(), QKeySequence(QStringLiteral("Ctrl+K")));
        QVERIFY(heard >= 1);
        // kept: a new registry of the same commands finds the key again
        QAction c2(QStringLiteral("C"));
        Shortcuts again;
        again.add(QStringLiteral("t.c"), &c2, QStringLiteral("C"), QStringLiteral("G"), QStringList());
        again.load();
        QCOMPARE(c2.shortcut(), QKeySequence(QStringLiteral("Ctrl+K")));
        sc.resetAll();
        QVERIFY(c.shortcut().isEmpty());
        QCOMPARE(a.shortcut(), QKeySequence(QStringLiteral("Ctrl+D")));
        const auto clash = Shortcuts::conflicts({{QStringLiteral("x"), {QStringLiteral("V")}},
                                                 {QStringLiteral("y"), {QStringLiteral("V"), QStringLiteral("W")}}});
        QCOMPARE(int(clash.size()), 1);
        QCOMPARE(clash[0].first, QStringLiteral("V"));
    }

    // ------------------------------------------------------------------------------------------------ the plot
    void snappingLikeOneX() {
        QCOMPARE(PlotWidget::snapStep(5.0), 0.1);
        QCOMPARE(PlotWidget::snapStep(60.0), 1.0);
        QCOMPARE(PlotWidget::snapStep(0.4), 0.001);
        QCOMPARE(PlotWidget::snapped(1.2345, 0.1, true), 1.2);
        QCOMPARE(PlotWidget::snapped(1.23456, 0.1, false), 1.235);
        QCOMPARE(PlotWidget::snapped(-0.04, 0.1, true), 0.0);      // (no "−0")
        QVERIFY(!std::signbit(PlotWidget::snapped(-0.04, 0.1, true)));
        QCOMPARE(PlotWidget::snapped(123.456, 10.0, true), 120.0);
        QCOMPARE(QByteArray(PlotWidget::ELEMENT_MIME), QByteArray(PALETTE_ELEMENT_MIME));
    }

    void pickAndSelectOnThePlot() {
        PlotWidget w;
        w.resize(1000, 640);
        w.applyTheme(Theme::light());
        const Element src = make(ElementType::Source, {{"x0", 1.0}, {"y0", 0.5}});
        const Element wall = make(ElementType::Wall, {{"xw", 0.0}, {"yw", -1.5}, {"theta_w", 0.0}, {"side", 0}});
        w.setElements({make(ElementType::Uniform), src, wall});
        w.setView({-4, 4, -2.5, 2.5});
        w.prepareFrame();
        const QPointF ps = pixelOf(w, {1.0, 0.5});
        QCOMPARE(w.pickElements(ps), std::vector<int>{1});
        QCOMPARE(w.pickElements(ps + QPointF(8, 0)), std::vector<int>{1});   // within 10 px
        QVERIFY(w.pickElements(ps + QPointF(30, 0)).empty());
        QCOMPARE(w.pickElements(pixelOf(w, {-2.0, -1.5}) + QPointF(0, 4)), std::vector<int>{2});   // the wall's line
        // a click in Select mode selects; on an empty place it clears
        QSignalSpy clicked(&w, &PlotWidget::elementClicked);
        QTest::mouseClick(&w, Qt::LeftButton, {}, ps.toPoint());
        QCOMPARE(clicked.count(), 1);
        QCOMPARE(clicked.last().at(0).toInt(), 1);
        QTest::mouseClick(&w, Qt::LeftButton, {}, pixelOf(w, {-3.0, 2.0}).toPoint());
        QCOMPARE(clicked.last().at(0).toInt(), -1);
        // Pan mode never selects
        w.setMouseMode(PlotWidget::MouseMode::Pan);
        QTest::mouseClick(&w, Qt::LeftButton, {}, ps.toPoint());
        QCOMPARE(clicked.count(), 2);
        // the glow is drawn round the selected symbol (its colour near the marker, not without it)
        auto paint = [&](int selected) {
            w.setSelectedElement(selected);
            QImage img(w.size(), QImage::Format_ARGB32_Premultiplied);
            img.fill(Qt::white);
            QPainter p(&img);
            w.paintOverlay(p);
            return img;
        };
        const QImage plain = paint(-1), glow = paint(1);
        const QPoint probe = (ps + QPointF(10, 0)).toPoint();
        QVERIFY(plain.pixel(probe) != glow.pixel(probe));
    }

    void dragAnElementLive() {
        PlotWidget w;
        w.resize(1000, 640);
        w.applyTheme(Theme::light());
        const Scene scene = {make(ElementType::Uniform, {{"V", 1.0}}), make(ElementType::Source, {{"m", 1.0}})};
        w.setElements(scene);
        w.setView({-4, 4, -2.5, 2.5});
        w.prepareFrame();
        QTRY_VERIFY_WITH_TIMEOUT(!w.featuresPending(), 30000);
        QCOMPARE(int(w.features().points.size()), 1);              // the half-body's nose
        const cplx nose0 = w.features().points[0].z;
        QSignalSpy moved(&w, &PlotWidget::elementMoved);
        // Select mode: pressing on the source pans (Move mode drags it)
        QVERIFY(!w.dragging());
        w.setMouseMode(PlotWidget::MouseMode::Move);
        const QPointF p0 = pixelOf(w, {0.0, 0.0});
        QVERIFY(w.beginDragAt(p0 + QPointF(3, 0)));               // grabbed 3 px to the right of its centre
        QVERIFY(w.dragging());
        const double upp = w.viewModel().unitsPerPixel();
        for (int i = 1; i <= 10; ++i) {
            w.dragTo(p0 + QPointF(3 + 10 * i, 0));
            QTest::qWait(30);
        }
        QVERIFY(w.dragPreview().has_value());
        QVERIFY(std::abs(w.dragPreview()->get("x0") - 100 * upp) < 2e-3);   // the grip offset is kept
        QVERIFY(w.elements()[1] == *w.dragPreview());              // the plot shows it where it is now
        // the features follow while it is dragged (live)
        QTRY_VERIFY_WITH_TIMEOUT(w.dragStats().featureUpdates >= 1, 30000);
        QTRY_VERIFY_WITH_TIMEOUT(!w.features().points.empty()
                                     && std::abs(w.features().points[0].z.real() - nose0.real() - 100 * upp) < 0.05,
                                 30000);
        std::printf("drag: %d moves, %d feature updates, %.1f ms mean, %.1f ms max\n", w.dragStats().moves,
                    w.dragStats().featureUpdates, w.dragStats().featureMsMean, w.dragStats().featureMsMax);
        // Shift snaps to the grid (0.1 for this view)
        w.dragTo(p0 + QPointF(3 + 123, 7), true);
        const double sx = w.dragPreview()->get("x0"), sy = w.dragPreview()->get("y0");
        QVERIFY(std::abs(sx * 10 - std::round(sx * 10)) < 1e-12 && std::abs(sy * 10 - std::round(sy * 10)) < 1e-12);
        // let go: one elementMoved with the place, the plot keeps the features until the new ones
        w.endDrag();
        QVERIFY(!w.dragging());
        QCOMPARE(moved.count(), 1);
        QCOMPARE(moved.last().at(0).toInt(), 1);
        // Esc: back where it was, no elementMoved
        QVERIFY(w.beginDragAt(pixelOf(w, {sx, sy})));
        w.dragTo(pixelOf(w, {sx, sy}) + QPointF(50, 50));
        QVERIFY(w.cancelDrag());
        QVERIFY(!w.cancelDrag());
        QCOMPARE(moved.count(), 1);
        QCOMPARE(w.elements()[1].get("x0"), sx);
        // Hide stagnation & bodies: the scene (streamlines) follows, the features are hidden and none are worked out
        auto overlay = [&] {
            QImage img(w.size(), QImage::Format_ARGB32_Premultiplied);
            img.fill(Qt::white);
            QPainter p(&img);
            w.paintOverlay(p);
            return img;
        };
        QTRY_VERIFY_WITH_TIMEOUT(!w.featuresPending() && !w.features().points.empty(), 30000);
        const QImage withNose = overlay();
        w.setDragMode(PlotWidget::DragMode::HideFeatures);
        QCOMPARE(w.dragMode(), PlotWidget::DragMode::HideFeatures);
        QVERIFY(w.beginDragAt(pixelOf(w, {sx, sy})));
        w.dragTo(pixelOf(w, {sx, sy}) + QPointF(20, 0));
        QVERIFY(std::abs(w.elements()[1].get("x0") - (sx + 20 * upp)) < 2e-3);
        const QPoint nose = pixelOf(w, w.features().points[0].z).toPoint();
        QVERIFY(withNose.pixel(nose) != overlay().pixel(nose));    // (the ⊗ is not drawn)
        QTest::qWait(300);
        QCOMPARE(w.dragStats().featureUpdates, 0);
        w.cancelDrag();
        QCOMPARE(w.elements()[1].get("x0"), sx);
        QCOMPARE(overlay().pixel(nose), withNose.pixel(nose));      // back: the features of the old place again
        // Freeze until released: nothing changes while dragging; a faint symbol + coordinates show where it goes
        w.setDragMode(PlotWidget::DragMode::Freeze);
        const Scene before = w.elements();
        const int generation = w.sceneGeneration();
        QVERIFY(w.beginDragAt(pixelOf(w, {sx, sy})));
        const QImage still = overlay();
        const QPointF target = pixelOf(w, {sx, sy}) + QPointF(-80, 40);
        w.dragTo(target);
        QTest::qWait(300);
        QVERIFY(w.elements() == before);
        QCOMPARE(w.sceneGeneration(), generation);
        QCOMPARE(w.dragStats().featureUpdates, 0);
        QVERIFY(w.dragPreview().has_value());
        QVERIFY(std::abs(w.dragPreview()->get("x0") - (sx - 80 * upp)) < 2e-3);
        QVERIFY(still.pixel(target.toPoint()) != overlay().pixel(target.toPoint()));   // the faint symbol
        std::optional<Element> letGo;
        const auto c = connect(&w, &PlotWidget::elementMoved, this, [&](int, const Element &e) { letGo = e; });
        w.endDrag();
        disconnect(c);
        QCOMPARE(moved.count(), 2);
        QVERIFY(letGo && std::abs(letGo->get("x0") - (sx - 80 * upp)) < 2e-3);
        w.setDragMode(PlotWidget::DragMode::Live);
    }

    void smoothWheel() {
        PlotWidget w;
        w.resize(1000, 640);
        w.applyTheme(Theme::light());
        w.setElements(liftingCylinder());
        w.fitView();
        w.prepareFrame();
        w.setSmoothZoom(true);
        const double upp = w.viewModel().unitsPerPixel();
        const QPointF at = w.dataRect().center() + QPointF(-100, 40);
        const double xBefore = w.viewModel().fromPx(at.x() - w.dataRect().left());
        QWheelEvent wheel(at, w.mapToGlobal(at), QPoint(), QPoint(0, 120), Qt::NoButton, Qt::NoModifier,
                          Qt::NoScrollPhase, false);
        QApplication::sendEvent(&w, &wheel);
        QVERIFY(w.viewModel().unitsPerPixel() / upp > std::pow(1.02, -15.0) * 1.0001);   // not all at once
        QTRY_VERIFY_WITH_TIMEOUT(std::abs(w.viewModel().unitsPerPixel() / upp - std::pow(1.02, -15.0)) < 1e-9, 2000);
        QVERIFY(std::abs(w.viewModel().fromPx(at.x() - w.dataRect().left()) - xBefore) < 1e-9);   // about the mouse
    }

    // ------------------------------------------------------------------------------------------------ the window
    void buildASceneByHand() {
        MainWindow win;
        win.resize(1536, 830);
        win.show();
        QVERIFY(QTest::qWaitForWindowExposed(&win));
        model::SceneModel &m = win.sceneModel();
        QVERIFY(m.elements().empty());
        // the palette's Uniform: the dialog with the defaults → Apply
        win.dialogHook = [](ElementDialog &d) {
            qobject_cast<QDoubleSpinBox *>(d.field(QStringLiteral("V")))->setValue(2.0);
            return true;
        };
        win.addElementDialog(QStringLiteral("uniform"));
        QCOMPARE(int(m.elements().size()), 1);
        QCOMPARE(m.elements()[0].get("V"), 2.0);
        QVERIFY(win.statusMessage().contains(QStringLiteral("Add uniform flow")));
        // a doublet dropped on the plot at (0.5, 0): the dialog opens with that position
        cplx shownAt;
        win.dialogHook = [&](ElementDialog &d) {
            shownAt = {d.element().get("x0"), d.element().get("y0")};
            return true;
        };
        win.addElementDialog(QStringLiteral("doublet"), cplx(0.5, 0.0));
        QCOMPARE(shownAt, cplx(0.5, 0.0));
        QCOMPARE(win.elementsPanel()->currentRow(), 1);            // the new element is selected …
        QCOMPARE(win.plot()->selectedElement(), 1);                // … in the list and on the plot
        // a cancelled dialog changes nothing
        win.dialogHook = [](ElementDialog &) { return false; };
        win.addElementDialog(QStringLiteral("vortex"));
        QCOMPARE(int(m.elements().size()), 2);
        // edit: Γ of a vortex added at the view's centre
        win.dialogHook = [](ElementDialog &) { return true; };
        win.addElementDialog(QStringLiteral("vortex"));
        const plot::Rect v = win.plot()->view();
        QCOMPARE(m.elements()[2].get("x0"), std::round(5.0 * (v.x0 + v.x1)) / 10.0 + 0.0);
        win.dialogHook = [](ElementDialog &d) {
            d.signGroup(QStringLiteral("Gamma"))->button(1)->setChecked(true);   // clockwise
            return true;
        };
        win.editElement(2);
        QVERIFY(m.elements()[2].get("Gamma") < 0);
        QCOMPARE(QString::fromStdString(m.undoText()), QStringLiteral("Edit vortex"));
        win.dialogHook = [](ElementDialog &) { return true; };
        win.editElement(2);                                         // nothing changed: no step
        QVERIFY(win.statusMessage().contains(QStringLiteral("No change")));
        // move (a drag let go), duplicate, hide in the list, delete
        Element moved = m.elements()[1];
        moved.set("x0", -1.0);
        win.moveElement(1, moved);
        QCOMPARE(QString::fromStdString(m.undoText()), QStringLiteral("Move doublet"));
        QCOMPARE(win.plot()->elements()[1].get("x0"), -1.0);
        win.duplicateElement(1);
        QCOMPARE(int(m.elements().size()), 4);
        QTreeWidget *tree = win.elementsPanel()->tree();
        QCOMPARE(m.elements()[2].get("x0"), -0.5);                  // (the copy goes right after the original)
        tree->topLevelItem(2)->setCheckState(0, Qt::Unchecked);
        QTRY_VERIFY(!m.elements()[2].enabled);
        QCOMPARE(QString::fromStdString(m.undoText()), QStringLiteral("Hide doublet"));
        win.selectElement(3);
        QVERIFY(win.elementsPanel()->deleteButton()->isEnabled());
        win.elementsPanel()->deleteButton()->click();
        QTRY_COMPARE(int(m.elements().size()), 3);
        // undo / redo through the window: the menu texts follow, the plot follows
        win.undo();
        QCOMPARE(int(m.elements().size()), 4);
        QVERIFY(win.statusMessage().startsWith(QStringLiteral("Undone: Delete")));
        win.redo();
        QCOMPARE(int(m.elements().size()), 3);
        QCOMPARE(int(win.plot()->elements().size()), 3);
        while (m.canUndo())
            win.undo();
        QVERIFY(m.elements().empty() && win.plot()->elements().empty());
        QVERIFY(!m.isModified());
        while (m.canRedo())
            win.redo();
        QCOMPARE(int(m.elements().size()), 3);
        QVERIFY(win.windowTitle().endsWith(QStringLiteral("*")));
        // Clear all is one step too
        win.clearAll();
        QVERIFY(m.elements().empty());
        win.undo();
        QCOMPARE(int(m.elements().size()), 3);
        // a click in the list selects; the plot's Move mode from the bar; the shortcuts are registered
        win.selectElement(0);
        QCOMPARE(win.plot()->selectedElement(), 0);
        win.selectElement(-1);
        QCOMPARE(win.plot()->selectedElement(), -1);
        QToolButton *move = win.card()->bar()->modeButton(QStringLiteral("move"));
        QVERIFY(move->isEnabled());
        move->click();
        QCOMPARE(win.plot()->mouseMode(), PlotWidget::MouseMode::Move);
        QVERIFY(win.shortcuts().entry(QStringLiteral("mode.move")));
        QCOMPARE(win.shortcuts().keys(QStringLiteral("edit.undo")),
                 QStringList{QKeySequence(QKeySequence::Undo).toString(QKeySequence::PortableText)});
        QVERIFY(win.shortcuts().entry(QStringLiteral("add.wall")));
        QComboBox *dragMode = win.settingsPanel()->dragMode();
        QVERIFY(dragMode->isEnabled());
        QCOMPARE(dragMode->currentIndex(), 0);                      // Everything live (the default)
        dragMode->setCurrentIndex(2);
        QCOMPARE(win.plot()->dragMode(), PlotWidget::DragMode::Freeze);
        dragMode->setCurrentIndex(1);
        QCOMPARE(win.plot()->dragMode(), PlotWidget::DragMode::HideFeatures);
        {
            MainWindow again;                                       // kept in the settings
            QCOMPARE(again.plot()->dragMode(), PlotWidget::DragMode::HideFeatures);
            QCOMPARE(again.settingsPanel()->dragMode()->currentIndex(), 1);
        }
        // hidden: after a move the features of the old place are not shown again (the new ones come)
        Element there = m.elements()[1];
        there.set("x0", there.get("x0") + 1.0);
        win.moveElement(1, there);
        QVERIFY(win.plot()->features().points.empty() || win.plot()->featuresPending());
        dragMode->setCurrentIndex(0);
        win.questions.saveChanges = [] { return QStringLiteral("discard"); };   // (unsaved: no question here)
        win.close();
    }

    void presetIsOneUndoStep() {
        MainWindow win;
        QDir dir(QString::fromUtf8(dev::repoDir().c_str()) + QStringLiteral("/presets"));
        QStringList files;
        for (const QString &sub : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot))
            for (const QString &f : QDir(dir.filePath(sub)).entryList({QStringLiteral("*.pflow")}))
                files << QDir(dir.filePath(sub)).filePath(f);
        QVERIFY(!files.isEmpty());
        win.openScene(files.first());
        model::SceneModel &m = win.sceneModel();
        QVERIFY(!m.elements().empty());
        QVERIFY(m.isModified());                                    // a preset is a new, unsaved scene
        QVERIFY(QString::fromStdString(m.undoText()).startsWith(QStringLiteral("Load")));
        win.undo();
        QVERIFY(m.elements().empty());
    }
};

int main(int argc, char **argv) {
    std::fprintf(stderr, "test_edit: start\n");
    std::fflush(stderr);
    qputenv("FLOWY_NO_1X_COMPARE", "1");
    QApplication app(argc, argv);
    loadBundledFonts();
    TestEdit t;
    return QTest::qExec(&t, argc, argv);
}

#include "test_edit.moc"
