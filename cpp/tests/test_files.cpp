// test_files.cpp — V2-15: the scene as a file (New / Open / Save / Save as / recent / presets, the "unsaved
// changes" question, the assignment's verification case 5), the recovery of a scene left by a crash, the log and
// its crash files, an exception in a slot, the scene check's list of issues.
#include "app/errors.h"
#include "app/recent_files.h"
#include "app/recovery.h"
#include "app_settings.h"
#include "chrome/window_chrome.h"
#include "dev/compare_1x.h"
#include "model/scene_file.h"
#include "model/scene_model.h"
#include "plot/plot_widget.h"
#include "theme/theme.h"
#include "window/issues_popup.h"
#include "window/main_window.h"
#include "window/panels.h"

#include <QCheckBox>
#include <QMessageBox>
#include <QPushButton>
#include <QDir>
#include <QFile>
#include <QSettings>
#include <QSignalSpy>
#include <QTemporaryDir>
#include <QtTest>

#include <cstdio>
#include <stdexcept>

using namespace flowy;
using physics::Element;
using physics::ElementType;
using physics::Scene;

namespace {
QString preset(const QString &relative) {
    return QString::fromUtf8(dev::repoDir().c_str()) + QStringLiteral("/presets/") + relative;
}
QString readAll(const QString &path) {
    QFile f(path);
    return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString();
}
void clearData() {
    QDir(recovery::folder()).removeRecursively();
    QSettings s(QStringLiteral("IZTECH"), settingsName());
    s.clear();
}
}  // namespace

class TestFiles : public QObject {
    Q_OBJECT
private slots:
    void initTestCase() {
        QVERIFY(settingsName() == QLatin1String("Flowy 2 (tests)"));   // (never his settings or files)
        clearData();
    }
    void cleanupTestCase() { clearData(); }

    // ------------------------------------------------------------------------------------------------ save / open
    void saveAndReopenIsTheSame() {
        // the assignment's verification case 5: save → reopen → the same list and the same plot
        QTemporaryDir tmp;
        const QString path = tmp.filePath(QStringLiteral("my scene.pflow"));
        model::SceneDocument saved;
        QString savedText;
        {
            MainWindow win;
            win.resize(1200, 800);
            QVERIFY(win.loadPreset(preset(QStringLiteral("2 Bodies/02_rankine_oval.pflow"))));
            QVERIFY(win.sceneModel().isModified());
            QVERIFY(win.scenePath().isEmpty());                    // a preset: Save never overwrites it
            Element e = win.sceneModel().elements()[1];
            e.set("m", e.get("m") * 1.25);
            win.sceneModel().replace(1, e, "Edit source");
            win.settingsPanel()->setSliderValue(QStringLiteral("density"), 1.4);
            win.settingsPanel()->arrows()->setChecked(false);
            win.plot()->setView({-3.0, 3.5, -2.0, 2.2});
            QString asked;
            win.questions.savePath = [&](const QString &suggested) {
                asked = suggested;
                return path;
            };
            QVERIFY(win.saveScene());                             // (no file yet: Save as)
            QVERIFY(asked.endsWith(QStringLiteral("Rankine oval.pflow")));   // the title is the suggested name
            QVERIFY(!win.sceneModel().isModified());
            QCOMPARE(QFileInfo(win.scenePath()), QFileInfo(path));
            QVERIFY(!win.windowTitle().endsWith(QLatin1Char('*')));
            saved = win.currentDocument();
            savedText = readAll(path);
            QVERIFY(savedText.contains(QStringLiteral("\"density\": 1.4")));
            QVERIFY(savedText.contains(QStringLiteral("\"show_arrows\": false")));
            QCOMPARE(RecentFiles().paths().value(0), QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath()));
            // Save again: the same bytes
            QVERIFY(win.saveScene());
            QCOMPARE(readAll(path), savedText);
        }
        MainWindow again;
        again.resize(1200, 800);
        QVERIFY(again.openScene(path));
        QVERIFY(again.sceneModel().elements() == saved.elements);  // the same list, bit for bit
        QVERIFY(!again.sceneModel().isModified());
        QVERIFY(!again.sceneModel().canUndo());                   // a new history
        QCOMPARE(again.settingsPanel()->sliderValue(QStringLiteral("density")), 1.4);
        QVERIFY(!again.settingsPanel()->arrows()->isChecked());
        const model::SceneDocument reopened = again.currentDocument();
        QVERIFY(reopened.view == saved.view);                     // the same view
        QVERIFY(reopened.settings == saved.settings);             // the same plot settings
        QCOMPARE(reopened.title, saved.title);
        QVERIFY(again.windowTitle().contains(QStringLiteral("my scene.pflow")));
        // the file written again is the file read
        const QString copy = tmp.filePath(QStringLiteral("copy.pflow"));
        again.questions.savePath = [&](const QString &) { return copy; };
        QVERIFY(again.saveSceneAs());
        QCOMPARE(readAll(copy), savedText);
    }

    void unsavedChangesAreAskedFor() {
        QTemporaryDir tmp;
        MainWindow win;
        win.sceneModel().add(Element::make(ElementType::Uniform));
        int asked = 0;
        win.questions.saveChanges = [&] {
            ++asked;
            return QStringLiteral("cancel");
        };
        QVERIFY(!win.newScene());                                 // cancelled: nothing changes
        QCOMPARE(int(win.sceneModel().elements().size()), 1);
        win.questions.openPath = [](const QString &) { return QString(); };
        QVERIFY(!win.openScene());
        QCOMPARE(asked, 2);
        win.show();
        QVERIFY(!win.close());                                    // the window stays
        QVERIFY(win.isVisible());
        win.questions.saveChanges = [] { return QStringLiteral("discard"); };
        QVERIFY(win.newScene());
        QVERIFY(win.sceneModel().elements().empty() && !win.sceneModel().isModified());
        QVERIFY(!win.sceneModel().canUndo());
        // "Save" in the question: saved first, then the new scene
        win.sceneModel().add(Element::make(ElementType::Vortex));
        const QString path = tmp.filePath(QStringLiteral("kept.pflow"));
        win.questions.saveChanges = [] { return QStringLiteral("save"); };
        win.questions.savePath = [&](const QString &) { return path; };
        QVERIFY(win.newScene());
        QVERIFY(QFile::exists(path));
        QCOMPARE(int(model::loadScene(path.toStdString()).elements.size()), 1);
        // a preset is not asked about (one undoable step) …
        asked = 0;
        win.questions.saveChanges = [&] {
            ++asked;
            return QStringLiteral("cancel");
        };
        win.sceneModel().add(Element::make(ElementType::Source));
        QVERIFY(win.loadPreset(preset(QStringLiteral("2 Bodies/01_rankine_half_body.pflow"))));
        QCOMPARE(asked, 0);
        win.undo();
        QCOMPARE(int(win.sceneModel().elements().size()), 1);     // … Undo brings the scene back
        QVERIFY(win.close() == false);
        win.questions.saveChanges = [] { return QStringLiteral("discard"); };
        QVERIFY(win.close());
    }

    void openProblems() {
        QTemporaryDir tmp;
        MainWindow win;
        QString told;
        bool warning = false;
        win.questions.notify = [&](bool w, const QString &, const QString &text) {
            warning = w;
            told = text;
        };
        // a broken file: a warning, nothing changes
        const QString bad = tmp.filePath(QStringLiteral("bad.pflow"));
        QFile f(bad);
        QVERIFY(f.open(QIODevice::WriteOnly));
        f.write("{ not json");
        f.close();
        QVERIFY(!win.openScene(bad));
        QVERIFY(warning && !told.isEmpty());
        // a recent file that is gone: removed from the list
        RecentFiles recent;
        const QString gone = tmp.filePath(QStringLiteral("gone.pflow"));
        recent.add(gone);
        QVERIFY(recent.paths().contains(QDir::toNativeSeparators(QFileInfo(gone).absoluteFilePath())));
        QVERIFY(!win.openScene(gone));
        QVERIFY(!recent.paths().contains(QDir::toNativeSeparators(QFileInfo(gone).absoluteFilePath())));
    }

    void recentFilesList() {
        QTemporaryDir tmp;
        RecentFiles r(3);
        r.clear();
        for (const char *n : {"a", "b", "c", "d"})
            r.add(tmp.filePath(QString::fromLatin1(n) + QStringLiteral(".pflow")));
        QCOMPARE(r.paths().size(), 3);                            // the newest 3
        QVERIFY(r.paths().first().endsWith(QStringLiteral("d.pflow")));
        r.add(tmp.filePath(QStringLiteral("b.pflow")));            // again: to the top, once
        QVERIFY(r.paths().first().endsWith(QStringLiteral("b.pflow")));
        QCOMPARE(r.paths().size(), 3);
        QCOMPARE(QFileInfo(r.lastFolder()), QFileInfo(tmp.path()));
        r.remove(tmp.filePath(QStringLiteral("b.pflow")));
        QCOMPARE(r.paths().size(), 2);
        r.clear();
        QVERIFY(r.paths().isEmpty());
    }

    // ------------------------------------------------------------------------------------------------ recovery
    void aCrashedScenesComesBack() {
        clearData();
        Scene lost;
        QString lostPath;
        {
            MainWindow crashed;
            crashed.resize(1200, 800);
            QVERIFY(crashed.loadPreset(preset(QStringLiteral("2 Bodies/03_cylinder_above_ground.pflow"))));
            crashed.sceneModel().add(Element::make(ElementType::Vortex));
            recovery::SessionRecovery *r = crashed.sessionRecovery();
            QVERIFY(r->timer()->isActive());                       // a copy a few seconds after the change
            r->saveNow();
            QVERIFY(r->saved() && QFile::exists(r->scenePath()));
            lost = crashed.sceneModel().elements();
            lostPath = r->scenePath();
            // undone back to the saved (empty) state: the copy goes; changed again: it comes back
            while (crashed.sceneModel().canUndo())
                crashed.undo();
            QVERIFY(!QFile::exists(lostPath));
            while (crashed.sceneModel().canRedo())
                crashed.redo();
            r->saveNow();
            QVERIFY(QFile::exists(lostPath));
            r->abandon();                                         // as if the program died here
        }
        QVERIFY(QFile::exists(lostPath));                         // (a crash leaves the copy)
        // a window of another program still running is never offered
        {
            MainWindow win;
            win.resize(1200, 800);
            int asked = 0;
            win.questions.restore = [&](const recovery::RecoveredScene &found) {
                ++asked;
                if (found.title != QLatin1String("Cylinder above the ground"))
                    return QStringLiteral("discard");
                return QStringLiteral("later");
            };
            QVERIFY(!win.offerRecovery());                        // "Not now": kept for the next start
            QCOMPARE(asked, 1);
            QVERIFY(QFile::exists(lostPath));
            win.questions.restore = [](const recovery::RecoveredScene &) { return QStringLiteral("restore"); };
            QVERIFY(win.offerRecovery());
            QVERIFY(win.sceneModel().elements() == lost);         // the scene as it was
            QVERIFY(win.sceneModel().isModified());               // not saved yet
            QCOMPARE(QString::fromStdString(win.sceneModel().undoText()), QStringLiteral("Restore unsaved scene"));
            QVERIFY(!QFile::exists(lostPath));                    // the old copy is gone …
            QVERIFY(QFile::exists(win.sessionRecovery()->scenePath()));   // … this session keeps its own
            QVERIFY(win.windowTitle().contains(QStringLiteral("Cylinder above the ground")));
            win.questions.restore = [&](const recovery::RecoveredScene &) {
                ++asked;
                return QStringLiteral("restore");
            };
            QVERIFY(!win.offerRecovery());                        // nothing left (its own copy is not offered)
            QCOMPARE(asked, 1);
            win.questions.saveChanges = [] { return QStringLiteral("discard"); };
            win.show();
            QVERIFY(win.close());
            QVERIFY(!QFile::exists(win.sessionRecovery()->scenePath()));   // closed normally: no copy
        }
        // "Discard" removes a copy
        {
            MainWindow crashed;
            crashed.sceneModel().add(Element::make(ElementType::Source));
            crashed.sessionRecovery()->saveNow();
            lostPath = crashed.sessionRecovery()->scenePath();
            crashed.sessionRecovery()->abandon();
        }
        MainWindow win;
        win.questions.restore = [](const recovery::RecoveredScene &) { return QStringLiteral("discard"); };
        QVERIFY(!win.offerRecovery());
        QVERIFY(!QFile::exists(lostPath));
        QVERIFY(recovery::findRecoverable().empty());
    }

    // ------------------------------------------------------------------------------------------------ the log
    void logAndCrashFiles() {
        QTemporaryDir tmp;
        const QString path = errors::setupLogging(tmp.path());
        QVERIFY(QFile::exists(path));
        errors::info(QStringLiteral("hello from the test"));
        QVERIFY(readAll(path).contains(QStringLiteral("hello from the test")));
        QVERIFY(readAll(path).contains(QStringLiteral("start: Flowy")));
        // this program's crash file is there while it runs
        const QString own = tmp.filePath(QStringLiteral("crash-%1.txt").arg(QCoreApplication::applicationPid()));
        QVERIFY(QFile::exists(own));
        QVERIFY(!errors::endedAbnormally());
        // a crash file of a program that is gone (no lock): read into the log at the next start, then removed
        {
            QFile c(tmp.filePath(QStringLiteral("crash-424242.txt")));
            QVERIFY(c.open(QIODevice::WriteOnly));
            c.write("Hard crash: exception 0xC0000005 at\n  Flowy.exe+0x1234\n");
        }
        {
            QFile c(tmp.filePath(QStringLiteral("crash-434343.txt")));   // empty: closed from outside
            QVERIFY(c.open(QIODevice::WriteOnly));
        }
        errors::setupLogging(tmp.path());
        QVERIFY(errors::previousCrash().contains(QStringLiteral("0xC0000005")));
        QVERIFY(errors::endedAbnormally());
        QVERIFY(!QFile::exists(tmp.filePath(QStringLiteral("crash-424242.txt"))));
        QVERIFY(!QFile::exists(tmp.filePath(QStringLiteral("crash-434343.txt"))));
        QVERIFY(readAll(path).contains(QStringLiteral("the previous session ended in a crash")));
        QVERIFY(readAll(path).contains(QStringLiteral("did not end normally")));
        QVERIFY(QFile::exists(own));                              // (its own is kept: it is still running)
        // a normal end removes it
        errors::shutdownLogging();
        QVERIFY(!QFile::exists(own));
        QVERIFY(readAll(path).trimmed().endsWith(QStringLiteral("end")));
        // a crash file of a program that is still running (its lock held) is left alone
        {
            QLockFile alive(tmp.filePath(QStringLiteral("crash-1.lock")));
            QVERIFY(alive.tryLock(0));
            QFile c(tmp.filePath(QStringLiteral("crash-1.txt")));
            QVERIFY(c.open(QIODevice::WriteOnly));
            c.write("still running");
            c.close();
            errors::setupLogging(tmp.path());
            QVERIFY(QFile::exists(tmp.filePath(QStringLiteral("crash-1.txt"))));
            QVERIFY(errors::previousCrash().isEmpty());
            errors::shutdownLogging();
        }
        // the log never grows past 3 × 1 MB
        const QString big(2000, QLatin1Char('x'));
        errors::setupLogging(tmp.path());
        for (int i = 0; i < 1100; ++i)
            errors::info(big);
        QVERIFY(QFileInfo(path).size() <= 1'000'000);
        QVERIFY(QFile::exists(path + QStringLiteral(".1")));
        QVERIFY(QFile::exists(path + QStringLiteral(".2")));
        QVERIFY(!QFile::exists(path + QStringLiteral(".3")));
        errors::shutdownLogging();
    }

    void anExceptionInASlotIsReported() {
        // Application::notify: logged, one window per distinct error, the program goes on
        QTemporaryDir tmp;
        const QString path = errors::setupLogging(tmp.path());
        errors::Reporter &r = errors::Reporter::instance();
        r.dialogs = false;
        const int before = r.reported();
        for (int i = 0; i < 3; ++i)
            QTimer::singleShot(0, this, [] { throw std::runtime_error("broken on purpose"); });
        QTest::qWait(50);
        QCOMPARE(r.reported(), before + 1);                       // three times, one error
        QVERIFY(readAll(path).contains(QStringLiteral("broken on purpose")));
        QVERIFY(readAll(path).contains(QStringLiteral("the same error again (2 times)")));
        // with windows: one window, the second error waits for it
        r.dialogs = true;
        QTimer::singleShot(0, this, [] { throw std::logic_error("first"); });
        QTimer::singleShot(0, this, [] { throw std::logic_error("second"); });
        QTRY_VERIFY(r.dialog() != nullptr);
        QVERIFY(r.dialog()->details().contains(QStringLiteral("first")));
        r.dialog()->accept();
        QTRY_VERIFY(r.dialog() != nullptr && r.dialog()->details().contains(QStringLiteral("second")));
        r.dialog()->accept();
        QTRY_VERIFY(r.dialog() == nullptr);
        r.dialogs = false;
        errors::shutdownLogging();
    }

    void messageBoxesInTheProgramsLook() {
        // (V2-15a) the program's icon instead of the system's, the main button in the plank colour, no button pictures
        WindowChrome::instance().setTheme(&Theme::light());
        QMessageBox box(QMessageBox::Warning, QStringLiteral("Unsaved changes"), QStringLiteral("Save?"),
                        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);
        box.setDefaultButton(QMessageBox::Save);
        box.show();
        QTRY_COMPARE(box.button(QMessageBox::Save)->objectName(), QStringLiteral("Primary"));
        QVERIFY(box.button(QMessageBox::Discard)->objectName() != QLatin1String("Primary"));
        QVERIFY(!box.iconPixmap().isNull());
        QCOMPARE(box.property("flowy_icon").toInt(), int(QMessageBox::Warning));
        for (QAbstractButton *b : box.buttons())
            QVERIFY(b->icon().isNull());
        // a box with one button: that one is the main button
        QMessageBox one(QMessageBox::Information, QStringLiteral("Saved"), QStringLiteral("Done."), QMessageBox::Ok);
        one.show();
        QTRY_COMPARE(one.button(QMessageBox::Ok)->objectName(), QStringLiteral("Primary"));
        box.close();
        one.close();
    }

    // ------------------------------------------------------------------------------------------------ scene check
    void issuesPopupSelects() {
        MainWindow win;
        win.resize(1200, 800);
        win.show();
        // two sector flows: an error (only one is allowed), each line about its element
        Scene s = {Element::make(ElementType::Sector), Element::make(ElementType::Sector),
                   Element::make(ElementType::Source)};
        win.sceneModel().load(s);
        const auto issues = physics::checkScene(s);
        QVERIFY(!issues.empty());
        IssuesPopup popup(issues, s, win.theme());
        QCOMPARE(popup.rows(), int(issues.size()));
        QSignalSpy picked(&popup, &IssuesPopup::select);
        int row = -1;
        for (const auto &i : issues)
            if (i.index) {
                row = *i.index;
                break;
            }
        QVERIFY(row >= 0);
        emit popup.select(row);
        QCOMPARE(picked.count(), 1);
        // from the status bar: the popup opens, a line selects its element
        win.showIssues();
        IssuesPopup *shown = win.findChild<IssuesPopup *>();
        QVERIFY(shown);
        emit shown->select(row);
        QCOMPARE(win.elementsPanel()->currentRow(), row);
        win.questions.saveChanges = [] { return QStringLiteral("discard"); };
    }
};

int main(int argc, char **argv) {
    std::fprintf(stderr, "test_files: start\n");
    std::fflush(stderr);
    qputenv("FLOWY_NO_1X_COMPARE", "1");
    if (qEnvironmentVariableIsEmpty("FLOWY_SETTINGS_NAME"))
        qputenv("FLOWY_SETTINGS_NAME", "Flowy 2 (tests)");
    errors::Application app(argc, argv);
    loadBundledFonts();
    TestFiles t;
    return QTest::qExec(&t, argc, argv);
}

#include "test_files.moc"
