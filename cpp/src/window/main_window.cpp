#include "window/main_window.h"

#include "app_info.h"
#include "chrome/cards.h"
#include "chrome/header.h"
#include "chrome/icons.h"
#include "chrome/palette.h"
#include "dev/benchmark.h"
#include "dev/compare_1x.h"
#include "model/scene_file.h"
#include "physics/field.h"
#include "physics/validation.h"
#include "plot/frame_meter.h"
#include "plot/plot_widget.h"
#include "system_info.h"
#include "theme/stylesheet.h"
#include "theme/theme.h"
#include "verify/report.h"
#include "window/gpu_panel.h"
#include "window/panels.h"
#include "window/plot_card.h"

#include <mutex>

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QDockWidget>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QLabel>
#include <QLayout>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QSettings>
#include <QSlider>
#include <QStandardPaths>
#include <QStatusBar>
#include <QSurfaceFormat>
#include <QThreadPool>
#include <QTimer>
#include <QToolButton>
#include <QTreeWidget>
#include <QUrl>

#include <cmath>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>   // (before dwmapi.h)
#include <dwmapi.h>
#endif

namespace flowy {

namespace {

constexpr int LAYOUT_STATE_VERSION = 2013;      // bump when the dock layout changes (an old saved layout is ignored)
constexpr int DEFAULT_ELEMENTS_HEIGHT = 260;    // px: the Elements panel of the default layout

QSettings settings() {
    return QSettings(QString::fromUtf8(app_info::ORGANIZATION), QString::fromUtf8(app_info::SETTINGS_NAME));
}

QString later(const char *package) {
    return QStringLiteral("Comes with %1 (Flowy 2.0 is built package by package)").arg(QLatin1String(package));
}

QAction *disabledAction(QMenu *m, const QString &text, const char *package) {
    QAction *a = m->addAction(text);
    a->setEnabled(false);
    a->setToolTip(later(package));
    a->setStatusTip(later(package));
    return a;
}

// the "Same as 1.x" line: worked out once per run, in the background (it takes seconds); "comparing …" until then.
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
    return s.done ? s.line : QStringLiteral("comparing … (Help → Developer → Compare with 1.x shows the details)");
}

QString count(int n, const char *word) {
    return QStringLiteral("%1 %2%3").arg(n).arg(QLatin1String(word)).arg(n > 1 ? QStringLiteral("s") : QString());
}

QString fixed(double v, int width = 7) {           // 1.x f"{v:7.3f}"
    return QStringLiteral("%1").arg(v, width, 'f', 3);
}

// the element types in the palette's order, with their short names (1.x PALETTE_NAMES) and specs
struct PaletteType {
    const char *key, *shortName, *name, *description;
};
const PaletteType PALETTE[] = {
    {"uniform", "Uniform", "Uniform flow",
     "Freestream of speed V∞ at angle α measured from the +x axis. α = 90° gives a vertical flow."},
    {"source", "Source", "Source / sink",
     "Strength |m| = volume flow rate per unit depth. A source pushes fluid out (m > 0), a sink pulls it in (m < 0)."},
    {"vortex", "Vortex", "Vortex",
     "Point vortex with circulation |Γ|. Counter-clockwise rotation is Γ > 0, clockwise is Γ < 0 (course convention)."},
    {"doublet", "Doublet", "Doublet",
     "Doublet of strength μ (μ = mε/π). δ rotates the doublet axis; δ = 0 is the orientation used in the course notes."},
    {"sector", "Sector", "Sector (wedge) flow",
     "Flow inside a wedge with vertex z₀; the walls are at θ₁ and θ₂ and the opening angle β = θ₂ − θ₁ is measured "
     "counter-clockwise (0° < β ≤ 360°). Only defined inside the wedge."},
    {"wall", "Wall", "Symmetry wall",
     "Straight impermeable wall (V·n = 0) enforced with the method of images. Fluid exists only on the chosen side."},
};

}  // namespace

// ------------------------------------------------------------------------------------------------ building
MainWindow::MainWindow(const QString &themeName, QWidget *parent) : QMainWindow(parent) {
    resize(int(layoutValue("window_size.0")), int(layoutValue("window_size.1")));
    // header: the wooden plank (logo, name, file, GPU box) + the ruler with the menus
    header_ = new HeaderBar(this);
    setMenuWidget(header_);
    // the plot card on the paper, the element palette beside it
    card_ = new PlotCard(this);
    desk_ = new QWidget(this);
    auto *deskLay = new QHBoxLayout(desk_);
    const int g = int(layoutValue("gap"));
    deskLay->setContentsMargins(g, 0, g - 4, g);          // (4 = the dock separator)
    deskLay->setSpacing(g);
    deskLay->addWidget(card_, 1);
    setCentralWidget(desk_);
    // the side panels: left or right of the plot, stacked (no floating, no tabs); nested (a second column)
    setDockOptions(QMainWindow::AnimatedDocks | QMainWindow::AllowNestedDocks);
    elements_ = new ElementsPanel;
    dockElements_ = makeDock(QStringLiteral("Elements"), elements_);
    dockElements_->widget()->setMinimumHeight(int(layoutValue("elements_panel_min_height")));
    settings_ = new SettingsPanel;
    dockSettings_ = makeDock(QStringLiteral("Plot settings"), settings_);
    defaultDockLayout();
    gpuPanel_ = new GpuPanel(plot(), this);                // over the window's right part (not a side panel)

    buildPalette();
    buildMenus();
    buildStatusBar();
    connectPanels();

    connect(plot(), &plot::PlotWidget::gpuReady, this, &MainWindow::onGpuReady);
    connect(plot(), &plot::PlotWidget::zoomLimitReached, this, &MainWindow::zoomLimit);
    connect(plot(), &plot::PlotWidget::viewChanged, this, &MainWindow::updateViewTexts);
    connect(plot(), &plot::PlotWidget::cursorMoved, this, [this] { probe_->setText(probeText()); });
    liveTimer_ = new QTimer(this);
    liveTimer_->setInterval(250);
    connect(liveTimer_, &QTimer::timeout, this, &MainWindow::refreshLive);
    liveTimer_->start();

    compareLine_ = compareLineNow();                       // (in the background; refreshLive takes the result)
    applyTheme(Theme::byName(themeName));
    sceneChanged();
    updateViewTexts();
    restoreLayout();                                       // the panels as the user left them last time
}

MainWindow::~MainWindow() = default;

plot::PlotWidget *MainWindow::plot() const { return card_->plot(); }

QDockWidget *MainWindow::makeDock(const QString &title, QWidget *body) {
    // a side panel: a card with a double frame; its title bar (heading over a rule) moves it
    auto *d = new QDockWidget(title, this);
    d->setObjectName(title);
    d->setWidget(new PanelBody(body));
    d->setTitleBarWidget(new PanelTitle(title));
    d->setFeatures(QDockWidget::DockWidgetMovable | QDockWidget::DockWidgetClosable);    // no floating
    d->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);              // never above / below
    connect(d, &QDockWidget::dockLocationChanged, this, [this, d] { placeDockCard(d); });
    connect(d, &QDockWidget::topLevelChanged, this, [this, d] { placeDockCard(d); });
    addDockWidget(Qt::RightDockWidgetArea, d);
    placeDockCard(d);
    return d;
}

void MainWindow::placeDockCard(QDockWidget *d) {
    // the paper between the card and the window's edge, depending on where the dock is
    const int g = int(layoutValue("gap"));
    QMargins title, body;
    if (!d->isFloating()) {
        if (dockWidgetArea(d) == Qt::LeftDockWidgetArea) {
            title = {g, 0, 0, 0};
            body = {g, 0, 0, g};
        } else {
            title = {0, 0, g, 0};
            body = {0, 0, g, g};
        }
    }
    static_cast<DockPart *>(d->titleBarWidget())->setOuter(title);
    static_cast<DockPart *>(d->widget())->setOuter(body);
}

void MainWindow::defaultDockLayout() {
    // Elements above Plot settings on the right; the heights again once the window has its final size
    for (QDockWidget *d : {dockElements_, dockSettings_})
        removeDockWidget(d);
    addDockWidget(Qt::RightDockWidgetArea, dockElements_);
    addDockWidget(Qt::RightDockWidgetArea, dockSettings_);
    splitDockWidget(dockElements_, dockSettings_, Qt::Vertical);
    for (QDockWidget *d : {dockElements_, dockSettings_}) {
        d->show();
        placeDockCard(d);
    }
    const int w = int(layoutValue("right_panel_width"));
    resizeDocks({dockElements_, dockSettings_}, {w, w}, Qt::Horizontal);
    defaultHeights();
    layoutIsDefault_ = true;
}

void MainWindow::defaultHeights() {
    if (dockWidgetArea(dockElements_) != dockWidgetArea(dockSettings_))
        return;
    resizeDock(dockElements_, DEFAULT_ELEMENTS_HEIGHT, Qt::Vertical);
}

void MainWindow::resizeDock(QDockWidget *d, int size, Qt::Orientation o) {
    // resizeDocks, made exact: Qt shares the room out in its own way, so ask, look, correct (a few px)
    int ask = size;
    for (int i = 0; i < 4; ++i) {
        resizeDocks({d}, {ask}, o);
        if (!d->isVisible())
            return;
        layout()->activate();
        const int now = o == Qt::Vertical ? d->height() : d->width();
        if (std::abs(size - now) <= 1)
            return;
        ask += size - now;
    }
}

void MainWindow::resetLayout() {
    defaultDockLayout();
    setPaletteSide(QStringLiteral("left"));
    for (const QString &k : settings_->sectionKeys())
        settings_->setSectionVisible(k, true);
    QTimer::singleShot(0, this, [this] { defaultHeights(); });
    flash(QStringLiteral("Layout reset."));
}

void MainWindow::saveLayout() {
    QSettings s = settings();
    s.setValue(QStringLiteral("layout/version"), LAYOUT_STATE_VERSION);
    s.setValue(QStringLiteral("layout/state"), saveState(LAYOUT_STATE_VERSION));
    s.setValue(QStringLiteral("layout/palette_side"), paletteSide_);
    s.setValue(QStringLiteral("layout/hidden_sections"), settings_->hiddenSections().join(QLatin1Char(',')));
}

void MainWindow::restoreLayout() {
    // the panels, the palette's side and the hidden sections as saved when the window was closed; a missing, old or
    // invalid saved layout leaves the default one
    QSettings s = settings();
    if (s.value(QStringLiteral("layout/version")).toInt() != LAYOUT_STATE_VERSION)
        return;
    const QByteArray state = s.value(QStringLiteral("layout/state")).toByteArray();
    if (!state.isEmpty() && QMainWindow::restoreState(state, LAYOUT_STATE_VERSION)) {
        layoutIsDefault_ = false;
        for (QDockWidget *d : {dockElements_, dockSettings_}) {
            const Qt::DockWidgetArea a = dockWidgetArea(d);
            if (d->isFloating() || (a != Qt::LeftDockWidgetArea && a != Qt::RightDockWidgetArea)) {
                defaultDockLayout();               // never a forbidden place
                break;
            }
        }
        for (QDockWidget *d : {dockElements_, dockSettings_})
            placeDockCard(d);
    }
    setPaletteSide(s.value(QStringLiteral("layout/palette_side"), QStringLiteral("left")).toString());
    const QStringList hidden = s.value(QStringLiteral("layout/hidden_sections")).toString().split(QLatin1Char(','));
    for (const QString &k : settings_->sectionKeys())
        settings_->setSectionVisible(k, !hidden.contains(k));
}

void MainWindow::setPaletteSide(const QString &side) {
    const QString s = side == QLatin1String("right") ? side : QStringLiteral("left");
    auto *lay = static_cast<QHBoxLayout *>(desk_->layout());
    lay->removeWidget(palette_);
    lay->insertWidget(s == QLatin1String("left") ? 0 : 1, palette_);
    paletteSide_ = s;
}

// ------------------------------------------------------------------------------------------------ palette
void MainWindow::buildPalette() {
    palette_ = new ElementPalette(desk_);
    for (const PaletteType &t : PALETTE) {
        if (qstrcmp(t.key, "wall") == 0)
            palette_->addSeparator();             // walls are boundaries, not flows
        auto *act = new QAction(QString::fromLatin1(t.shortName), this);
        act->setObjectName(QStringLiteral("add.%1").arg(QLatin1String(t.key)));
        act->setToolTip(QStringLiteral("<b>%1</b><br>%2<br><i>%3</i>")
                            .arg(QString::fromUtf8(t.name), QString::fromUtf8(t.description), later("V2-14")));
        act->setEnabled(false);                   // (the Add dialog and dragging onto the plot: V2-14)
        palette_->addAction(act, QString::fromLatin1(t.key));
    }
    setPaletteSide(QStringLiteral("left"));
    drop_ = new DropIndicator(desk_);
    auto target = [this](QPoint global) {
        return desk_->mapFromGlobal(global).x() < desk_->width() / 2 ? QStringLiteral("left") : QStringLiteral("right");
    };
    auto slot = [this](const QString &side) {
        const QMargins m = desk_->layout()->contentsMargins();
        const int w = palette_->width(), h = desk_->height() - m.top() - m.bottom();
        const int x = side == QLatin1String("left") ? m.left() : desk_->width() - m.right() - w;
        return QRect(x, m.top(), w, h);
    };
    connect(palette_, &ElementPalette::dragMoved, this, [this, target, slot](QPoint g) {
        drop_->setGeometry(slot(target(g)));
        drop_->raise();
        drop_->show();
    });
    connect(palette_, &ElementPalette::dragFinished, this, [this, target](QPoint g) {
        drop_->hide();
        if (target(g) != paletteSide_)
            setPaletteSide(target(g));
    });
}

// ------------------------------------------------------------------------------------------------ menus
void MainWindow::buildMenus() {
    QMenuBar *bar = header_->menuBar();

    // File
    QMenu *file = bar->addMenu(QStringLiteral("&File"));
    disabledAction(file, QStringLiteral("New"), "V2-15")->setShortcut(QKeySequence::New);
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
    QMenu *recent = file->addMenu(QStringLiteral("Open recent"));
    disabledAction(recent, QStringLiteral("(recent files: V2-15)"), "V2-15");
    file->addSeparator();
    disabledAction(file, QStringLiteral("Save"), "V2-15")->setShortcut(QKeySequence::Save);
    QAction *saveAs = file->addAction(QStringLiteral("Save as…"));
    saveAs->setShortcuts({QKeySequence::SaveAs, QKeySequence(QStringLiteral("Ctrl+Shift+S"))});
    connect(saveAs, &QAction::triggered, this, [this] {
        if (!sceneDoc_) {
            QMessageBox::information(this, QStringLiteral("Save as"), QStringLiteral("Open a scene first."));
            return;
        }
        const QString start = sceneDocPath_.isEmpty() ? QString::fromStdString(sceneDoc_->title) + QStringLiteral(".pflow")
                                                      : sceneDocPath_;
        const QString path = QFileDialog::getSaveFileName(this, QStringLiteral("Save the scene as"), start,
                                                          QStringLiteral("Flowy scenes (*.pflow)"));
        if (path.isEmpty())
            return;
        try {
            const plot::Rect v = plot()->view();                    // (the view as it is now, as 1.x saves it)
            sceneDoc_->view = model::View{v.x0, v.x1, v.y0, v.y1};
            model::saveScene(std::filesystem::path(path.toStdU16String()), *sceneDoc_);
            sceneDocPath_ = path;
            modified_ = false;
            updateTitles();
            flash(QStringLiteral("Saved: %1").arg(QFileInfo(path).fileName()), 6000);
        } catch (const model::SceneFileError &e) {
            QMessageBox::warning(this, QStringLiteral("Save as"), QString::fromUtf8(e.what()));
        }
    });
    file->addSeparator();
    disabledAction(file, QStringLiteral("Export figure (PNG / SVG / PDF)…"), "V2-18");
    disabledAction(file, QStringLiteral("Export animation (GIF / MP4)…"), "V2-18");
    disabledAction(file, QStringLiteral("Export data (CSV)…"), "V2-18");
    file->addSeparator();
    disabledAction(file, QStringLiteral("Clear all"), "V2-14");
    file->addSeparator();
    QAction *quit = file->addAction(QStringLiteral("Exit"));
    quit->setShortcut(QKeySequence(QStringLiteral("Ctrl+Q")));
    connect(quit, &QAction::triggered, this, &QWidget::close);

    // Edit
    QMenu *edit = bar->addMenu(QStringLiteral("&Edit"));
    disabledAction(edit, QStringLiteral("Undo"), "V2-14")->setShortcut(QKeySequence::Undo);
    disabledAction(edit, QStringLiteral("Redo"), "V2-14")->setShortcut(QKeySequence::Redo);
    edit->addSeparator();
    disabledAction(edit, QStringLiteral("Edit selected element…\tEnter"), "V2-14");
    disabledAction(edit, QStringLiteral("Duplicate selected element"), "V2-14")->setShortcut(QKeySequence(QStringLiteral("Ctrl+D")));
    disabledAction(edit, QStringLiteral("Delete selected element\tDel"), "V2-14");
    edit->addSeparator();
    disabledAction(edit, QStringLiteral("Keyboard shortcuts…"), "V2-19");

    // Elements (rebuilt whenever the scene changes)
    elementsMenu_ = bar->addMenu(QStringLiteral("E&lements"));

    // View
    QMenu *view = bar->addMenu(QStringLiteral("&View"));
    QMenu *layers = view->addMenu(QStringLiteral("Layers"));
    for (const QString &key : settings_->layerKeys()) {        // the same switches as Plot settings → Layers
        QCheckBox *box = settings_->layer(key);
        QAction *a = layers->addAction(box->text());
        a->setCheckable(true);
        a->setChecked(box->isChecked());
        a->setEnabled(box->isEnabled());
        connect(a, &QAction::toggled, box, &QCheckBox::setChecked);
        connect(box, &QCheckBox::toggled, a, &QAction::setChecked);
        layerActions_.insert(key, a);
    }
    auto *viewModes = new QActionGroup(this);
    const std::pair<const char *, const char *> modes[] = {{"static", "Static streamlines"},
                                                           {"particles", "Particles (animated)"},
                                                           {"pulses", "Pulses along streamlines (animated)"}};
    for (const auto &[key, text] : modes) {
        QAction *a = view->addAction(QString::fromLatin1(text));
        a->setCheckable(true);
        a->setChecked(qstrcmp(key, "static") == 0);
        if (qstrcmp(key, "static") != 0) {
            a->setEnabled(false);
            a->setToolTip(later("V2-17"));
        }
        viewModes->addAction(a);
    }
    disabledAction(view, QStringLiteral("Pause animation"), "V2-17")->setShortcut(QKeySequence(QStringLiteral("Space")));
    view->addSeparator();
    QAction *fit = view->addAction(QStringLiteral("Fit view"));
    fit->setShortcut(QKeySequence(QStringLiteral("F")));
    connect(fit, &QAction::triggered, plot(), &plot::PlotWidget::fitView);
    QMenu *mouse = view->addMenu(QStringLiteral("Mouse mode"));
    auto *mouseGroup = new QActionGroup(this);
    const struct {
        const char *mode, *text, *key;
    } mouseModes[] = {{"select", "Select", "V"}, {"move", "Move elements", "M"}, {"pan", "Pan", "H"}};
    for (const auto &m : mouseModes) {
        const QString mode = QString::fromLatin1(m.mode);
        QAction *a = mouse->addAction(QString::fromLatin1(m.text));
        a->setCheckable(true);
        a->setChecked(mode == QLatin1String("select"));
        a->setShortcut(QKeySequence(QString::fromLatin1(m.key)));
        mouseGroup->addAction(a);
        modeActions_.insert(mode, a);
        if (mode == QLatin1String("move")) {
            a->setEnabled(false);
            a->setToolTip(later("V2-14"));
        }
        connect(a, &QAction::triggered, this, [this, mode] {
            if (QToolButton *b = card_->bar()->modeButton(mode))
                b->setChecked(true);
        });
        addAction(a);
    }
    view->addSeparator();
    QMenu *panels = view->addMenu(QStringLiteral("Panels"));
    panels->addAction(dockElements_->toggleViewAction());
    panels->addAction(dockSettings_->toggleViewAction());
    disabledAction(panels, QStringLiteral("Surface pressure"), "V2-16");
    QAction *gpuPanel = panels->addAction(QStringLiteral("Graphics card"));     // = the arrow beside the GPU box
    gpuPanel->setCheckable(true);
    connect(gpuPanel, &QAction::toggled, this, &MainWindow::setGpuPanelShown);
    connect(header_->plank()->gpuMore(), &QToolButton::toggled, gpuPanel, &QAction::setChecked);
    panels->addSeparator();
    QMenu *sections = panels->addMenu(QStringLiteral("Plot settings sections"));
    for (const QString &key : settings_->sectionKeys()) {
        QAction *a = sections->addAction(settings_->sectionTitle(key));
        a->setCheckable(true);
        a->setChecked(true);
        connect(a, &QAction::toggled, this, [this, key](bool on) { settings_->setSectionVisible(key, on); });
        sectionActions_.insert(key, a);
    }
    // the same menu opens with a right-click on the panel's title
    QWidget *settingsTitle = dockSettings_->titleBarWidget();
    settingsTitle->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(settingsTitle, &QWidget::customContextMenuRequested, this,
            [sections, settingsTitle](QPoint pos) { sections->exec(settingsTitle->mapToGlobal(pos)); });
    panels->addSeparator();
    connect(panels->addAction(QStringLiteral("Reset layout")), &QAction::triggered, this, &MainWindow::resetLayout);
    view->addSeparator();
    QMenu *themes = view->addMenu(QStringLiteral("Theme"));
    themeGroup_ = new QActionGroup(this);
    for (const char *name : {"light", "dark"}) {
        QAction *a = themes->addAction(name[0] == 'l' ? QStringLiteral("Light") : QStringLiteral("Dark"));
        a->setCheckable(true);
        a->setData(QString::fromLatin1(name));
        themeGroup_->addAction(a);
        connect(a, &QAction::triggered, this, [this, a] { applyTheme(Theme::byName(a->data().toString())); });
    }
    QAction *gpu = disabledAction(view, QStringLiteral("Draw with the graphics card (GPU)"), "V2-20");
    gpu->setCheckable(true);
    gpu->setChecked(true);
    hudAction_ = view->addAction(QStringLiteral("Frame rate meter"));
    hudAction_->setShortcut(QKeySequence(QStringLiteral("F3")));
    hudAction_->setCheckable(true);
    hudAction_->setToolTip(QStringLiteral("How smooth the plot is: frames per second, the 1 % low and the worst frame"));
    connect(hudAction_, &QAction::toggled, plot(), &plot::PlotWidget::setHudVisible);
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
    connect(gpuPanel_, &GpuPanel::frameRateChosen, this, [this, unlimited](bool u) {
        if (u != unlimited)
            emit reopenRequested(u);
    });
    QAction *beaver = disabledAction(view, QStringLiteral("Beaver"), "V2-21");
    beaver->setCheckable(true);

    // Presets: one section per group folder
    QMenu *presets = bar->addMenu(QStringLiteral("&Presets"));
    const QDir root(QString::fromUtf8(dev::repoDir().c_str()) + QStringLiteral("/presets"));
    bool first = true;
    for (const QString &folder : root.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name)) {
        const QDir dir(root.filePath(folder));
        QList<QPair<QString, QString>> items;
        for (const QString &fn : dir.entryList({QStringLiteral("*.pflow")}, QDir::Files, QDir::Name)) {
            const QString path = QFileInfo(dir.filePath(fn)).canonicalFilePath();
            QString title;
            try {
                title = QString::fromStdString(model::loadScene(std::filesystem::path(path.toStdU16String())).title);
            } catch (const model::SceneFileError &) {
                continue;
            }
            items.append({title.isEmpty() ? QFileInfo(fn).completeBaseName() : title, path});
        }
        if (items.isEmpty())
            continue;
        if (!first)
            presets->addSeparator();
        first = false;
        presets->addAction(QString(folder).remove(QRegularExpression(QStringLiteral("^\\d+\\s*"))))->setEnabled(false);
        for (const auto &[title, path] : items) {
            QAction *a = presets->addAction(QStringLiteral("    ") + title);
            connect(a, &QAction::triggered, this, [this, path] { openScene(path); });
        }
    }
    presets->addSeparator();
    connect(presets->addAction(QStringLiteral("Show presets folder")), &QAction::triggered, this,
            [root] { QDesktopServices::openUrl(QUrl::fromLocalFile(root.absolutePath())); });

    // Help
    QMenu *help = bar->addMenu(QStringLiteral("&Help"));
    disabledAction(help, QStringLiteral("User guide"), "V2-19")->setShortcut(QKeySequence(QStringLiteral("F1")));
    disabledAction(help, QStringLiteral("Sign conventions"), "V2-19");
    QAction *verifyAction = help->addAction(QStringLiteral("Write the verification report…"));
    verifyAction->setToolTip(QStringLiteral("Every check of the program against the theory (the dialog with the "
                                            "explanations: V2-19)"));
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
        QPushButton *openReport = box.addButton(QStringLiteral("Open the report"), QMessageBox::AcceptRole);
        box.addButton(QMessageBox::Close);
        box.exec();
        if (box.clickedButton() == openReport)
            QDesktopServices::openUrl(QUrl::fromLocalFile(dir + QStringLiteral("/verification.html")));
    });
    disabledAction(help, QStringLiteral("Keyboard shortcuts…"), "V2-19");
    QMenu *beaverMenu = help->addMenu(QStringLiteral("Beaver"));
    disabledAction(beaverMenu, QStringLiteral("Call the beaver (his menu)"), "V2-21");
    disabledAction(beaverMenu, QStringLiteral("Show me around (tour)"), "V2-22");
    disabledAction(beaverMenu, QStringLiteral("Questions && answers"), "V2-22");
    help->addSeparator();
    disabledAction(help, QStringLiteral("Open log folder"), "V2-15");
    disabledAction(help, QStringLiteral("Your computer…"), "V2-20");

    // (while 2.0 is built: the developer's tools)
    QMenu *devMenu = help->addMenu(QStringLiteral("Developer (2.0)"));
    QAction *compare = devMenu->addAction(QStringLiteral("Compare with 1.x…"));
    connect(compare, &QAction::triggered, this, [this] {
        QApplication::setOverrideCursor(Qt::WaitCursor);
        const dev::Report r = dev::compareWith1x();
        QApplication::restoreOverrideCursor();
        compareLine_ = QString::fromStdString(r.oneLine());
        {
            CompareState &st = compareState();
            std::lock_guard<std::mutex> lock(st.m);
            st.started = st.done = true;                    // (the panel keeps this run's result)
            st.line = compareLine_;
        }
        gpuPanel_->setBuildFacts(infoText());
        QMessageBox box(this);
        box.setWindowTitle(QStringLiteral("Compare with 1.x"));
        box.setIcon(r.ok() ? QMessageBox::Information : QMessageBox::Warning);
        box.setText(r.ok() ? QStringLiteral("The C++ program gives the same results as 1.x.")
                           : QStringLiteral("Some results differ from 1.x:"));
        box.setInformativeText(QStringLiteral("<pre style='font-family: \"%1\"'>%2</pre>")
                                   .arg(makeFont("mono", 9).family(), QString::fromStdString(r.text()).toHtmlEscaped()));
        box.exec();
    });
    QAction *gpuCheck = devMenu->addAction(QStringLiteral("Check the GPU against the CPU"));
    connect(gpuCheck, &QAction::triggered, this, [this] {
        // (V2-06d: the tests check the shader in a bare context; this checks it in the program's own, on this card)
        const plot::PlotWidget::GpuCheck c = plot()->checkGpuAgainstCpu();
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
                                       .arg(plot()->gpuInfo().renderer));
        }
        box.exec();
    });
    QAction *gpuReport = devMenu->addAction(QStringLiteral("Save a GPU report…"));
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
        QPushButton *openFolder = box.addButton(QStringLiteral("Open the folder"), QMessageBox::AcceptRole);
        box.addButton(QMessageBox::Close);
        box.exec();
        if (box.clickedButton() == openFolder)
            QDesktopServices::openUrl(QUrl::fromLocalFile(dir));
    });
    QAction *bench = devMenu->addAction(QStringLiteral("Smoothness benchmark…"));
    connect(bench, &QAction::triggered, this, [this] {
        dev::Benchmark probe(plot(), 3.0);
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
    QAction *about = help->addAction(QStringLiteral("About"));
    connect(about, &QAction::triggered, this, [this] {
        QMessageBox::about(this, QStringLiteral("About %1").arg(QString::fromUtf8(app_info::APP_NAME)),
                           QStringLiteral("<b>%1 %2</b><br>%3<br><br>The C++ rewrite of Flowy (2.0), being built "
                                          "package by package (ROADMAP_V2.md) — now: %4.<br><br>%5")
                               .arg(QString::fromUtf8(app_info::APP_NAME), QString::fromUtf8(app_info::APP_VERSION),
                                    QString::fromUtf8(app_info::APP_SUBTITLE), QString::fromUtf8(app_info::STAGE),
                                    infoText().toHtmlEscaped().replace('\n', QStringLiteral("<br>"))));
    });
    addActions({open, saveAs, quit, fit, hudAction_});    // (their keys work anywhere in the window, as in 1.x)
}

void MainWindow::rebuildElementsMenu() {
    // the Elements menu (asked for by the assignment): Add, then every element with its actions
    QMenu *m = elementsMenu_;
    m->clear();
    QMenu *add = m->addMenu(QStringLiteral("Add"));
    for (const PaletteType &t : PALETTE) {
        QAction *a = add->addAction(elementIcon(QString::fromLatin1(t.key), *theme_, 48),
                                    QString::fromUtf8(t.name) + QStringLiteral("…"));
        a->setEnabled(false);
        a->setToolTip(later("V2-14"));
    }
    m->addSeparator();
    const physics::Scene empty;
    const physics::Scene &els = sceneDoc_ ? sceneDoc_->elements : empty;
    m->addAction(els.empty() ? QStringLiteral("No elements — use Add or a preset") : QStringLiteral("Current elements:"))
        ->setEnabled(false);
    for (size_t row = 0; row < els.size(); ++row) {
        const physics::Element &e = els[row];
        const QString label = QStringLiteral("%1. %2   (%3)%4")
                                  .arg(row + 1)
                                  .arg(elementTitle(e), QString::fromStdString(physics::summary(e)),
                                       e.enabled ? QString() : QStringLiteral("   [hidden]"));
        QMenu *sub = m->addMenu(elementIcon(e, *theme_), label);
        disabledAction(sub, QStringLiteral("Edit…"), "V2-14");
        disabledAction(sub, QStringLiteral("Duplicate"), "V2-14");
        disabledAction(sub, e.enabled ? QStringLiteral("Hide") : QStringLiteral("Show"), "V2-14");
        sub->addSeparator();
        disabledAction(sub, QStringLiteral("Delete"), "V2-14");
    }
    m->addSeparator();
    disabledAction(m, QStringLiteral("Delete all elements"), "V2-14");
}

// ------------------------------------------------------------------------------------------------ status bar
void MainWindow::buildStatusBar() {
    QStatusBar *sb = statusBar();
    probe_ = new QLabel(QStringLiteral("Move the mouse over the plot"));
    probe_->setObjectName(QStringLiteral("ProbeLabel"));
    issue_ = new QToolButton;                       // (a click lists every issue: the popup comes with V2-15)
    issue_->setAutoRaise(true);
    issue_->setFocusPolicy(Qt::NoFocus);
    count_ = new QLabel;
    sb->addPermanentWidget(probe_);
    // a message gets the room of the probe text while it is shown
    connect(sb, &QStatusBar::messageChanged, this, [this](const QString &text) { probe_->setVisible(text.isEmpty()); });
    sb->addPermanentWidget(issue_);
    sb->addPermanentWidget(count_);
}

void MainWindow::flash(const QString &text, int ms) {
    statusBar()->showMessage(text, ms);
}

QString MainWindow::probeText() const {
    const auto c = plot()->cursorData();
    if (!c || !sceneDoc_)
        return QStringLiteral("Move the mouse over the plot");
    const physics::Scene &els = sceneDoc_->elements;
    const double x = c->x(), y = c->y();
    const physics::cplx z(x, y);
    const QString where = QStringLiteral("x = %1   y = %2   │   ").arg(fixed(x), fixed(y));
    const double upp = plot()->viewModel().unitsPerPixel();
    for (const physics::StagnationPoint &s : plot()->features().points)
        if (std::abs(s.z - z) < 6.0 * upp) {
            const double sx = std::round(s.z.real() * 1e4) / 1e4 + 0.0, sy = std::round(s.z.imag() * 1e4) / 1e4 + 0.0;
            return where + QStringLiteral("Stagnation point (%1, %2), %3")
                               .arg(sx, 0, 'f', 4)
                               .arg(sy, 0, 'f', 4)
                               .arg(QString::fromLatin1(physics::stagnationWhere(s.kind)));
        }
    const plot::Rect shown = plot()->viewModel().shown();
    for (const physics::cplx &p : physics::singularPoints(els))
        if (std::abs(z - p) < 0.5 * shown.width() / 200.0)
            return where + QStringLiteral("singular point (velocity → ∞)");
    if (!physics::inFluid(els, z))
        return where + QStringLiteral("outside the fluid region");
    const physics::cplx w = physics::complexVelocity(els, z);
    const double u = w.real(), v = -w.imag(), V = std::hypot(u, v);
    QString text = where + QStringLiteral("u = %1   v = %2   |V| = %3").arg(fixed(u), fixed(v), fixed(V));
    if (const auto vRef = physics::referenceSpeed(els))
        text += QStringLiteral("   Cp = %1").arg(fixed(1.0 - (V / *vRef) * (V / *vRef)));
    else
        text += QStringLiteral("   Cp: no V_ref");
    const physics::cplx F = physics::complexPotential(els, z);
    return text + QStringLiteral("   │   φ = %1   ψ = %2").arg(fixed(F.real()), fixed(F.imag()));
}

QString MainWindow::issueText() const { return issue_->text(); }

// ------------------------------------------------------------------------------------------------ wiring
void MainWindow::connectPanels() {
    CanvasBar *bar = card_->bar();
    // the bar: Static now; Particles / Pulses (V2-17), Move (V2-14) and Export (V2-18) later
    for (const char *mode : {"particles", "pulses"}) {
        bar->viewButton(QString::fromLatin1(mode))->setEnabled(false);
        bar->viewButton(QString::fromLatin1(mode))->setToolTip(later("V2-17"));
    }
    bar->modeButton(QStringLiteral("move"))->setEnabled(false);
    bar->modeButton(QStringLiteral("move"))->setToolTip(later("V2-14"));
    bar->exportButton()->setEnabled(false);
    bar->exportButton()->setToolTip(later("V2-18"));
    bar->setShortcutHints({{QStringLiteral("select"), QStringLiteral("V")}, {QStringLiteral("pan"), QStringLiteral("H")}});
    connect(bar->fitButton(), &QToolButton::clicked, plot(), &plot::PlotWidget::fitView);
    connect(bar, &CanvasBar::modeSelected, this, [this](const QString &mode) {
        if (QAction *a = modeActions_.value(mode))
            a->setChecked(true);
    });
    // Plot settings → the plot
    connect(settings_, &SettingsPanel::fitRequested, plot(), &plot::PlotWidget::fitView);
    connect(settings_, &SettingsPanel::viewEdited, this, [this](double x0, double x1, double y0, double y1) {
        plot()->setView({x0, x1, y0, y1});
    });
    connect(settings_, &SettingsPanel::settingChanged, this, &MainWindow::applySetting);
    connect(settings_, &SettingsPanel::arrowsChanged, this, [this](bool on) {
        plot::StreamSettings st = plot()->streamSettings();
        st.arrows = on;
        plot()->setStreamSettings(st);
        settings_->slider(QStringLiteral("arrow_density"))->setEnabled(on);
    });
    connect(settings_, &SettingsPanel::layerChanged, this, &MainWindow::layerToggled);
    connect(settings_, &SettingsPanel::message, this, [this](const QString &t) { flash(t); });
    connect(settings_, &SettingsPanel::sectionsChanged, this, [this] {
        const QStringList hidden = settings_->hiddenSections();
        static_cast<PanelTitle *>(dockSettings_->titleBarWidget())
            ->note()
            ->setText(hidden.isEmpty() ? QString() : QStringLiteral("%1 HIDDEN").arg(hidden.size()));
        for (auto it = sectionActions_.begin(); it != sectionActions_.end(); ++it) {
            it.value()->blockSignals(true);
            it.value()->setChecked(settings_->sectionVisible(it.key()));
            it.value()->blockSignals(false);
        }
    });
    // the plot's settings as the panel shows them (1.x's defaults)
    plot::StreamSettings st = plot()->streamSettings();
    st.density = settings_->sliderValue(QStringLiteral("density"));
    st.lineWidth = settings_->sliderValue(QStringLiteral("line_width"));
    st.arrowDensity = settings_->sliderValue(QStringLiteral("arrow_density"));
    st.arrows = settings_->arrows()->isChecked();
    plot()->setStreamSettings(st);
    // the GPU box: drawn by the graphics card always (switching to the processor: V2-20)
    QCheckBox *gpu = header_->plank()->gpu();
    gpu->setChecked(true);
    gpu->setEnabled(false);
    gpu->setToolTip(QStringLiteral("2.0 always draws with the graphics card (switching to the processor: V2-20)"));
    connect(header_->plank()->gpuMore(), &QToolButton::toggled, this, &MainWindow::setGpuPanelShown);
}

void MainWindow::applySetting(const QString &key, double value) {
    plot::StreamSettings st = plot()->streamSettings();
    if (key == QLatin1String("density"))
        st.density = value;
    else if (key == QLatin1String("line_width"))
        st.lineWidth = value;
    else if (key == QLatin1String("arrow_density"))
        st.arrowDensity = value;
    else
        return;                                   // (the animations' sliders: V2-17)
    plot()->setStreamSettings(st);
}

void MainWindow::layerToggled(const QString &key, bool on) {
    plot::PlotWidget *p = plot();
    if (key == QLatin1String("streamlines"))
        p->setStreamlinesShown(on);
    else if (key == QLatin1String("dividing"))
        p->setAllDividingShown(on);
    else if (key == QLatin1String("stagnation"))
        p->setStagnationShown(on);
    else if (key == QLatin1String("equipotential"))
        p->setEquipotentialsShown(on);
    else if (key == QLatin1String("markers"))
        p->setMarkersShown(on);
    else if (key == QLatin1String("walls"))
        p->setWallsShown(on);
    else if (key == QLatin1String("bodies"))
        p->setBodiesShown(on);
    else if (key == QLatin1String("grid"))
        p->setGridShown(on);
    else if (key == QLatin1String("speed") || key == QLatin1String("cp")) {
        QCheckBox *speed = settings_->layer(QStringLiteral("speed")), *cp = settings_->layer(QStringLiteral("cp"));
        if (on)                                   // (one map at a time, as 1.x)
            (key == QLatin1String("speed") ? cp : speed)->setChecked(false);
        p->setMap(speed->isChecked() ? plot::MapKind::Speed : cp->isChecked() ? plot::MapKind::Cp : plot::MapKind::None);
    }
}

void MainWindow::setFieldLayers(bool streamlines, bool equipotentials, plot::MapKind map, bool stagnation,
                                bool dividing, bool arrows, bool bodies) {
    settings_->layer(QStringLiteral("streamlines"))->setChecked(streamlines);
    settings_->layer(QStringLiteral("bodies"))->setChecked(bodies);
    settings_->arrows()->setChecked(arrows);
    settings_->layer(QStringLiteral("stagnation"))->setChecked(stagnation);
    settings_->layer(QStringLiteral("dividing"))->setChecked(dividing);
    settings_->layer(QStringLiteral("equipotential"))->setChecked(equipotentials);
    settings_->layer(QStringLiteral("speed"))->setChecked(map == plot::MapKind::Speed);
    settings_->layer(QStringLiteral("cp"))->setChecked(map == plot::MapKind::Cp);
}

// ------------------------------------------------------------------------------------------------ scenes
void MainWindow::openScene(const QString &path) {
    // a file of the presets folder opens as a new, unsaved scene (1.x Presets: Save would not overwrite a preset)
    const QString presets = QFileInfo(QString::fromUtf8(dev::repoDir().c_str()) + QStringLiteral("/presets"))
                                .canonicalFilePath();
    const QString canonical = QFileInfo(path).canonicalFilePath();
    const bool preset = !presets.isEmpty() && canonical.startsWith(presets + QLatin1Char('/'));
    try {
        sceneDoc_ = std::make_shared<model::SceneDocument>(model::loadScene(std::filesystem::path(path.toStdU16String())));
    } catch (const model::SceneFileError &e) {
        QMessageBox::warning(this, QStringLiteral("Open"), QString::fromUtf8(e.what()));
        return;
    }
    if (sceneDoc_->title.empty())
        sceneDoc_->title = QFileInfo(path).completeBaseName().toStdString();
    sceneDocPath_ = preset ? QString() : path;
    modified_ = preset;
    plot()->setElements(sceneDoc_->elements);
    if (!preset)
        applySceneSettings(*sceneDoc_);           // (a preset keeps the plot settings, as in 1.x)
    if (sceneDoc_->view)
        plot()->setView({sceneDoc_->view->x0, sceneDoc_->view->x1, sceneDoc_->view->y0, sceneDoc_->view->y1});
    else
        plot()->fitView();
    sceneChanged();
    flash(preset ? QStringLiteral("Preset: %1").arg(QString::fromStdString(sceneDoc_->title))
                 : QStringLiteral("Opened: %1").arg(QFileInfo(path).fileName()));
}

void MainWindow::applySceneSettings(const model::SceneDocument &doc) {
    // the plot settings saved with a scene (1.x writes them all): those that 2.0 draws so far
    for (const auto &[key, v] : doc.settings) {
        const QString k = QString::fromStdString(key);
        if (v.isBool) {
            if (k == QLatin1String("show_arrows"))
                settings_->arrows()->setChecked(v.b);
            continue;
        }
        if (k == QLatin1String("density") || k == QLatin1String("line_width") || k == QLatin1String("arrow_density")
            || k == QLatin1String("particles") || k == QLatin1String("anim_speed") || k == QLatin1String("trail")
            || k == QLatin1String("pulse_speed") || k == QLatin1String("pulse_length")
            || k == QLatin1String("pulse_spacing"))
            settings_->setSliderValue(k, v.x);
    }
}

void MainWindow::sceneChanged() {
    const physics::Scene empty;
    const physics::Scene &els = sceneDoc_ ? sceneDoc_->elements : empty;
    elements_->setElements(els);
    int shown = 0;
    for (const physics::Element &e : els)
        shown += e.enabled ? 1 : 0;
    static_cast<PanelTitle *>(dockElements_->titleBarWidget())
        ->note()
        ->setText(QStringLiteral("%1 ITEM%2").arg(els.size()).arg(els.size() == 1 ? QString() : QStringLiteral("S")));
    // the scene check: the status bar, and a red strip above the plot for errors
    const auto issues = physics::checkScene(els);
    int errors = 0, warnings = 0, notes = 0;
    QStringList tip;
    for (const auto &iss : issues) {
        errors += iss.isError() ? 1 : 0;
        warnings += iss.issue.severity == physics::Severity::Warning ? 1 : 0;
        notes += iss.issue.severity == physics::Severity::Info ? 1 : 0;
        tip << QStringLiteral("%1%2: %3")
                   .arg(QString::fromLatin1(physics::severityName(iss.issue.severity)),
                        iss.index ? QStringLiteral(" [%1]").arg(*iss.index + 1) : QString(),
                        QString::fromStdString(iss.issue.message));
    }
    QString text, colour;
    if (errors) {
        text = QStringLiteral("✖ ") + count(errors, "error");
        colour = theme_->value("danger");
    } else if (warnings) {
        text = QStringLiteral("⚠ ") + count(warnings, "warning");
        colour = theme_->value("el_doublet");
    } else {
        text = QStringLiteral("✓ scene OK");
        colour = theme_->value("el_sector");
    }
    if (notes && !errors)
        text += QStringLiteral("  ·  ") + count(notes, "note");
    issue_->setText(text);
    issue_->setStyleSheet(QStringLiteral("QToolButton { color: %1; font-weight: 600; border: none; padding: 1px 6px; }"
                                         "QToolButton:hover { background: %2; border-radius: 3px; }")
                              .arg(colour, theme_->value("panel_header")));
    issue_->setToolTip(issues.empty() ? QStringLiteral("No problems found.") : tip.join(QLatin1Char('\n')));
    QString banner;
    for (const auto &iss : issues)
        if (iss.isError()) {
            banner = QStringLiteral("✖ Not physically consistent — %1%2%3")
                         .arg(iss.index ? QStringLiteral("[%1] ").arg(*iss.index + 1) : QString(),
                              QString::fromStdString(iss.issue.message),
                              errors > 1 ? QStringLiteral("   (+%1 more: see the status bar)").arg(errors - 1) : QString());
            break;
        }
    card_->setBanner(banner);
    count_->setText(QStringLiteral("%1 elements (%2 shown)").arg(els.size()).arg(shown));
    updateTitles();
    rebuildElementsMenu();
}

void MainWindow::updateTitles() {
    const bool modified = sceneDoc_ && modified_;
    const QString star = modified ? QStringLiteral(" *") : QString();
    const QString title = sceneDoc_ ? QString::fromStdString(sceneDoc_->title) : QStringLiteral("untitled");
    const QString fileName = QFileInfo(sceneDocPath_).fileName();
    setWindowTitle(QStringLiteral("%1 — %2%3").arg(QString::fromUtf8(app_info::APP_NAME),
                                                   fileName.isEmpty() ? title : fileName, star));
    setWindowFilePath(sceneDocPath_);
    header_->plank()->sheet()->setSheet(fileName, modified);
    TitleBlock *tb = card_->titleBlock();
    tb->set(QStringLiteral("scene"), title);
    tb->set(QStringLiteral("file"), (fileName.isEmpty() ? QStringLiteral("not saved") : fileName) + star);
    const int n = sceneDoc_ ? int(sceneDoc_->elements.size()) : 0;
    tb->set(QStringLiteral("elements"), QStringLiteral("%1  ·  ⊗ %2").arg(n).arg(plot()->features().points.size()));
}

void MainWindow::updateViewTexts() {
    const plot::Rect v = plot()->viewModel().shown();
    shownView_ = v;
    settings_->setView(v.x0, v.x1, v.y0, v.y1);
    const double w = std::max(v.width(), v.height());
    QString text = QStringLiteral("x[%1, %2]  y[%3, %4]")
                       .arg(viewNumber(v.x0, w, 100.0), viewNumber(v.x1, w, 100.0), viewNumber(v.y0, w, 100.0),
                            viewNumber(v.y1, w, 100.0));
    text.replace(QLatin1Char('-'), QStringLiteral("−")).replace(QStringLiteral("e−"), QStringLiteral("e-"));
    card_->titleBlock()->set(QStringLiteral("view"), text);
}

void MainWindow::zoomLimit(bool closer) {
    flash(closer ? QStringLiteral("Zoom limit: 10 000× closer than Fit. Closer in, the flow only looks straighter.")
                 : QStringLiteral("Zoom limit: 10 000× wider than Fit. Further out, the scene is only a dot."));
}

// ------------------------------------------------------------------------------------------------ state
void MainWindow::setMeterOn(bool on) {
    hudAction_->setChecked(on);                    // (toggled → the plot's meter)
    plot()->setHudVisible(on);
}

WindowState MainWindow::state() const {
    WindowState s;
    s.theme = theme_->name();
    s.scene = sceneDoc_;
    s.scenePath = sceneDocPath_;
    s.modified = modified_;
    s.view = plot()->viewModel().target();
    s.hud = plot()->hudVisible();
    s.density = settings_->sliderValue(QStringLiteral("density"));
    s.lineWidth = settings_->sliderValue(QStringLiteral("line_width"));
    s.arrowDensity = settings_->sliderValue(QStringLiteral("arrow_density"));
    s.arrows = settings_->arrows()->isChecked();
    for (const QString &k : settings_->layerKeys())
        s.layers.insert(k, settings_->layer(k)->isChecked());
    s.maximized = isMaximized();
    s.geometry = geometry();
    s.docks = saveState(LAYOUT_STATE_VERSION);
    s.paletteSide = paletteSide_;
    s.hiddenSections = settings_->hiddenSections();
    return s;
}

void MainWindow::restoreState(const WindowState &s) {
    applyTheme(Theme::byName(s.theme));
    sceneDoc_ = s.scene;
    sceneDocPath_ = s.scenePath;
    modified_ = s.modified;
    if (sceneDoc_)
        plot()->setElements(sceneDoc_->elements);
    plot()->setView(s.view);
    plot()->setHudVisible(s.hud);
    hudAction_->setChecked(s.hud);
    settings_->setSliderValue(QStringLiteral("density"), s.density);
    settings_->setSliderValue(QStringLiteral("line_width"), s.lineWidth);
    settings_->setSliderValue(QStringLiteral("arrow_density"), s.arrowDensity);
    settings_->arrows()->setChecked(s.arrows);
    for (auto it = s.layers.begin(); it != s.layers.end(); ++it)
        if (QCheckBox *c = settings_->layer(it.key()))
            c->setChecked(it.value());
    if (!s.docks.isEmpty() && QMainWindow::restoreState(s.docks, LAYOUT_STATE_VERSION)) {
        layoutIsDefault_ = false;
        for (QDockWidget *d : {dockElements_, dockSettings_})
            placeDockCard(d);
    }
    setPaletteSide(s.paletteSide);
    for (const QString &k : settings_->sectionKeys())
        settings_->setSectionVisible(k, !s.hiddenSections.contains(k));
    if (!s.maximized)
        setGeometry(s.geometry);
    sceneChanged();
}

// ------------------------------------------------------------------------------------------------ Graphics card panel
void MainWindow::setGpuPanelShown(bool on) {
    QToolButton *more = header_->plank()->gpuMore();
    if (more->isChecked() != on)
        more->setChecked(on);
    if (on) {
        gpuPanel_->setBuildFacts(infoText());
        placeGpuPanel();
        gpuPanel_->show();
        gpuPanel_->raise();
    } else {
        gpuPanel_->hide();
    }
}

void MainWindow::placeGpuPanel() {
    // under the arrow, its right edge near the window's right edge; the notch points at the arrow
    QToolButton *more = header_->plank()->gpuMore();
    const QPoint arrow = more->mapTo(this, QPoint(more->width() / 2, more->height()));
    const int w = gpuPanel_->width();
    const int x = std::clamp(arrow.x() + 40 - w, 8, std::max(8, width() - w - 4));
    gpuPanel_->move(x, arrow.y() + 2);
    gpuPanel_->setNotchX(arrow.x() - x);
}

// ------------------------------------------------------------------------------------------------ dev tools
plot::PlotWidget::GpuReport MainWindow::saveGpuReport(const QString &dir) {
    QDir().mkpath(dir);
    if (sceneDoc_) {
        try {
            model::SceneDocument doc = *sceneDoc_;                    // (a copy: the open scene stays as it is)
            const plot::Rect v = plot()->view();
            doc.view = model::View{v.x0, v.x1, v.y0, v.y1};
            model::saveScene(std::filesystem::path(QDir(dir).filePath(QStringLiteral("scene.pflow")).toStdU16String()),
                             doc);
        } catch (const model::SceneFileError &) {
            // (the report itself still has the frame)
        }
    }
    return plot()->saveGpuReport(dir);
}

void MainWindow::runBenchmark(const QString &fileIn, double secondsPerRow, bool quitAfter) {
    if (bench_)
        return;
    const QString file = !fileIn.isEmpty() ? fileIn
                                           : QCoreApplication::applicationDirPath()
                                                 + QStringLiteral("/benchmark-%1.json")
                                                       .arg(QDateTime::currentDateTime().toString(
                                                           QStringLiteral("yyyyMMdd-HHmmss")));
    const bool hud = plot()->hudVisible();
    plot()->setHudVisible(true);
    bench_ = new dev::Benchmark(plot(), secondsPerRow, this);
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
        plot()->setHudVisible(hud);
        flash(saved ? QStringLiteral("Benchmark saved: %1").arg(QDir::toNativeSeparators(file))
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
    qApp->setStyleSheet(buildStyleSheet(theme));
    // Qt draws the "panel will go here" band of a dragged dock in the palette's Highlight colour
    QPalette pal = qApp->palette();
    pal.setColor(QPalette::Highlight, theme.color("accent_strong"));
    pal.setColor(QPalette::HighlightedText, theme.color("accent_text"));
    pal.setColor(QPalette::Link, theme.color("accent"));
    qApp->setPalette(pal);
    header_->applyTheme(theme);
    for (QDockWidget *d : {dockElements_, dockSettings_}) {
        static_cast<DockPart *>(d->titleBarWidget())->setTheme(&theme);
        static_cast<DockPart *>(d->widget())->setTheme(&theme);
    }
    for (QToolButton *b : palette_->findChildren<QToolButton *>())
        if (QAction *a = b->defaultAction())
            a->setIcon(paletteIcon(b->property("element_key").toString(), theme.color("text")));
    palette_->applyTheme(theme);
    drop_->setTheme(&theme);
    card_->applyTheme(theme);
    elements_->applyTheme(theme);
    gpuPanel_->applyTheme(theme);
    for (QAction *a : themeGroup_->actions())
        a->setChecked(a->data().toString() == theme.name());
    if (sceneDoc_ || elementsMenu_)
        sceneChanged();
    update();
    colourTitleBar();
}

void MainWindow::paintEvent(QPaintEvent *) {
    if (!theme_)
        return;
    QPainter p(this);
    paintPaperGrid(p, rect(), *theme_);
}

void MainWindow::resizeEvent(QResizeEvent *e) {
    QMainWindow::resizeEvent(e);
    if (gpuPanel_ && gpuPanel_->isVisible())
        placeGpuPanel();
}

void MainWindow::showEvent(QShowEvent *e) {
    QMainWindow::showEvent(e);
    if (!shownOnce_) {
        shownOnce_ = true;
        if (layoutIsDefault_) {                   // the default heights, at the final size (after a maximize too)
            defaultHeights();
            QTimer::singleShot(50, this, [this] { defaultHeights(); });
        }
    }
}

void MainWindow::closeEvent(QCloseEvent *e) {
    saveLayout();
    QMainWindow::closeEvent(e);
}

QString MainWindow::infoText() const {
    QStringList rows;
    rows << QStringLiteral("Program      %1 %2 (C++, %3 build, %4) · Qt %5 · %6 threads")
                .arg(QString::fromUtf8(app_info::APP_NAME), QString::fromUtf8(app_info::APP_VERSION), buildType(),
                     compilerName(), qtVersions())
                .arg(computeThreads());
    rows << QStringLiteral("Stage        %1").arg(QString::fromUtf8(app_info::STAGE));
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
    gpuPanel_->setCard(info);
    gpuPanel_->setBuildFacts(infoText());
}

void MainWindow::refreshLive() {
    // the counts in the status bar (with the frame rate while the plot moves), the title block's ⊗ count, the panel
    if (!theme_)
        return;
    plot::FrameMeter &meter = plot()->meter();
    const double fps = meter.fps(plot()->now());
    const physics::Scene empty;
    const physics::Scene &els = sceneDoc_ ? sceneDoc_->elements : empty;
    int shown = 0;
    for (const physics::Element &e : els)
        shown += e.enabled ? 1 : 0;
    count_->setText(QStringLiteral("%1 elements (%2 shown)  |  %3")
                        .arg(els.size())
                        .arg(shown)
                        .arg(fps < 1.5 ? QStringLiteral("still") : QStringLiteral("%1 fps").arg(fps, 0, 'f', 0)));
    if (const plot::Rect v = plot()->viewModel().shown();
        v.x0 != shownView_.x0 || v.x1 != shownView_.x1 || v.y0 != shownView_.y0 || v.y1 != shownView_.y1)
        updateViewTexts();                        // (the plot's size changed the shown range: no viewChanged then)
    const int n = int(els.size());
    card_->titleBlock()->set(QStringLiteral("elements"),
                             QStringLiteral("%1  ·  ⊗ %2").arg(n).arg(plot()->features().points.size()));
    if (const QString line = compareLineNow(); line != compareLine_) {
        compareLine_ = line;
        gpuPanel_->setBuildFacts(infoText());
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
