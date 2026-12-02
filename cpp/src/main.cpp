// main.cpp — Flowy 2.0 (C++). Run: Flowy [scene.pflow] [--theme light|dark] [--screenshot FILE [--after-ms N]]
#include "app_info.h"
#include "system_info.h"
#include "theme/theme.h"
#include "window/main_window.h"

#include <QApplication>
#include <QCommandLineParser>
#include <QSurfaceFormat>
#include <QTimer>

#ifdef Q_OS_WIN
// Laptops with two graphics cards: ask the driver for the strong one (NVIDIA Optimus / AMD PowerXpress). 1.x needed
// a relaunch for this; a C++ program only has to export these two symbols.
extern "C" {
__declspec(dllexport) unsigned long NvOptimusEnablement = 1;
__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}
#endif

int main(int argc, char **argv) {
    // OpenGL 3.3 core for every view; swap interval 1 = frames in step with the screen (vsync)
    QSurfaceFormat fmt;
    fmt.setRenderableType(QSurfaceFormat::OpenGL);
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setSwapInterval(1);
    QSurfaceFormat::setDefaultFormat(fmt);

    QApplication app(argc, argv);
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
    QCommandLineOption shotOpt(QStringLiteral("screenshot"),
                               QStringLiteral("save a picture of the window to FILE and quit (checks)"),
                               QStringLiteral("file"));
    QCommandLineOption afterOpt(QStringLiteral("after-ms"), QStringLiteral("wait this long before the screenshot"),
                                QStringLiteral("ms"), QStringLiteral("2500"));
    args.addOptions({themeOpt, shotOpt, afterOpt});
    args.addPositionalArgument(QStringLiteral("scene"), QStringLiteral("a .pflow scene to open"),
                               QStringLiteral("[scene.pflow]"));
    args.process(app);

    flowy::loadBundledFonts();
    QApplication::setFont(flowy::makeFont("families", flowy::fontSize("size_pt")));

    flowy::MainWindow window(args.value(themeOpt));
    if (!args.positionalArguments().isEmpty())
        window.openScene(args.positionalArguments().first());
    if (args.isSet(shotOpt)) {
        window.resize(1536, 830);                          // the owner's screen (1920 × 1080 at 125 %)
        window.show();
        const QString file = args.value(shotOpt);
        QTimer::singleShot(args.value(afterOpt).toInt(), &app, [&] {
            window.grab().save(file);
            app.quit();
        });
    } else {
        window.showMaximized();
    }
    return app.exec();
}
