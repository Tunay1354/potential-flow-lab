#include "app/recovery.h"

#include "app/errors.h"
#include "app_info.h"
#include "app_settings.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>

#include <algorithm>
#include <fstream>
#include <sstream>

namespace flowy::recovery {

namespace {
void removeFile(const QString &path) { QFile::remove(path); }

bool writeText(const QString &path, const QByteArray &bytes) {
    QSaveFile f(path);                            // (a temporary file, then renamed: never half a copy)
    if (!f.open(QIODevice::WriteOnly))
        return false;
    f.write(bytes);
    return f.commit();
}
}  // namespace

QString folder() { return dataFolder(QStringLiteral("recovery")); }

QString RecoveredScene::when() const {
    const QDateTime t = QDateTime::fromString(savedAt, Qt::ISODate);
    return t.isValid() ? t.toString(QStringLiteral("dd MMM yyyy, HH:mm")) : QStringLiteral("unknown time");
}

model::SceneDocument RecoveredScene::document() const {
    QFile f(scenePath);
    if (!f.open(QIODevice::ReadOnly))
        throw model::SceneFileError("The recovered scene cannot be read.");
    const QByteArray text = f.readAll();
    return model::loads(std::string_view(text.constData(), size_t(text.size())), "the recovered scene");
}

void RecoveredScene::discard() {
    const QString stem = scenePath.left(scenePath.size() - 6);
    removeFile(stem + QStringLiteral(".pflow"));
    removeFile(stem + QStringLiteral(".json"));
    if (lock)
        lock->unlock();                           // (removes the lock file)
    removeFile(stem + QStringLiteral(".lock"));
}

void RecoveredScene::release() {
    if (lock)
        lock->unlock();
}

std::vector<RecoveredScene> findRecoverable(const QString &dirIn, const QString &excludeStem) {
    const QDir dir(dirIn.isEmpty() ? folder() : dirIn);
    std::vector<RecoveredScene> out;
    for (const QString &name : dir.entryList({QStringLiteral("session-*.pflow")}, QDir::Files)) {
        const QString path = dir.filePath(name);
        const QString stem = path.left(path.size() - 6);
        if (!excludeStem.isEmpty() && QFileInfo(stem).absoluteFilePath() == QFileInfo(excludeStem).absoluteFilePath())
            continue;
        auto lock = std::make_shared<QLockFile>(stem + QStringLiteral(".lock"));
        lock->setStaleLockTime(0);                // stale only when its program is gone
        if (!lock->tryLock(0))
            continue;                             // that program is still running
        RecoveredScene r;
        r.scenePath = path;
        r.lock = lock;
        QFile meta(stem + QStringLiteral(".json"));
        if (meta.open(QIODevice::ReadOnly)) {
            const QJsonObject o = QJsonDocument::fromJson(meta.readAll()).object();
            r.title = o.value(QStringLiteral("title")).toString();
            r.original = o.value(QStringLiteral("path")).toString();
            r.savedAt = o.value(QStringLiteral("saved_at")).toString();
        }
        if (r.title.isEmpty())
            r.title = QStringLiteral("untitled");
        out.push_back(r);
    }
    std::stable_sort(out.begin(), out.end(),
                     [](const RecoveredScene &a, const RecoveredScene &b) { return a.savedAt > b.savedAt; });
    return out;
}

// ------------------------------------------------------------------------------------------------ this session
SessionRecovery::SessionRecovery(Source source, const QString &dir, QObject *parent)
    : QObject(parent), source_(std::move(source)), dir_(dir.isEmpty() ? folder() : dir),
      stem_(QDir(dir_).filePath(QStringLiteral("session-%1-%2")
                                    .arg(QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss-zzz")))
                                    .arg(QCoreApplication::applicationPid()))),
      lock_(stem_ + QStringLiteral(".lock")) {
    QDir().mkpath(dir_);
    lock_.setStaleLockTime(0);                    // (taken with the first copy: no files before that)
    timer_.setSingleShot(true);
    timer_.setInterval(AUTOSAVE_DELAY_MS);
    connect(&timer_, &QTimer::timeout, this, &SessionRecovery::saveNow);
}

SessionRecovery::~SessionRecovery() { close(); }

void SessionRecovery::changed() {
    if (closed_)
        return;
    if (source_.modified()) {
        timer_.start();
    } else {
        timer_.stop();
        remove();
    }
}

void SessionRecovery::saveNow() {
    if (closed_ || !source_.modified())
        return;
    try {
        if (!lock_.isLocked())
            lock_.tryLock(0);
        const std::string text = model::dumps(source_.document(), std::string(app_info::APP_NAME) + " " +
                                                                      app_info::APP_VERSION);
        QJsonObject meta;
        const QString path = source_.path();
        meta.insert(QStringLiteral("path"), path.isEmpty() ? QJsonValue() : QJsonValue(path));
        meta.insert(QStringLiteral("title"), source_.title());
        meta.insert(QStringLiteral("saved_at"), QDateTime::currentDateTime().toString(Qt::ISODate));
        if (!writeText(scenePath(), QByteArray::fromStdString(text)) ||
            !writeText(stem_ + QStringLiteral(".json"), QJsonDocument(meta).toJson()))
            throw std::runtime_error("cannot write in " + dir_.toStdString());
        saved_ = true;
    } catch (const std::exception &e) {
        errors::error(QStringLiteral("autosave failed: ") + QString::fromUtf8(e.what()));
    }
}

void SessionRecovery::remove() {
    if (saved_ || QFile::exists(scenePath())) {
        removeFile(scenePath());
        removeFile(stem_ + QStringLiteral(".json"));
        saved_ = false;
    }
}

void SessionRecovery::close() {
    if (closed_)
        return;
    timer_.stop();
    remove();
    closed_ = true;
    if (lock_.isLocked())
        lock_.unlock();
}

void SessionRecovery::abandon() {
    timer_.stop();
    closed_ = true;
    if (lock_.isLocked())
        lock_.unlock();                           // (the files stay; with no lock they look like a crashed session's)
}

}  // namespace flowy::recovery
