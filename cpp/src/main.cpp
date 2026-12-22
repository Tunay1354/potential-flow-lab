// main.cpp — Flowy 2.0 (C++). Run:
//   Flowy [scene.pflow] [--theme light|dark] [--fps screen|unlimited]
//         [--screenshot FILE [--after-ms N] [--gpu-panel]]   a picture of the window (with the Graphics card
//                                                     panel), then quit (checks)
//         [--benchmark FILE [--seconds S] [--quit]]   the smoothness benchmark (Help → Smoothness benchmark)
//         [--gpu-check]                               Help → Check the GPU against the CPU, printed, then quit
//         [--gpu-report DIR]                          Help → Save a GPU report into DIR, then quit
//         [--view x0,x1,y0,y1] [--density D]          (checks)
//         [--layers streamlines,arrows,phi,speed|cp,stagnation,dividing,bodies,surface]   the plot's layers for this run (checks)
//         [--animate particles|pulses]                the animation runs from the start (checks)
//         [--startup-check FILE [--no-warmup]]        V2-20: right after the start vs 25 s later (frame times, JSON),
//                                                     then quit; --no-warmup: start as before V2-20 (for comparing)
//         [--first-run]                               start as a first-time user (the beaver offers the tour)
//         [--selftest]                                every result against 1.x's golden data, printed; exit code
//         [--verify DIR [--no-figures]]               the verification report into DIR (HTML / MD / CSV + figures);
//                                                     exit code 0 = every check OK (Help → Write the verification report)
//   Flowy scene.pflow [--figure FILE.png|svg|pdf] [--data FILE.csv]  File → Export figure / data without a window
//         [--tables all|elements,stagnation,streamlines,field,surface] [--view x0,x1,y0,y1]
//         [--layers +bodies,-markers | streamlines,bodies]  (the default layers changed, or exactly these)
//         [--width PX] [--height PX] [--scale 1…4] [--background white|paper|transparent] [--dark] [--vref V]
//         [--grid N] [--separator ,|;|tab]          exit code 0 done, 2 wrong arguments / a file not read or written
#include "app/errors.h"
#include "app/gpu_mode.h"
#include "app/hardware.h"
#include "app/loading_screen.h"
#include "app/settings_from_1x.h"
#include "app_settings.h"
#include "dev/startup_check.h"
#include "app_info.h"
#include "dev/compare_1x.h"
#include "export/cli_export.h"
#include "system_info.h"
#include "theme/theme.h"
#include "verify/report.h"
#include "plot/plot_widget.h"
#include "window/main_window.h"
#include "window/window_host.h"

#include <QApplication>
#include "window/panels.h"

#include <QCheckBox>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QPointer>
#include <QProcess>
#include <QSurfaceFormat>
#include <QCommandLineParser>
#include <QPixmap>
#include <QRegularExpression>
#include <QScreen>
#include <QTimer>

#include <cstdio>


#ifdef Q_OS_WIN
// Laptops with two graphics cards: ask the driver for the strong one (NVIDIA Optimus / AMD PowerXpress). 1.x needed
// a relaunch for this; a C++ program only has to export these two symbols.
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

int main(int argc, char **argv) {
    flowy::WindowHost::setFrameRate(false);   // (before QApplication: the default for every surface)
    flowy::errors::Application app(argc, argv);   // (an exception in a slot: logged + a window, the program goes on)
    QApplication::setApplicationName(QString::fromUtf8(flowy::app_info::APP_NAME));
    QApplication::setApplicationVersion(QString::fromUtf8(flowy::app_info::APP_VERSION));
    QApplication::setOrganizationName(QString::fromUtf8(flowy::app_info::ORGANIZATION));
    QApplication::setStyle(QStringLiteral("Fusion"));     // the same widget look on every system (as 1.x)

    QCommandLineParser args;
    args.setApplicationDescription(QStringLiteral("Flowy 2.0 — interactive 2D potential flow (C++)"));
    args.addHelpOption();
    args.addVersionOption();
    QCommandLineOption themeOpt(QStringLiteral("theme"), QStringLiteral("light or dark"), QStringLiteral("name"),
                                QStringLiteral("light"));
    QCommandLineOption fpsOpt(QStringLiteral("fps"),
                              QStringLiteral("screen (vsync) or unlimited, for this run (default: View → Frame rate)"),
                              QStringLiteral("mode"));
    QCommandLineOption shotOpt(QStringLiteral("screenshot"),
                               QStringLiteral("save a picture of the window to FILE and quit (checks)"),
                               QStringLiteral("file"));
    QCommandLineOption afterOpt(QStringLiteral("after-ms"), QStringLiteral("wait this long before the screenshot"),
                                QStringLiteral("ms"), QStringLiteral("2500"));
    QCommandLineOption benchOpt(QStringLiteral("benchmark"),
                                QStringLiteral("run the smoothness benchmark, results to FILE (JSON)"),
                                QStringLiteral("file"));
    QCommandLineOption secondsOpt(QStringLiteral("seconds"), QStringLiteral("benchmark: seconds per row"),
                                  QStringLiteral("s"), QStringLiteral("3"));
    QCommandLineOption quitOpt(QStringLiteral("quit"), QStringLiteral("benchmark: quit at the end (no window)"));
    QCommandLineOption viewOpt(QStringLiteral("view"), QStringLiteral("show this region: x0,x1,y0,y1 (checks)"),
                               QStringLiteral("x0,x1,y0,y1"));
    QCommandLineOption meterOpt(QStringLiteral("fps-meter"), QStringLiteral("start with the frame rate meter (F3) on"));
    QCommandLineOption gpuCheckOpt(QStringLiteral("gpu-check"),
                                   QStringLiteral("draw the view on the GPU, compare with the CPU, print, quit "
                                                  "(exit code 0: the same, 1: they differ, 2: not checked)"));
    QCommandLineOption gpuReportOpt(QStringLiteral("gpu-report"),
                                    QStringLiteral("save a GPU report of the view into DIR, quit (exit code 0: the card "
                                                   "draws as the CPU, 1: it differs, 2: no report)"),
                                    QStringLiteral("dir"));
    QCommandLineOption startupCheckOpt(QStringLiteral("startup-check"),
                                       QStringLiteral("right after the start vs 25 s later: frame times to FILE (JSON), "
                                                      "then quit"),
                                       QStringLiteral("file"));
    QCommandLineOption noWarmupOpt(QStringLiteral("no-warmup"),
                                   QStringLiteral("start as before V2-20: no warm-up, the 1.x comparison at once "
                                                  "(comparisons)"));
    QCommandLineOption chainOpt(QStringLiteral("startup-chain"),
                                QStringLiteral("Help → Developer → Startup check: run N of 3 (1: as now, 2: as before "
                                               "V2-20, 3: the results)"),
                                QStringLiteral("N"));
    QCommandLineOption animateOpt(QStringLiteral("animate"),
                                  QStringLiteral("the animation from the start: particles or pulses (checks)"),
                                  QStringLiteral("mode"));
    QCommandLineOption layersOpt(QStringLiteral("layers"),
                                 QStringLiteral("the plot's layers: a list of streamlines, arrows, phi, speed, cp, stagnation, dividing, bodies, surface (checks)"),
                                 QStringLiteral("list"));
    QCommandLineOption densityOpt(QStringLiteral("density"), QStringLiteral("streamline density for this run (checks)"),
                                  QStringLiteral("D"));
    QCommandLineOption firstRunOpt(QStringLiteral("first-run"),
                                   QStringLiteral("start as a first-time user: the beaver offers the tour"));
    QCommandLineOption selftestOpt(QStringLiteral("selftest"),
                                   QStringLiteral("compare every result with 1.x's (the golden data), print it, quit: "
                                                  "exit code 0 = all the same (Help → Compare with 1.x in the window)"));
    QCommandLineOption verifyOpt(QStringLiteral("verify"),
                                 QStringLiteral("write the verification report (HTML, Markdown, CSV, figures) into DIR, "
                                                "quit: exit code 0 = every check OK"),
                                 QStringLiteral("dir"));
    QCommandLineOption gpuPanelOpt(QStringLiteral("gpu-panel"),
                                   QStringLiteral("--screenshot: with the Graphics card panel open"));
    QCommandLineOption noFiguresOpt(QStringLiteral("no-figures"), QStringLiteral("--verify: without the figures"));
    // File → Export figure / data without a window (1.x main.py scene --figure / --data)
    QCommandLineOption figureOpt(QStringLiteral("figure"), QStringLiteral("write the plot of SCENE to FILE (.png, .svg, .pdf)"),
                                 QStringLiteral("file"));
    QCommandLineOption dataOpt(QStringLiteral("data"),
                               QStringLiteral("write CSV tables of SCENE (several tables: FILE_<table>.csv)"),
                               QStringLiteral("file"));
    QCommandLineOption tablesOpt(QStringLiteral("tables"),
                                 QStringLiteral("--data: all, or a list of elements, stagnation, streamlines, field, surface"),
                                 QStringLiteral("list"), QStringLiteral("all"));
    QCommandLineOption widthOpt(QStringLiteral("width"), QStringLiteral("--figure: plot area width in pixels (default 900)"),
                                QStringLiteral("px"));
    QCommandLineOption heightOpt(QStringLiteral("height"),
                                 QStringLiteral("--figure: plot area height in pixels (default: from the view; with "
                                                "--width too, the view is widened to that shape)"),
                                 QStringLiteral("px"));
    QCommandLineOption scaleOpt(QStringLiteral("scale"), QStringLiteral("PNG resolution: 1–4 × the screen (default 2)"),
                                QStringLiteral("k"), QStringLiteral("2"));
    QCommandLineOption backgroundOpt(QStringLiteral("background"),
                                     QStringLiteral("figure background: white (default), paper, transparent"),
                                     QStringLiteral("name"), QStringLiteral("white"));
    QCommandLineOption darkOpt(QStringLiteral("dark"), QStringLiteral("--figure: dark theme colors (default: light)"));
    QCommandLineOption vrefOpt(QStringLiteral("vref"), QStringLiteral("Cp reference speed (default: the scene's, or V∞)"),
                               QStringLiteral("V"));
    QCommandLineOption gridOpt(QStringLiteral("grid"), QStringLiteral("--data: grid points along x of the field table"),
                               QStringLiteral("N"), QStringLiteral("101"));
    QCommandLineOption separatorOpt(QStringLiteral("separator"), QStringLiteral("--data: CSV separator , ; or tab"),
                                    QStringLiteral("sep"), QStringLiteral(","));
    args.addOption(firstRunOpt);
    args.addOptions({themeOpt, fpsOpt, shotOpt, afterOpt, benchOpt, secondsOpt, quitOpt, viewOpt, meterOpt, gpuCheckOpt,
                     gpuReportOpt, densityOpt, layersOpt, selftestOpt, verifyOpt, noFiguresOpt, gpuPanelOpt,
                     animateOpt, figureOpt, dataOpt, tablesOpt, widthOpt, heightOpt, scaleOpt, backgroundOpt, darkOpt,
                     vrefOpt, gridOpt, separatorOpt, startupCheckOpt, noWarmupOpt, chainOpt});
    args.addPositionalArgument(QStringLiteral("scene"), QStringLiteral("a .pflow scene to open"),
                               QStringLiteral("[scene.pflow]"));
    args.process(app);
    if (args.isSet(selftestOpt)) {
        const flowy::dev::Report r = flowy::dev::compareWith1x();
        std::printf("%s\n%s\n", r.text().c_str(), r.oneLine().c_str());
        return r.ok() ? 0 : 1;
    }
    if (args.isSet(figureOpt) || args.isSet(dataOpt)) {
        auto fail = [](const QString &why) {
            std::fprintf(stderr, "Flowy: error: %s\n", why.toUtf8().constData());
            return 2;
        };
        if (args.positionalArguments().isEmpty())
            return fail(QStringLiteral("--figure / --data need a scene file (.pflow)"));
        flowy::exporting::CliExport e;
        e.scene = args.positionalArguments().first();
        e.figure = args.value(figureOpt);
        e.data = args.value(dataOpt);
        e.tables = args.value(tablesOpt);
        e.layers = args.value(layersOpt);
        bool ok = true;
        if (args.isSet(viewOpt)) {
            const QStringList v = args.value(viewOpt).split(QRegularExpression(QStringLiteral("[,\\s]+")), Qt::SkipEmptyParts);
            std::array<double, 4> r{};
            for (int i = 0; i < 4 && v.size() == 4; ++i)
                r[size_t(i)] = v[i].toDouble(&ok);
            if (v.size() != 4 || !ok)
                return fail(QStringLiteral("--view: four numbers x0,x1,y0,y1"));
            e.view = r;
        }
        if (args.isSet(widthOpt))
            e.width = args.value(widthOpt).toInt(&ok);
        if (ok && args.isSet(heightOpt))
            e.height = args.value(heightOpt).toInt(&ok);
        if (ok)
            e.scale = args.value(scaleOpt).toDouble(&ok);
        if (ok && args.isSet(vrefOpt))
            e.vref = args.value(vrefOpt).toDouble(&ok);
        if (ok)
            e.grid = args.value(gridOpt).toInt(&ok);
        if (!ok)
            return fail(QStringLiteral("--width / --height / --scale / --vref / --grid need a number"));
        const QString bg = args.value(backgroundOpt);
        if (bg != QLatin1String("white") && bg != QLatin1String("paper") && bg != QLatin1String("transparent"))
            return fail(QStringLiteral("--background: white, paper or transparent"));
        e.background = bg == QLatin1String("paper") ? flowy::exporting::Background::Paper
                       : bg == QLatin1String("transparent") ? flowy::exporting::Background::Transparent
                                                            : flowy::exporting::Background::White;
        const QString sep = args.value(separatorOpt);
        if (sep != QLatin1String(",") && sep != QLatin1String(";") && sep != QLatin1String("tab"))
            return fail(QStringLiteral("--separator: , ; or tab"));
        e.separator = sep == QLatin1String("tab") ? QLatin1Char('\t') : sep.at(0);
        e.dark = args.isSet(darkOpt) || args.value(themeOpt) == QLatin1String("dark");
        flowy::loadBundledFonts();               // (the figure's axes; the program's font, as the window)
        QApplication::setFont(flowy::makeFont("families", flowy::fontSize("size_pt")));
        return flowy::exporting::runCliExport(e, [](const QString &line) {
            std::printf("%s\n", line.toUtf8().constData());
            std::fflush(stdout);
        });
    }
    if (args.isSet(verifyOpt)) {
        flowy::loadBundledFonts();               // (the figures' axes)
        return flowy::verify::run(args.value(verifyOpt), !args.isSet(noFiguresOpt), [](const std::string &line) {
            std::printf("%s\n", line.c_str());
            std::fflush(stdout);
        });
    }

    const bool checkRun = args.isSet(shotOpt) || args.isSet(gpuCheckOpt) || args.isSet(gpuReportOpt) ||
                          (args.isSet(benchOpt) && args.isSet(quitOpt));
    const int chainStep = args.isSet(chainOpt) ? args.value(chainOpt).toInt() : 0;
    const QString chainFolder = chainStep ? flowy::dataFolder(QStringLiteral("startup-check")) : QString();
    const bool noWarmup = args.isSet(noWarmupOpt);
    if (args.isSet(firstRunOpt))
        app.setProperty("first_run", true);              // (MainWindow::startBeaverSession: the tour is offered)
    if (noWarmup)
        qputenv("FLOWY_COMPARE_AT_START", "1");   // (as before V2-20: the 1.x comparison at once)
    bool unlimited = flowy::WindowHost::savedUnlimited();
    if (args.isSet(fpsOpt))
        unlimited = args.value(fpsOpt).compare(QStringLiteral("unlimited"), Qt::CaseInsensitive) == 0;
    flowy::WindowHost::setFrameRate(unlimited);

    flowy::loadBundledFonts();
    QApplication::setFont(flowy::makeFont("families", flowy::fontSize("size_pt")));
    // the log (and this program's crash file); what a crashed or killed previous session left goes into it
    flowy::errors::setupLogging();
    {   // 2.0's own settings; on the first start what 1.x remembers is copied once (V2-19, his choice)
        const QStringList copied = flowy::settings::copyFrom1xOnce();
        if (!copied.isEmpty())
            flowy::errors::info(QStringLiteral("settings copied from 1.x: ") + copied.join(QStringLiteral(", ")));
    }
    struct LogEnd {
        ~LogEnd() { flowy::errors::shutdownLogging(); }   // (a normal end: no crash to report next time)
    } logEnd;

    // ---- V2-20: the loading screen, this computer, who draws
    QPointer<flowy::LoadingScreen> splash;
    if (!checkRun && !qEnvironmentVariableIsSet("FLOWY_NO_SPLASH")) {
        splash = new flowy::LoadingScreen(flowy::Theme::light(), false);
        splash->show();
        splash->setStep(QStringLiteral("Loading the program…"), 0.05);
    }
    auto step = [&splash](const QString &text, double fraction) {
        if (splash)
            splash->setStep(text, fraction);
    };
    step(QStringLiteral("Looking at this computer…"), 0.12);
    flowy::gpu::Startup &start = flowy::gpu::startup();
    start.facts = flowy::hardware::detect();
    start.known = true;
    for (const QString &line : flowy::hardware::summaryLines(start.facts)) {
        flowy::errors::info(QStringLiteral("computer: ") + line);
        if (splash)
            splash->addLine(line);
    }
    if (!start.facts.gl.ok) {
        // no OpenGL 3.3: the plot asks for any OpenGL (Qt's painter needs 2.0) and the processor draws
        QSurfaceFormat any;
        any.setSwapInterval(unlimited ? 0 : 1);
        QSurfaceFormat::setDefaultFormat(any);
        const flowy::hardware::OpenGl plain = flowy::hardware::probeOpenGl();
        flowy::errors::warning(QStringLiteral("no OpenGL 3.3 (%1); OpenGL without it: %2")
                                   .arg(start.facts.gl.error, plain.major ? plain.renderer : plain.error));
#ifdef Q_OS_WIN
        if (plain.major == 0 && qEnvironmentVariableIsEmpty("FLOWY_SOFTWARE_GL")) {
            // no OpenGL at all: once more with Qt's own software OpenGL (opengl32sw.dll, packed in V2-25)
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert(QStringLiteral("QT_OPENGL"), QStringLiteral("software"));
            env.insert(QStringLiteral("FLOWY_SOFTWARE_GL"), QStringLiteral("1"));
            QProcess child;
            child.setProcessEnvironment(env);
            child.setProgram(QCoreApplication::applicationFilePath());
            child.setArguments(QCoreApplication::arguments().mid(1));
            if (child.startDetached()) {
                flowy::errors::info(QStringLiteral("started again with software OpenGL"));
                return 0;
            }
        }
#endif
    }
    start.crashedBefore = flowy::gpu::guard().crashedBefore();
    if (start.crashedBefore) {                   // (the processor until the user ticks the box again)
        flowy::gpu::setOnCardWanted(false);
        flowy::errors::warning(QStringLiteral("the last run ended while the graphics card was drawing: the processor "
                                              "draws this time"));
    }
    start.onCard = start.facts.gl.ok && flowy::gpu::onCardWanted();
    const QString prepared = flowy::LoadingScreen::signature(start.facts.gl.renderer, start.facts.gl.version);
    if (splash)
        splash->setFirstStart(flowy::LoadingScreen::isFirstStart(prepared));
    step(QStringLiteral("Opening the window…"), 0.3);

    flowy::WindowHost host(args.value(themeOpt));    // (View → Frame rate makes a new window: host.window())
    if (!args.positionalArguments().isEmpty())
        host.window()->openScene(args.positionalArguments().first());
    if (args.isSet(viewOpt)) {
        const QStringList v = args.value(viewOpt).split(QLatin1Char(','));
        if (v.size() == 4)
            host.window()->plot()->setView({v[0].toDouble(), v[1].toDouble(), v[2].toDouble(), v[3].toDouble()});
    }
    if (args.isSet(meterOpt))
        host.window()->setMeterOn(true);
    if (args.isSet(densityOpt)) {
        flowy::plot::StreamSettings st = host.window()->plot()->streamSettings();
        st.density = args.value(densityOpt).toDouble();
        host.window()->plot()->setStreamSettings(st);
    }
    if (args.isSet(layersOpt)) {
        const QStringList l = args.value(layersOpt).split(QLatin1Char(','));
        host.window()->setFieldLayers(l.contains(QStringLiteral("streamlines")), l.contains(QStringLiteral("phi")),
                                      l.contains(QStringLiteral("speed")) ? flowy::plot::MapKind::Speed
                                      : l.contains(QStringLiteral("cp"))  ? flowy::plot::MapKind::Cp
                                                                          : flowy::plot::MapKind::None,
                                      l.contains(QStringLiteral("stagnation")), l.contains(QStringLiteral("dividing")),
                                      l.contains(QStringLiteral("arrows")), l.contains(QStringLiteral("bodies")));
        if (l.contains(QStringLiteral("surface")))      // (Surface pressure: the layer and its panel)
            host.window()->settingsPanel()->layer(QStringLiteral("surface"))->setChecked(true);
    }
    if (args.isSet(animateOpt))
        host.window()->setViewMode(args.value(animateOpt));
    if (args.isSet(gpuCheckOpt)) {
        host.window()->resize(1536, 830);
        host.window()->show();
        QTimer::singleShot(1500, &app, [&] {             // (after a few frames: Qt's own drawing has run)
            const auto c = host.window()->plot()->checkGpuAgainstCpu();
            if (!c.ran) {
                std::printf("GPU check: not checked (%s)\n", qPrintable(c.note));
                app.exit(2);
                return;
            }
            const bool ok = c.differ <= c.pixels / 2000 && c.meanDiff < 1e-3;
            std::printf("GPU check: %d of %d pixels differ, mean %.3g: %s\n", c.differ, c.pixels, c.meanDiff,
                        ok ? "the same" : "DIFFERENT");
            app.exit(ok ? 0 : 1);
        });
        return app.exec();
    }
    if (args.isSet(gpuReportOpt)) {
        host.window()->resize(1536, 830);
        host.window()->show();
        const QString dir = args.value(gpuReportOpt);
        QTimer::singleShot(1500, &app, [&, dir] {
            const auto r = host.window()->saveGpuReport(dir);
            if (!r.ran) {
                std::printf("GPU report: none (%s)\n", qPrintable(r.note));
                app.exit(2);
                return;
            }
            std::printf("GPU report in %s:\n%s\n", qPrintable(dir), qPrintable(r.summary));
            app.exit(r.same ? 0 : 1);
        });
        return app.exec();
    }
    if (args.isSet(shotOpt)) {
        host.window()->resize(1536, 830);                  // the owner's screen (1920 × 1080 at 125 %)
        host.window()->show();
        if (args.isSet(gpuPanelOpt))
            QTimer::singleShot(200, &app, [&] { host.window()->setGpuPanelShown(true); });
        const QString file = args.value(shotOpt);
        QTimer::singleShot(args.value(afterOpt).toInt(), &app, [&, file] {
            // what is on the screen (QWidget::grab() would paint the plot's overlay under its OpenGL picture)
            QScreen *screen = host.window()->screen();
            const QPixmap shot = screen ? screen->grabWindow(host.window()->winId()) : host.window()->grab();
            shot.save(file);
            app.exit(0);                                    // (not quit(): Qt 6 would close the window first and
                                                             // a preset is an unsaved scene: "Save changes?" would wait)
        });
        return app.exec();
    }
    if (checkRun) {                                  // --benchmark FILE --quit: no loading screen, no warm-up
        host.window()->showMaximized();
        const QString file = args.value(benchOpt);
        const double seconds = args.value(secondsOpt).toDouble();
        QTimer::singleShot(1500, &app, [&, file, seconds] {   // (the graphics card is up by then)
            host.window()->runBenchmark(file, seconds > 0 ? seconds : 3.0, true);
        });
        return app.exec();
    }

    // ---- V2-20 / V2-20a: the window opens with the loading screen over it (a curtain: the user sees only the loading
    // screen); the plot warms up underneath on the graphics card; then the curtain goes and the program is ready
    host.window()->showMaximized();
    QPointer<flowy::LoadingCurtain> curtain;
    if (splash) {
        curtain = new flowy::LoadingCurtain(host.window(), flowy::Theme::light(), splash);
        app.processEvents();
        splash->close();                         // (the same card goes on inside the window)
        splash = curtain->card();
    }
    const int chain = chainStep;                 // the startup check started from the menu (1, 2: measured runs)
    bool ready = false;
    auto whenReady = [&] {
        if (ready)
            return;
        ready = true;
        if (splash)
            splash->setStep(QStringLiteral("Ready!"), 1.0);
        flowy::LoadingScreen::markPrepared(prepared);
        // the next frames on the screen first, then the window is the user's
        QTimer::singleShot(120, &app, [&] {
            if (curtain)
                delete curtain.data();           // (now: a dialog's own event loop would never run a deleteLater)
            flowy::MainWindow *w = host.window();
            w->raise();
            w->activateWindow();
            if (chain == 0 || chain == 3) {      // (the measured runs ask nothing: nobody is there to answer)
                if (start.crashedBefore)
                    w->noteGpuCrash();
                w->offerRecovery();              // a scene left unsaved by a crash: "Restore it?"
                w->startBeaverSession();         // the beaver: a hello the first time, now and then a greeting
            }
            if (chain == 3)
                w->showStartupCheck(chainFolder);
            if (args.isSet(benchOpt)) {
                const QString file = args.value(benchOpt);
                const double seconds = args.value(secondsOpt).toDouble();
                w->runBenchmark(file, seconds > 0 ? seconds : 3.0, false);
            }
            if (args.isSet(startupCheckOpt) || chain == 1 || chain == 2) {
                const QString file = chain ? QDir(chainFolder).filePath(chain == 1 ? QStringLiteral("a.json")
                                                                                     : QStringLiteral("b.json"))
                                           : args.value(startupCheckOpt);
                auto *check = new flowy::dev::StartupCheck(w->plot(), [w](const QString &m) { w->setViewMode(m); }, w);
                QObject::connect(check, &flowy::dev::StartupCheck::finished, &app, [check, file, chain] {
                    QFile f(file);
                    const bool saved = f.open(QIODevice::WriteOnly) &&
                                       f.write(QJsonDocument(check->result()).toJson(QJsonDocument::Indented)) > 0;
                    f.close();
                    QFile t(file.left(file.size() - 5) + QStringLiteral(".txt"));
                    if (t.open(QIODevice::WriteOnly))
                        t.write(check->resultText().toUtf8());
                    std::printf("%s\n%s\n", qPrintable(check->resultText()),
                                saved ? qPrintable(QStringLiteral("saved: ") + file) : "could not write the file");
                    std::fflush(stdout);
                    if (chain == 1 || chain == 2) {   // the next run of the chain, then this one ends
                        QStringList next{QStringLiteral("--startup-chain"), QString::number(chain + 1)};
                        if (chain == 1)
                            next << QStringLiteral("--no-warmup");
                        QProcess::startDetached(QCoreApplication::applicationFilePath(), next);
                    }
                    QCoreApplication::exit(saved ? 0 : 1);
                });
                check->start();
            }
        });
    };
    if (noWarmup) {
        whenReady();
    } else {
        step(QStringLiteral("Preparing the graphics card…"), 0.45);
        if (splash)
            splash->creepTo(0.95);
        flowy::plot::PlotWidget *pw = host.window()->plot();
        QObject::connect(pw, &flowy::plot::PlotWidget::warmedUp, &app, [&](double ms) {
            if (splash)
                splash->addLine(QStringLiteral("Ready to draw in %1 ms").arg(ms, 0, 'f', 0));
            whenReady();
        });
        pw->warmUp();
        QTimer::singleShot(10000, &app, [&] { whenReady(); });   // (never longer: a window that is not drawn)
    }
    return app.exec();
}
