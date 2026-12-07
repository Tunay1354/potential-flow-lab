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
    plot_->setFrameLog(true);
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
    // the late frames (> 25 ms) and why: what the frame log saw in each of them
    using PW = plot::PlotWidget;
    std::vector<PW::FrameRecord> rec;
    for (const PW::FrameRecord &r : plot_->frameLog())
        if (r.t > t0_ && r.t <= t1 + 1e-9)
            rec.push_back(r);
    QJsonObject causes{{"background result in the window's thread", 0}, {"drawing on the processor", 0},
                       {"graphics card", 0}, {"waiting (window / driver)", 0}};
    QJsonArray slowest;
    std::vector<PW::FrameRecord> slow;
    for (const PW::FrameRecord &r : rec)
        if (r.intervalMs > 25.0)
            slow.push_back(r);
    auto cause = [](const PW::FrameRecord &r) {
        if (r.handlerMs > 8.0)
            return QStringLiteral("background result in the window's thread");
        if (r.paintMs > 0.5 * r.intervalMs)
            return QStringLiteral("drawing on the processor");
        if (r.gpuMs > 0.5 * r.intervalMs)
            return QStringLiteral("graphics card");
        return QStringLiteral("waiting (window / driver)");
    };
    for (const PW::FrameRecord &r : slow) {
        const QString c = cause(r);
        causes[c] = causes[c].toInt() + 1;
    }
    std::sort(slow.begin(), slow.end(), [](const auto &a, const auto &b) { return a.intervalMs > b.intervalMs; });
    for (size_t i = 0; i < std::min<size_t>(5, slow.size()); ++i) {
        const PW::FrameRecord &r = slow[i];
        slowest.append(QJsonObject{{"at_s", r.t - t0_}, {"frame_ms", r.intervalMs}, {"paint_ms", r.paintMs},
                                   {"gpu_ms", r.gpuMs}, {"resolution", r.scale}, {"handled_ms", r.handlerMs},
                                   {"events", PW::eventNames(r.events)}, {"cause", cause(r)}});
    }
    plot_->setFrameLog(false);
    collected_.push_back(QJsonObject{{"when", pass_ == 0 ? QStringLiteral("right after the start")
                                                         : QStringLiteral("%1 s later").arg(waitS_, 0, 'f', 0)},
                                     {"mode", QLatin1String(MODES[row_])},
                                     {"frames", int(n)},
                                     {"fps", n / std::max(1e-9, t1 - t0_)},
                                     {"low_1", low},
                                     {"worst_ms", worst},
                                     {"over_25ms", over(25.0)},
                                     {"over_50ms", over(50.0)},
                                     {"late_causes", causes},
                                     {"slowest", slowest}});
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
    // why the late frames were late (the frame log)
    out += QStringLiteral("\nLate frames (> 25 ms) and why:\n");
    for (const QJsonValue &v : result_.value("rows").toArray()) {
        const QJsonObject r = v.toObject();
        QStringList parts;
        const QJsonObject c = r.value("late_causes").toObject();
        for (auto it = c.begin(); it != c.end(); ++it)
            if (it.value().toInt() > 0)
                parts << QStringLiteral("%1 × %2").arg(it.value().toInt()).arg(it.key());
        out += QStringLiteral("%1 · %2: %3\n")
                   .arg(r.value("when").toString(), r.value("mode").toString(),
                        parts.isEmpty() ? QStringLiteral("none") : parts.join(QStringLiteral("; ")));
        for (const QJsonValue &sv : r.value("slowest").toArray()) {
            const QJsonObject f = sv.toObject();
            out += QStringLiteral("    at %1 s: %2 ms (draw %3, card %4, handled %5 ms%6, resolution %7 %)\n")
                       .arg(f.value("at_s").toDouble(), 0, 'f', 2)
                       .arg(f.value("frame_ms").toDouble(), 0, 'f', 1)
                       .arg(f.value("paint_ms").toDouble(), 0, 'f', 1)
                       .arg(f.value("gpu_ms").toDouble(), 0, 'f', 1)
                       .arg(f.value("handled_ms").toDouble(), 0, 'f', 1)
                       .arg(f.value("events").toString().isEmpty() ? QString()
                                                                   : QStringLiteral(": ") + f.value("events").toString())
                       .arg(qRound(100 * f.value("resolution").toDouble()));
        }
    }
    return out;
}

}  // namespace flowy::dev
