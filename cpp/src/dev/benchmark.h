// benchmark.h — the smoothness benchmark of Flowy 2.0 (Help → Smoothness benchmark…, or the command line
// `Flowy --benchmark FILE`): the same hand movements as 1.x's `benchmark.py --baseline` (V2-01), so the numbers can
// be compared with benchmarks/v2_baseline_1x.json.
//
// Every frame is a new view (game-style: the view is moved for the time of the frame, then drawn), for a few
// seconds per row: scenes × {pan, whip pan (~16 screens / s), zoom 30× in / out, deep zoom to 10 000× and back}.
// Each row: frames, fps, 1 % low, worst frame, share of the time below 45 fps, median draw time (the F3 numbers).
#pragma once

#include "physics/field.h"
#include "plot/view.h"

#include <QJsonObject>
#include <QObject>
#include <QString>

#include <vector>

namespace flowy::plot {
class PlotWidget;
}

namespace flowy::dev {

class Benchmark : public QObject {
    Q_OBJECT
public:
    struct Scene {
        QString name;
        physics::Scene elements;
        plot::Rect view;
    };
    static std::vector<Scene> scenes();            // the rows' scenes (presets + 1.x's code-made ones)
    static QStringList motions();

    Benchmark(plot::PlotWidget *plot, double secondsPerRow, QObject *parent = nullptr);
    void start();
    bool running() const { return running_; }
    QJsonObject result() const { return result_; }
    QString resultText() const;                    // a table for the results window
    double totalSeconds() const;

signals:
    void progress(const QString &what);
    void finished();

private:
    void frame();                                  // called by the plot before each frame
    void beginRow();
    void endRow(double t1);

    plot::PlotWidget *plot_;
    double seconds_;
    std::vector<Scene> scenes_;
    QStringList motions_;
    size_t scene_ = 0;
    int motion_ = 0;
    bool running_ = false, settling_ = false;
    double t0_ = 0.0, phaseEnd_ = 0.0;
    double scaleSum_ = 0.0;               // dynamic resolution over the row (average scale)
    int scaleCount_ = 0;
    plot::Rect start_;
    QJsonObject result_;
    QList<QJsonObject> rows_;
    // the plot's state before the benchmark (put back afterwards)
    physics::Scene savedElements_;
    plot::Rect savedView_;
};

}  // namespace flowy::dev
