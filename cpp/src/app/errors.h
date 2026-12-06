// errors.h — what happens when something goes wrong (port of 1.x app/errors.py, V2-15).
//
//   setupLogging()     a log file in the program's data folder (logs/flowy.log, at most 3 × 1 MB): the start-up
//                      line (versions, system, graphics card later), opened / saved files, every unexpected error,
//                      Qt's own warnings. The program has no console on Windows: the log is where problems go.
//                      Every running program keeps logs/crash-<pid>.txt and holds crash-<pid>.lock; a hard crash
//                      (an access violation, an abort, an exception nobody caught on a background thread) writes
//                      what it can into the .txt before the process dies; a normal end removes both. The next start
//                      reads a file whose program is gone into the log: with details (a crash) or empty — that
//                      program ended without a word: it froze and was closed from outside (Task Manager), or the
//                      computer went off. previousCrash() / endedAbnormally() say what was found.
//   Application        QApplication whose notify() catches an exception thrown in a button handler, in drawing, in
//                      any slot: logged, and a window says what happened (details, copy, open the log folder). The
//                      program stays open. The same error is shown once (repeats are only counted in the log), never
//                      several windows at once.
#pragma once

#include <QApplication>
#include <QDialog>
#include <QString>

#include <map>
#include <vector>

class QPlainTextEdit;
class QPushButton;

namespace flowy::errors {

// ---- the log
QString setupLogging(const QString &folder = QString());   // (again with another folder: tests) → the log file's path
void shutdownLogging();                                     // a normal end: no crash to report next time
QString logFolder();
QString logPath();
enum class Level { Info, Warning, Error };
void log(Level level, const QString &text);
inline void info(const QString &t) { log(Level::Info, t); }
inline void warning(const QString &t) { log(Level::Warning, t); }
inline void error(const QString &t) { log(Level::Error, t); }
QString previousCrash();                                    // what the previous session's crash wrote ("" if none)
bool endedAbnormally();                                     // the previous session did not end normally
QString versions();                                         // "Flowy 2.0.0-dev · Qt 6.12.1 · Windows 11 …"
void openLogFolder();                                       // Help → Open log folder

// ---- unexpected errors
class ErrorDialog : public QDialog {
    Q_OBJECT
public:
    ErrorDialog(const QString &message, const QString &details, QWidget *parent = nullptr);
    QString details() const { return details_; }

private:
    QString details_;
    QPlainTextEdit *box_ = nullptr;
    QPushButton *toggle_ = nullptr;
};

class Reporter : public QObject {
    Q_OBJECT
public:
    static Reporter &instance();
    // an error nobody caught: logged (the first time with its details), one window per distinct error
    void report(const QString &kind, const QString &message, const QString &where);
    QWidget *windowParent = nullptr;          // the main window (the dialog is centred on it)
    bool dialogs = true;                      // false: only logged (tests)
    int count(const QString &signature) const;
    int reported() const { return int(shown_.size()); }
    ErrorDialog *dialog() const { return dialog_; }

private:
    void show(const QString &message, const QString &details);
    void closed();
    std::map<QString, int> shown_;
    ErrorDialog *dialog_ = nullptr;
    std::vector<std::pair<QString, QString>> waiting_;
};

class Application : public QApplication {
    Q_OBJECT
public:
    Application(int &argc, char **argv);
    bool notify(QObject *receiver, QEvent *event) override;
};

}  // namespace flowy::errors
