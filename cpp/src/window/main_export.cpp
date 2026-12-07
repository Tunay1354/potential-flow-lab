// main_export.cpp — MainWindow's File → Export figure…, Export animation (GIF / MP4)…, Export data (CSV)… and the
// Surface pressure panel's Export CSV… (1.x app/window/exporting.py). The options chosen last time and the folder are
// remembered (QSettings "export/figure|animation|data" as JSON, "export/folder").

#include "window/main_window.h"

#include "app_settings.h"
#include "export/data_tables.h"
#include "export/figure.h"
#include "plot/pulse_lines.h"
#include "window/export_dialogs.h"

#include <QApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProgressDialog>
#include <QSettings>

#include <memory>

namespace flowy {

namespace {

QJsonObject savedOptions(const char *kind) {
    const QString raw = appSettings().value(QStringLiteral("export/") + QLatin1String(kind)).toString();
    const QJsonDocument doc = QJsonDocument::fromJson(raw.toUtf8());
    return doc.isObject() ? doc.object() : QJsonObject();
}

void saveOptions(const char *kind, const QJsonObject &options, const QString &path) {
    QSettings s = appSettings();
    s.setValue(QStringLiteral("export/") + QLatin1String(kind),
               QString::fromUtf8(QJsonDocument(options).toJson(QJsonDocument::Compact)));
    s.setValue(QStringLiteral("export/folder"), QFileInfo(path).absolutePath());
}

QString fileNames(const QStringList &paths) {
    QStringList names;
    for (const QString &p : paths)
        names << QFileInfo(p).fileName();
    return names.join(QStringLiteral(", "));
}

}  // namespace

QString MainWindow::exportSuggestion(const QString &extension) const {
    // the last export folder + the scene's file name (or title)
    QString folder = appSettings().value(QStringLiteral("export/folder")).toString();
    if (folder.isEmpty())
        folder = recent_.lastFolder();
    const QString base = !sceneDocPath_.isEmpty() ? QFileInfo(sceneDocPath_).completeBaseName()
                                                  : QString::fromStdString(sceneDoc_->title);
    return QDir(folder).filePath(safeFileName(base, QStringLiteral("figure")) + extension);
}

QString MainWindow::askExportPath(const QString &extension, const QString &filter) {
    QString path = questions.exportPath(exportSuggestion(extension), filter);
    if (!path.isEmpty() && QFileInfo(path).suffix().isEmpty())
        path += extension.mid(extension.lastIndexOf(QLatin1Char('.')));
    return path;
}

bool MainWindow::exportFigure() {
    // File → Export figure…: options, where to save, then the file
    ExportFigureDialog dlg(*plot(), savedOptions("figure"), this);
    if (!questions.exportOptions(dlg))
        return false;
    const exporting::FigureOptions o = dlg.options();
    const QString path = askExportPath(QLatin1Char('.') + o.format,
                                       QStringLiteral("%1 files (*.%2)").arg(o.format.toUpper(), o.format));
    if (path.isEmpty())
        return false;
    QString error;
    QApplication::setOverrideCursor(Qt::WaitCursor);
    const bool ok = exporting::renderFigure(*plot(), path, o, &error);
    QApplication::restoreOverrideCursor();
    if (!ok) {
        questions.notify(true, QStringLiteral("Cannot export the figure"), error);
        return false;
    }
    saveOptions("figure", dlg.json(), path);
    flash(QStringLiteral("Figure saved: %1").arg(QFileInfo(path).fileName()));
    tellBeaver(QStringLiteral("exported"), QStringLiteral("figure"));
    return true;
}

bool MainWindow::exportAnimation() {
    // File → Export animation…: options, where to save, then the frames (a progress window that can cancel). The plot
    // switches to the chosen animation and stays there.
    ExportAnimationDialog dlg(*plot(), plot()->animated(), viewMode(), savedOptions("animation"), this);
    if (!questions.exportOptions(dlg) || !dlg.canExport())
        return false;
    const exporting::AnimationOptions o = dlg.options();
    const QString path = askExportPath(QLatin1Char('.') + o.format,
                                       QStringLiteral("%1 files (*.%2)").arg(o.format.toUpper(), o.format));
    if (path.isEmpty())
        return false;
    setViewMode(dlg.view());
    if (plot()->paused())
        plot()->setPaused(false);
    QProgressDialog progress(QStringLiteral("Recording the animation…"), QStringLiteral("Cancel"), 0,
                             exporting::frameCount(o.seconds, o.fps), this);
    progress.setWindowTitle(QStringLiteral("Export"));
    progress.setWindowModality(Qt::WindowModal);
    progress.setMinimumDuration(300);
    progress.setAutoClose(false);
    progress.setAutoReset(false);
    QString error;
    const bool ok = exporting::renderAnimation(*plot(), path, o, [&progress](int done, int total) {
        progress.setMaximum(total);
        progress.setValue(done);
        QApplication::processEvents();
        return !progress.wasCanceled();
    }, &error);
    progress.close();
    if (!ok) {
        if (error == QLatin1String("cancelled"))
            flash(QStringLiteral("Animation export cancelled."));
        else
            questions.notify(true, QStringLiteral("Cannot export the animation"), error);
        return false;
    }
    saveOptions("animation", dlg.json(), path);
    flash(QStringLiteral("Animation saved: %1").arg(QFileInfo(path).fileName()));
    tellBeaver(QStringLiteral("exported"), QStringLiteral("animation"));
    return true;
}

bool MainWindow::exportData() {
    // File → Export data (CSV)…: which tables, then where to save
    ExportDataDialog dlg(savedOptions("data"), this);
    if (!questions.exportOptions(dlg) || dlg.datasets().isEmpty())
        return false;
    const QString path = askExportPath(QStringLiteral(".csv"), QStringLiteral("CSV files (*.csv)"));
    if (path.isEmpty())
        return false;
    plot::PlotWidget *pw = plot();
    exporting::DataInputs in;
    in.elements = pw->elements();
    in.view = pw->view();
    in.stagnation = pw->features().points;
    in.vRef = pw->cpReference();
    in.gridNx = dlg.grid();
    in.separator = dlg.separator();
    if (pw->surfacesReady())
        in.surfaces = pw->surfaces();
    QApplication::setOverrideCursor(Qt::WaitCursor);
    QStringList written;
    try {
        if (dlg.datasets().contains(QStringLiteral("streamlines")))
            in.streamlines = plot::drawnStreamlines(in.elements, in.view, std::max(1, int(pw->dataRect().width())),
                                                    pw->shownStreamSettings());
        written = exporting::exportData(path, dlg.datasets(), in);
    } catch (const std::exception &e) {
        QApplication::restoreOverrideCursor();
        questions.notify(true, QStringLiteral("Cannot export the data"), QString::fromUtf8(e.what()));
        return false;
    }
    QApplication::restoreOverrideCursor();
    saveOptions("data", dlg.json(), path);
    flash(QStringLiteral("Saved ") + fileNames(written));
    tellBeaver(QStringLiteral("exported"), QStringLiteral("data"));
    return true;
}

bool MainWindow::exportSurface() {
    // Surface pressure panel → Export CSV…: Cp along all surfaces, one table (the separator of File → Export data)
    const QJsonObject opt = savedOptions("data");
    const QString path = askExportPath(QStringLiteral("_surface_cp.csv"), QStringLiteral("CSV files (*.csv)"));
    if (path.isEmpty())
        return false;
    plot::PlotWidget *pw = plot();
    exporting::DataInputs in;
    in.elements = pw->elements();
    in.view = pw->view();
    in.vRef = pw->cpReference();
    const QString sep = opt.value(QStringLiteral("separator")).toString(QStringLiteral(","));
    in.separator = sep.isEmpty() ? QLatin1Char(',') : sep.at(0);
    if (pw->surfacesReady())
        in.surfaces = pw->surfaces();
    QStringList written;
    try {
        written = exporting::exportData(path, {QStringLiteral("surface")}, in);
    } catch (const std::exception &e) {
        questions.notify(true, QStringLiteral("Cannot export the data"), QString::fromUtf8(e.what()));
        return false;
    }
    appSettings().setValue(QStringLiteral("export/folder"), QFileInfo(path).absolutePath());
    flash(QStringLiteral("Saved ") + fileNames(written));
    return true;
}

}  // namespace flowy
