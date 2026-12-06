// recent_files.h — the "Open recent" list and the last used folder, remembered between sessions (the program's
// settings; port of 1.x app/recent_files.py, V2-15).
#pragma once

#include <QString>
#include <QStringList>

namespace flowy {

class RecentFiles {
public:
    explicit RecentFiles(int limit = 8) : limit_(limit) {}
    QStringList paths() const;
    void add(const QString &path);                // to the top (and its folder becomes the last folder)
    void remove(const QString &path);
    void clear();
    QString lastFolder() const;                   // the last folder used, else Documents, else home
    void setLastFolder(const QString &folder);

private:
    int limit_;
};

}  // namespace flowy
