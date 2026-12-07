// main_files.cpp — part of MainWindow: the scene as a file (V2-15; 1.x app/window/files.py). File → New / Open /
// Open recent / Save / Save as, presets, a .pflow file dropped on the window, the "unsaved changes" question, the
// recovery of a scene left by a crash, and the scene check's list of issues. The questions (dialogs) are
// MainWindow::questions, so the tests can answer them.
#include "app/errors.h"
#include "app_info.h"
#include "dev/compare_1x.h"
#include "model/scene_file.h"
#include "model/scene_model.h"
#include "plot/view.h"
#include "theme/theme.h"
#include "window/issues_popup.h"
#include "window/main_window.h"

#include "beaver/beaver.h"
#include "window/panels.h"

#include <QCheckBox>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFileInfo>
#include <QMenu>
#include <QMimeData>
#include <QRegularExpression>
#include <QTimer>
#include <QToolButton>
#include <QUrl>

#include <filesystem>

namespace flowy {

QString safeFileName(const QString &text, const QString &fallback) {
    // without the characters Windows does not allow in file names
    QString s = QString(text).replace(QRegularExpression(QStringLiteral("[\\\\/:*?\"<>|]+")), QStringLiteral(" "))
                    .trimmed();
    return s.isEmpty() ? fallback : s;
}

namespace {
std::filesystem::path fsPath(const QString &path) { return std::filesystem::path(path.toStdU16String()); }

QString presetsFolder() {
    return QFileInfo(QString::fromUtf8(dev::repoDir().c_str()) + QStringLiteral("/presets")).canonicalFilePath();
}

bool isPreset(const QString &path) {
    const QString presets = presetsFolder();
    const QString canonical = QFileInfo(path).canonicalFilePath();
    return !presets.isEmpty() && canonical.startsWith(presets + QLatin1Char('/'));
}
}  // namespace

// ------------------------------------------------------------------------------------------------ the document
model::SceneDocument MainWindow::currentDocument() const {
    // as 1.x saves it: the elements, the title, the view as it is now and every plot setting (1.x's order); what
    // 2.0 does not show yet (grid quality, Cp reference) comes from the scene as it was opened
    model::SceneDocument doc;
    doc.elements = model_->elements();
    doc.title = sceneDoc_->title.empty() ? "untitled" : sceneDoc_->title;
    const plot::Rect v = plot()->view();
    doc.view = model::View{v.x0, v.x1, v.y0, v.y1};
    auto saved = [this](const std::string &key) -> std::optional<model::SettingValue> {
        for (const auto &[k, value] : sceneDoc_->settings)
            if (k == key)
                return value;
        return std::nullopt;
    };
    for (const model::SettingSpec &spec : model::settingSpecs()) {
        const std::string key = spec.key;
        model::SettingValue value;
        if (key == "show_arrows") {
            value.isBool = true;
            value.b = settings_->arrows()->isChecked();
        } else if (key == "field_quality") {
            value.x = saved(key) ? saved(key)->x : 2.0;
        } else if (key == "cp_reference") {
            const std::optional<double> custom = settings_->cpReference();
            if (!custom)
                continue;                         // (none = V∞ of the uniform flow: not written, as 1.x)
            value.x = *custom;
        } else {
            value.x = settings_->sliderValue(QString::fromStdString(key));
        }
        doc.settings.emplace_back(key, value);
    }
    return doc;
}

void MainWindow::applyDocument(const model::SceneDocument &doc, bool settings) {
    if (settings)
        applySceneSettings(doc);
    if (doc.view)
        plot()->setView({doc.view->x0, doc.view->x1, doc.view->y0, doc.view->y1});
    else
        plot()->fitView();
}

// ------------------------------------------------------------------------------------------------ File menu
bool MainWindow::maybeSave() {
    // before the scene is replaced or the window closes: offer to save unsaved changes (false = cancelled / failed)
    if (!model_->isModified())
        return true;
    const QString answer = questions.saveChanges();
    if (answer == QLatin1String("save"))
        return saveScene();
    return answer == QLatin1String("discard");
}

bool MainWindow::newScene() {
    if (!maybeSave())
        return false;
    plot()->cancelDrag();
    auto doc = std::make_shared<model::SceneDocument>();
    doc->title = "untitled";
    doc->settings = sceneDoc_->settings;          // (the plot settings stay, as in 1.x)
    sceneDoc_ = doc;
    sceneDocPath_.clear();
    model_->reset({});
    plot()->setView(plot::initialRange());
    updateTitles();
    flash(QStringLiteral("New scene — add elements from the toolbar or choose a preset."));
    return true;
}

bool MainWindow::openScene(const QString &pathIn) {
    QString path = pathIn;
    if (!path.isEmpty() && isPreset(path))
        return loadPreset(path);                  // (a preset: a new, unsaved scene — Save never overwrites it)
    if (!maybeSave())
        return false;
    if (path.isEmpty()) {
        const QString start = !sceneDocPath_.isEmpty() ? QFileInfo(sceneDocPath_).absolutePath() : recent_.lastFolder();
        path = questions.openPath(start);
        if (path.isEmpty())
            return false;
        if (isPreset(path))
            return loadPreset(path);
    }
    std::shared_ptr<model::SceneDocument> doc;
    try {
        doc = std::make_shared<model::SceneDocument>(model::loadScene(fsPath(path)));
    } catch (const model::SceneFileError &e) {
        errors::warning(QStringLiteral("cannot open %1: %2").arg(path, QString::fromUtf8(e.what())));
        questions.notify(true, QStringLiteral("Cannot open the file"), QString::fromUtf8(e.what()));
        if (!QFileInfo::exists(path))
            recent_.remove(path);
        return false;
    }
    if (doc->title.empty())
        doc->title = QFileInfo(path).completeBaseName().toStdString();
    plot()->cancelDrag();
    sceneDoc_ = doc;
    sceneDocPath_ = QFileInfo(path).absoluteFilePath();
    model_->reset(doc->elements);                 // (a new history; nothing selected)
    applyDocument(*doc, true);
    recent_.add(path);
    updateTitles();
    flash(QStringLiteral("Opened %1  —  %2 elements").arg(QFileInfo(path).fileName()).arg(doc->elements.size()));
    errors::info(QStringLiteral("opened %1 (%2 elements)").arg(path).arg(doc->elements.size()));
    if (!doc->warnings.empty()) {
        QStringList lines;
        for (const std::string &w : doc->warnings)
            lines << QString::fromStdString(w);
        questions.notify(false, QStringLiteral("File opened with small problems"),
                         QStringLiteral("The file was opened, but:\n\n• ") + lines.join(QStringLiteral("\n• ")));
    }
    return true;
}

bool MainWindow::loadPreset(const QString &path) {
    // Presets: the preset becomes a new, unsaved scene (one undoable step); the plot settings stay (1.x)
    std::shared_ptr<model::SceneDocument> doc;
    try {
        doc = std::make_shared<model::SceneDocument>(model::loadScene(fsPath(path)));
    } catch (const model::SceneFileError &e) {
        questions.notify(true, QStringLiteral("Cannot load the preset"), QString::fromUtf8(e.what()));
        return false;
    }
    if (doc->title.empty())
        doc->title = QFileInfo(path).completeBaseName().toStdString();
    plot()->cancelDrag();
    sceneDoc_ = doc;
    sceneDocPath_.clear();
    model_->load(doc->elements, "Load “" + doc->title + "”");
    applyDocument(*doc, false);
    updateTitles();
    flashDone();
    tellBeaver(QStringLiteral("preset"));
    return true;
}

bool MainWindow::saveScene() {
    if (sceneDocPath_.isEmpty())
        return saveSceneAs();
    return writeScene(sceneDocPath_);
}

bool MainWindow::saveSceneAs() {
    const QString title = QString::fromStdString(sceneDoc_->title);
    const QString base = safeFileName(title == QLatin1String("untitled") ? QStringLiteral("scene") : title,
                                      QStringLiteral("scene"));
    const QString start = !sceneDocPath_.isEmpty() ? QFileInfo(sceneDocPath_).absolutePath() : recent_.lastFolder();
    QString path = questions.savePath(QDir(start).filePath(base + QLatin1String(model::EXTENSION)));
    if (path.isEmpty())
        return false;
    if (QFileInfo(path).suffix().isEmpty())
        path += QLatin1String(model::EXTENSION);
    if (sceneDoc_->title.empty() || sceneDoc_->title == "untitled")
        sceneDoc_->title = QFileInfo(path).completeBaseName().toStdString();
    return writeScene(path);
}

bool MainWindow::writeScene(const QString &path) {
    try {
        model::saveScene(fsPath(path), currentDocument());
    } catch (const model::SceneFileError &e) {
        errors::warning(QStringLiteral("cannot save %1: %2").arg(path, QString::fromUtf8(e.what())));
        questions.notify(true, QStringLiteral("Cannot save the file"), QString::fromUtf8(e.what()));
        return false;
    }
    sceneDocPath_ = QFileInfo(path).absoluteFilePath();
    model_->markClean();
    recovery_->changed();                         // (nothing unsaved: the copy goes)
    recent_.add(path);
    updateTitles();
    flash(QStringLiteral("Saved %1").arg(QFileInfo(path).fileName()));
    errors::info(QStringLiteral("saved %1").arg(path));
    if (beaver_)
        beaver_->onSaved();
    return true;
}

void MainWindow::rebuildRecentMenu() {
    QMenu *m = recentMenu_;
    m->clear();
    const QStringList paths = recent_.paths();
    if (paths.isEmpty()) {
        m->addAction(QStringLiteral("(no recent files)"))->setEnabled(false);
        return;
    }
    int i = 1;
    for (const QString &path : paths) {
        const QFileInfo f(path);
        const QString folder = f.absoluteDir().dirName().isEmpty() ? f.absolutePath() : f.absoluteDir().dirName();
        const QString text = i < 10 ? QStringLiteral("&%1  %2").arg(i).arg(f.fileName()) : f.fileName();
        QAction *a = m->addAction(text + QStringLiteral("      — ") + folder);
        a->setToolTip(QDir::toNativeSeparators(path));
        a->setStatusTip(QDir::toNativeSeparators(path));
        connect(a, &QAction::triggered, this, [this, path] { openScene(path); });
        ++i;
    }
    m->addSeparator();
    connect(m->addAction(QStringLiteral("Clear this list")), &QAction::triggered, this, [this] { recent_.clear(); });
}

// ------------------------------------------------------------------------------------------------ after a crash
bool MainWindow::offerRecovery() {
    // at start: a scene left unsaved by a session that did not end normally → "Restore it?". It comes back as an
    // unsaved change (Undo returns to the start scene), with its file name if it had one
    std::vector<recovery::RecoveredScene> found = recovery::findRecoverable(QString(), recovery_->stem());
    if (found.empty()) {
        if (errors::endedAbnormally())
            flash(QStringLiteral("The program closed unexpectedly last time — details: Help → Open log folder."), 10000);
        return false;
    }
    recovery::RecoveredScene newest = found.front();
    for (size_t i = 1; i < found.size(); ++i)
        found[i].release();                       // (several crashed sessions: offered next time)
    const QString answer = questions.restore(newest);
    if (answer == QLatin1String("later")) {
        newest.release();
        return false;
    }
    if (answer != QLatin1String("restore")) {
        newest.discard();
        errors::info(QStringLiteral("recovered scene discarded: %1").arg(newest.scenePath));
        return false;
    }
    model::SceneDocument doc;
    try {
        doc = newest.document();
    } catch (const model::SceneFileError &e) {
        questions.notify(true, QStringLiteral("Cannot restore the scene"), QString::fromUtf8(e.what()));
        newest.release();
        return false;
    }
    plot()->cancelDrag();
    auto kept = std::make_shared<model::SceneDocument>(doc);
    kept->title = newest.title.toStdString();
    sceneDoc_ = kept;
    const QString original = newest.original;
    sceneDocPath_ = !original.isEmpty() && QFileInfo(QFileInfo(original).absolutePath()).isDir() ? original : QString();
    model_->load(doc.elements, "Restore unsaved scene");
    applyDocument(doc, true);
    newest.discard();
    recovery_->saveNow();                          // this session's copy from now on
    updateTitles();
    errors::info(QStringLiteral("recovered scene restored (%1, %2 elements)").arg(newest.title).arg(doc.elements.size()));
    flash(QStringLiteral("Restored “%1” — not saved yet (Ctrl+S). Undo goes back to the start scene.").arg(newest.title),
          10000);
    return true;
}

// ------------------------------------------------------------------------------------------------ scene check
void MainWindow::showIssues() {
    const physics::Scene &els = model_->elements();
    auto *popup = new IssuesPopup(physics::checkScene(els), els, *theme_, this);
    connect(popup, &IssuesPopup::select, this, &MainWindow::selectElement);
    popup->showAbove(issue_);
}

// ------------------------------------------------------------------------------------------------ a dropped file
QString MainWindow::droppedScene(const QMimeData *mime) {
    if (!mime || !mime->hasUrls())
        return {};
    for (const QUrl &url : mime->urls()) {
        const QString path = url.toLocalFile();
        if (path.endsWith(QLatin1String(model::EXTENSION), Qt::CaseInsensitive) ||
            path.endsWith(QLatin1String(".json"), Qt::CaseInsensitive))
            return path;
    }
    return {};
}

void MainWindow::dragEnterEvent(QDragEnterEvent *e) {
    if (!droppedScene(e->mimeData()).isEmpty())
        e->acceptProposedAction();
}

void MainWindow::dropEvent(QDropEvent *e) {
    const QString path = droppedScene(e->mimeData());
    if (path.isEmpty())
        return;
    e->acceptProposedAction();
    QTimer::singleShot(0, this, [this, path] { openScene(path); });   // (not inside the drop handler)
}

}  // namespace flowy
