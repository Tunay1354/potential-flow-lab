// test_core.cpp — the basics every later package builds on: the program's identity, the theme copied from 1.x,
// the bundled fonts and the system facts shown in the window.
#include "app_info.h"
#include "system_info.h"
#include "theme/theme.h"
#include "dev/compare_1x.h"
#include "model/scene_file.h"
#include "plot/plot_widget.h"
#include "window/main_window.h"
#include "window/window_host.h"

#include <QFontDatabase>
#include <QFontInfo>
#include <QApplication>
#include <QtTest>

#include <cstdio>

using namespace flowy;

class TestCore : public QObject {
    Q_OBJECT
private slots:
    void identity() {
        QCOMPARE(QString::fromUtf8(app_info::APP_NAME), QStringLiteral("Flowy"));
        QVERIFY(QString::fromUtf8(app_info::APP_VERSION).startsWith(QStringLiteral("2.")));
    }

    void parsesCssColours() {
        QCOMPARE(parseColor("#3A3326"), QColor(0x3A, 0x33, 0x26));
        const QColor c = parseColor("#3A332610");           // CSS order: alpha last
        QCOMPARE(c.alpha(), 0x10);
        QCOMPARE(c.red(), 0x3A);
        QCOMPARE(parseColor("nonsense"), QColor(255, 0, 255));
    }

    void bothThemesHaveTheSameKeys() {
        QStringList l = Theme::light().keys(), d = Theme::dark().keys();
        l.sort();
        d.sort();
        QCOMPARE(l, d);
        QVERIFY(l.size() > 50);
        QCOMPARE(Theme::light().name(), QStringLiteral("light"));
        QVERIFY(Theme::dark().isDark());
        for (const QString &k : l)                          // every colour of both palettes is readable
            if (Theme::light().value(k).startsWith(QLatin1Char('#'))) {
                QVERIFY2(Theme::light().color(k) != QColor(255, 0, 255), qPrintable(k));
                QVERIFY2(Theme::dark().color(k) != QColor(255, 0, 255), qPrintable(k));
            }
    }

    void sizesComeFrom1x() {
        QCOMPARE(layoutValue("plank_height"), 58.0);
        QCOMPARE(layoutValue("paper_grid_px"), 24.0);
        QCOMPARE(fontSize("title_size_pt"), 14.0);
        QCOMPARE(fontFamilies("mono").first(), QStringLiteral("IBM Plex Mono"));
    }

    void bundledFontsLoad() {
        const QStringList added = loadBundledFonts();
        for (const char *fam : {"IBM Plex Mono", "Barlow", "Barlow Condensed"})
            QVERIFY2(added.contains(QString::fromLatin1(fam)), fam);
        QCOMPARE(QFontInfo(makeFont("mono", 10)).family(), QStringLiteral("IBM Plex Mono"));
        const QFont title = makeFont("mono", 14, QFont::DemiBold, true, 114);
        QCOMPARE(title.capitalization(), QFont::AllUppercase);
        QCOMPARE(title.letterSpacing(), 114.0);
    }

    void systemFacts() {
        QVERIFY(!compilerName().isEmpty());
        QVERIFY(qtVersions().startsWith(QString::fromLatin1(qVersion())));
        QVERIFY(computeThreads() >= 1);
        QVERIFY(screenSummary().contains(QStringLiteral("Hz")));
    }

    void windowBuildsInBothThemes() {
        loadBundledFonts();
        MainWindow w(QStringLiteral("dark"));
        QVERIFY(w.theme().isDark());
        w.applyTheme(Theme::light());
        QVERIFY(!w.theme().isDark());
        QVERIFY(w.infoText().contains(QStringLiteral("Qt")));
        QVERIFY(w.infoText().contains(QString::fromUtf8(app_info::APP_VERSION)));
    }

    void frameRateSettingMakesANewWindowWithTheSameScene() {
        // View → Frame rate: a new window made with the other swap interval; scene, view, theme and meter stay
        loadBundledFonts();
        WindowHost::setFrameRate(false);
        WindowHost host(QStringLiteral("dark"));
        host.window()->openScene(QString::fromUtf8(dev::repoDir().c_str())
                                 + QStringLiteral("/presets/4 Walls/02_source_in_corner.pflow"));
        host.window()->plot()->setView({0.5, 1.5, 0.25, 0.75});
        host.window()->plot()->setHudVisible(true);
        const plot::Rect view = host.window()->plot()->viewModel().target();
        host.reopen(true, false);                           // (false: the tests never write the settings)
        QVERIFY(host.window() != nullptr);
        QVERIFY(WindowHost::unlimitedNow());
        QCOMPARE(host.window()->plot()->viewModel().target(), view);
        QVERIFY(host.window()->scene() != nullptr);
        QCOMPARE(int(host.window()->scene()->elements.size()), 3);
        QCOMPARE(int(host.window()->plot()->elements().size()), 3);
        QVERIFY(host.window()->theme().isDark());
        QVERIFY(host.window()->plot()->hudVisible());
        QVERIFY(host.window()->infoText().contains(QStringLiteral("unlimited")));
        host.reopen(false, false);
        QVERIFY(!WindowHost::unlimitedNow());
        QVERIFY(host.window()->infoText().contains(QStringLiteral("screen refresh")));
    }
};

// (own main instead of QTEST_MAIN: each start-up stage is written to stderr, so a test that stops early shows where)
int main(int argc, char **argv) {
    std::fprintf(stderr, "test_core: start\n");
    std::fflush(stderr);
    qputenv("FLOWY_NO_1X_COMPARE", "1");             // (the windows' "Same as 1.x" line: test_physics compares)
    QApplication app(argc, argv);
    std::fprintf(stderr, "test_core: QApplication ready (platform %s)\n", qPrintable(QGuiApplication::platformName()));
    std::fflush(stderr);
    TestCore tc;
    const int rc = QTest::qExec(&tc, argc, argv);
    std::fprintf(stderr, "test_core: done (%d)\n", rc);
    std::fflush(stderr);
    return rc;
}
#include "test_core.moc"
