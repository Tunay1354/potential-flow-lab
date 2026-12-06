#include "app/recent_files.h"

#include "app_settings.h"

#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

namespace flowy {

namespace {
const QString KEY = QStringLiteral("recent_files");
const QString DIR_KEY = QStringLiteral("last_folder");

QString same(const QString &path) {               // Windows: C:\A.pflow and c:\a.pflow are the same file
#ifdef Q_OS_WIN
    return QDir::cleanPath(QFileInfo(path).absoluteFilePath()).toLower();
#else
    return QDir::cleanPath(QFileInfo(path).absoluteFilePath());
#endif
}
}  // namespace

QStringList RecentFiles::paths() const {
    QStringList out = appSettings().value(KEY).toStringList();
    out.removeAll(QString());
    return out;
}

void RecentFiles::add(const QString &path) {
    const QString abs = QDir::toNativeSeparators(QFileInfo(path).absoluteFilePath());
    QStringList items{abs};
    for (const QString &p : paths())
        if (same(p) != same(abs))
            items << p;
    while (items.size() > limit_)
        items.removeLast();
    QSettings s = appSettings();
    s.setValue(KEY, items);
    s.setValue(DIR_KEY, QFileInfo(abs).absolutePath());
}

void RecentFiles::remove(const QString &path) {
    QStringList items;
    for (const QString &p : paths())
        if (same(p) != same(path))
            items << p;
    appSettings().setValue(KEY, items);
}

void RecentFiles::clear() { appSettings().setValue(KEY, QStringList()); }

QString RecentFiles::lastFolder() const {
    const QString folder = appSettings().value(DIR_KEY).toString();
    if (!folder.isEmpty() && QFileInfo(folder).isDir())
        return folder;
    const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
    return !docs.isEmpty() && QFileInfo(docs).isDir() ? docs : QDir::homePath();
}

void RecentFiles::setLastFolder(const QString &folder) { appSettings().setValue(DIR_KEY, folder); }

}  // namespace flowy
