#include "window/main_window.h"

#include "app_info.h"
#include "chrome/header.h"
#include "dev/benchmark.h"
#include "dev/compare_1x.h"
#include "model/scene_file.h"
#include "physics/validation.h"
#include "plot/plot_widget.h"
#include "system_info.h"
#include "theme/theme.h"
#include "verify/report.h"

#include <mutex>

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QSlider>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLabel>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPushButton>
#include <QPainter>
#include <QScreen>
#include <QScrollArea>
#include <QSettings>
#include <QStatusBar>
#include <QSurfaceFormat>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

#include <cmath>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>   // (before dwmapi.h)
#include <dwmapi.h>
#endif

namespace flowy {

// Drafting paper behind everything: the window colour with a faint 24 px grid.
class PaperArea : public QWidget {
public:
    using QWidget::QWidget;
    void setTheme(const Theme *t) {
        theme_ = t;
        update();
    }

protected:
    void paintEvent(QPaintEvent *) override {
        if (!theme_)
            return;
        QPainter p(this);
        p.fillRect(rect(), theme_->color("window_bg"));
        p.setPen(QPen(theme_->color("paper_grid"), 1));
        const int step = int(layoutValue("paper_grid_px"));
        for (int x = 0; x < width(); x += step)
            p.drawLine(x, 0, x, height());
        for (int y = 0; y < height(); y += step)
            p.drawLine(0, y, width(), y);
    }

private:
    const Theme *theme_ = nullptr;
};

namespace {

// the card's "Same as 1.x" line: worked out once per run, in the background (it takes seconds since the stagnation
// points and the bodies are compared too, V2-10); the windows show "comparing …" until then (refreshLive picks it up).
// FLOWY_NO_1X_COMPARE: not at all (the tests: test_physics compares).
struct CompareState {
    std::mutex m;
    bool started = false, done = false;
    QString line;
};
CompareState &compareState() {
    static CompareState s;
    return s;
}
QString compareLineNow() {
    CompareState &s = compareState();
    std::lock_guard<std::mutex> g(s.m);
    if (qEnvironmentVariableIsSet("FLOWY_NO_1X_COMPARE"))
        return QStringLiteral("not compared in this run");
    if (!s.started) {
        s.started = true;
        QThreadPool::globalInstance()->start([] {
            const QString line = QString::fromStdString(dev::compareWith1x().oneLine());
            CompareState &st = compareState();
            std::lock_guard<std::mutex> g2(st.m);
            st.line = line;
            st.done = true;
        });
    }
    return s.done ? s.line : QStringLiteral("comparing … (Help → Compare with 1.x shows the details)");
}

QString g6(double x) {
    return QString::number(x, 'g', 6);
}
}  // namespace

MainWindow::MainWindow(const QString &themeName, QWidget *parent) : QMainWindow(parent) {
    setWindowTitle(QStringLiteral("%1 %2").arg(QString::fromUtf8(app_info::APP_NAME),
                                               QString::fromUtf8(app_info::APP_VERSION)));
    resize(1400, 860);
    paper_ = new PaperArea(this);
    setCentralWidget(paper_);
    auto *lay = new QVBoxLayout(paper_);
    lay->setContentsMargins(0, 0, 0, int(layoutValue("gap")));
    lay->setSpacing(0);
    header_ = new HeaderBar(paper_);
    lay->addWidget(header_);

    // the engine room card
    card_ = new QWidget(paper_);
    card_->setObjectName(QStringLiteral("Card"));
    card_->setAttribute(Qt::WA_StyledBackground);
    card_->setMaximumWidth(1600);
    auto *cardLay = new QVBoxLayout(card_);
    cardLay->setContentsMargins(18, 12, 18, 12);
    cardLay->setSpacing(8);
    cardTitle_ = new QLabel(QStringLiteral("Engine room — %1").arg(QString::fromUtf8(app_info::STAGE)), card_);
    cardTitle_->setFont(makeFont("heading", fontSize("heading_size_pt") + 2, QFont::Bold, true, 118));
    info_ = new QLabel(card_);
    info_->setFont(makeFont("mono", fontSize("mono_size_pt") - 0.5));
    info_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    plot_ = new plot::PlotWidget(card_);
    plot_->setMinimumSize(560, 300);
    plot_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    live_ = new QLabel(QStringLiteral("starting the graphics card …"), card_);
    live_->setFont(makeFont("mono", fontSize("mono_size_pt")));
    live_->setTextFormat(Qt::RichText);

    // right: the preset picker and the opened scene (its elements and the scene check)
    auto *side = new QWidget(card_);
    side->setFixedWidth(380);
    auto *sideLay = new QVBoxLayout(side);
    sideLay->setContentsMargins(0, 0, 0, 0);
    sideLay->setSpacing(8);
    presets_ = new QComboBox(side);
    presets_->setFont(makeFont("families", fontSize("size_pt")));
    presets_->setMaxVisibleItems(30);
    sideLay->addWidget(presets_);
    sideLay->addWidget(buildStreamControls(side));
    sideLay->addWidget(buildLayerControls(side));
    scene_ = new QLabel(side);
    scene_->setFont(makeFont("mono", fontSize("mono_size_pt") - 0.5));
    scene_->setTextFormat(Qt::RichText);
    scene_->setWordWrap(true);
    scene_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
    scene_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *sceneScroll = new QScrollArea(side);           // (a scene with many elements scrolls)
    sceneScroll->setWidget(scene_);
    sceneScroll->setWidgetResizable(true);
    sceneScroll->setFrameShape(QFrame::NoFrame);
    sceneScroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    sceneScroll->setStyleSheet(QStringLiteral("QScrollArea, QScrollArea > QWidget > QWidget { background: transparent; }"));
    sideLay->addWidget(sceneScroll, 1);

    auto *middle = new QHBoxLayout;
    middle->setSpacing(14);
    middle->addWidget(plot_, 1);
    middle->addWidget(side);
    cardLay->addWidget(cardTitle_);
    cardLay->addWidget(info_);
    cardLay->addLayout(middle, 1);
    cardLay->addWidget(live_);
    auto *row = new QHBoxLayout;
    row->setContentsMargins(int(layoutValue("gap")), 0, int(layoutValue("gap")), 0);
    row->addStretch(1);
    row->addWidget(card_, 100);
    row->addStretch(1);
    lay->addLayout(row, 1);

    status_ = new QLabel(QStringLiteral("%1 %2 · C++ · %3")
                             .arg(QString::fromUtf8(app_info::APP_NAME), QString::fromUtf8(app_info::APP_VERSION),
                                  QString::fromUtf8(app_info::STAGE)));
    status_->setFont(makeFont("mono", 9));
    statusBar()->addPermanentWidget(status_);

    connect(plot_, &plot::PlotWidget::gpuReady, this, &MainWindow::onGpuReady);
    connect(plot_, &plot::PlotWidget::zoomLimitReached, this, &MainWindow::zoomLimit);
    liveTimer_ = new QTimer(this);
    liveTimer_->setInterval(100);
    connect(liveTimer_, &QTimer::timeout, this, &MainWindow::refreshLive);
    liveTimer_->start();

    compareLine_ = compareLineNow();                // (in the background; refreshLive takes the result)
    buildMenus();
    fillPresets();
    connect(presets_, &QComboBox::activated, this, [this](int index) {
        const QString path = presets_->itemData(index).toString();
        if (!path.isEmpty())
            openScene(path);
    });
    applyTheme(Theme::byName(themeName));
}

MainWindow::~MainWindow() = default;

// ------------------------------------------------------------------------------------------------ scenes
void MainWindow::fillPresets() {
    presets_->clear();
    presets_->addItem(QStringLiteral("Presets: pick a scene …"));
    const QDir root(QString::fromUtf8(dev::repoDir().c_str()) + QStringLiteral("/presets"));
    for (const QString &folder : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QDir dir(root.filePath(folder));
        for (const QString &fn : dir.entryList({QStringLiteral("*.pflow")}, QDir::Files, QDir::Name))
            presets_->addItem(QStringLiteral("%1 · %2").arg(folder, QFileInfo(fn).completeBaseName()),
                              QFileInfo(dir.filePath(fn)).canonicalFilePath());
    }
}

void MainWindow::openScene(const QString &path) {
    try {
        sceneDoc_ = std::make_shared<model::SceneDocument>(
            model::loadScene(std::filesystem::path(path.toStdU16String())));
        sceneDocPath_ = path;
    } catch (const model::SceneFileError &e) {
        QMessageBox::warning(this, QStringLiteral("Open"), QString::fromUtf8(e.what()));
        return;
    }
    plot_->setElements(sceneDoc_->elements);
    applySceneSettings(*sceneDoc_);
    if (sceneDoc_->view)
        plot_->setView({sceneDoc_->view->x0, sceneDoc_->view->x1, sceneDoc_->view->y0, sceneDoc_->view->y1});
    else
        plot_->fitView();
    const int idx = presets_->findData(QFileInfo(path).canonicalFilePath());
    presets_->setCurrentIndex(idx >= 0 ? idx : 0);
    showScene();
}

void MainWindow::showScene() {
    if (!theme_)
        return;
    if (!sceneDoc_) {
        scene_->setText(QStringLiteral("<b>SCENE</b><br><span style='color:%1'>Pick a preset above or File → Open… a "
                                       ".pflow scene: its elements are drawn on the plot (symbols and walls) and "
                                       "listed here with the scene check, computed by the C++ physics.</span>")
                            .arg(theme_->value("text_muted")));
        return;
    }
    const model::SceneDocument &d = *sceneDoc_;
    QString html = QStringLiteral("<b>SCENE</b> &nbsp;%1<br><span style='color:%2'>%3</span><br><br>")
                       .arg(QString::fromStdString(d.title).toHtmlEscaped(), theme_->value("text_muted"),
                            QFileInfo(sceneDocPath_).fileName().toHtmlEscaped());
    for (size_t k = 0; k < d.elements.size(); ++k) {
        const physics::Element &e = d.elements[k];
        html += QStringLiteral("<span style='color:%1'>[%2] %3</span><br>&nbsp;&nbsp;%4<br>")
                    .arg(e.enabled ? theme_->value("text") : theme_->value("text_disabled"))
                    .arg(k + 1)
                    .arg(QString::fromUtf8(e.info().name).toHtmlEscaped(),
                         QString::fromStdString(physics::summary(e)).toHtmlEscaped());
    }
    const auto issues = physics::checkScene(d.elements);
    html += QStringLiteral("<br><b>SCENE CHECK</b><br>");
    if (issues.empty())
        html += QStringLiteral("OK: no errors, warnings or notes<br>");
    for (const auto &iss : issues) {
        const QString colour = iss.isError() ? theme_->value("danger") : theme_->value("text");
        html += QStringLiteral("<span style='color:%1'>%2%3: %4</span><br>")
                    .arg(colour, QString::fromLatin1(physics::severityName(iss.issue.severity)),
                         iss.index ? QStringLiteral(" [%1]").arg(*iss.index + 1) : QString(),
                         QString::fromStdString(iss.issue.message).toHtmlEscaped());
    }
    if (physics::imagesNeeded(d.elements)) {             // the method of images (V2-06)
        const physics::ImageSystem sys = physics::buildImageSystem(d.elements);
        const QString what = sys.periodic ? QStringLiteral("rows of images summed in closed form (a channel)")
                                          : QStringLiteral("%1 image%2").arg(sys.nImages).arg(sys.nImages == 1 ? "" : "s");
        html += QStringLiteral("<br><b>WALL IMAGES</b><br>%1, %2<br>")
                    .arg(what, sys.exact() ? QStringLiteral("exact") : QStringLiteral("only approximate"));
    }
    if (!d.warnings.empty()) {
        html += QStringLiteral("<br><b>FILE</b><br>");
        for (const auto &w : d.warnings)
            html += QString::fromStdString(w).toHtmlEscaped() + QStringLiteral("<br>");
    }
    scene_->setText(html);
}

void MainWindow::zoomLimit(bool closer) {
    statusBar()->showMessage(closer ? QStringLiteral("Zoom limit: 10 000× closer than Fit. Closer in, the flow only "
                                                     "looks straighter.")
                                    : QStringLiteral("Zoom limit: 10 000× wider than Fit. Further out, the scene is "
                                                     "only a dot."),
                             5000);
}

// ------------------------------------------------------------------------------------------------ streamlines
// 1.x's sliders (app/canvas/settings.py SLIDERS): density = 0.2 × position (1 … 10), line width = 0.6 + 0.4 × position,
// arrow density = 0.5 + 0.5 × position (1 … 5); "Direction arrows" (1.x app/panels.py)
QWidget *MainWindow::buildStreamControls(QWidget *parent) {
    auto *box = new QWidget(parent);
    auto *grid = new QGridLayout(box);
    grid->setContentsMargins(0, 4, 0, 4);
    grid->setHorizontalSpacing(10);
    grid->setVerticalSpacing(4);
    auto *title = new QLabel(QStringLiteral("<b>STREAMLINES</b>"), box);
    showLines_ = new QCheckBox(QStringLiteral("Show"), box);
    showLines_->setChecked(true);
    connect(showLines_, &QCheckBox::toggled, plot_, &plot::PlotWidget::setStreamlinesShown);
    grid->addWidget(title, 0, 0);
    grid->addWidget(showLines_, 0, 1, 1, 2, Qt::AlignRight);
    auto slider = [&](int row, const QString &name, int lo, int hi, QLabel *&value) {
        auto *label = new QLabel(name, box);
        auto *sl = new QSlider(Qt::Horizontal, box);
        sl->setRange(lo, hi);
        sl->setPageStep(1);
        value = new QLabel(box);
        value->setMinimumWidth(52);
        grid->addWidget(label, row, 0);
        grid->addWidget(sl, row, 1);
        grid->addWidget(value, row, 2);
        return sl;
    };
    density_ = slider(1, QStringLiteral("Density"), 1, 10, densityValue_);
    width_ = slider(2, QStringLiteral("Line width"), 1, 5, widthValue_);
    arrows_ = new QCheckBox(QStringLiteral("Direction arrows"), box);
    arrows_->setChecked(true);
    grid->addWidget(arrows_, 3, 0, 1, 3);
    arrowDensity_ = slider(4, QStringLiteral("Arrow density"), 1, 5, arrowDensityValue_);
    grid->setColumnStretch(1, 1);
    auto apply = [this] {
        plot::StreamSettings st = plot_->streamSettings();
        st.density = std::round(0.2 * density_->value() * 1e9) / 1e9;
        st.lineWidth = std::round((0.6 + 0.4 * width_->value()) * 1e9) / 1e9;
        st.arrows = arrows_->isChecked();
        st.arrowDensity = 0.5 + 0.5 * arrowDensity_->value();
        densityValue_->setText(QStringLiteral("%1×").arg(st.density, 0, 'g', 3));
        widthValue_->setText(QStringLiteral("%1 px").arg(st.lineWidth, 0, 'g', 3));
        arrowDensityValue_->setText(QStringLiteral("%1×").arg(st.arrowDensity, 0, 'g', 3));
        arrowDensity_->setEnabled(st.arrows);
        plot_->setStreamSettings(st);
    };
    connect(density_, &QSlider::valueChanged, this, apply);
    connect(width_, &QSlider::valueChanged, this, apply);
    connect(arrows_, &QCheckBox::toggled, this, apply);
    connect(arrowDensity_, &QSlider::valueChanged, this, apply);
    density_->setValue(5);                          // 1.x's defaults: density 1, line width 1.4 px, arrows on, 1×
    width_->setValue(2);
    arrowDensity_->setValue(1);
    apply();
    return box;
}

// 1.x Plot settings → Layers (app/canvas/canvas.py LAYERS, in its order); |V| and Cp bands are one or the other
QWidget *MainWindow::buildLayerControls(QWidget *parent) {
    auto *box = new QWidget(parent);
    auto *lay = new QVBoxLayout(box);
    lay->setContentsMargins(0, 4, 0, 4);
    lay->setSpacing(3);
    lay->addWidget(new QLabel(QStringLiteral("<b>LAYERS</b>"), box));
    showDividing_ = new QCheckBox(QStringLiteral("All dividing streamlines"), box);
    showStagnation_ = new QCheckBox(QStringLiteral("Stagnation points"), box);
    showStagnation_->setChecked(true);
    showDividing_->setToolTip(QStringLiteral("Those of a selected stagnation point (click it) are always shown"));
    lay->addWidget(showDividing_);
    lay->addWidget(showStagnation_);
    connect(showDividing_, &QCheckBox::toggled, plot_, &plot::PlotWidget::setAllDividingShown);
    connect(showStagnation_, &QCheckBox::toggled, plot_, &plot::PlotWidget::setStagnationShown);
    showPhi_ = new QCheckBox(QStringLiteral("Equipotential lines (φ)"), box);
    showSpeed_ = new QCheckBox(QStringLiteral("Speed |V| (color bands)"), box);
    showCp_ = new QCheckBox(QStringLiteral("Pressure coefficient Cp (color bands)"), box);
    showBodies_ = new QCheckBox(QStringLiteral("Solid bodies (filled)"), box);
    for (QCheckBox *c : {showPhi_, showSpeed_, showCp_, showBodies_})
        lay->addWidget(c);
    connect(showBodies_, &QCheckBox::toggled, plot_, &plot::PlotWidget::setBodiesShown);
    connect(showPhi_, &QCheckBox::toggled, plot_, &plot::PlotWidget::setEquipotentialsShown);
    auto mapChanged = [this](QCheckBox *on) {
        if (on->isChecked())                       // (one map at a time, as 1.x)
            (on == showSpeed_ ? showCp_ : showSpeed_)->setChecked(false);
        plot_->setMap(showSpeed_->isChecked() ? plot::MapKind::Speed
                      : showCp_->isChecked()  ? plot::MapKind::Cp
                                              : plot::MapKind::None);
    };
    connect(showSpeed_, &QCheckBox::toggled, this, [this, mapChanged] { mapChanged(showSpeed_); });
    connect(showCp_, &QCheckBox::toggled, this, [this, mapChanged] { mapChanged(showCp_); });
    return box;
}

void MainWindow::setFieldLayers(bool streamlines, bool equipotentials, plot::MapKind map, bool stagnation,
                                bool dividing, bool arrows, bool bodies) {
    showLines_->setChecked(streamlines);
    showBodies_->setChecked(bodies);
    arrows_->setChecked(arrows);
    showStagnation_->setChecked(stagnation);
    showDividing_->setChecked(dividing);
    showPhi_->setChecked(equipotentials);
    showSpeed_->setChecked(map == plot::MapKind::Speed);
    showCp_->setChecked(map == plot::MapKind::Cp);
}

void MainWindow::applySceneSettings(const model::SceneDocument &doc) {
    // the plot settings saved with a scene (1.x writes them all): those of the streamlines so far
    for (const auto &[key, v] : doc.settings) {
        if (v.isBool) {
            if (key == "show_arrows")
                arrows_->setChecked(v.b);
            continue;
        }
        if (key == "arrow_density")
            arrowDensity_->setValue(std::clamp(int(std::lround((v.x - 0.5) / 0.5)), 1, 5));
        if (key == "density")
            density_->setValue(std::clamp(int(std::lround(v.x / 0.2)), 1, 10));
        else if (key == "line_width")
            width_->setValue(std::clamp(int(std::lround((v.x - 0.6) / 0.4)), 1, 5));
    }
}

// ------------------------------------------------------------------------------------------------ state
void MainWindow::setMeterOn(bool on) {
    hudAction_->setChecked(on);                    // (toggled → the plot's meter)
    plot_->setHudVisible(on);
}

WindowState MainWindow::state() const {
    WindowState s;
    s.theme = theme_->name();
    s.scene = sceneDoc_;
    s.scenePath = sceneDocPath_;
    s.view = plot_->viewModel().target();
    s.hud = plot_->hudVisible();
    s.density = density_->value();
    s.lineWidth = width_->value();
    s.arrows = arrows_->isChecked();
    s.arrowDensity = arrowDensity_->value();
    s.streamlines = showLines_->isChecked();
    s.equipotentials = showPhi_->isChecked();
    s.stagnation = showStagnation_->isChecked();
    s.dividing = showDividing_->isChecked();
    s.bodies = showBodies_->isChecked();
    s.map = int(plot_->map());
    s.maximized = isMaximized();
    s.geometry = geometry();
    return s;
}

void MainWindow::restoreState(const WindowState &s) {
    applyTheme(Theme::byName(s.theme));
    sceneDoc_ = s.scene;
    sceneDocPath_ = s.scenePath;
    if (sceneDoc_)
        plot_->setElements(sceneDoc_->elements);
    plot_->setView(s.view);
    plot_->setHudVisible(s.hud);
    hudAction_->setChecked(s.hud);
    density_->setValue(s.density);
    width_->setValue(s.lineWidth);
    arrows_->setChecked(s.arrows);
    arrowDensity_->setValue(s.arrowDensity);
    showLines_->setChecked(s.streamlines);
    showPhi_->setChecked(s.equipotentials);
    showStagnation_->setChecked(s.stagnation);
    showDividing_->setChecked(s.dividing);
    showBodies_->setChecked(s.bodies);
    showSpeed_->setChecked(s.map == int(plot::MapKind::Speed));
    showCp_->setChecked(s.map == int(plot::MapKind::Cp));
    const int idx = presets_->findData(QFileInfo(s.scenePath).canonicalFilePath());
    presets_->setCurrentIndex(idx >= 0 ? idx : 0);
    if (!s.maximized)
        setGeometry(s.geometry);
    showScene();
}

// ------------------------------------------------------------------------------------------------ menus
void MainWindow::buildMenus() {
    QMenuBar *bar = header_->menuBar();
    QMenu *file = bar->addMenu(QStringLiteral("File"));
    QAction *open = file->addAction(QStringLiteral("Open…"));
    open->setShortcut(QKeySequence::Open);
    connect(open, &QAction::triggered, this, [this] {
        const QString start = sceneDocPath_.isEmpty()
                                  ? QString::fromUtf8(dev::repoDir().c_str()) + QStringLiteral("/presets")
                                  : QFileInfo(sceneDocPath_).absolutePath();
        const QString path = QFileDialog::getOpenFileName(this, QStringLiteral("Open a scene"), start,
                                                          QStringLiteral("Flowy scenes (*.pflow)"));
        if (!path.isEmpty())
            openScene(path);
    });
    QAction *saveAs = file->addAction(QStringLiteral("Save as…"));
    saveAs->setShortcut(QKeySequence::SaveAs);
    connect(saveAs, &QAction::triggered, this, [this] {
        if (!sceneDoc_) {
            QMessageBox::information(this, QStringLiteral("Save as"), QStringLiteral("Open a scene first."));
            return;
        }
        const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Save the scene as"), sceneDocPath_,
                                                          QStringLiteral("Flowy scenes (*.pflow)"));
        if (path.isEmpty())
            return;
        try {
            const plot::Rect v = plot_->view();                    // (the view as it is now, as 1.x saves it)
            sceneDoc_->view = model::View{v.x0, v.x1, v.y0, v.y1};
            model::saveScene(std::filesystem::path(path.toStdU16String()), *sceneDoc_);
            statusBar()->showMessage(QStringLiteral("Saved: %1").arg(QFileInfo(path).fileName()), 6000);
        } catch (const model::SceneFileError &e) {
            QMessageBox::warning(this, QStringLiteral("Save as"), QString::fromUtf8(e.what()));
        }
    });
    file->addSeparator();
    QAction *quit = file->addAction(QStringLiteral("Quit"));
    quit->setShortcut(QKeySequence(QStringLiteral("Ctrl+Q")));
    connect(quit, &QAction::triggered, this, &QWidget::close);

    QMenu *view = bar->addMenu(QStringLiteral("View"));
    QAction *fit = view->addAction(QStringLiteral("Fit view"));
    fit->setShortcut(QKeySequence(QStringLiteral("F")));
    connect(fit, &QAction::triggered, plot_, &plot::PlotWidget::fitView);
    hudAction_ = view->addAction(QStringLiteral("Frame rate meter"));
    hudAction_->setShortcut(QKeySequence(QStringLiteral("F3")));
    hudAction_->setCheckable(true);
    connect(hudAction_, &QAction::toggled, plot_, &plot::PlotWidget::setHudVisible);
    QMenu *rate = view->addMenu(QStringLiteral("Frame rate"));
    auto *rateGroup = new QActionGroup(this);
    const bool unlimited = QSurfaceFormat::defaultFormat().swapInterval() == 0;
    for (const bool u : {false, true}) {
        QAction *a = rate->addAction(u ? QStringLiteral("Unlimited (as fast as the graphics card can)")
                                       : QStringLiteral("Screen refresh (vsync)"));
        a->setCheckable(true);
        a->setChecked(u == unlimited);
        rateGroup->addAction(a);
        connect(a, &QAction::triggered, this, [this, u, unlimited] {
            if (u != unlimited)
                emit reopenRequested(u);       // (the window presents its frames with the setting it was made with)
        });
    }
    view->addSeparator();
    themeGroup_ = new QActionGroup(this);
    for (const char *name : {"light", "dark"}) {
        QAction *a = view->addAction(QStringLiteral("%1 theme").arg(QString::fromLatin1(name).at(0).toUpper()
                                                                    + QString::fromLatin1(name + 1)));
        a->setCheckable(true);
        a->setData(QString::fromLatin1(name));
        themeGroup_->addAction(a);
        connect(a, &QAction::triggered, this, [this, a] { applyTheme(Theme::byName(a->data().toString())); });
    }

    addActions({open, saveAs, quit, fit, hudAction_});    // (their keys work anywhere in the window, as in 1.x)

    QMenu *help = bar->addMenu(QStringLiteral("Help"));
    QAction *compare = help->addAction(QStringLiteral("Compare with 1.x…"));
    connect(compare, &QAction::triggered, this, [this] {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const dev::Report r = dev::compareWith1x();
        QApplication::restoreOverrideCursor();
        compareLine_ = QString::fromStdString(r.oneLine());
        {
            CompareState &st = compareState();
            std::lock_guard<std::mutex> g(st.m);
            st.started = st.done = true;                    // (the card keeps this run's result)
            st.line = compareLine_;
        }
        info_->setText(infoText());
        QMessageBox box(this);
        box.setWindowTitle(QStringLiteral("Compare with 1.x"));
        box.setIcon(r.ok() ? QMessageBox::Information : QMessageBox::Warning);
        box.setText(r.ok() ? QStringLiteral("The C++ program gives the same results as 1.x.")
                           : QStringLiteral("Some results differ from 1.x:"));
        box.setInformativeText(QStringLiteral("<pre style='font-family: \"%1\"'>%2</pre>")
                                   .arg(makeFont("mono", 9).family(), QString::fromStdString(r.text()).toHtmlEscaped()));
        box.exec();
    });
    QAction *verifyAction = help->addAction(QStringLiteral("Write the verification report…"));
    connect(verifyAction, &QAction::triggered, this, [this] {
        // (V2-12: `Flowy --verify DIR` from the window; the verification dialog with its explanations comes in V2-19)
        const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        const QString dir = QDir(docs).filePath(
            QStringLiteral("%1 verification/%2")
                .arg(QLatin1String(app_info::APP_NAME), QDateTime::currentDateTime().toString(QStringLiteral(
                                                            "yyyy-MM-dd_HH-mm-ss"))));
        QApplication::setOverrideCursor(Qt::WaitCursor);
        std::string lines;
        int code = 1;
        try {
            code = verify::run(dir, true, [&lines](const std::string &line) { lines += line + "\n"; });
        } catch (const std::exception &e) {
            lines += std::string("Stopped: ") + e.what() + "\n";
        }
        QApplication::restoreOverrideCursor();
        QMessageBox box(this);
        box.setWindowTitle(QStringLiteral("Verification report"));
        box.setIcon(code == 0 ? QMessageBox::Information : QMessageBox::Warning);
        box.setText(code == 0 ? QStringLiteral("Every check holds.") : QStringLiteral("Some checks FAILED."));
        box.setInformativeText(QStringLiteral("<pre style='font-family: \"%1\"'>%2</pre>")
                                   .arg(makeFont("mono", 9).family(), QString::fromStdString(lines).toHtmlEscaped()));
        QPushButton *open = box.addButton(QStringLiteral("Open the report"), QMessageBox::AcceptRole);
        box.addButton(QMessageBox::Close);
        box.exec();
        if (box.clickedButton() == open)
            QDesktopServices::openUrl(QUrl::fromLocalFile(dir + QStringLiteral("/verification.html")));
    });
    QAction *gpuCheck = help->addAction(QStringLiteral("Check the GPU against the CPU"));
    connect(gpuCheck, &QAction::triggered, this, [this] {
        // (V2-06d: the tests check the shader in a bare context; this checks it in the program's own, on this card)
        const plot::PlotWidget::GpuCheck c = plot_->checkGpuAgainstCpu();
        QMessageBox box(this);
        box.setWindowTitle(QStringLiteral("GPU against CPU"));
        if (!c.ran) {
            box.setIcon(QMessageBox::Information);
            box.setText(QStringLiteral("Not checked: %1.").arg(c.note));
        } else {
            const bool ok = c.differ <= c.pixels / 2000 && c.meanDiff < 1e-3;
            box.setIcon(ok ? QMessageBox::Information : QMessageBox::Warning);
            box.setText(ok ? QStringLiteral("The graphics card draws this view's layers as the CPU computes them.")
                           : QStringLiteral("The graphics card's picture differs from the CPU's."));
            box.setInformativeText(QStringLiteral("%1 pixels of this view compared: %2 differ (%3 %), mean "
                                                  "difference %4.\n%5")
                                       .arg(c.pixels)
                                       .arg(c.differ)
                                       .arg(100.0 * c.differ / c.pixels, 0, 'f', 3)
                                       .arg(c.meanDiff, 0, 'g', 3)
                                       .arg(plot_->gpuInfo().renderer));
        }
        box.exec();
    });
    QAction *gpuReport = help->addAction(QStringLiteral("Save a GPU report…"));
    connect(gpuReport, &QAction::triggered, this, [this] {
        // (V2-06e: what this card computes for the view on the screen, saved to send for a check)
        const QString docs = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        const QString dir = QDir(docs).filePath(
            QStringLiteral("%1 GPU report/%2")
                .arg(QLatin1String(app_info::APP_NAME), QDateTime::currentDateTime().toString(QStringLiteral(
                                                            "yyyy-MM-dd_HH-mm-ss"))));
        const plot::PlotWidget::GpuReport r = saveGpuReport(dir);
        QMessageBox box(this);
        box.setWindowTitle(QStringLiteral("GPU report"));
        if (!r.ran) {
            box.setIcon(QMessageBox::Information);
            box.setText(QStringLiteral("No report: %1.").arg(r.note));
            box.exec();
            return;
        }
        box.setIcon(r.same ? QMessageBox::Information : QMessageBox::Warning);
        box.setText(QStringLiteral("Saved in %1").arg(QDir::toNativeSeparators(dir)));
        box.setInformativeText(r.summary);
        QPushButton *open = box.addButton(QStringLiteral("Open the folder"), QMessageBox::AcceptRole);
        box.addButton(QMessageBox::Close);
        box.exec();
        if (box.clickedButton() == open)
            QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    });
    QAction *bench = help->addAction(QStringLiteral("Smoothness benchmark…"));
    connect(bench, &QAction::triggered, this, [this] {
        dev::Benchmark probe(plot_, 3.0);
        const auto answer = QMessageBox::question(
            this, QStringLiteral("Smoothness benchmark"),
            QStringLiteral("The plot is moved by itself for about %1 s (%2 scenes × 4 movements: pan, whip pan, "
                           "zoom 30×, deep zoom 10 000×), one new view every frame. Leave the mouse alone until "
                           "the results appear.\n\nFrame rate now: %3 (View → Frame rate).\n\nStart?")
                .arg(std::lround(probe.totalSeconds()))
                .arg(dev::Benchmark::scenes().size())
                .arg(QSurfaceFormat::defaultFormat().swapInterval() != 0 ? QStringLiteral("screen refresh")
                                                                         : QStringLiteral("unlimited")));
        if (answer == QMessageBox::Yes)
            runBenchmark(QString(), 3.0, false);
    });
    help->addSeparator();
    QAction *about = help->addAction(QStringLiteral("About %1").arg(QString::fromUtf8(app_info::APP_NAME)));
    connect(about, &QAction::triggered, this, [this] {
        QMessageBox::about(this, QStringLiteral("About %1").arg(QString::fromUtf8(app_info::APP_NAME)),
                           QStringLiteral("<b>%1 %2</b><br>%3<br><br>The C++ rewrite of Flowy (2.0), being built "
                                          "package by package (ROADMAP_V2.md).<br>%4")
                               .arg(QString::fromUtf8(app_info::APP_NAME), QString::fromUtf8(app_info::APP_VERSION),
                                    QString::fromUtf8(app_info::APP_SUBTITLE), infoText().toHtmlEscaped()
                                                                                   .replace('\n', "<br>")));
    });
}

plot::PlotWidget::GpuReport MainWindow::saveGpuReport(const QString &dir) {
    QDir().mkpath(dir);
    if (sceneDoc_) {
        try {
            model::SceneDocument doc = *sceneDoc_;                    // (a copy: the open scene stays as it is)
            const plot::Rect v = plot_->view();
            doc.view = model::View{v.x0, v.x1, v.y0, v.y1};
            model::saveScene(std::filesystem::path(QDir(dir).filePath(QStringLiteral("scene.pflow")).toStdU16String()),
                             doc);
        } catch (const model::SceneFileError &) {
            // (the report itself still has the frame)
        }
    }
    return plot_->saveGpuReport(dir);
}

void MainWindow::runBenchmark(const QString &fileIn, double secondsPerRow, bool quitAfter) {
    if (bench_)
        return;
    const QString file = !fileIn.isEmpty() ? fileIn
                                           : QCoreApplication::applicationDirPath()
                                                 + QStringLiteral("/benchmark-%1.json")
                                                       .arg(QDateTime::currentDateTime().toString(
                                                           QStringLiteral("yyyyMMdd-HHmmss")));
    const bool hud = plot_->hudVisible();
    plot_->setHudVisible(true);
    bench_ = new dev::Benchmark(plot_, secondsPerRow, this);
    connect(bench_, &dev::Benchmark::progress, this, [this](const QString &what) {
        statusBar()->showMessage(QStringLiteral("Benchmark: %1 …").arg(what));
    });
    connect(bench_, &dev::Benchmark::finished, this, [this, file, quitAfter, hud] {
        QFile f(file);
        const bool saved = f.open(QIODevice::WriteOnly)
                           && f.write(QJsonDocument(bench_->result()).toJson(QJsonDocument::Indented)) > 0;
        f.close();
        const QString text = bench_->resultText();
        bench_->deleteLater();
        bench_ = nullptr;
        plot_->setHudVisible(hud);
        statusBar()->showMessage(saved ? QStringLiteral("Benchmark saved: %1").arg(QDir::toNativeSeparators(file))
                                       : QStringLiteral("Benchmark: could not write %1").arg(file),
                                 15000);
        if (quitAfter) {
            QCoreApplication::exit(saved ? 0 : 1);
            return;
        }
        QMessageBox box(this);
        box.setWindowTitle(QStringLiteral("Smoothness benchmark"));
        box.setText(saved ? QStringLiteral("Saved to %1").arg(QDir::toNativeSeparators(file))
                          : QStringLiteral("Could not write %1").arg(QDir::toNativeSeparators(file)));
        box.setInformativeText(QStringLiteral("<pre style='font-family: \"%1\"'>%2</pre>")
                                   .arg(makeFont("mono", 9).family(), text.toHtmlEscaped()));
        box.exec();
    });
    bench_->start();
}

// ------------------------------------------------------------------------------------------------ look
void MainWindow::applyTheme(const Theme &theme) {
    theme_ = &theme;
    paper_->setTheme(&theme);
    header_->applyTheme(theme);
    plot_->applyTheme(theme);
    card_->setStyleSheet(QStringLiteral("QWidget#Card { background: %1; border: 1px solid %2; }"
                                        "QWidget#Card QLabel { color: %3; background: transparent; }")
                             .arg(theme.value("panel_bg"), theme.value("ink"), theme.value("text")));
    statusBar()->setStyleSheet(QStringLiteral("QStatusBar { background: %1; border-top: 1px solid %2; color: %3; }"
                                              "QStatusBar::item { border: none; }"
                                              "QStatusBar QLabel { padding: 0 10px; color: %3; }")
                                   .arg(theme.value("status_bg"), theme.value("border"), theme.value("text")));
    for (QAction *a : themeGroup_->actions())
        a->setChecked(a->data().toString() == theme.name());
    info_->setText(infoText());
    showScene();
    refreshLive();
    colourTitleBar();
}

QString MainWindow::infoText() const {
    QStringList rows;
    rows << QStringLiteral("Program      %1 %2 (C++, %3 build, %4) · Qt %5 · %6 threads")
                .arg(QString::fromUtf8(app_info::APP_NAME), QString::fromUtf8(app_info::APP_VERSION), buildType(),
                     compilerName(), qtVersions())
                .arg(computeThreads());
    rows << QStringLiteral("Screen       %1 · frames: %2 (View → Frame rate)")
                .arg(screenSummary(), QSurfaceFormat::defaultFormat().swapInterval() != 0
                                          ? QStringLiteral("screen refresh (vsync)")
                                          : QStringLiteral("unlimited"));
    rows << QStringLiteral("Graphics     %1").arg(gpuLine_.isEmpty() ? QStringLiteral("…") : gpuLine_);
    rows << QStringLiteral("Same as 1.x  %1").arg(compareLine_);
    return rows.join(QLatin1Char('\n'));
}

void MainWindow::onGpuReady(const GpuInfo &info) {
    gpuLine_ = info.ok ? QStringLiteral("%1 — OpenGL %2").arg(info.renderer, info.version)
                       : QStringLiteral("NO OpenGL 3.3: %1 (%2)").arg(info.renderer, info.error.left(120));
    info_->setText(infoText());
}

QString MainWindow::liveText() const {
    if (!theme_)
        return {};
    const QScreen *s = screen();
    const double hz = s ? s->refreshRate() : 60.0;
    plot::FrameMeter &meter = plot_->meter();
    const double now = plot_->now();
    const double fps = meter.fps(now);
    const plot::FrameSummary sum = meter.summary(now - 1.0, now, 0.5);
    QString frames;
    if (fps < 1.5) {
        frames = QStringLiteral("<span style='color:%1'>still</span>").arg(theme_->value("text_muted"));
    } else {
        const bool smooth = sum.low1.value_or(0.0) >= 45.0;
        frames = QStringLiteral("<span style='color:%1'><b>%2 fps</b></span> · worst %3 ms")
                     .arg(smooth ? theme_->value("text") : theme_->value("danger"))
                     .arg(fps, 0, 'f', 0)
                     .arg(sum.worstMs.value_or(0.0), 0, 'f', 1);
    }
    const plot::Rect v = plot_->view();
    QString text = QStringLiteral("%1 · screen %2 Hz &nbsp;|&nbsp; view centre (%3, %4), width %5, %6× Fit")
                       .arg(frames)
                       .arg(qRound(hz))
                       .arg(g6(v.cx()), g6(v.cy()), g6(v.width()))
                       .arg(QString::number(plot_->zoomVsFit(), 'g', 4));
    if (const auto c = plot_->cursorData())
        text += QStringLiteral(" &nbsp;|&nbsp; x = %1, y = %2").arg(g6(c->x()), g6(c->y()));
    return text;
}

void MainWindow::refreshLive() {
    if (theme_)
        live_->setText(liveText());
    if (const QString line = compareLineNow(); line != compareLine_ && theme_) {
        compareLine_ = line;
        info_->setText(infoText());
    }
}

void MainWindow::colourTitleBar() {
#ifdef Q_OS_WIN
    // Windows 11: the title bar in the plank's colours (caption 35, caption text 36, border 34)
    auto ref = [](const QColor &c) { return COLORREF(c.red() | (c.green() << 8) | (c.blue() << 16)); };
    const HWND hwnd = reinterpret_cast<HWND>(winId());
    const std::pair<DWORD, const char *> attrs[] = {{35, "plank"}, {36, "plank_text"}, {34, "plank_edge"}};
    for (const auto &[attr, key] : attrs) {
        const COLORREF c = ref(theme_->color(key));
        DwmSetWindowAttribute(hwnd, attr, &c, sizeof(c));
    }
#endif
}

}  // namespace flowy
