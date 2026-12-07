#include "dev/startup_check.h"

#include "app_info.h"
#include "dev/compare_1x.h"
#include "model/scene_file.h"
#include "plot/plot_widget.h"
#include "system_info.h"

#include <QDateTime>
#include <QJsonArray>
#include <QTimer>

#include <algorithm>
#include <cmath>
#include <filesystem>
#include <numbers>

namespace flowy::dev {

namespace {
constexpr double ROW_S[] = {4.0, 4.0, 3.0};
const char *const MODES[] = {"static", "pulses", "particles"};
constexpr double SETTLE_S = 0.15;          // (short: the point is the first seconds)
}  // namespace

StartupCheck::StartupCheck(plot::PlotWidget *plot, std::function<void(const QString &)> setMode, QObject *parent)
    : QObject(parent), plot_(plot), setMode_(std::move(setMode)) {}

void StartupCheck::start(double waitS) {
    waitS_ = waitS;
    running_ = true;
    pass_ = 0;
    row_ = 0;
    try {
        const auto doc = model::loadScene(std::filesystem::path(std::u8string(reinterpret_cast<const char8_t *>(
            (repoDir() + "/presets/1 Verification cases (assignment)/08_lifting_cylinder.pflow").c_str()))));
        plot_->setElements(doc.elements);
        plot_->setView(doc.view ? plot::Rect{doc.view->x0, doc.view->x1, doc.view->y0, doc.view->y1}
                                : plot::fitRange(doc.elements));
    } catch (const std::exception &) {
    }
    start_ = plot_->view();
    result_ = QJsonObject{{"machine", QJsonObject{{"program", QStringLiteral("%1 %2 (%3, %4)")
                                                                  .arg(QString::fromUtf8(app_info::APP_NAME),
                                                                       QString::fromUtf8(app_info::APP_VERSION),
                                                                       buildType(), compilerName())},
                                                  {"stage", QString::fromUtf8(app_info::STAGE)},
                                                  {"gpu", plot_->gpuInfo().renderer},
                                                  {"card_draws", plot_->cardDraws()},
                                                  {"threads", computeThreads()},
                                                  {"screen", screenSummary()},
                                                  {"date", QDateTime::currentDateTime().toString(Qt::ISODate)}}}};
    plot_->setBeforeFrame([this] { frame(); });
    plot_->setContinuous(true);
    beginRow();
}

void StartupCheck::beginRow() {
    setMode_(QLatin1String(MODES[row_]));
    settling_ = true;
    phaseEnd_ = plot_->now() + SETTLE_S;
    gaps_.clear();
}

void StartupCheck::frame() {
    if (!running_)
        return;
    const double now = plot_->now();
    if (settling_) {
        if (now < phaseEnd_)
            return;
        settling_ = false;
        t0_ = last_ = now;
        return;
    }
    gaps_.push_back(1000.0 * (now - last_));
    last_ = now;
    const double t = now - t0_;
    if (t >= ROW_S[row_]) {
        endRow(now);
        return;
    }
    // a hand dragging the plot: ±0.5 screen, 1 swing / 2 s
    const double hw = 0.5 * start_.width(), hh = 0.5 * start_.height();
    const double dx = 0.5 * 2 * hw * std::sin(2 * std::numbers::pi * t / 2.0);
    const double dy = 0.15 * 2 * hh * std::sin(2 * std::numbers::pi * t / 4.0);
    plot_->setView({start_.cx() + dx - hw, start_.cx() + dx + hw, start_.cy() + dy - hh, start_.cy() + dy + hh});
}

void StartupCheck::endRow(double t1) {
    std::vector<double> g = gaps_;
    std::sort(g.begin(), g.end());
    const double n = double(g.size());
    const double worst = g.empty() ? 0.0 : g.back();
    // 1 % low = the frame rate of the slowest 1 % of the frames
    double low = 0.0;
    if (!g.empty()) {
        const size_t k = std::max<size_t>(1, size_t(std::ceil(0.01 * n)));
        double sum = 0;
        for (size_t i = g.size() - k; i < g.size(); ++i)
            sum += g[i];
        low = 1000.0 / (sum / double(k));
    }
    const auto over = [&](double ms) { return int(std::count_if(g.begin(), g.end(), [ms](double v) { return v > ms; })); };
    collected_.push_back(QJsonObject{{"when", pass_ == 0 ? QStringLiteral("right after the start")
                                                         : QStringLiteral("%1 s later").arg(waitS_, 0, 'f', 0)},
                                     {"mode", QLatin1String(MODES[row_])},
                                     {"frames", int(n)},
                                     {"fps", n / std::max(1e-9, t1 - t0_)},
                                     {"low_1", low},
                                     {"worst_ms", worst},
                                     {"over_25ms", over(25.0)},
                                     {"over_50ms", over(50.0)}});
    if (++row_ < int(std::size(MODES))) {
        beginRow();
        return;
    }
    row_ = 0;
    if (++pass_ < 2) {                            // the second pass after a wait (the program idle meanwhile)
        setMode_(QStringLiteral("static"));
        plot_->setContinuous(false);
        running_ = false;
        QTimer::singleShot(int(waitS_ * 1000), this, [this] {
            running_ = true;
            plot_->setContinuous(true);
            beginRow();
        });
        return;
    }
    running_ = false;
    QJsonArray rows;
    for (const QJsonObject &r : collected_)
        rows.append(r);
    result_.insert(QStringLiteral("rows"), rows);
    QTimer::singleShot(0, this, [this] {
        plot_->setContinuous(false);
        plot_->setBeforeFrame({});
        setMode_(QStringLiteral("static"));
        emit finished();
    });
}

QString StartupCheck::resultText() const {
    QString out = QStringLiteral("%1 · %2\n\n%3 %4 %5 %6 %7 %8 %9\n")
                      .arg(result_.value("machine").toObject().value("gpu").toString(),
                           result_.value("machine").toObject().value("screen").toString())
                      .arg(QStringLiteral("when · mode"), -34)
                      .arg(QStringLiteral("frames"), 7)
                      .arg(QStringLiteral("fps"), 6)
                      .arg(QStringLiteral("1% low"), 7)
                      .arg(QStringLiteral("worst"), 9)
                      .arg(QStringLiteral(">25ms"), 6)
                      .arg(QStringLiteral(">50ms"), 6);
    for (const QJsonValue &v : result_.value("rows").toArray()) {
        const QJsonObject r = v.toObject();
        out += QStringLiteral("%1 %2 %3 %4 %5 %6 %7\n")
                   .arg((r.value("when").toString() + QStringLiteral(" · ") + r.value("mode").toString()), -34)
                   .arg(r.value("frames").toInt(), 7)
                   .arg(r.value("fps").toDouble(), 6, 'f', 0)
                   .arg(r.value("low_1").toDouble(), 7, 'f', 0)
                   .arg(QStringLiteral("%1 ms").arg(r.value("worst_ms").toDouble(), 0, 'f', 1), 9)
                   .arg(r.value("over_25ms").toInt(), 6)
                   .arg(r.value("over_50ms").toInt(), 6);
    }
    return out;
}

}  // namespace flowy::dev
