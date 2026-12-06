// video_writer.h — an MP4 video (H.264, yuv420p: plays in every browser, PowerPoint, phone) by ffmpeg: the frames go
// to ffmpeg's input as raw RGB as they are made (1.x: imageio-ffmpeg's ffmpeg, CRF 18, veryfast, faststart).
// ffmpeg is not part of the program's code: the exe's folder has ffmpeg.exe (V2-25 puts it there); while developing,
// the one of 1.x's .venv (imageio-ffmpeg) or one on PATH is used.
#pragma once

#include <QImage>
#include <QProcess>
#include <QString>

namespace flowy::exporting {

// where ffmpeg is: FLOWY_FFMPEG, next to the program, the repository's .venv (imageio-ffmpeg), PATH; empty: none
QString findFfmpeg();

class VideoWriter {
public:
    ~VideoWriter();
    bool open(const QString &path, int width, int height, int fps);   // (even sizes: H.264 needs them)
    bool add(const QImage &frame);
    bool close();                                // waits for ffmpeg; false: it failed (error())
    void abort();
    QString error() const { return error_; }

private:
    QProcess ff_;
    int w_ = 0, h_ = 0;
    QString error_;
    bool ok_ = false;
};

}  // namespace flowy::exporting
