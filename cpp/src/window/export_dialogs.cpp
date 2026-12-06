#include "window/export_dialogs.h"

#include "chrome/cards.h"
#include "chrome/window_chrome.h"
#include "export/data_tables.h"
#include "export/video_writer.h"
#include "plot/plot_widget.h"
#include "theme/theme.h"

#include <QButtonGroup>
#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QJsonArray>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <cmath>

namespace flowy {

namespace {

const std::pair<const char *, const char *> FIGURE_FORMATS[] = {
    {"png", "PNG image"}, {"svg", "SVG (vector)"}, {"pdf", "PDF (vector)"}};
const std::pair<const char *, const char *> FIGURE_BACKGROUNDS[] = {
    {"paper", "Plot color"}, {"white", "White"}, {"transparent", "Transparent"}};
const std::pair<const char *, const char *> ANIMATION_FORMATS[] = {
    {"gif", "GIF (animated image)"}, {"mp4", "MP4 video (H.264)"}};
const std::pair<const char *, const char *> VIDEO_BACKGROUNDS[] = {{"paper", "Plot color"}, {"white", "White"}};
const std::pair<const char *, const char *> ANIMATION_VIEWS[] = {
    {"particles", "Particles"}, {"pulses", "Pulses along streamlines"}};
const int DURATIONS[] = {1, 2, 3, 5, 10};

std::vector<double> frameRates(const QString &fmt) {
    return fmt == QLatin1String("gif") ? std::vector<double>{20, 25} : std::vector<double>{24, 30, 60};
}
std::vector<double> scales(const QString &fmt) {
    return fmt == QLatin1String("gif") ? std::vector<double>{1, 1.5, 2} : std::vector<double>{1, 2, 3, 4};
}

QLabel *dialogTitle(const QString &text) {
    auto *l = new QLabel(text);
    l->setObjectName(QStringLiteral("DialogTitle"));
    return l;
}

QLabel *muted(const QString &text) {
    auto *l = new QLabel(text);
    l->setObjectName(QStringLiteral("Muted"));
    return l;
}

QComboBox *combo() { return themedCombo(new QComboBox()); }

void selectData(QComboBox *c, const QVariant &v) {
    int i = c->findData(v);
    if (i < 0 && v.canConvert<double>())         // (a number saved as 2 or 2.0)
        for (int k = 0; k < c->count(); ++k)
            if (std::abs(c->itemData(k).toDouble() - v.toDouble()) < 1e-9)
                i = k;
    c->setCurrentIndex(std::max(0, i));
}

QHBoxLayout *buttonRow(QDialog *dlg, QPushButton **okOut) {
    auto *row = new QHBoxLayout();
    row->addStretch(1);
    auto *cancel = new QPushButton(QStringLiteral("Cancel"));
    QObject::connect(cancel, &QPushButton::clicked, dlg, &QDialog::reject);
    auto *ok = new QPushButton(QStringLiteral("Export…"));
    ok->setDefault(true);
    makePrimary(ok);
    QObject::connect(ok, &QPushButton::clicked, dlg, &QDialog::accept);
    row->addWidget(cancel);
    row->addWidget(ok);
    if (okOut)
        *okOut = ok;
    return row;
}

QVBoxLayout *dialogLayout(QDialog *dlg) {
    auto *lay = new QVBoxLayout(dlg);
    lay->setContentsMargins(18, 16, 18, 14);
    lay->setSpacing(10);
    return lay;
}

QFormLayout *formLayout() {
    auto *form = new QFormLayout();
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(10);
    return form;
}

QString numberText(double v) { return QString::number(v, 'g', 6); }

bool isDark(const plot::PlotWidget &plot) { return plot.theme() && plot.theme()->name() != QLatin1String("light"); }

}  // namespace

QString backgroundKey(exporting::Background b) {
    switch (b) {
    case exporting::Background::White: return QStringLiteral("white");
    case exporting::Background::Transparent: return QStringLiteral("transparent");
    default: return QStringLiteral("paper");
    }
}

exporting::Background backgroundFromKey(const QString &key) {
    if (key == QLatin1String("white"))
        return exporting::Background::White;
    if (key == QLatin1String("transparent"))
        return exporting::Background::Transparent;
    return exporting::Background::Paper;
}

// ------------------------------------------------------------------------------------------------ figure
ExportFigureDialog::ExportFigureDialog(const plot::PlotWidget &plot, const QJsonObject &saved, QWidget *parent)
    : QDialog(parent), plot_(plot) {
    setWindowTitle(QStringLiteral("Export figure"));
    QVBoxLayout *lay = dialogLayout(this);
    lay->addWidget(dialogTitle(QStringLiteral("Export figure")));
    lay->addWidget(muted(QStringLiteral("The plot as shown (view, layers, selection), with its axes.")));
    QFormLayout *form = formLayout();
    auto *fmtRow = new QHBoxLayout();
    fmtRow->setSpacing(18);
    auto *group = new QButtonGroup(this);
    for (const auto &[key, text] : FIGURE_FORMATS) {
        auto *b = new QRadioButton(QString::fromUtf8(text));
        group->addButton(b);
        fmtRow->addWidget(b);
        formats_.insert(QLatin1String(key), b);
        connect(b, &QRadioButton::toggled, this, [this] { update(); });
    }
    fmtRow->addStretch(1);
    form->addRow(QStringLiteral("Format"), fmtRow);

    scale_ = combo();
    for (int k = 1; k <= 4; ++k)
        scale_->addItem(QStringLiteral("%1×").arg(k), double(k));
    connect(scale_, &QComboBox::currentIndexChanged, this, [this] { update(); });
    size_ = muted(QString());
    resRow_ = new QWidget();
    auto *res = new QHBoxLayout(resRow_);
    res->setContentsMargins(0, 0, 0, 0);
    res->addWidget(scale_);
    res->addWidget(size_, 1);
    form->addRow(QStringLiteral("Resolution"), resRow_);

    background_ = combo();
    for (const auto &[key, text] : FIGURE_BACKGROUNDS)
        background_->addItem(QString::fromUtf8(text), QLatin1String(key));
    form->addRow(QStringLiteral("Background"), background_);

    mirror_ = new QCheckBox(QStringLiteral("Axes on all four sides (plot area centered)"));
    mirror_->setToolTip(QStringLiteral("The figure gets the same axis bar on the top and the right as on the bottom and "
                                       "the left (only in the file; the screen does not change)"));
    mirrorNumbers_ = new QCheckBox(QStringLiteral("with numbers and axis titles"));
    connect(mirror_, &QCheckBox::toggled, this, [this] { update(); });
    form->addRow(QStringLiteral("Frame"), mirror_);
    form->addRow(QString(), mirrorNumbers_);
    light_ = new QCheckBox(QStringLiteral("Light colors (for printing)"));
    light_->setToolTip(QStringLiteral("The dark theme is exported with the colors of the light theme"));
    light_->setVisible(isDark(plot));
    form->addRow(QString(), light_);
    lay->addLayout(form);
    lay->addLayout(buttonRow(this, nullptr));

    setFormat(saved.value(QStringLiteral("format")).toString(QStringLiteral("png")));
    selectData(scale_, saved.value(QStringLiteral("scale")).toDouble(2));
    selectData(background_, saved.value(QStringLiteral("background")).toString(QStringLiteral("paper")));
    light_->setChecked(saved.value(QStringLiteral("light")).toBool(true));
    mirror_->setChecked(saved.value(QStringLiteral("mirror")).toBool(true));
    mirrorNumbers_->setChecked(saved.value(QStringLiteral("mirror_numbers")).toBool(true));
    update();
}

void ExportFigureDialog::setFormat(const QString &fmt) {
    (formats_.contains(fmt) ? formats_[fmt] : formats_[QStringLiteral("png")])->setChecked(true);
}

QString ExportFigureDialog::fmt() const {
    for (auto it = formats_.begin(); it != formats_.end(); ++it)
        if (it.value()->isChecked())
            return it.key();
    return QStringLiteral("png");
}

exporting::FigureOptions ExportFigureDialog::options() const {
    exporting::FigureOptions o;
    o.format = fmt();
    o.scale = scale_->currentData().toDouble();
    o.background = backgroundFromKey(background_->currentData().toString());
    o.light = light_->isChecked() && isDark(plot_);
    o.mirror = mirror_->isChecked();
    o.mirrorNumbers = mirrorNumbers_->isChecked();
    return o;
}

QJsonObject ExportFigureDialog::json() const {
    const exporting::FigureOptions o = options();
    return {{QStringLiteral("format"), o.format},
            {QStringLiteral("scale"), o.scale},
            {QStringLiteral("background"), backgroundKey(o.background)},
            {QStringLiteral("light"), light_->isChecked()},
            {QStringLiteral("mirror"), o.mirror},
            {QStringLiteral("mirror_numbers"), o.mirrorNumbers}};
}

QString ExportFigureDialog::sizeText() const { return size_->text(); }

void ExportFigureDialog::update() {
    if (!scale_ || !mirror_)
        return;
    const bool png = fmt() == QLatin1String("png");
    resRow_->setEnabled(png);
    mirrorNumbers_->setEnabled(mirror_->isChecked());
    const double k = scale_->currentData().toDouble();
    const bool m = mirror_->isChecked();
    size_->setText(png ? QStringLiteral("→ %1 × %2 px").arg(exporting::figurePixelsW(plot_, k, m))
                             .arg(exporting::figurePixelsH(plot_, k, m))
                       : QStringLiteral("vector: sharp at any size"));
}

// ------------------------------------------------------------------------------------------------ animation
ExportAnimationDialog::ExportAnimationDialog(const plot::PlotWidget &plot, bool animated, const QString &viewMode,
                                             const QJsonObject &saved, QWidget *parent)
    : QDialog(parent), plot_(plot), saved_(saved) {
    setWindowTitle(QStringLiteral("Export animation"));
    QVBoxLayout *lay = dialogLayout(this);
    lay->addWidget(dialogTitle(QStringLiteral("Export animation")));
    lay->addWidget(muted(QStringLiteral("The animation as shown (view, layers), with its axes, recorded frame by frame:\n"
                                        "it plays smoothly however fast this computer is.")));
    QFormLayout *form = formLayout();
    auto *fmtRow = new QHBoxLayout();
    fmtRow->setSpacing(18);
    auto *group = new QButtonGroup(this);
    for (const auto &[key, text] : ANIMATION_FORMATS) {
        auto *b = new QRadioButton(QString::fromUtf8(text));
        group->addButton(b);
        fmtRow->addWidget(b);
        formats_.insert(QLatin1String(key), b);
    }
    fmtRow->addStretch(1);
    form->addRow(QStringLiteral("Format"), fmtRow);

    view_ = combo();
    for (const auto &[key, text] : ANIMATION_VIEWS)
        view_->addItem(QString::fromUtf8(text), QLatin1String(key));
    view_->setToolTip(QStringLiteral("Which animation is recorded (the plot switches to it)"));
    form->addRow(QStringLiteral("Animation"), view_);
    duration_ = combo();
    for (int s : DURATIONS)
        duration_->addItem(QStringLiteral("%1 s").arg(s), s);
    form->addRow(QStringLiteral("Length"), duration_);
    fps_ = combo();
    form->addRow(QStringLiteral("Frame rate"), fps_);
    scale_ = combo();
    size_ = muted(QString());
    auto *res = new QHBoxLayout();
    res->setContentsMargins(0, 0, 0, 0);
    res->addWidget(scale_);
    res->addWidget(size_, 1);
    form->addRow(QStringLiteral("Resolution"), res);
    background_ = combo();
    for (const auto &[key, text] : VIDEO_BACKGROUNDS)
        background_->addItem(QString::fromUtf8(text), QLatin1String(key));
    form->addRow(QStringLiteral("Background"), background_);
    mirror_ = new QCheckBox(QStringLiteral("Axes on all four sides (plot area centered)"));
    mirrorNumbers_ = new QCheckBox(QStringLiteral("with numbers and axis titles"));
    connect(mirror_, &QCheckBox::toggled, this, [this] { update(); });
    form->addRow(QStringLiteral("Frame"), mirror_);
    form->addRow(QString(), mirrorNumbers_);
    light_ = new QCheckBox(QStringLiteral("Light colors"));
    light_->setToolTip(QStringLiteral("The dark theme is exported with the colors of the light theme"));
    light_->setVisible(isDark(plot));
    form->addRow(QString(), light_);
    lay->addLayout(form);
    info_ = muted(QString());
    info_->setWordWrap(true);
    lay->addWidget(info_);
    lay->addLayout(buttonRow(this, &ok_));

    (formats_.value(saved.value(QStringLiteral("format")).toString(QStringLiteral("mp4")), formats_[QStringLiteral("mp4")]))
        ->setChecked(true);
    selectData(view_, animated ? viewMode : saved.value(QStringLiteral("view")).toString(QStringLiteral("particles")));
    selectData(duration_, saved.value(QStringLiteral("seconds")).toInt(3));
    selectData(background_, saved.value(QStringLiteral("background")).toString(QStringLiteral("paper")));
    light_->setChecked(saved.value(QStringLiteral("light")).toBool(true));
    mirror_->setChecked(saved.value(QStringLiteral("mirror")).toBool(true));
    mirrorNumbers_->setChecked(saved.value(QStringLiteral("mirror_numbers")).toBool(true));
    fillFormatChoices();
    for (QRadioButton *b : std::as_const(formats_))
        connect(b, &QRadioButton::toggled, this, [this](bool on) {
            if (on) {
                fillFormatChoices();
                update();
            }
        });
    for (QComboBox *c : {duration_, fps_, scale_})
        connect(c, &QComboBox::currentIndexChanged, this, [this] { update(); });
    update();
}

QString ExportAnimationDialog::fmt() const {
    for (auto it = formats_.begin(); it != formats_.end(); ++it)
        if (it.value()->isChecked())
            return it.key();
    return QStringLiteral("mp4");
}

void ExportAnimationDialog::setFormat(const QString &fmt) {
    if (formats_.contains(fmt))
        formats_[fmt]->setChecked(true);
}
void ExportAnimationDialog::setSeconds(int s) { selectData(duration_, s); }
void ExportAnimationDialog::setFps(int fps) { selectData(fps_, double(fps)); }
void ExportAnimationDialog::setScale(double k) { selectData(scale_, k); }
QString ExportAnimationDialog::infoText() const { return info_->text(); }
bool ExportAnimationDialog::canExport() const { return ok_->isEnabled(); }
QString ExportAnimationDialog::view() const { return view_->currentData().toString(); }

void ExportAnimationDialog::fillFormatChoices() {
    // the frame rates and resolutions of the chosen format (the last choice of that format)
    const QString f = fmt();
    const QJsonObject last = saved_.value(f).toObject();
    const bool gif = f == QLatin1String("gif");
    struct Choice {
        QComboBox *c;
        std::vector<double> values;
        const char *unit;
        const char *key;
        double fallback;
    };
    for (const Choice &ch : {Choice{fps_, frameRates(f), " fps", "fps", gif ? 25.0 : 30.0},
                             Choice{scale_, scales(f), "×", "scale", gif ? 1.0 : 2.0}}) {
        ch.c->blockSignals(true);
        ch.c->clear();
        for (double v : ch.values)
            ch.c->addItem(numberText(v) + QString::fromUtf8(ch.unit), v);
        selectData(ch.c, last.value(QLatin1String(ch.key)).toDouble(ch.fallback));
        ch.c->blockSignals(false);
    }
}

exporting::AnimationOptions ExportAnimationDialog::options() const {
    exporting::AnimationOptions o;
    o.format = fmt();
    o.seconds = duration_->currentData().toInt();
    o.fps = int(std::lround(fps_->currentData().toDouble()));
    o.scale = scale_->currentData().toDouble();
    o.background = backgroundFromKey(background_->currentData().toString());
    o.light = light_->isChecked() && isDark(plot_);
    o.mirror = mirror_->isChecked();
    o.mirrorNumbers = mirrorNumbers_->isChecked();
    return o;
}

QJsonObject ExportAnimationDialog::json() const {
    const exporting::AnimationOptions o = options();
    QJsonObject j = {{QStringLiteral("format"), o.format},
                     {QStringLiteral("view"), view()},
                     {QStringLiteral("seconds"), o.seconds},
                     {QStringLiteral("fps"), o.fps},
                     {QStringLiteral("scale"), o.scale},
                     {QStringLiteral("background"), backgroundKey(o.background)},
                     {QStringLiteral("light"), light_->isChecked()},
                     {QStringLiteral("mirror"), o.mirror},
                     {QStringLiteral("mirror_numbers"), o.mirrorNumbers}};
    for (const QString &f : {QStringLiteral("gif"), QStringLiteral("mp4")})
        if (saved_.contains(f))
            j.insert(f, saved_.value(f));
    j.insert(o.format, QJsonObject{{QStringLiteral("fps"), o.fps}, {QStringLiteral("scale"), o.scale}});
    return j;
}

void ExportAnimationDialog::update() {
    if (!info_ || !scale_ || scale_->count() == 0)
        return;
    mirrorNumbers_->setEnabled(mirror_->isChecked());
    const double k = scale_->currentData().toDouble();
    const bool m = mirror_->isChecked();
    int w = exporting::figurePixelsW(plot_, k, m), h = exporting::figurePixelsH(plot_, k, m);
    size_->setText(QStringLiteral("→ %1 × %2 px").arg(w - w % 2).arg(h - h % 2));
    const QString f = fmt();
    const int n = exporting::frameCount(duration_->currentData().toInt(), int(std::lround(fps_->currentData().toDouble())));
    const bool noFfmpeg = f == QLatin1String("mp4") && exporting::findFfmpeg().isEmpty();
    if (noFfmpeg)
        info_->setText(QStringLiteral("⚠  MP4 needs ffmpeg, which comes with the program (ffmpeg.exe next to Flowy.exe) "
                                      "— it was not found. GIF works without it."));
    else if (f == QLatin1String("gif"))
        info_->setText(QStringLiteral("%1 frames. GIF files are large (a few MB per second); MP4 is about 10× smaller "
                                      "and sharper.").arg(n));
    else
        info_->setText(QStringLiteral("%1 frames, H.264: plays in every browser, PowerPoint and phone.").arg(n));
    ok_->setEnabled(!noFfmpeg);
}

// ------------------------------------------------------------------------------------------------ data
ExportDataDialog::ExportDataDialog(const QJsonObject &saved, QWidget *parent) : QDialog(parent) {
    setWindowTitle(QStringLiteral("Export data"));
    QVBoxLayout *lay = dialogLayout(this);
    lay->addWidget(dialogTitle(QStringLiteral("Export data (CSV)")));
    QLabel *note = muted(QStringLiteral("Several tables are written as separate files: name_elements.csv, "
                                        "name_field.csv …"));
    note->setWordWrap(true);
    lay->addWidget(note);
    QStringList chosen;
    const QJsonValue d = saved.value(QStringLiteral("datasets"));
    if (d.isArray())
        for (const QJsonValue &v : d.toArray())
            chosen << v.toString();
    else
        chosen = {QStringLiteral("elements"), QStringLiteral("stagnation")};
    for (const exporting::DataSet &s : exporting::dataSets()) {
        auto *c = new QCheckBox(QString::fromUtf8(s.text));
        c->setChecked(chosen.contains(QLatin1String(s.key)));
        connect(c, &QCheckBox::toggled, this, [this] { update(); });
        lay->addWidget(c);
        boxes_.insert(QLatin1String(s.key), c);
    }
    QFormLayout *form = formLayout();
    grid_ = new QSpinBox();
    grid_->setRange(11, 1001);
    grid_->setSingleStep(10);
    grid_->setValue(saved.value(QStringLiteral("grid")).toInt(101));
    grid_->setSuffix(QStringLiteral("  points across"));
    form->addRow(QStringLiteral("Field grid"), grid_);
    separator_ = combo();
    separator_->addItem(QStringLiteral("Comma  ,"), QStringLiteral(","));
    separator_->addItem(QStringLiteral("Semicolon ;  decimal comma  (Excel with Turkish settings)"), QStringLiteral(";"));
    selectData(separator_, saved.value(QStringLiteral("separator")).toString(QStringLiteral(",")));
    form->addRow(QStringLiteral("Separator"), separator_);
    lay->addLayout(form);
    lay->addLayout(buttonRow(this, &ok_));
    update();
}

QStringList ExportDataDialog::datasets() const {
    QStringList out;
    for (const exporting::DataSet &s : exporting::dataSets())   // (1.x's order)
        if (boxes_.value(QLatin1String(s.key))->isChecked())
            out << QLatin1String(s.key);
    return out;
}

int ExportDataDialog::grid() const { return grid_->value(); }
QChar ExportDataDialog::separator() const { return separator_->currentData().toString().at(0); }

QJsonObject ExportDataDialog::json() const {
    return {{QStringLiteral("datasets"), QJsonArray::fromStringList(datasets())},
            {QStringLiteral("grid"), grid()},
            {QStringLiteral("separator"), QString(separator())}};
}

void ExportDataDialog::setDatasets(const QStringList &keys) {
    for (auto it = boxes_.begin(); it != boxes_.end(); ++it)
        it.value()->setChecked(keys.contains(it.key()));
}

void ExportDataDialog::update() {
    if (!ok_ || !grid_)
        return;
    bool any = false;
    for (QCheckBox *c : std::as_const(boxes_))
        any = any || c->isChecked();
    ok_->setEnabled(any);
    grid_->setEnabled(boxes_.value(QStringLiteral("field"))->isChecked());
}

}  // namespace flowy
