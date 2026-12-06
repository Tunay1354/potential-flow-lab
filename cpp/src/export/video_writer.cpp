#include "export/video_writer.h"

#include "repo_dir.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QStandardPaths>

namespace flowy::exporting {

QString findFfmpeg() {
    const QString env = qEnvironmentVariable("FLOWY_FFMPEG");
    if (!env.isEmpty() && QFileInfo(env).isExecutable())
        return env;
#ifdef Q_OS_WIN
    const QString exe = QStringLiteral("ffmpeg.exe");
#else
    const QString exe = QStringLiteral("ffmpeg");
#endif
    const QString beside = QCoreApplication::applicationDirPath() + QLatin1Char('/') + exe;
    if (QFileInfo(beside).isExecutable())
        return beside;
#ifdef FLOWY_REPO_DIR
    // while developing: the ffmpeg of 1.x's virtual environment (imageio-ffmpeg)
    const QString repo = QStringLiteral(FLOWY_REPO_DIR);
    QStringList roots{repo + QStringLiteral("/.venv/Lib/site-packages/imageio_ffmpeg/binaries")};
    const QDir lib(repo + QStringLiteral("/.venv/lib"));
    for (const QString &py : lib.entryList({QStringLiteral("python*")}, QDir::Dirs))
        roots << lib.filePath(py) + QStringLiteral("/site-packages/imageio_ffmpeg/binaries");
    for (const QString &r : roots)
        for (const QFileInfo &f : QDir(r).entryInfoList({QStringLiteral("ffmpeg*")}, QDir::Files))
            if (f.isExecutable())
                return f.absoluteFilePath();
#endif
    return QStandardPaths::findExecutable(QStringLiteral("ffmpeg"));
}

VideoWriter::~VideoWriter() {
    if (ff_.state() != QProcess::NotRunning)
        abort();
}

bool VideoWriter::open(const QString &path, int width, int height, int fps) {
    const QString ffmpeg = findFfmpeg();
    if (ffmpeg.isEmpty()) {
        error_ = QStringLiteral("ffmpeg was not found (it is needed for MP4; it comes with the program in its folder).");
        return false;
    }
    w_ = width;
    h_ = height;
    ff_.setProgram(ffmpeg);
    ff_.setArguments({QStringLiteral("-y"), QStringLiteral("-loglevel"), QStringLiteral("error"),
                      QStringLiteral("-f"), QStringLiteral("rawvideo"), QStringLiteral("-pix_fmt"), QStringLiteral("rgb24"),
                      QStringLiteral("-s"), QStringLiteral("%1x%2").arg(width).arg(height),
                      QStringLiteral("-r"), QString::number(fps), QStringLiteral("-i"), QStringLiteral("-"),
                      QStringLiteral("-an"), QStringLiteral("-c:v"), QStringLiteral("libx264"),
                      QStringLiteral("-pix_fmt"), QStringLiteral("yuv420p"), QStringLiteral("-crf"), QStringLiteral("18"),
                      QStringLiteral("-preset"), QStringLiteral("veryfast"), QStringLiteral("-movflags"),
                      QStringLiteral("+faststart"), path});
    ff_.setProcessChannelMode(QProcess::SeparateChannels);
    ff_.start();
    ok_ = ff_.waitForStarted(10000);
    if (!ok_)
        error_ = QStringLiteral("ffmpeg did not start: ") + ff_.errorString();
    return ok_;
}

bool VideoWriter::add(const QImage &frame) {
    if (!ok_)
        return false;
    const QImage rgb = frame.convertToFormat(QImage::Format_RGB888);
    if (rgb.width() != w_ || rgb.height() != h_) {
        error_ = QStringLiteral("a frame of another size");
        ok_ = false;
        return false;
    }
    for (int y = 0; y < h_ && ok_; ++y)
        ok_ = ff_.write(reinterpret_cast<const char *>(rgb.constScanLine(y)), qint64(w_) * 3) == qint64(w_) * 3;
    // (do not let the pipe's buffer grow without end: ffmpeg encodes while the next frame is made)
    while (ok_ && ff_.bytesToWrite() > (qint64(8) << 20))
        if (!ff_.waitForBytesWritten(30000))
            ok_ = false;
    if (!ok_)
        error_ = QStringLiteral("ffmpeg stopped: ") + QString::fromUtf8(ff_.readAllStandardError()).trimmed();
    return ok_;
}

bool VideoWriter::close() {
    if (ff_.state() == QProcess::NotRunning)
        return false;
    while (ff_.bytesToWrite() > 0 && ff_.waitForBytesWritten(30000)) {
    }
    ff_.closeWriteChannel();
    if (!ff_.waitForFinished(120000)) {
        ff_.kill();
        error_ = QStringLiteral("ffmpeg did not finish");
        return false;
    }
    if (ff_.exitStatus() != QProcess::NormalExit || ff_.exitCode() != 0) {
        error_ = QStringLiteral("ffmpeg failed: ") + QString::fromUtf8(ff_.readAllStandardError()).trimmed();
        return false;
    }
    return ok_;
}

void VideoWriter::abort() {
    ff_.kill();
    ff_.waitForFinished(5000);
    ok_ = false;
}

}  // namespace flowy::exporting
