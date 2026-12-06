// test_surface.cpp — V2-16: the plot's Surface pressure layer (Cp on the body surfaces and the walls, the colour scale,
// the legend and its "needs a reference speed" card), Cp's reference speed (Computation → Cp reference), the Surface
// pressure panel (the list, the axis, the graph, the forces against Kutta–Joukowski) and the window around them.
#include "app_settings.h"
#include "dev/compare_1x.h"
#include "model/scene_file.h"
#include "model/scene_model.h"
#include "physics/surface.h"
#include "plot/plot_widget.h"
#include "theme/theme.h"
#include "window/main_window.h"
#include "window/panels.h"
#include "window/surface_panel.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDockWidget>
#include <QDoubleSpinBox>
#include <QPainter>
#include <QPushButton>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <cmath>
#include <cstdio>

using namespace flowy;
using physics::Element;
using physics::ElementType;
using physics::Scene;
using plot::PlotWidget;

namespace {
Scene preset(const char *relative) {
    const std::string path = dev::repoDir() + "/presets/" + relative;
    return model::loadScene(path).elements;
}
const char *CYLINDER = "1 Verification cases (assignment)/07_cylinder.pflow";
const char *LIFTING = "1 Verification cases (assignment)/08_lifting_cylinder.pflow";
const char *GROUND = "2 Bodies/03_cylinder_above_ground.pflow";

void setUp(PlotWidget &w, const Scene &s) {
    w.resize(1000, 640);
    w.applyTheme(Theme::light());
    w.setElements(s);
    w.fitView();
    w.prepareFrame();
}

QImage overlay(PlotWidget &w) {
    QImage img(w.size(), QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::white);
    QPainter p(&img);
    w.paintOverlay(p);
    w.paintLegends(p);
    return img;
}
}  // namespace

class TestSurface : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QVERIFY(settingsName() == QLatin1String("Flowy 2 (tests)"));
        QSettings(QStringLiteral("IZTECH"), settingsName()).clear();
    }
    void cleanupTestCase() { QSettings(QStringLiteral("IZTECH"), settingsName()).clear(); }

    // ------------------------------------------------------------------------------------------------ the plot
    void cpOnTheCylinder() {
        PlotWidget w;
        setUp(w, preset(CYLINDER));
        QVERIFY(w.surfaces().empty());                       // (nobody needs them: not worked out)
        QVERIFY(!w.surfacesPending());
        w.setSurfaceShown(true);
        QTRY_VERIFY_WITH_TIMEOUT(!w.surfacesPending() && !w.surfaces().empty(), 30000);
        const auto surfaces = w.surfaces();
        QCOMPARE(QString::fromStdString(surfaces[0].name), QStringLiteral("Body 1"));
        QVERIFY(surfaces[0].closed);
        // the colour scale: 1.x cp_scale = a round value below the 0.5 % percentile (−3.0004 on the traced cylinder:
        // 1.x gives −4 too)
        QCOMPARE(w.surfaceCpLow(), -4.0);
        QVERIFY(w.surfaceColour(-3.0) != w.surfaceColour(1.0));
        QCOMPARE(w.surfaceColour(-3.0), w.surfaceColour(-2.99));    // (the same of the 48 steps)
        QVERIFY(w.surfaceColour(-3.0) != w.surfaceColour(-2.0));
        // the top of the cylinder (Cp = −3) is drawn in the suction colour
        const physics::Surface &s = surfaces[0];
        size_t top = 0;
        for (size_t k = 0; k < s.z.size(); ++k)
            if (s.z[k].imag() > s.z[top].imag())
                top = k;
        const QImage img = overlay(w);
        const QPointF px = w.widgetPoint(s.z[top]);
        const QColor got = img.pixelColor(px.toPoint() + QPoint(0, 0)), want = w.surfaceColour(-3.0);
        QVERIFY2(std::abs(got.red() - want.red()) + std::abs(got.green() - want.green()) +
                         std::abs(got.blue() - want.blue()) < 60,
                 qPrintable(QStringLiteral("%1 vs %2").arg(got.name(), want.name())));
        // a custom reference speed changes Cp and the scale
        w.setCpReference(2.0);
        QCOMPARE(*w.cpReference(), 2.0);
        QCOMPARE(w.surfaceCpLow(), -0.5);                     // (Cp = 1 − (V/2)² ≥ 0 on a V∞ = 1 cylinder: at most −0.5)
        w.setCpReference(std::nullopt);
        QCOMPARE(*w.cpReference(), 1.0);
        // switched off: nothing drawn (the surfaces stay for the panel only while it wants them)
        w.setSurfaceShown(false);
        const QImage off = overlay(w);
        QVERIFY(off.pixelColor(px.toPoint()) != want);
    }

    void wallsFollowTheView() {
        PlotWidget w;
        setUp(w, preset(GROUND));
        w.setSurfaceShown(true);
        QTRY_VERIFY_WITH_TIMEOUT(!w.surfacesPending() && w.surfaces().size() == 2, 30000);
        QCOMPARE(QString::fromStdString(w.surfaces()[0].name), QStringLiteral("Body 1"));   // (bodies first)
        QCOMPARE(w.surfaces()[1].kind, std::string("wall"));
        const double before = w.surfaces()[1].z.front().real();
        w.panByPixels(-300, 0);                               // the wall's wetted part over the new view (120 ms later)
        QTRY_VERIFY_WITH_TIMEOUT(w.surfaces().size() == 2 && std::abs(w.surfaces()[1].z.front().real() - before) > 0.1,
                                 5000);
        QCOMPARE(QString::fromStdString(w.surfaces()[0].name), QStringLiteral("Body 1"));   // (the body stays)
    }

    void noReferenceSpeedCard() {
        // a source alone: no V∞ — the legend is a card that sends the user to Computation → Cp reference
        PlotWidget w;
        setUp(w, {Element::make(ElementType::Source)});
        w.setSurfaceShown(true);
        QVERIFY(!w.cpReference());
        overlay(w);
        QSignalSpy asked(&w, &PlotWidget::cpReferenceRequested);
        QTest::mouseClick(&w, Qt::LeftButton, {}, (w.dataRect().topLeft() + QPointF(60, 60)).toPoint());
        QCOMPARE(asked.count(), 1);
        // a Cp colour map without V∞: its card (top right) asks the same
        w.setSurfaceShown(false);
        w.setMap(plot::MapKind::Cp);
        overlay(w);
        QTest::mouseClick(&w, Qt::LeftButton, {}, (w.dataRect().topRight() + QPointF(-60, 60)).toPoint());
        QCOMPARE(asked.count(), 2);
        // with a custom V_ref: Cp exists, no card
        w.setCpReference(1.5);
        QVERIFY(w.mapBands().valid());
        QCOMPARE(w.mapBands().vRef, 1.5);
    }

    // ------------------------------------------------------------------------------------------------ the panel
    void panelShowsCpAndTheForces() {
        PlotWidget w;
        const Scene scene = preset(LIFTING);
        setUp(w, scene);
        SurfacePanel panel;
        panel.applyTheme(Theme::light());
        panel.setPlot(&w);
        panel.setElements(scene);
        panel.resize(330, 700);
        w.setSurfacesWanted(true);                            // (the panel open: worked out without the layer)
        QTRY_VERIFY_WITH_TIMEOUT(!w.surfacesPending() && !w.surfaces().empty(), 30000);
        QVERIFY(panel.surfaceBox()->count() >= 1);
        QCOMPARE(panel.surfaceBox()->currentText(), QStringLiteral("Body 1"));
        QCOMPARE(panel.axisBox()->currentData().toString(), QStringLiteral("theta"));
        const CpGraph::Data &d = panel.graph()->data();
        QVERIFY(panel.graph()->hasData());
        QCOMPARE(d.x0, 0.0);
        QCOMPARE(d.x1, 360.0);
        QCOMPARE(d.exact.size(), d.x.size());                 // a (lifting) cylinder: the analytic curve
        QVERIFY(panel.keyText().contains(QStringLiteral("Dashed")));
        double worst = 0;                                      // the surface's Cp follows the analytic one
        for (size_t k = 0; k < d.x.size(); ++k)
            if (std::isfinite(d.cp[k]) && std::isfinite(d.exact[k]))
                worst = std::max(worst, std::abs(d.cp[k] - d.exact[k]));
        QVERIFY2(worst < 5e-3, qPrintable(QString::number(worst)));
        // the forces: lift against Kutta–Joukowski, drag against d'Alembert, with ρ
        const QString info = panel.infoText();
        QVERIFY(info.contains(QStringLiteral("Lift L′")) && info.contains(QStringLiteral("Kutta–Joukowski")));
        QVERIFY(info.contains(QStringLiteral("d'Alembert")));
        QVERIFY(info.contains(QStringLiteral("✓")));
        const auto force = physics::pressureForce(w.surfaces()[0], scene, w.cpReference());
        QVERIFY(force && force->lift && force->kjLift);
        QVERIFY(std::abs(*force->lift - *force->kjLift) < 1e-2 * std::abs(*force->kjLift));
        panel.rhoBox()->setValue(2.0);
        QVERIFY(panel.infoText().contains(QStringLiteral("ρ = 2 kg/m³")));
        QVERIFY(panel.exportButton()->isEnabled());           // (Export CSV, V2-18: the window writes it)
        // suction up: the lowest Cp at the top of the graph
        const QPointF lowest = panel.graph()->toScreen(0.0, d.y0), highest = panel.graph()->toScreen(0.0, d.y1);
        QVERIFY(lowest.y() < highest.y());
        panel.suctionBox()->setChecked(false);
        QVERIFY(panel.graph()->toScreen(0.0, d.y0).y() > panel.graph()->toScreen(0.0, d.y1).y());
        // s along the surface, x along the flow
        panel.axisBox()->setCurrentIndex(1);
        emit panel.axisBox()->activated(1);
        QCOMPARE(panel.graph()->data().xLabel, QStringLiteral("s  [m]  along the surface"));
        QVERIFY(panel.graph()->data().exact.empty());
        // the hover: the nearest point on the screen gets the dot
        panel.show();
        QVERIFY(QTest::qWaitForWindowExposed(&panel));
        const QPointF at = panel.graph()->area().center();
        QTest::mouseMove(panel.graph(), at.toPoint());
        QTRY_VERIFY(panel.graph()->dot() >= 0);
    }

    void wallSurfaceHasOnlyS() {
        PlotWidget w;
        const Scene scene = preset(GROUND);
        setUp(w, scene);
        SurfacePanel panel;
        panel.applyTheme(Theme::light());
        panel.setPlot(&w);
        panel.setElements(scene);
        w.setSurfacesWanted(true);
        QTRY_VERIFY_WITH_TIMEOUT(!w.surfacesPending() && panel.surfaceBox()->count() == 2, 30000);
        const int wall = panel.surfaceBox()->findText(QStringLiteral("Wall 1"));
        QVERIFY(wall >= 0);
        panel.surfaceBox()->setCurrentIndex(wall);
        QCOMPARE(panel.axisBox()->currentData().toString(), QStringLiteral("s"));
        QVERIFY(panel.infoText().contains(QStringLiteral("Highest Cp")));
    }

    // ------------------------------------------------------------------------------------------------ the window
    void windowLayerPanelAndReference() {
        QTemporaryDir tmp;
        MainWindow win;
        win.resize(1536, 830);
        win.show();
        QVERIFY(QTest::qWaitForWindowExposed(&win));
        win.questions.saveChanges = [] { return QStringLiteral("discard"); };
        QVERIFY(win.loadPreset(QString::fromStdString(dev::repoDir() + "/presets/" + CYLINDER)));
        QCheckBox *layer = win.settingsPanel()->layer(QStringLiteral("surface"));
        QVERIFY(layer->isEnabled());
        QVERIFY(win.surfaceDock()->isHidden());
        layer->setChecked(true);                               // the panel comes with its layer …
        QTRY_VERIFY(win.surfaceDock()->isVisible());
        QCOMPARE(win.dockWidgetArea(win.surfaceDock()), Qt::LeftDockWidgetArea);
        QVERIFY(win.plot()->surfaceShown());
        QTRY_VERIFY_WITH_TIMEOUT(win.surfacePanel()->surfaceBox()->count() >= 1, 30000);
        // as wide as 1.x's: the combo boxes may be narrower than their longest item (themedCombo), so nothing on the
        // other side stops it (the drag-mode box once made Plot settings 405 px at least)
        QVERIFY(win.settingsDock()->minimumSizeHint().width() <= 360);
        QTRY_VERIFY(win.surfaceDock()->width() >= 290);
        // its width is remembered when it closes (1.x layout/surface_width) and used when it opens again
        win.resizeDocks({win.surfaceDock()}, {270}, Qt::Horizontal);
        QTRY_VERIFY(std::abs(win.surfaceDock()->width() - 270) <= 2);
        const int narrow = win.surfaceDock()->width();
        layer->setChecked(false);                              // … and goes with it
        QTRY_VERIFY(win.surfaceDock()->isHidden());
        QCOMPARE(appSettings().value(QStringLiteral("layout/surface_width")).toInt(), narrow);
        layer->setChecked(true);
        QTRY_VERIFY(win.surfaceDock()->isVisible());
        QTRY_VERIFY(std::abs(win.surfaceDock()->width() - narrow) <= 1);
        layer->setChecked(false);
        QTRY_VERIFY(win.surfaceDock()->isHidden());
        // Cp reference: a source alone has no V∞ — the notes, "set V_ref…", a custom V_ref saved with the scene
        win.sceneModel().load({Element::make(ElementType::Source)});
        QVERIFY(win.settingsPanel()->cpNoteShown(QStringLiteral("cp")));
        QVERIFY(win.settingsPanel()->cpNoteShown(QStringLiteral("surface")));
        win.showCpReference();
        QCOMPARE(win.settingsPanel()->cpReferenceBox()->currentIndex(), 1);
        QVERIFY(win.settingsPanel()->vRefBox()->isEnabled());
        QCOMPARE(*win.plot()->cpReference(), 1.0);
        QVERIFY(!win.settingsPanel()->cpNoteShown(QStringLiteral("cp")));
        win.settingsPanel()->vRefBox()->setValue(2.5);
        emit win.settingsPanel()->vRefBox()->editingFinished();
        QCOMPARE(*win.plot()->cpReference(), 2.5);
        const QString path = tmp.filePath(QStringLiteral("vref.pflow"));
        win.questions.savePath = [&](const QString &) { return path; };
        QVERIFY(win.saveSceneAs());
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        QVERIFY(QString::fromUtf8(f.readAll()).contains(QStringLiteral("\"cp_reference\": 2.5")));
        MainWindow again;
        QVERIFY(again.openScene(path));
        QCOMPARE(again.settingsPanel()->cpReferenceBox()->currentIndex(), 1);
        QCOMPARE(again.settingsPanel()->vRefBox()->value(), 2.5);
        QCOMPARE(*again.plot()->cpReference(), 2.5);
        // back to V∞: not written (as 1.x)
        again.settingsPanel()->cpReferenceBox()->setCurrentIndex(0);
        QVERIFY(!again.plot()->customCpReference());
        bool written = false;
        for (const auto &[k, v] : again.currentDocument().settings)
            written = written || k == "cp_reference";
        QVERIFY(!written);
    }
};

int main(int argc, char **argv) {
    std::fprintf(stderr, "test_surface: start\n");
    std::fflush(stderr);
    qputenv("FLOWY_NO_1X_COMPARE", "1");
    if (qEnvironmentVariableIsEmpty("FLOWY_SETTINGS_NAME"))
        qputenv("FLOWY_SETTINGS_NAME", "Flowy 2 (tests)");
    QApplication app(argc, argv);
    loadBundledFonts();
    TestSurface t;
    return QTest::qExec(&t, argc, argv);
}

#include "test_surface.moc"
