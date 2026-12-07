// test_help.cpp — V2-19: Help. The settings copied once from 1.x, the user guide (chapters, the shortcut table as set
// now, search, Save as web page), the verification dialog (the checks on a thread, the tree, the explanations, the
// report written), Sign conventions, About and the Help menu.
#include "app/settings_from_1x.h"
#include "app_settings.h"
#include "help/conventions_dialog.h"
#include "help/guide_text.h"
#include "help/user_guide.h"
#include "help/verification_dialog.h"
#include "theme/theme.h"
#include "window/main_window.h"
#include "window/shortcuts.h"

#include <QAction>
#include <QFile>
#include <QLineEdit>
#include <QMessageBox>
#include <QSettings>
#include <QTemporaryDir>
#include <QTextBrowser>
#include <QTreeWidget>
#include <QtTest>

using namespace flowy;

class TestHelp : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QVERIFY(settingsName() == QLatin1String("Flowy 2 (tests)"));
        QSettings(QStringLiteral("IZTECH"), settingsName()).clear();
    }
    void cleanupTestCase() { QSettings(QStringLiteral("IZTECH"), settingsName()).clear(); }

    // ------------------------------------------------------------------------------------------------ settings
    void settingsCopiedFrom1xOnce() {
        QSettings from(QStringLiteral("IZTECH"), QStringLiteral("Flowy 2 (tests, 1.x)"));
        QSettings to(QStringLiteral("IZTECH"), QStringLiteral("Flowy 2 (tests, copy)"));
        from.clear();
        to.clear();
        from.setValue(QStringLiteral("shortcuts/file.save"), QStringLiteral("Ctrl+Alt+S"));
        from.setValue(QStringLiteral("export/figure"), QStringLiteral("{\"format\": \"svg\"}"));
        from.setValue(QStringLiteral("export/folder"), QStringLiteral("C:/figures"));
        from.setValue(QStringLiteral("recent_files"), QStringList{QStringLiteral("C:/a.pflow")});
        from.setValue(QStringLiteral("surface/rho"), 1.2);
        from.setValue(QStringLiteral("layout/state"), QByteArray("1.x's dock state"));   // (another format: kept out)
        from.setValue(QStringLiteral("gpu/particles_max"), 9000);
        to.setValue(QStringLiteral("surface/rho"), 1.0);                                 // (2.0 has one: kept)
        const QStringList copied = settings::copyFrom1x(from, to);
        QCOMPARE(to.value(QStringLiteral("shortcuts/file.save")).toString(), QStringLiteral("Ctrl+Alt+S"));
        QCOMPARE(to.value(QStringLiteral("export/figure")).toString(), QStringLiteral("{\"format\": \"svg\"}"));
        QCOMPARE(to.value(QStringLiteral("export/folder")).toString(), QStringLiteral("C:/figures"));
        QCOMPARE(to.value(QStringLiteral("recent_files")).toStringList(), QStringList{QStringLiteral("C:/a.pflow")});
        QCOMPARE(to.value(QStringLiteral("surface/rho")).toDouble(), 1.0);
        QVERIFY(!to.contains(QStringLiteral("layout/state")) && !to.contains(QStringLiteral("gpu/particles_max")));
        QCOMPARE(copied.size(), 4);
        // the tests never read his 1.x (their own settings name)
        QVERIFY(settings::copyFrom1xOnce().isEmpty());
        from.clear();
        to.clear();
    }

    // ------------------------------------------------------------------------------------------------ user guide
    void guideChapters() {
        QCOMPARE(help::chapters().size(), size_t(14));
        Shortcuts sc;
        QAction save, fit;
        save.setShortcut(QKeySequence(QStringLiteral("Ctrl+S")));
        fit.setShortcut(QKeySequence(QStringLiteral("F")));
        sc.add(QStringLiteral("file.save"), &save, QStringLiteral("Save"), QStringLiteral("File"));
        sc.add(QStringLiteral("view.fit"), &fit, QStringLiteral("Fit view"), QStringLiteral("View"));
        for (const help::Chapter &c : help::chapters()) {
            const QString html = help::chapterHtml(QLatin1String(c.key), &sc);
            QVERIFY2(html.contains(QStringLiteral("<h2>")), c.key);
            QVERIFY(!html.contains(QLatin1String("{app}")) && !html.contains(QLatin1String("{keys}")) &&
                    !html.contains(QLatin1String("{beaver}")));
            QVERIFY(!html.contains(QLatin1String("python")));   // (2.0: no Python commands in the guide)
        }
        const QString keys = help::chapterHtml(QStringLiteral("keys"), &sc);
        QVERIFY(keys.contains(QStringLiteral("<th colspan='2'>File</th>")) && keys.contains(QStringLiteral("Ctrl+S")));
        sc.setKeys(QStringLiteral("file.save"), {QStringLiteral("Ctrl+Alt+S")}, false);   // the table as set NOW
        QVERIFY(help::chapterHtml(QStringLiteral("keys"), &sc).contains(QStringLiteral("Ctrl+Alt+S")));
    }

    void guideWindow() {
        MainWindow w(QStringLiteral("light"));
        w.resize(1400, 860);
        w.show();
        QVERIFY(QTest::qWaitForWindowExposed(&w));
        QTest::keyClick(&w, Qt::Key_F1);           // F1 anywhere in the window
        help::UserGuideDialog *g = w.userGuide();
        QVERIFY(g && g->isVisible() && !g->isModal());
        QCOMPARE(g->currentKey(), QStringLiteral("start"));
        QVERIFY(g->text()->toPlainText().contains(QStringLiteral("Getting started")));
        // search: Enter = the next match, into the following chapters
        g->findField()->setText(QStringLiteral("Kutta"));
        g->findNext();
        QCOMPARE(g->currentKey(), QStringLiteral("bodies"));
        g->findField()->setText(QStringLiteral("no such words here"));
        g->findNext();
        QVERIFY(g->note().contains(QStringLiteral("is not in the guide")));
        // the shortcut table of the window's own shortcuts
        w.showUserGuide(QStringLiteral("keys"));
        QVERIFY(g->text()->toPlainText().contains(QStringLiteral("Ctrl+O")));
        // the whole guide as one web page
        QTemporaryDir dir;
        QString opened;
        g->openUrl = [&opened](const QString &p) { opened = p; };
        const QString path = g->saveWebPage(dir.filePath(QStringLiteral("guide.html")));
        QCOMPARE(opened, path);
        QFile f(path);
        QVERIFY(f.open(QIODevice::ReadOnly));
        const QString page = QString::fromUtf8(f.readAll());
        for (const help::Chapter &c : help::chapters())
            QVERIFY(page.contains(QString::fromUtf8(c.title).toHtmlEscaped()));
        // a theme change reaches it
        w.applyTheme(Theme::dark());
        QVERIFY(g->styleSheet().contains(Theme::dark().value(QStringLiteral("panel_bg"))));
        g->close();
    }

    // ------------------------------------------------------------------------------------------------ verification
    void verificationDialog() {
        help::VerificationDialog dlg(Theme::light());
        dlg.setFiguresWanted(false);              // (the figures: the report's test, test_verify / --verify)
        QString opened;
        dlg.openPath = [&opened](const QString &p) { opened = p; };
        bool ok = false, finished = false;
        connect(&dlg, &help::VerificationDialog::finished, this, [&](bool good) {
            finished = true;
            ok = good;
        });
        dlg.show();
        dlg.start();
        QVERIFY(dlg.running());
        QVERIFY(QTest::qWaitFor([&] { return finished; }, 120000));
        QVERIFY(ok);
        QVERIFY2(dlg.resultText().contains(QStringLiteral("108 of 108 checks OK")), qPrintable(dlg.resultText()));
        QVERIFY(QFile::exists(dlg.folder() + QStringLiteral("/verification.html")));
        QTreeWidget *tree = dlg.tree();
        QCOMPARE(tree->topLevelItemCount(), 3);
        QCOMPARE(tree->topLevelItem(0)->text(4), QStringLiteral("34 / 34"));
        QCOMPARE(tree->topLevelItem(1)->childCount(), 10);    // the 10 assignment scenes
        // a section, a scene, a check: what it shows on the right
        tree->setCurrentItem(tree->topLevelItem(0));
        QVERIFY(dlg.detailHtml().contains(QStringLiteral("34 of 34 checks OK")));
        QTreeWidgetItem *scene = tree->topLevelItem(1)->child(7);
        tree->setCurrentItem(scene);
        QVERIFY(dlg.detailHtml().contains(QStringLiteral("08_lifting_cylinder.pflow")));
        tree->setCurrentItem(scene->child(0));
        const QString how = dlg.detailHtml();
        QVERIFY(how.contains(QStringLiteral("Theory:")) && how.contains(QStringLiteral("Tolerance:")) &&
                how.contains(QStringLiteral("Result:")));
        // a run stopped by closing: no result
        dlg.start();
        dlg.close();
        QVERIFY(!dlg.running());
        QVERIFY(dlg.resultText().contains(QStringLiteral("Stopped")));
    }

    // ------------------------------------------------------------------------------------------------ the rest
    void conventionsAndAbout() {
        MainWindow w(QStringLiteral("dark"));
        w.resize(1400, 860);
        w.show();
        QStringList shown;
        int figures = 0;
        w.questions.modal = [&](QDialog &d) {
            shown << d.windowTitle();
            figures += int(d.findChildren<help::ConventionFigure *>().size());
            if (auto *box = qobject_cast<QMessageBox *>(&d))
                shown << box->text();
        };
        w.showConventions();
        w.showAbout();
        QCOMPARE(shown.value(0), QStringLiteral("Sign conventions"));
        QCOMPARE(figures, 6);                     // one figure per element
        QCOMPARE(shown.value(1), QStringLiteral("About Flowy"));
        QVERIFY(shown.value(2).contains(QString::fromUtf8(app_info::APP_VERSION)));
        // each card's figure draws something on its paper
        help::ConventionFigure fig(QStringLiteral("vortex"), Theme::light());
        const QImage img = fig.grab().toImage();
        const QColor paper = Theme::light().color(QStringLiteral("plot_bg"));
        int ink = 0;
        for (int y = 4; y < img.height() - 4; ++y)
            for (int x = 4; x < img.width() - 4; ++x)
                ink += img.pixelColor(x, y) != paper ? 1 : 0;
        QVERIFY(ink > 200);
        // the Help menu: everything of V2-19 is enabled
        for (const QString &text : {QStringLiteral("User guide"), QStringLiteral("Sign conventions"),
                                    QStringLiteral("Run verification…"), QStringLiteral("About")}) {
            bool found = false;
            for (QAction *a : w.findChildren<QAction *>())
                if (a->text() == text)
                    found = a->isEnabled();
            QVERIFY2(found, qPrintable(text));
        }
    }
};

QTEST_MAIN(TestHelp)
#include "test_help.moc"
