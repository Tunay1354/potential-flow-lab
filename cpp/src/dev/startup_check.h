// startup_check.h — does the program run at full speed right after it opens? (V2-20, `Flowy --startup-check FILE`)
//
// The same hand movements twice: at once when the window is ready (the loading screen gone), and again 25 s later —
// a pan in Static, in Pulses and in Particles over the lifting cylinder. Each row: frames, fps, 1 % low, the worst
// frame, frames slower than 25 / 50 ms. A program that is warm from the start has the same rows both times.
// `--no-warmup` starts as before V2-20 (no warm-up, the 1.x comparison at once): the difference is what V2-20 changed.
#pragma once

#include "plot/view.h"

#include <QJsonObject>
#include <QObject>

#include <functional>
#include <vector>

namespace flowy::plot {
class PlotWidget;
}

namespace flowy::dev {

class StartupCheck : public QObject {
    Q_OBJECT
public:
    StartupCheck(plot::PlotWidget *plot, std::function<void(const QString &)> setMode, QObject *parent = nullptr);
    void start(double waitS = 25.0);
    QJsonObject result() const { return result_; }
    QString resultText() const;

signals:
    void finished();

private:
    void frame();
    void beginRow();
    void endRow(double t1);

    plot::PlotWidget *plot_;
    std::function<void(const QString &)> setMode_;   // the window's Static / Particles / Pulses
    double waitS_ = 25.0;
    int pass_ = 0, row_ = 0;
    bool running_ = false, settling_ = false;
    double t0_ = 0, phaseEnd_ = 0, last_ = 0;
    std::vector<double> gaps_;                       // the row's frame-to-frame times (ms)
    plot::Rect start_;
    QJsonObject result_;
    QList<QJsonObject> collected_;
};

}  // namespace flowy::dev
