#include "dev/benchmark.h"

#include "app_info.h"
#include "dev/compare_1x.h"
#include "model/scene_file.h"
#include "plot/plot_widget.h"
#include "system_info.h"

#include <QDateTime>
#include <QGuiApplication>
#include <QJsonArray>
#include <QScreen>
#include <QSurfaceFormat>
#include <QTimer>

#include <cmath>
#include <filesystem>
#include <numbers>

namespace flowy::dev {

using physics::Element;
using physics::ElementType;
using plot::Rect;

namespace {

constexpr double SETTLE_S = 0.4;        // frames before a row is measured (scene just set)

Element make(ElementType t, std::initializer_list<std::pair<const char *, double>> values) {
    Element e = Element::make(t);
    for (const auto &[k, v] : values)
        e.set(k, v);
    return e;
}

// the same scenes as 1.x's scripts/benchmark.py (busy_scene, stress_scene, boxed_scene)
physics::Scene busyScene() {
    using T = ElementType;
    return {make(T::Uniform, {{"V", 1.0}, {"alpha", 10.0}}),
            make(T::Source, {{"m", 2.0}, {"x0", -2.5}, {"y0", 0.8}}),
            make(T::Source, {{"m", -2.0}, {"x0", -1.0}, {"y0", 0.8}}),
            make(T::Source, {{"m", 1.0}, {"x0", 2.0}, {"y0", -1.2}}),
            make(T::Vortex, {{"Gamma", 2.0}, {"x0", 1.5}, {"y0", 1.0}}),
            make(T::Vortex, {{"Gamma", -1.5}, {"x0", -2.0}, {"y0", -1.0}}),
            make(T::Doublet, {{"mu", 0.6}, {"x0", 0.5}, {"y0", -0.2}, {"delta", 10.0}}),
            make(T::Source, {{"m", -1.0}, {"x0", 3.0}, {"y0", 0.5}})};
}

physics::Scene stressScene() {
    using T = ElementType;
    return {make(T::Uniform, {{"V", 1.0}, {"alpha", 15.0}}),
            make(T::Source, {{"m", 2.0}, {"x0", -4.0}, {"y0", 1.5}}),
            make(T::Source, {{"m", -1.5}, {"x0", -3.0}, {"y0", -1.8}}),
            make(T::Source, {{"m", 1.2}, {"x0", 3.5}, {"y0", 2.0}}),
            make(T::Source, {{"m", -2.0}, {"x0", 4.0}, {"y0", -1.0}}),
            make(T::Source, {{"m", 0.8}, {"x0", 0.5}, {"y0", 2.4}}),
            make(T::Source, {{"m", -0.8}, {"x0", -0.5}, {"y0", -2.4}}),
            make(T::Vortex, {{"Gamma", 2.5}, {"x0", -2.0}, {"y0", 0.5}}),
            make(T::Vortex, {{"Gamma", -2.0}, {"x0", 2.0}, {"y0", -0.5}}),
            make(T::Vortex, {{"Gamma", 1.0}, {"x0", 0.0}, {"y0", 1.2}}),
            make(T::Vortex, {{"Gamma", -1.2}, {"x0", -1.0}, {"y0", -1.0}}),
            make(T::Doublet, {{"mu", 0.8}, {"x0", 0.0}, {"y0", 0.0}, {"delta", 15.0}}),
            make(T::Doublet, {{"mu", 0.4}, {"x0", -3.0}, {"y0", 0.0}, {"delta", 60.0}}),
            make(T::Doublet, {{"mu", 0.5}, {"x0", 3.0}, {"y0", 0.5}, {"delta", -30.0}}),
            make(T::Source, {{"m", 1.0}, {"x0", 1.5}, {"y0", -2.0}}),
            make(T::Vortex, {{"Gamma", 0.8}, {"x0", 2.8}, {"y0", 1.5}})};
}

physics::Scene boxedScene() {           // a lifting cylinder boxed in by 4 walls (1–4 fps in 1.x before 23.x)
    using T = ElementType;
    const double width = 3.56, height = 2.1;
    return {make(T::Doublet, {{"mu", 0.3}, {"x0", 0.2}, {"y0", 0.0}, {"delta", 0.0}}),
            make(T::Vortex, {{"Gamma", -2.0}}),
            make(T::Wall, {{"xw", 0.0}, {"yw", -height / 2}, {"theta_w", 0.0}, {"side", 0}}),
            make(T::Wall, {{"xw", 0.0}, {"yw", height / 2}, {"theta_w", 0.0}, {"side", 1}}),
            make(T::Wall, {{"xw", -width / 2}, {"yw", 0.0}, {"theta_w", 90.0}, {"side", 1}}),
            make(T::Wall, {{"xw", width / 2}, {"yw", 0.0}, {"theta_w", 90.0}, {"side", 0}})};
}

std::filesystem::path presetPath(const char *rel) {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t *>(repoDir().c_str())))
           / std::filesystem::path(std::u8string(reinterpret_cast<const char8_t *>(rel)));
}

QJsonValue num(const std::optional<double> &v) {
    return v ? QJsonValue(*v) : QJsonValue();
}

}  // namespace

std::vector<Benchmark::Scene> Benchmark::scenes() {
    std::vector<Scene> out;
    out.push_back({QStringLiteral("empty plot"), {}, plot::initialRange()});
    const std::pair<const char *, const char *> presets[] = {
        {"lifting cylinder", "presets/1 Verification cases (assignment)/08_lifting_cylinder.pflow"},
        {"Rankine oval", "presets/2 Bodies/02_rankine_oval.pflow"},
        {"channel", "presets/4 Walls/04_channel.pflow"},
        {"corner 270°", "presets/3 Sector flows/03_corner_270.pflow"},
    };
    for (const auto &[name, rel] : presets) {
        try {
            const auto doc = model::loadScene(presetPath(rel));
            Rect v = plot::fitRange(doc.elements);
            if (doc.view)
                v = {doc.view->x0, doc.view->x1, doc.view->y0, doc.view->y1};
            out.push_back({QString::fromUtf8(name), doc.elements, v});
        } catch (const std::exception &) {
            // (a preset missing from this copy of the repository: the row is left out)
        }
    }
    out.push_back({QStringLiteral("lifting cylinder boxed in by 4 walls"), boxedScene(), {-2.2, 2.2, -1.4, 1.4}});
    out.push_back({QStringLiteral("busy (8 elements)"), busyScene(), {-4.0, 4.0, -2.6, 2.6}});
    out.push_back({QStringLiteral("stress (16 elements)"), stressScene(), {-5.0, 5.0, -3.0, 3.0}});
    return out;
}

QStringList Benchmark::motions() {
    return {QStringLiteral("pan"), QStringLiteral("whip pan"), QStringLiteral("zoom 30× in / out"),
            QStringLiteral("deep zoom 10 000× in / out")};
}

Benchmark::Benchmark(plot::PlotWidget *plot, double secondsPerRow, QObject *parent)
    : QObject(parent), plot_(plot), seconds_(secondsPerRow), scenes_(scenes()), motions_(motions()) {}

double Benchmark::totalSeconds() const {
    return double(scenes_.size()) * double(motions_.size()) * (seconds_ + SETTLE_S);
}

void Benchmark::start() {
    running_ = true;
    savedElements_ = plot_->elements();
    savedView_ = plot_->viewModel().target();
    rows_.clear();
    scene_ = 0;
    motion_ = 0;
    const QScreen *s = plot_->screen();
    QJsonObject machine{
        {"program", QStringLiteral("%1 %2 (C++, %3, %4)")
                        .arg(QString::fromUtf8(app_info::APP_NAME), QString::fromUtf8(app_info::APP_VERSION),
                             buildType(), compilerName())},
        {"stage", QString::fromUtf8(app_info::STAGE)},
        {"qt", qtVersions()},
        {"threads", computeThreads()},
        {"screen", screenSummary()},
        {"screen_hz", s ? s->refreshRate() : 0.0},
        {"device_pixel_ratio", plot_->devicePixelRatioF()},
        {"gpu", plot_->gpuInfo().renderer},
        {"opengl", plot_->gpuInfo().version},
        {"frame_rate", QSurfaceFormat::defaultFormat().swapInterval() != 0 ? QStringLiteral("screen refresh (vsync)")
                                                                           : QStringLiteral("unlimited")},
        {"plot_px", QJsonArray{plot_->dataRect().width(), plot_->dataRect().height()}},
        {"seconds_per_row", seconds_},
        {"date", QDateTime::currentDateTime().toString(Qt::ISODate)},
        {"platform", QGuiApplication::platformName()},
    };
    result_ = QJsonObject{{"machine", machine}};
    plot_->setBeforeFrame([this] { frame(); });
    beginRow();
    plot_->setContinuous(true);
}

void Benchmark::beginRow() {
    const Scene &sc = scenes_[scene_];
    plot_->setElements(sc.elements);
    plot_->setView(sc.view);
    start_ = plot_->view();
    settling_ = true;
    phaseEnd_ = plot_->now() + SETTLE_S;
    emit progress(QStringLiteral("%1 · %2").arg(sc.name, motions_[motion_]));
}

void Benchmark::frame() {
    if (!running_)
        return;
    const double now = plot_->now();
    if (settling_) {
        if (now < phaseEnd_)
            return;
        settling_ = false;
        t0_ = now;
        scaleSum_ = 0.0;
        scaleCount_ = 0;
    }
    const double t = now - t0_;
    scaleSum_ += plot_->resolutionScale();
    ++scaleCount_;
    if (t >= seconds_) {
        endRow(now);
        return;
    }
    const double ph = t / seconds_;
    const double cx = start_.cx(), cy = start_.cy(), hw = 0.5 * start_.width(), hh = 0.5 * start_.height();
    const double pi = std::numbers::pi;
    double dx = 0, dy = 0, s = 1;
    switch (motion_) {
    case 0:                          // a hand dragging the plot: ±0.6 screen, 1 swing / 2.5 s
        dx = 0.6 * 2 * hw * std::sin(2 * pi * t / 2.5);
        dy = 0.2 * 2 * hh * std::sin(2 * pi * t / 5.0);
        break;
    case 1:                          // flung across: ±3 screens, 1 swing / 1.2 s (~16 screens / s)
        dx = 3.0 * 2 * hw * std::sin(2 * pi * t / 1.2);
        break;
    case 2:                          // in to 30× and out again (log scale), twice
        s = std::exp(-std::log(30.0) * std::sin(pi * std::fmod(2 * ph, 1.0)));
        break;
    default:                         // to the 10 000× limit and back, once
        s = std::exp(-std::log(plot::ZOOM_RANGE) * std::sin(pi * ph));
        break;
    }
    plot_->setView({cx + dx - hw * s, cx + dx + hw * s, cy + dy - hh * s, cy + dy + hh * s});
}

void Benchmark::endRow(double t1) {
    const plot::FrameSummary s = plot_->meter().summary(t0_, t1);
    const auto paint = plot_->meter().paintMedianMs();
    rows_.push_back(QJsonObject{{"scene", scenes_[scene_].name},
                                {"motion", motions_[motion_]},
                                {"frames", s.frames},
                                {"seconds", t1 - t0_},
                                {"fps", num(s.fps)},
                                {"low_1", num(s.low1)},
                                {"worst_ms", num(s.worstMs)},
                                {"below_45", num(s.below45)},
                                {"draw_ms", num(paint)},
                                {"resolution", scaleCount_ ? scaleSum_ / scaleCount_ : 1.0}});
    if (++motion_ >= motions_.size()) {
        motion_ = 0;
        ++scene_;
    }
    if (scene_ < scenes_.size()) {
        beginRow();
        return;
    }
    // done: the plot as it was
    running_ = false;
    QJsonArray rows;
    for (const auto &r : rows_)
        rows.append(r);
    result_.insert(QStringLiteral("rows"), rows);
    QTimer::singleShot(0, this, [this] {
        plot_->setContinuous(false);
        plot_->setBeforeFrame({});
        plot_->setElements(savedElements_);
        plot_->setView(savedView_);
        emit finished();
    });
}

QString Benchmark::resultText() const {
    QString out = QStringLiteral("%1\n%2 · %3\n\n")
                      .arg(result_.value("machine").toObject().value("gpu").toString(),
                           result_.value("machine").toObject().value("screen").toString(),
                           result_.value("machine").toObject().value("frame_rate").toString());
    out += QStringLiteral("%1 %2 %3 %4 %5 %6 %7\n")
               .arg(QStringLiteral("scene · motion"), -52)
               .arg(QStringLiteral("fps"), 6)
               .arg(QStringLiteral("1% low"), 7)
               .arg(QStringLiteral("worst"), 8)
               .arg(QStringLiteral("<45fps"), 7)
               .arg(QStringLiteral("draw"), 7)
               .arg(QStringLiteral("res."), 5);
    int good = 0, all = 0;
    double minLow = 1e300;
    for (const QJsonValue &v : result_.value("rows").toArray()) {
        const QJsonObject r = v.toObject();
        const double low = r.value("low_1").toDouble();
        ++all;
        good += low >= 45.0 ? 1 : 0;
        minLow = std::min(minLow, low);
        out += QStringLiteral("%1 %2 %3 %4 %5 %6 %7\n")
                   .arg((r.value("scene").toString() + QStringLiteral(" · ") + r.value("motion").toString()).left(52),
                        -52)
                   .arg(r.value("fps").toDouble(), 6, 'f', 0)
                   .arg(r.value("low_1").toDouble(), 7, 'f', 0)
                   .arg(QStringLiteral("%1 ms").arg(r.value("worst_ms").toDouble(), 0, 'f', 1), 8)
                   .arg(QStringLiteral("%1 %").arg(r.value("below_45").toDouble(), 0, 'f', 1), 7)
                   .arg(QStringLiteral("%1 ms").arg(r.value("draw_ms").toDouble(), 0, 'f', 2), 7)
                   .arg(QStringLiteral("%1%").arg(qRound(100 * r.value("resolution").toDouble())), 5);
    }
    out += QStringLiteral("\n%1 / %2 rows with a 1 % low of at least 45 fps (lowest: %3)")
               .arg(good)
               .arg(all)
               .arg(minLow, 0, 'f', 0);
    return out;
}

}  // namespace flowy::dev
