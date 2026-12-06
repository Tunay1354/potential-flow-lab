// recovery.h — the scene is never lost when the program does not close normally (a crash, the computer switched
// off, the process killed). Port of 1.x app/recovery.py (V2-15).
//
// While the scene has unsaved changes, a copy is written a few seconds after the last change (and after a change of
// the view) into the program's data folder: recovery/session-<id>.pflow (the normal scene format, with the plot
// settings) + .json (which file it was, its title, the time). A session holds a lock file (QLockFile) while it runs.
// When the scene is saved, or the changes are undone back to the saved state, or the program closes normally, the
// copy is removed.
//
// At the next start, a copy whose session is no longer running (its lock is stale) means that session did not end
// normally: MainWindow::offerRecovery asks "Restore it?" — the scene comes back as an unsaved change of the current
// one (Undo goes back), with its file name if it had one. Several programs open at once each keep their own copy and
// never touch the others'.
#pragma once

#include "model/scene_file.h"

#include <QLockFile>
#include <QObject>
#include <QString>
#include <QTimer>

#include <functional>
#include <memory>
#include <vector>

namespace flowy::recovery {

inline constexpr int AUTOSAVE_DELAY_MS = 3000;
QString folder();                                  // the data folder's recovery/

// a copy left by a session that did not end normally; locked while the user decides (no other program takes it)
struct RecoveredScene {
    QString scenePath;
    QString title;                                 // "untitled" if it had none
    QString original;                              // the file it was ("" = never saved)
    QString savedAt;                               // ISO time of the copy
    std::shared_ptr<QLockFile> lock;
    QString when() const;                          // "06 Dec 2026, 17:52"
    model::SceneDocument document() const;         // throws model::SceneFileError
    void discard();                                // delete the copy and its session files
    void release();                                // keep it for the next start ("Not now")
};

// copies of sessions that are not running any more, newest first (each stays locked until discard / release)
std::vector<RecoveredScene> findRecoverable(const QString &dir = QString(), const QString &excludeStem = QString());

class SessionRecovery : public QObject {
    Q_OBJECT
public:
    struct Source {
        std::function<model::SceneDocument()> document;   // the scene as it would be saved
        std::function<bool()> modified;                   // unsaved changes?
        std::function<QString()> path;                    // its file ("" = never saved)
        std::function<QString()> title;
    };
    SessionRecovery(Source source, const QString &dir = QString(), QObject *parent = nullptr);
    ~SessionRecovery() override;                           // (as close(): a window rebuilt keeps nothing old)
    void changed();                                        // the scene / view changed: a copy a few seconds later
    void saveNow();
    void close();                                          // the program closes normally: nothing to recover
    void abandon();                                        // (tests) as a crash: the copy stays, the lock goes
    QString stem() const { return stem_; }
    QString scenePath() const { return stem_ + QStringLiteral(".pflow"); }
    bool saved() const { return saved_; }
    QTimer *timer() { return &timer_; }

private:
    void remove();
    Source source_;
    QString dir_, stem_;
    QLockFile lock_;
    QTimer timer_;
    bool saved_ = false, closed_ = false;
};

}  // namespace flowy::recovery
