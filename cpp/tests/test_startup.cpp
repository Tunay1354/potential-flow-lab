// test_startup.cpp — V2-20: the start. What the program finds about the computer (the strong card rule, Windows'
// preference text), the crash guard, the loading screen, who draws (the GPU box, View → Draw with the graphics card,
// remembered), Help → Your computer…, and that the 1.x comparison no longer runs at the start. (The warm-up and the
// processor's picture against the card's: test_gpu.)
#include "app/gpu_mode.h"
#include "app/hardware.h"
#include "app/loading_screen.h"
#include "app_settings.h"
#include "chrome/header.h"
#include "help/computer_dialog.h"
#include "theme/theme.h"
#include "window/main_window.h"

#include <QAction>
#include <QCheckBox>
#include <QFile>
#include <QPushButton>
#include <QSettings>
#include <QTemporaryDir>
#include <QtTest>

using namespace flowy;
using hardware::Adapter;
using hardware::Facts;

class TestStartup : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QVERIFY(settingsName() == QLatin1String("Flowy 2 (tests)"));
        QSettings(QStringLiteral("IZTECH"), settingsName()).clear();
    }
    void cleanupTestCase() { QSettings(QStringLiteral("IZTECH"), settingsName()).clear(); }

    // ------------------------------------------------------------------------------------------------ the computer
    void cardsAndRenderers() {
        QVERIFY(hardware::isSoftwareRenderer(QStringLiteral("llvmpipe (LLVM 20.1.2, 256 bits)")));
        QVERIFY(hardware::isSoftwareRenderer(QStringLiteral("Microsoft Basic Render Driver")));
        QVERIFY(!hardware::isSoftwareRenderer(QStringLiteral("NVIDIA GeForce RTX 3050 Laptop GPU/PCIe/SSE2")));
        QCOMPARE(hardware::vendorOf(QStringLiteral("NVIDIA GeForce RTX 3050 Laptop GPU")), QStringLiteral("nvidia"));
        QCOMPARE(hardware::vendorOf(QStringLiteral("AMD Radeon RX 6600M")), QStringLiteral("amd"));
        QCOMPARE(hardware::vendorOf(QStringLiteral("Intel(R) UHD Graphics")), QStringLiteral("intel"));
        // a laptop whose program got the Intel graphics: the NVIDIA card is the stronger one
        Facts f;
        f.adapters = {{QStringLiteral("Intel(R) UHD Graphics"), 0.125, false},
                      {QStringLiteral("NVIDIA GeForce RTX 3050 Laptop GPU"), 4.0, false},
                      {QStringLiteral("Microsoft Basic Render Driver"), 0.0, true}};
        f.gl.ok = true;
        f.gl.vendor = QStringLiteral("Intel");
        f.gl.renderer = QStringLiteral("Intel(R) UHD Graphics");
        const Adapter *s = hardware::strongerThanOpenGl(f);
        QVERIFY(s && s->name.contains(QStringLiteral("RTX 3050")));
        // … the program got the NVIDIA card: nothing to say
        f.gl.vendor = QStringLiteral("NVIDIA Corporation");
        f.gl.renderer = QStringLiteral("NVIDIA GeForce RTX 3050 Laptop GPU/PCIe/SSE2");
        QVERIFY(!hardware::strongerThanOpenGl(f));
        // … software OpenGL on a computer with a real card
        f.gl.vendor = QStringLiteral("Microsoft Corporation");
        f.gl.renderer = QStringLiteral("GDI Generic");
        f.gl.software = true;
        QVERIFY(hardware::strongerThanOpenGl(f));
        // only integrated graphics, or no list (Linux): nothing
        f.adapters = {{QStringLiteral("Intel(R) Iris Xe Graphics"), 0.125, false}};
        QVERIFY(!hardware::strongerThanOpenGl(f));
        f.adapters.clear();
        QVERIFY(!hardware::strongerThanOpenGl(f));
    }

    void windowsPreferenceText() {
        // 1.x gpu.merge_preference: GpuPreference=2 set, other entries kept
        QCOMPARE(hardware::mergePreference(QString()), QStringLiteral("GpuPreference=2;"));
        QCOMPARE(hardware::mergePreference(QStringLiteral("GpuPreference=1;")), QStringLiteral("GpuPreference=2;"));
        QCOMPARE(hardware::mergePreference(QStringLiteral("SwapEffectUpgradeEnable=1;")),
                 QStringLiteral("GpuPreference=2;SwapEffectUpgradeEnable=1;"));
        QCOMPARE(hardware::mergePreference(QStringLiteral("SwapEffectUpgradeEnable=1;gpupreference=0;")),
                 QStringLiteral("SwapEffectUpgradeEnable=1;GpuPreference=2;"));
    }

    void detectFindsTheComputer() {
        const Facts f = hardware::detect();
        QVERIFY(!f.cpu.isEmpty() && f.threads >= 1);
        QVERIFY(!f.date.isEmpty());
        const QStringList lines = hardware::summaryLines(f);
        QVERIFY(lines.first().startsWith(QStringLiteral("Processor: ")));
        bool gl = false;
        for (const QString &l : lines)
            gl = gl || l.startsWith(QStringLiteral("OpenGL"));
        QVERIFY(gl);                              // (a version, or why there is none: the offscreen platform)
        QCOMPARE(f.gl.ok, f.gl.major > 3 || (f.gl.major == 3 && f.gl.minor >= 3));
    }

    // ------------------------------------------------------------------------------------------------ crash guard
    void crashGuard() {
        QTemporaryDir dir;
        gpu::SessionGuard mine(dir.path());
        mine.hold();
        QVERIFY(mine.holding());
        gpu::SessionGuard other(dir.path());
        QVERIFY(!other.crashedBefore());          // (a running program's lock is no crash)
        // a lock left by a program that is gone (QLockFile's text: pid, program, host)
        QFile left(dir.filePath(QStringLiteral("session-999999.lock")));
        QVERIFY(left.open(QIODevice::WriteOnly));
        left.write(QByteArrayLiteral("999999\nFlowy\n") + QSysInfo::machineHostName().toUtf8() + "\n");
        left.close();
        QVERIFY(other.crashedBefore());
        QVERIFY(!other.crashedBefore());          // (reported once)
        mine.release();
        QVERIFY(!mine.holding());
        QVERIFY(!other.crashedBefore());          // (a normal end leaves nothing)
    }

    // ------------------------------------------------------------------------------------------------ loading screen
    void loadingScreen() {
        const QString sig = LoadingScreen::signature(QStringLiteral("card"), QStringLiteral("4.6"));
        QVERIFY(LoadingScreen::isFirstStart(sig));
        LoadingScreen::markPrepared(sig);
        QVERIFY(!LoadingScreen::isFirstStart(sig));
        QVERIFY(LoadingScreen::isFirstStart(LoadingScreen::signature(QStringLiteral("other card"), QStringLiteral("4.6"))));
        auto *s = new LoadingScreen(Theme::light(), true);
        s->setStep(QStringLiteral("Looking at this computer…"), 0.12);
        s->addLine(QStringLiteral("Processor: test, 2 threads"));
        s->creepTo(0.9);
        QTest::qWait(200);
        QVERIFY(s->fraction() > 0.12 && s->fraction() < 0.9);   // (creeps, never there)
        s->setStep(QStringLiteral("Ready!"), 1.0);
        QCOMPARE(s->fraction(), 1.0);
        const QImage img = s->grab().toImage();
        QCOMPARE(img.size(), QSize(580, 400) * img.devicePixelRatio());
        QCOMPARE(img.pixelColor(300, 30), Theme::light().color("plank"));   // the wooden header
        delete s;
    }

    void curtainInTheWindow() {
        // V2-20a: the loading screen over the whole window while the plot warms up underneath; keys do nothing
        QWidget win;
        win.resize(800, 600);
        bool fired = false;
        QAction act(&win);
        act.setShortcut(QKeySequence(Qt::Key_F5));
        connect(&act, &QAction::triggered, this, [&fired] { fired = true; });
        win.addAction(&act);
        win.show();
        win.activateWindow();
        QVERIFY(QTest::qWaitForWindowActive(&win));
        LoadingScreen splash(Theme::light(), true);
        splash.setStep(QStringLiteral("Opening the window…"), 0.3);
        splash.addLine(QStringLiteral("Processor: test"));
        auto *c = new LoadingCurtain(&win, Theme::light(), &splash);
        QCOMPARE(c->geometry(), win.rect());
        QCOMPARE(c->card()->step(), splash.step());
        QVERIFY(c->card()->firstStart());
        QCOMPARE(c->card()->pos(), QPoint((800 - 580) / 2, (600 - 400) / 2));
        QVERIFY(!c->testAttribute(Qt::WA_OpaquePaintEvent) && !c->autoFillBackground());   // (what is under it paints)
        QTest::keyClick(&win, Qt::Key_F5);
        QVERIFY(!fired);                          // (no shortcut while loading)
        win.resize(1000, 700);
        QTest::qWait(50);
        QCOMPARE(c->geometry(), win.rect());      // (it follows the window)
        delete c;
        QTest::keyClick(&win, Qt::Key_F5);
        QVERIFY(fired);                           // (and the keys are the window's again)
    }

    // ------------------------------------------------------------------------------------------------ who draws
    void gpuBoxAndViewMenu() {
        gpu::setOnCardWanted(true);
        MainWindow w(QStringLiteral("light"));
        w.resize(1400, 860);
        w.show();
        QCheckBox *box = w.findChild<HeaderBar *>()->plank()->gpu();
        QAction *view = nullptr;
        for (QAction *a : w.findChildren<QAction *>())
            if (a->text() == QLatin1String("Draw with the graphics card (GPU)"))
                view = a;
        QVERIFY(view && view->isCheckable());
        QVERIFY(w.plot()->drawOnCard() && box->isChecked() && view->isChecked());
        // (offscreen: OpenGL never starts, so the box can be switched)
        w.setDrawOnCard(false);
        QVERIFY(!w.plot()->drawOnCard() && !box->isChecked() && !view->isChecked());
        QVERIFY(!gpu::onCardWanted());            // remembered for the next start
        QVERIFY(w.drawingText().contains(QStringLiteral("processor")));
        view->trigger();                          // View → Draw with the graphics card
        QVERIFY(w.plot()->drawOnCard() && box->isChecked() && gpu::onCardWanted());
        box->click();                             // the box in the header
        QVERIFY(!w.plot()->drawOnCard() && !view->isChecked());
        box->click();
        QVERIFY(w.plot()->drawOnCard());
        // the next window starts as the user left it
        gpu::setOnCardWanted(false);
        MainWindow w2(QStringLiteral("light"));
        QVERIFY(!w2.plot()->drawOnCard());
        gpu::setOnCardWanted(true);
    }

    void yourComputer() {
        MainWindow w(QStringLiteral("light"));
        w.resize(1400, 860);
        w.show();
        QString text;
        bool strongShown = true;
        w.questions.modal = [&](QDialog &d) {
            auto *c = qobject_cast<help::ComputerDialog *>(&d);
            QVERIFY(c);
            text = c->text();
            strongShown = c->strongButton()->isVisibleTo(c);
        };
        w.showComputer();
        QVERIFY(text.contains(QStringLiteral("Processor:")));
        QVERIFY(text.contains(QStringLiteral("draws the plot")));
#ifndef Q_OS_WIN
        QVERIFY(!strongShown);                    // (only Windows lets a program choose its card)
#endif
        // the dialog with a laptop that got the weak card: it says so
        Facts f;
        f.cpu = QStringLiteral("test");
        f.threads = 8;
        f.adapters = {{QStringLiteral("Intel(R) UHD Graphics"), 0.125, false},
                      {QStringLiteral("NVIDIA GeForce RTX 3050 Laptop GPU"), 4.0, false}};
        f.gl.ok = true;
        f.gl.major = 4;
        f.gl.minor = 6;
        f.gl.vendor = QStringLiteral("Intel");
        f.gl.renderer = QStringLiteral("Intel(R) UHD Graphics");
        help::ComputerDialog dlg(f, QStringLiteral("The graphics card draws the plot."));
        QVERIFY(dlg.text().contains(QStringLiteral("also has <b>NVIDIA GeForce RTX 3050 Laptop GPU</b>")));
        dlg.checkAgain = [] {
            Facts g;
            g.cpu = QStringLiteral("again");
            g.date = QStringLiteral("now");
            return g;
        };
        Facts seen;
        connect(&dlg, &help::ComputerDialog::factsChanged, this, [&seen](const Facts &g) { seen = g; });
        for (QPushButton *b : dlg.findChildren<QPushButton *>())
            if (b->text() == QLatin1String("Check again"))
                b->click();
        QCOMPARE(seen.cpu, QStringLiteral("again"));
        QVERIFY(dlg.text().contains(QStringLiteral("again")));
    }

    void noComparisonAtTheStart() {
        // the 1.x comparison kept every core busy for seconds after the start: now only when asked
        const QByteArray before = qgetenv("FLOWY_NO_1X_COMPARE");
        qunsetenv("FLOWY_NO_1X_COMPARE");
        qunsetenv("FLOWY_COMPARE_AT_START");
        MainWindow w(QStringLiteral("light"));
        QTest::qWait(600);                        // (the status bar's refresh ran)
        QVERIFY2(w.infoText().contains(QStringLiteral("not compared yet")), qPrintable(w.infoText()));
        if (!before.isEmpty())
            qputenv("FLOWY_NO_1X_COMPARE", before);
    }
};

QTEST_MAIN(TestStartup)
#include "test_startup.moc"
