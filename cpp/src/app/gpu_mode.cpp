#include "app/gpu_mode.h"

#include "app_settings.h"

#include <QCoreApplication>
#include <QDir>

namespace flowy::gpu {

namespace {
constexpr const char *KEY_ON_CARD = "gpu/on_card";
QString lockName() { return QStringLiteral("session-%1.lock").arg(QCoreApplication::applicationPid()); }
}  // namespace

bool onCardWanted() { return appSettings().value(QLatin1String(KEY_ON_CARD), true).toBool(); }
void setOnCardWanted(bool on) { appSettings().setValue(QLatin1String(KEY_ON_CARD), on); }

SessionGuard::SessionGuard(const QString &folder)
    : folder_(folder.isEmpty() ? dataFolder(QStringLiteral("gpu")) : folder),
      path_(QDir(folder_).filePath(lockName())), lock_(path_) {
    lock_.setStaleLockTime(0);                   // stale only when its program is gone
}

SessionGuard::~SessionGuard() { release(); }

void SessionGuard::hold() {
    QDir().mkpath(folder_);
    if (!lock_.isLocked())
        lock_.tryLock(0);
}

void SessionGuard::release() {
    if (lock_.isLocked())
        lock_.unlock();                          // (removes the file)
}

bool SessionGuard::crashedBefore() {
    bool found = false;
    const QDir dir(folder_);
    for (const QString &name : dir.entryList({QStringLiteral("session-*.lock")}, QDir::Files)) {
        const QString path = dir.filePath(name);
        if (QDir::cleanPath(path) == QDir::cleanPath(path_))
            continue;
        QLockFile other(path);
        other.setStaleLockTime(0);
        if (other.tryLock(0)) {                  // its program is not running any more
            other.unlock();
            found = true;
        }
    }
    return found;
}

Startup &startup() {
    static Startup s;
    return s;
}

SessionGuard &guard() {
    static SessionGuard g;
    return g;
}

}  // namespace flowy::gpu
