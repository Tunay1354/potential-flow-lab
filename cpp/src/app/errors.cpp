#include "app/errors.h"

#include "app_info.h"
#include "app_settings.h"
#include "chrome/window_chrome.h"
#include "system_info.h"
#include "theme/theme.h"

#include <QClipboard>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QLabel>
#include <QLockFile>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStyle>
#include <QSysInfo>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <csignal>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <exception>
#include <memory>
#include <mutex>
#include <typeinfo>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <execinfo.h>
#include <unistd.h>
#endif

namespace flowy::errors {

namespace {
constexpr qint64 LOG_LIMIT = 1'000'000;          // bytes per file; flowy.log, .1, .2 (1.x RotatingFileHandler)
constexpr int LOG_BACKUPS = 2;
const char *CRASH_PREFIX = "crash-";

struct State {
    std::mutex m;
    QString folder;                               // the log folder in use
    std::unique_ptr<QFile> file;
    std::unique_ptr<QLockFile> crashLock;
    QString crashPath;
    QString previousCrash;
    bool abnormal = false;
    bool handlerInstalled = false;
};
State &state() {
    static State s;
    return s;
}

// the crash file is written from a crash handler: a plain C stream opened at start (no allocation, no Qt there)
std::FILE *crashFile = nullptr;

void crashWrite(const char *text) {
    if (crashFile) {
        std::fputs(text, crashFile);
        std::fflush(crashFile);
    }
}

#ifdef Q_OS_WIN
void writeAddress(void *addr) {
    // "  Flowy.exe+0x1a2b3c" (the module and the offset: enough to find the function with the .pdb)
    char line[600];
    HMODULE module = nullptr;
    char name[MAX_PATH] = "?";
    if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                           static_cast<LPCSTR>(addr), &module) &&
        module) {
        GetModuleFileNameA(module, name, MAX_PATH);
        const char *base = std::strrchr(name, '\\');
        std::snprintf(line, sizeof(line), "  %s+0x%llx\n", base ? base + 1 : name,
                      static_cast<unsigned long long>(static_cast<char *>(addr) - reinterpret_cast<char *>(module)));
    } else {
        std::snprintf(line, sizeof(line), "  0x%p\n", addr);
    }
    crashWrite(line);
}

LONG WINAPI onCrash(EXCEPTION_POINTERS *info) {
    char line[200];
    std::snprintf(line, sizeof(line), "Hard crash: exception 0x%08lX at\n",
                  static_cast<unsigned long>(info->ExceptionRecord->ExceptionCode));
    crashWrite(line);
    writeAddress(info->ExceptionRecord->ExceptionAddress);
    crashWrite("Stack:\n");
    void *frames[48];
    const USHORT n = CaptureStackBackTrace(0, 48, frames, nullptr);
    for (USHORT i = 0; i < n; ++i)
        writeAddress(frames[i]);
    return EXCEPTION_CONTINUE_SEARCH;           // (Windows ends the program as before)
}
#else
void onSignal(int sig) {
    char line[100];
    std::snprintf(line, sizeof(line), "Hard crash: signal %d (%s)\nStack:\n", sig, strsignal(sig));
    crashWrite(line);
    if (crashFile) {
        void *frames[48];
        const int n = backtrace(frames, 48);
        backtrace_symbols_fd(frames, n, fileno(crashFile));
    }
    std::signal(sig, SIG_DFL);
    std::raise(sig);
}
#endif

void onTerminate() {
    // an exception nobody caught outside the event loop (a background thread …), or std::terminate itself
    crashWrite("Hard crash: std::terminate");
    if (std::exception_ptr e = std::current_exception()) {
        try {
            std::rethrow_exception(e);
        } catch (const std::exception &x) {
            crashWrite(" — uncaught ");
            crashWrite(typeid(x).name());
            crashWrite(": ");
            crashWrite(x.what());
        } catch (...) {
            crashWrite(" — uncaught exception of an unknown type");
        }
    }
    crashWrite("\n");
    std::abort();
}

void installCrashHandlers() {
    State &s = state();
    if (s.handlerInstalled)
        return;
    s.handlerInstalled = true;
    std::set_terminate(onTerminate);
#ifdef Q_OS_WIN
    SetUnhandledExceptionFilter(onCrash);
#else
    for (int sig : {SIGSEGV, SIGABRT, SIGFPE, SIGILL, SIGBUS})
        std::signal(sig, onSignal);
#endif
}

void writeLine(State &s, Level level, const QString &text) {
    if (!s.file || !s.file->isOpen())
        return;
    const char *name = level == Level::Error ? "ERROR  " : level == Level::Warning ? "WARNING" : "INFO   ";
    const QByteArray line = (QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm:ss")) +
                             QStringLiteral("  ") + QLatin1String(name) + QLatin1Char(' ') + text + QLatin1Char('\n'))
                                .toUtf8();
    if (s.file->size() + line.size() > LOG_LIMIT) {       // rotate: flowy.log → .1 → .2
        const QString path = s.file->fileName();
        s.file->close();
        QFile::remove(path + QStringLiteral(".%1").arg(LOG_BACKUPS));
        for (int i = LOG_BACKUPS - 1; i >= 1; --i)
            QFile::rename(path + QStringLiteral(".%1").arg(i), path + QStringLiteral(".%1").arg(i + 1));
        QFile::rename(path, path + QStringLiteral(".1"));
        if (!s.file->open(QIODevice::WriteOnly | QIODevice::Append))
            return;                                       // (the folder became read-only: no log from here on)
    }
    s.file->write(line);
    s.file->flush();
}

void qtMessages(QtMsgType type, const QMessageLogContext &, const QString &message) {
    // Qt's own warnings into the log (and the console, if there is one)
    if (message.contains(QLatin1String("propagateSizeHints")))
        return;                                           // (offscreen platform noise)
    if (type == QtWarningMsg || type == QtCriticalMsg || type == QtFatalMsg)
        log(Level::Warning, QStringLiteral("Qt: ") + message);
    std::fprintf(stderr, "%s\n", message.toLocal8Bit().constData());
}

void closeCrashFile(State &s) {
    if (crashFile) {
        std::fclose(crashFile);
        crashFile = nullptr;
        QFile::remove(s.crashPath);
    }
    if (s.crashLock && s.crashLock->isLocked())
        s.crashLock->unlock();                            // (removes the lock file)
    s.crashLock.reset();
}

void readLeftCrashFiles(State &s) {
    // crash files whose program is not running any more (its lock is stale): into the log, then removed; those of
    // programs still running (another window open) are left alone
    const QDir dir(s.folder);
    for (const QString &name : dir.entryList({QString::fromLatin1(CRASH_PREFIX) + QStringLiteral("*.txt")},
                                             QDir::Files, QDir::Name)) {
        const QString path = dir.filePath(name);
        if (path == s.crashPath)
            continue;
        QLockFile lock(path.left(path.size() - 4) + QStringLiteral(".lock"));
        lock.setStaleLockTime(0);
        if (!lock.tryLock(0))
            continue;                                     // its program is still running
        QFile f(path);
        QString text;
        if (f.open(QIODevice::ReadOnly))
            text = QString::fromUtf8(f.readAll());
        f.close();
        if (!text.trimmed().isEmpty()) {
            s.previousCrash = text;
            writeLine(s, Level::Error, QStringLiteral("the previous session ended in a crash:\n") + text.trimmed());
        } else {
            s.abnormal = true;
            writeLine(s, Level::Warning,
                      QStringLiteral("the previous session did not end normally (no crash details: it froze and was "
                                     "closed from outside, e.g. with the Task Manager, or the computer went off)"));
        }
        QFile::remove(path);
        lock.unlock();
    }
}
}  // namespace

// ------------------------------------------------------------------------------------------------ the log
QString logFolder() {
    State &s = state();
    std::lock_guard<std::mutex> g(s.m);
    return s.folder.isEmpty() ? dataFolder(QStringLiteral("logs")) : s.folder;
}

QString logPath() {
    return QDir(logFolder()).filePath(QString::fromUtf8(app_info::APP_NAME).toLower() + QStringLiteral(".log"));
}

QString versions() {
    return QStringLiteral("%1 %2 · %3 build · %4 · Qt %5 · %6 · %7 threads")
        .arg(QString::fromUtf8(app_info::APP_NAME), QString::fromUtf8(app_info::APP_VERSION), buildType(),
             compilerName(), qtVersions(), QSysInfo::prettyProductName())
        .arg(computeThreads());
}

QString setupLogging(const QString &folder) {
    State &s = state();
    QString path;
    {
        std::lock_guard<std::mutex> g(s.m);
        const QString wanted = folder.isEmpty() ? (s.folder.isEmpty() ? dataFolder(QStringLiteral("logs")) : s.folder)
                                                : folder;
        QDir().mkpath(wanted);
        path = QDir(wanted).filePath(QString::fromUtf8(app_info::APP_NAME).toLower() + QStringLiteral(".log"));
        if (!s.file || s.file->fileName() != path) {
            if (s.file)
                closeCrashFile(s);
            s.folder = wanted;
            s.file = std::make_unique<QFile>(path);
            if (!s.file->open(QIODevice::WriteOnly | QIODevice::Append))
                std::fprintf(stderr, "cannot write the log %s\n", qPrintable(path));   // (writeLine skips it)
        }
        s.previousCrash.clear();
        s.abnormal = false;
        // the crash files of programs that are gone, then this program's own
        s.crashPath = QDir(s.folder).filePath(QStringLiteral("%1%2.txt").arg(QLatin1String(CRASH_PREFIX))
                                                  .arg(QCoreApplication::applicationPid()));
        writeLine(s, Level::Info, QString(60, QLatin1Char('=')));
        writeLine(s, Level::Info, QStringLiteral("start: ") + versions());
        readLeftCrashFiles(s);
        if (!crashFile) {
            s.crashLock = std::make_unique<QLockFile>(s.crashPath.left(s.crashPath.size() - 4) + QStringLiteral(".lock"));
            s.crashLock->setStaleLockTime(0);              // stale only when its program is gone
            s.crashLock->tryLock(0);
#ifdef Q_OS_WIN
            if (_wfopen_s(&crashFile, reinterpret_cast<const wchar_t *>(s.crashPath.utf16()), L"w") != 0)
                crashFile = nullptr;
#else
            crashFile = std::fopen(QFile::encodeName(s.crashPath).constData(), "w");
#endif
        }
    }
    installCrashHandlers();
    qInstallMessageHandler(qtMessages);
    return path;
}

void shutdownLogging() {
    State &s = state();
    std::lock_guard<std::mutex> g(s.m);
    closeCrashFile(s);
    writeLine(s, Level::Info, QStringLiteral("end"));
}

void log(Level level, const QString &text) {
    State &s = state();
    std::lock_guard<std::mutex> g(s.m);
    writeLine(s, level, text);
}

QString previousCrash() {
    State &s = state();
    std::lock_guard<std::mutex> g(s.m);
    return s.previousCrash;
}

bool endedAbnormally() {
    State &s = state();
    std::lock_guard<std::mutex> g(s.m);
    return !s.previousCrash.isEmpty() || s.abnormal;
}

void openLogFolder() {
    QDesktopServices::openUrl(QUrl::fromLocalFile(logFolder()));
}

// ------------------------------------------------------------------------------------------------ the window
ErrorDialog::ErrorDialog(const QString &message, const QString &details, QWidget *parent)
    : QDialog(parent), details_(details) {
    setWindowTitle(QStringLiteral("Unexpected error"));
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(18, 16, 18, 14);
    lay->setSpacing(10);
    auto *top = new QHBoxLayout;
    auto *icon = new QLabel;
    icon->setPixmap(dialogIcon(QMessageBox::Warning, WindowChrome::instance().theme(), 36));
    icon->setAlignment(Qt::AlignTop);
    top->addWidget(icon);
    auto *text = new QLabel(QStringLiteral(
        "<b>Something went wrong inside the program.</b><br>The program is still running and your scene is not lost "
        "— you can go on working (saving it now is a good idea). The error has been written to the log file; if it "
        "happens again, please send that file."));
    text->setWordWrap(true);
    top->addWidget(text, 1);
    lay->addLayout(top);
    auto *what = new QLabel(message);
    what->setObjectName(QStringLiteral("Muted"));
    what->setWordWrap(true);
    what->setTextInteractionFlags(Qt::TextSelectableByMouse);
    lay->addWidget(what);
    box_ = new QPlainTextEdit(details);
    box_->setReadOnly(true);
    box_->setVisible(false);
    box_->setMinimumHeight(220);
    box_->setLineWrapMode(QPlainTextEdit::NoWrap);
    box_->setFont(makeFont("mono", 8.5));
    lay->addWidget(box_, 1);
    auto *where = new QLabel(QStringLiteral("Log file: ") + QDir::toNativeSeparators(logPath()));
    where->setObjectName(QStringLiteral("Muted"));
    where->setWordWrap(true);
    where->setTextInteractionFlags(Qt::TextSelectableByMouse);
    lay->addWidget(where);
    auto *row = new QHBoxLayout;
    toggle_ = new QPushButton(QStringLiteral("Show details"));
    connect(toggle_, &QPushButton::clicked, this, [this] {
        const bool show = !box_->isVisible();
        box_->setVisible(show);
        toggle_->setText(show ? QStringLiteral("Hide details") : QStringLiteral("Show details"));
        resize(width(), show ? 480 : 220);
    });
    auto *copy = new QPushButton(QStringLiteral("Copy details"));
    connect(copy, &QPushButton::clicked, this,
            [this] { QGuiApplication::clipboard()->setText(versions() + QStringLiteral("\n\n") + details_); });
    auto *folder = new QPushButton(QStringLiteral("Open log folder"));
    connect(folder, &QPushButton::clicked, this, [] { openLogFolder(); });
    auto *ok = new QPushButton(QStringLiteral("Continue"));
    makePrimary(ok);
    ok->setDefault(true);
    connect(ok, &QPushButton::clicked, this, &QDialog::accept);
    for (QPushButton *b : {toggle_, copy, folder})
        row->addWidget(b);
    row->addStretch(1);
    row->addWidget(ok);
    lay->addLayout(row);
    resize(560, 220);
}

Reporter &Reporter::instance() {
    static Reporter r;
    return r;
}

int Reporter::count(const QString &signature) const {
    const auto it = shown_.find(signature);
    return it == shown_.end() ? 0 : it->second;
}

void Reporter::report(const QString &kind, const QString &message, const QString &where) {
    // the same error from the same place = the same signature: logged and shown once, repeats counted
    const QString signature = kind + QLatin1Char('@') + where + QLatin1Char(':') + message;
    const int n = ++shown_[signature];
    const QString details = QStringLiteral("%1: %2\nwhile handling: %3").arg(kind, message, where);
    if (n == 1)
        error(QStringLiteral("unexpected error:\n") + details);
    else if (n == 2 || n == 10 || n == 100 || n == 1000)
        error(QStringLiteral("the same error again (%1 times): %2").arg(n).arg(signature));
    if (n != 1 || !dialogs)
        return;
    const QString text = message.isEmpty() ? kind : kind + QStringLiteral(": ") + message;
    // (not inside the handler that failed: the next turn of the event loop)
    QTimer::singleShot(0, this, [this, text, details] { show(text, details); });
}

void Reporter::show(const QString &message, const QString &details) {
    if (dialog_) {
        waiting_.emplace_back(message, details);
        return;
    }
    dialog_ = new ErrorDialog(message, details, windowParent);
    dialog_->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog_, &QDialog::finished, this, [this] { closed(); });
    dialog_->show();
    dialog_->raise();
}

void Reporter::closed() {
    dialog_ = nullptr;
    if (waiting_.empty())
        return;
    auto more = std::move(waiting_);
    waiting_.clear();
    QString message = more.front().first;
    if (more.size() > 1)
        message += QStringLiteral("\n\n(+ %1 more error%2 — all in the log)")
                       .arg(more.size() - 1)
                       .arg(more.size() > 2 ? QStringLiteral("s") : QString());
    const QString details = more.front().second;
    QTimer::singleShot(0, this, [this, message, details] { show(message, details); });
}

Application::Application(int &argc, char **argv) : QApplication(argc, argv) {}

bool Application::notify(QObject *receiver, QEvent *event) {
    // an exception thrown while Qt delivers an event (a click, a timer, a slot, a paint) ends here instead of
    // ending the program: logged and reported
    auto where = [&] {
        const char *cls = receiver ? receiver->metaObject()->className() : "?";
        QString name = receiver ? receiver->objectName() : QString();
        return QStringLiteral("%1%2, event %3")
            .arg(QLatin1String(cls), name.isEmpty() ? QString() : QStringLiteral(" \"%1\"").arg(name))
            .arg(event ? int(event->type()) : -1);
    };
    try {
        return QApplication::notify(receiver, event);
    } catch (const std::exception &x) {
        Reporter::instance().report(QString::fromLatin1(typeid(x).name()), QString::fromUtf8(x.what()), where());
    } catch (...) {
        Reporter::instance().report(QStringLiteral("unknown exception"), QString(), where());
    }
    return false;
}

}  // namespace flowy::errors
