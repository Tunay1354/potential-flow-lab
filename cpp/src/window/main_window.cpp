#include "window/main_window.h"

#include "beaver/beaver.h"

#include "app/errors.h"
#include "app_info.h"
#include "app_settings.h"
#include "chrome/cards.h"
#include "chrome/header.h"
#include "chrome/window_chrome.h"
#include "chrome/icons.h"
#include "chrome/palette.h"
#include "dev/benchmark.h"
#include "dev/compare_1x.h"
#include "model/scene_file.h"
#include "model/scene_model.h"
#include "physics/field.h"
#include "physics/validation.h"
#include "plot/frame_meter.h"
#include "plot/plot_widget.h"
#include "system_info.h"
#include "theme/stylesheet.h"
#include "theme/theme.h"
#include "app/gpu_mode.h"
#include "help/computer_dialog.h"
#include "help/conventions_dialog.h"
#include "help/user_guide.h"
#include "help/verification_dialog.h"
#include "verify/report.h"
#include "window/element_dialog.h"
#include "window/element_specs.h"
#include "window/gpu_panel.h"
#include "window/panels.h"
#include "window/plot_card.h"
#include "window/surface_panel.h"

#include <mutex>

#include <QAction>
#include <QActionGroup>
#include <QApplication>
#include <QCheckBox>
#include <QCloseEvent>
#include <QComboBox>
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
#include <QGuiApplication>
#include <QVBoxLayout>
#include <QProcess>
#include <QClipboard>
#include <QPlainTextEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QRegularExpression>
#include <QScreen>
#include <QSettings>
#include <QShortcut>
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

constexpr const char *SURFACE_WIDTH_KEY = "layout/surface_width";   // the Surface pressure panel's width (1.x)
constexpr int LAYOUT_STATE_VERSION = 2013;      // bump when the dock layout changes (an old saved layout is ignored)
constexpr int DEFAULT_ELEMENTS_HEIGHT = 260;    // px: the Elements panel of the default layout

QSettings settings() {
    return appSettings();
}

// an element's kind as the beaver says it: its type, a source of negative m a "sink"
QString elementKind(const physics::Element &e) {
    if (e.type == physics::ElementType::Source && e.v[physics::P::S_M] < 0)
        return QStringLiteral("sink");
    return QString::fromLatin1(e.info().key);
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
// V2-20: started only when asked (the ▾ panel or About opened; FLOWY_COMPARE_AT_START: at once, as before V2-20 — the
// startup check's "as before") — it keeps every core busy for seconds, which made the first seconds after a start
// stutter
QString compareLineNow(bool start) {
    CompareState &s = compareState();
    std::lock_guard<std::mutex> g(s.m);
    if (qEnvironmentVariableIsSet("FLOWY_NO_1X_COMPARE"))
        return QStringLiteral("not compared in this run");
    if (!s.started && !start && !qEnvironmentVariableIsSet("FLOWY_COMPARE_AT_START"))
        return QStringLiteral("not compared yet (it starts when this panel opens)");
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

using model::SceneModel;
constexpr physics::cplx DUPLICATE_OFFSET{0.5, 0.5};   // 1.x: a copy lands up and right of the original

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
    // the scene: every change goes through the model (undo / redo); the document keeps its title, view, settings
    model_ = std::make_unique<model::SceneModel>();
    sceneDoc_ = std::make_shared<model::SceneDocument>();
    sceneDoc_->title = "untitled";
    elements_ = new ElementsPanel;
    dockElements_ = makeDock(QStringLiteral("Elements"), elements_);
    dockElements_->widget()->setMinimumHeight(int(layoutValue("elements_panel_min_height")));
    settings_ = new SettingsPanel;
    dockSettings_ = makeDock(QStringLiteral("Plot settings"), settings_);
    surfacePanel_ = new SurfacePanel;              // (V2-16: on the left, hidden; it opens with its layer)
    surfacePanel_->setPlot(plot());
    dockSurface_ = makeDock(QStringLiteral("Surface pressure"), surfacePanel_);
    defaultDockLayout();
    gpuPanel_ = new GpuPanel(plot(), this);                // over the window's right part (not a side panel)

    buildPalette();
    buildMenus();
    buildStatusBar();
    connectPanels();
    registerShortcuts();
    model_->subscribe([this](std::optional<int> focus) { onModelChanged(focus); });
    // a copy of an unsaved scene, restored if the program does not close normally (app/recovery.h)
    recovery_ = new recovery::SessionRecovery(
        {[this] { return currentDocument(); }, [this] { return model_->isModified(); },
         [this] { return sceneDocPath_; }, [this] { return QString::fromStdString(sceneDoc_->title); }},
        QString(), this);
    connect(plot(), &plot::PlotWidget::viewChanged, recovery_, &recovery::SessionRecovery::changed);
    setAcceptDrops(true);                                  // (a .pflow file dropped on the window)
    errors::Reporter::instance().windowParent = this;      // (an unexpected error's window: over this one)
    questions.saveChanges = [this] {
        const QString name = !sceneDocPath_.isEmpty() ? QFileInfo(sceneDocPath_).fileName()
                                                      : QString::fromStdString(sceneDoc_->title);
        QMessageBox box(QMessageBox::Warning, QStringLiteral("Unsaved changes"),
                        QStringLiteral("Do you want to save the changes to “%1”?").arg(name),
                        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, this);
        box.setInformativeText(QStringLiteral("Your changes will be lost if you don't save them."));
        box.setDefaultButton(QMessageBox::Save);
        const int answer = box.exec();
        return answer == QMessageBox::Save      ? QStringLiteral("save")
               : answer == QMessageBox::Discard ? QStringLiteral("discard")
                                                : QStringLiteral("cancel");
    };
    const QString filter = QStringLiteral("%1 scenes (*%2);;JSON files (*.json);;All files (*)")
                               .arg(QLatin1String(app_info::APP_NAME), QLatin1String(model::EXTENSION));
    questions.openPath = [this, filter](const QString &start) {
        return QFileDialog::getOpenFileName(this, QStringLiteral("Open scene"), start, filter);
    };
    questions.savePath = [this, filter](const QString &suggested) {
        return QFileDialog::getSaveFileName(this, QStringLiteral("Save scene as"), suggested, filter);
    };
    questions.exportOptions = [](QDialog &dlg) { return dlg.exec() == QDialog::Accepted; };
    questions.modal = [](QDialog &dlg) { dlg.exec(); };
    questions.exportPath = [this](const QString &suggested, const QString &filter) {
        return QFileDialog::getSaveFileName(this, QStringLiteral("Export"), suggested, filter);
    };
    questions.notify = [this](bool warning, const QString &title, const QString &text) {
        if (warning)
            QMessageBox::warning(this, title, text);
        else
            QMessageBox::information(this, title, text);
    };
    questions.restore = [this](const recovery::RecoveredScene &found) {
        const QString where = found.original.isEmpty() ? QStringLiteral("never saved") : QFileInfo(found.original).fileName();
        QMessageBox box(QMessageBox::Question, QStringLiteral("Restore unsaved scene"),
                        QStringLiteral("%1 did not close normally last time.").arg(QLatin1String(app_info::APP_NAME)),
                        QMessageBox::NoButton, this);
        box.setInformativeText(
            QStringLiteral("A scene with unsaved changes was kept:\n\n    %1   (%2)\n    last change: %3\n\nRestore it? "
                           "It opens as an unsaved scene — save it to keep it.%4")
                .arg(found.title, where, found.when(),
                     errors::endedAbnormally() ? QStringLiteral("\n\nWhat went wrong is in the log (Help → Open log "
                                                                "folder).")
                                               : QString()));
        QPushButton *restore = box.addButton(QStringLiteral("Restore"), QMessageBox::AcceptRole);
        QPushButton *discard = box.addButton(QStringLiteral("Discard"), QMessageBox::DestructiveRole);
        box.addButton(QStringLiteral("Not now"), QMessageBox::RejectRole);
        box.setDefaultButton(restore);
        box.exec();
        return box.clickedButton() == restore   ? QStringLiteral("restore")
               : box.clickedButton() == discard ? QStringLiteral("discard")
                                                : QStringLiteral("later");
    };

    connect(plot(), &plot::PlotWidget::gpuReady, this, &MainWindow::onGpuReady);
    connect(plot(), &plot::PlotWidget::zoomLimitReached, this, &MainWindow::zoomLimit);
    connect(plot(), &plot::PlotWidget::viewChanged, this, &MainWindow::updateViewTexts);
    connect(plot(), &plot::PlotWidget::cursorMoved, this, [this] { probe_->setText(probeText()); });
    liveTimer_ = new QTimer(this);
    liveTimer_->setInterval(250);
    connect(liveTimer_, &QTimer::timeout, this, &MainWindow::refreshLive);
    liveTimer_->start();

    compareLine_ = compareLineNow(false);                  // (when asked, in the background; refreshLive takes it)
    applyTheme(Theme::byName(themeName));
    sceneChanged();
    updateEditActions();
    updateViewTexts();
    restoreLayout();                                       // the panels as the user left them last time
    qApp->installEventFilter(this);                        // (a click elsewhere clears the selection)
    // the beaver mascot (beaver/): on the ruler next to Help; View → Beaver switches him off (remembered)
    beaver_ = new beaver::Beaver(this);
    const bool beaverOn = settings().value(QStringLiteral("beaver/enabled"), true).toBool();
    beaverShown_->setChecked(beaverOn);
    beaver_->setEnabled(beaverOn);
    for (const physics::Element &e : model_->elements())
        typesBefore_.push_back(QString::fromLatin1(e.info().key));
}

MainWindow::~MainWindow() {
    if (errors::Reporter::instance().windowParent == this)
        errors::Reporter::instance().windowParent = nullptr;
    // ~QWidget closes the window AFTER this body: the focus leaves a field (V_ref's editingFinished …) and events still
    // come — nothing of that may reach this half-destroyed window (its model and panels' data are gone by then)
    qApp->removeEventFilter(this);
    if (beaver_)
        beaver_->shutdown();
    for (QObject *child : findChildren<QObject *>())
        QObject::disconnect(child, nullptr, this, nullptr);
}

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
    // Elements above Plot settings on the right; the heights again once the window has its final size. Surface
    // pressure on the left (the graph needs the height), hidden: View → Panels, or it opens with its layer (1.x);
    // an open one stays open
    const bool surfaceOpen = dockSurface_->isVisible();
    for (QDockWidget *d : {dockElements_, dockSettings_, dockSurface_})
        removeDockWidget(d);
    addDockWidget(Qt::LeftDockWidgetArea, dockSurface_);
    placeDockCard(dockSurface_);
    dockSurface_->setVisible(surfaceOpen);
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
    // the layout of the first start; an open Surface pressure panel stays open, in its default place and width
    const bool surfaceOpen = dockSurface_->isVisible();
    defaultDockLayout();
    settings().remove(QString::fromLatin1(SURFACE_WIDTH_KEY));   // (after: hiding it just remembered its width)
    if (surfaceOpen)
        dockSurface_->show();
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
    if (dockSurface_->isVisible())
        rememberSurfaceWidth();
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
        for (QDockWidget *d : {dockElements_, dockSettings_, dockSurface_}) {
            const Qt::DockWidgetArea a = dockWidgetArea(d);
            if (d->isFloating() || (a != Qt::LeftDockWidgetArea && a != Qt::RightDockWidgetArea)) {
                defaultDockLayout();               // never a forbidden place
                break;
            }
        }
        for (QDockWidget *d : {dockElements_, dockSettings_, dockSurface_})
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
    for (const ElementView &t : elementViews()) {
        if (t.type == physics::ElementType::Wall)
            palette_->addSeparator();             // walls are boundaries, not flows
        auto *act = new QAction(t.shortName, this);
        act->setObjectName(QStringLiteral("add.") + t.key);
        act->setToolTip(QStringLiteral("<b>%1</b><br>%2").arg(t.name, t.description));
        const QString key = t.key;
        connect(act, &QAction::triggered, this, [this, key] { addElementDialog(key); });
        palette_->addAction(act, t.key);
        addAction(act);                           // (its keyboard shortcut, if the user sets one, works)
        addActions_.insert(t.key, act);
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
    connect(palette_, &ElementPalette::elementDragStarted, this,
            [this](const QString &key) { tellBeaver(QStringLiteral("palette_drag"), key); });       // (the tour)
    connect(palette_, &ElementPalette::elementDragFinished, this,
            [this](const QString &key) { tellBeaver(QStringLiteral("palette_drag_end"), key); });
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
    newAct_ = file->addAction(QStringLiteral("New"));
    newAct_->setShortcut(QKeySequence::New);
    connect(newAct_, &QAction::triggered, this, [this] { newScene(); });
    QAction *open = openAct_ = file->addAction(QStringLiteral("Open…"));
    open->setShortcut(QKeySequence::Open);
    connect(open, &QAction::triggered, this, [this] { openScene(); });
    recentMenu_ = file->addMenu(QStringLiteral("Open recent"));
    connect(recentMenu_, &QMenu::aboutToShow, this, &MainWindow::rebuildRecentMenu);
    rebuildRecentMenu();
    file->addSeparator();
    saveAct_ = file->addAction(QStringLiteral("Save"));
    saveAct_->setShortcut(QKeySequence::Save);
    connect(saveAct_, &QAction::triggered, this, [this] { saveScene(); });
    QAction *saveAs = saveAsAct_ = file->addAction(QStringLiteral("Save as…"));
    saveAs->setShortcuts({QKeySequence::SaveAs, QKeySequence(QStringLiteral("Ctrl+Shift+S"))});
    connect(saveAs, &QAction::triggered, this, [this] { saveSceneAs(); });
    file->addSeparator();
    exportFig_ = file->addAction(QStringLiteral("Export figure (PNG / SVG / PDF)…"));
    exportFig_->setShortcut(QKeySequence(QStringLiteral("Ctrl+E")));
    connect(exportFig_, &QAction::triggered, this, [this] { exportFigure(); });
    exportAnim_ = file->addAction(QStringLiteral("Export animation (GIF / MP4)…"));
    exportAnim_->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+E")));
    connect(exportAnim_, &QAction::triggered, this, [this] { exportAnimation(); });
    exportData_ = file->addAction(QStringLiteral("Export data (CSV)…"));
    connect(exportData_, &QAction::triggered, this, [this] { exportData(); });
    file->addSeparator();
    connect(file->addAction(QStringLiteral("Clear all")), &QAction::triggered, this, &MainWindow::clearAll);
    file->addSeparator();
    QAction *quit = exitAct_ = file->addAction(QStringLiteral("Exit"));
    quit->setShortcut(QKeySequence(QStringLiteral("Ctrl+Q")));
    connect(quit, &QAction::triggered, this, &QWidget::close);

    // Edit
    QMenu *edit = bar->addMenu(QStringLiteral("&Edit"));
    undo_ = edit->addAction(QStringLiteral("Undo"));
    undo_->setShortcut(QKeySequence::Undo);
    connect(undo_, &QAction::triggered, this, &MainWindow::undo);
    redo_ = edit->addAction(QStringLiteral("Redo"));
    redo_->setShortcuts({QKeySequence(QKeySequence::Redo), QKeySequence(QStringLiteral("Ctrl+Shift+Z"))});
    connect(redo_, &QAction::triggered, this, &MainWindow::redo);
    edit->addSeparator();
    // "\t…" shows the key in the menu; the keys themselves work only in the list / on the plot (Delete in a number
    // field never deletes an element)
    editAct_ = edit->addAction(QStringLiteral("Edit selected element…\tEnter"));
    connect(editAct_, &QAction::triggered, this, [this] { editElement(elements_->currentRow()); });
    dupAct_ = edit->addAction(QStringLiteral("Duplicate selected element"));
    dupAct_->setShortcut(QKeySequence(QStringLiteral("Ctrl+D")));
    connect(dupAct_, &QAction::triggered, this, [this] { duplicateElement(elements_->currentRow()); });
    delAct_ = edit->addAction(QStringLiteral("Delete selected element\tDel"));
    connect(delAct_, &QAction::triggered, this, [this] { deleteElement(elements_->currentRow()); });
    edit->addSeparator();
    connect(edit->addAction(QStringLiteral("Keyboard shortcuts…")), &QAction::triggered, this,
            &MainWindow::editShortcuts);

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
        viewModes->addAction(a);
        viewModeActions_.insert(QString::fromLatin1(key), a);
        const QString mode = QString::fromLatin1(key);
        connect(a, &QAction::triggered, this, [this, mode] { setViewMode(mode); });
    }
    pauseAct_ = view->addAction(QStringLiteral("Pause animation"));
    pauseAct_->setCheckable(true);
    pauseAct_->setEnabled(false);              // (only while an animation runs)
    pauseAct_->setShortcut(QKeySequence(QStringLiteral("Space")));
    connect(pauseAct_, &QAction::triggered, this, &MainWindow::togglePause);
    view->addSeparator();
    QAction *fit = fitAct_ = view->addAction(QStringLiteral("Fit view"));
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
        connect(a, &QAction::triggered, this, [this, mode] { setMouseMode(mode); });
        addAction(a);
    }
    view->addSeparator();
    QMenu *panels = view->addMenu(QStringLiteral("Panels"));
    panels->addAction(dockElements_->toggleViewAction());
    panels->addAction(dockSettings_->toggleViewAction());
    panels->addAction(dockSurface_->toggleViewAction());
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
        connect(a, &QAction::triggered, this, [this, a] {
            applyTheme(Theme::byName(a->data().toString()));
            tellBeaver(QStringLiteral("theme"), a->data().toString());
        });
    }
    gpuAct_ = view->addAction(QStringLiteral("Draw with the graphics card (GPU)"));
    gpuAct_->setCheckable(true);
    gpuAct_->setToolTip(QStringLiteral("The graphics card draws the plot; off: the processor draws it (slower)"));
    connect(gpuAct_, &QAction::triggered, this, [this](bool on) {
        setDrawOnCard(on);
        tellBeaver(QStringLiteral("gpu"), plot()->drawOnCard());
    });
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
    beaverShown_ = view->addAction(QStringLiteral("Beaver"));
    beaverShown_->setCheckable(true);
    beaverShown_->setChecked(true);
    beaverShown_->setToolTip(QStringLiteral("The pixel beaver on the ruler: drag him onto the plot"));
    connect(beaverShown_, &QAction::toggled, this, &MainWindow::setBeaverShown);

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
            connect(a, &QAction::triggered, this, [this, path] { loadPreset(path); });
        }
    }
    presets->addSeparator();
    connect(presets->addAction(QStringLiteral("Show presets folder")), &QAction::triggered, this,
            [root] { QDesktopServices::openUrl(QUrl::fromLocalFile(root.absolutePath())); });

    // Help
    QMenu *help = bar->addMenu(QStringLiteral("&Help"));
    guideAct_ = help->addAction(QStringLiteral("User guide"));
    guideAct_->setShortcut(QKeySequence(QStringLiteral("F1")));
    connect(guideAct_, &QAction::triggered, this, [this] { showUserGuide(); });
    connect(help->addAction(QStringLiteral("Sign conventions")), &QAction::triggered, this,
            &MainWindow::showConventions);
    QAction *verifyAction = help->addAction(QStringLiteral("Run verification…"));
    verifyAction->setToolTip(QStringLiteral("Every check of the program against the theory, with how each one is "
                                            "computed"));
    connect(verifyAction, &QAction::triggered, this, &MainWindow::runVerification);
    connect(help->addAction(QStringLiteral("Keyboard shortcuts…")), &QAction::triggered, this,
            &MainWindow::editShortcuts);
    QMenu *beaverMenu = help->addMenu(QStringLiteral("Beaver"));
    // (one action per command: the same shortcut on two actions would be ambiguous and do nothing)
    beaverAct_ = beaverMenu->addAction(QStringLiteral("Call the beaver (his menu)"));
    beaverAct_->setShortcut(QKeySequence(QStringLiteral("P")));
    connect(beaverAct_, &QAction::triggered, this, [this] {
        beaverOn();
        beaver_->toggleMenu();
    });
    QAction *tourAct = beaverMenu->addAction(QStringLiteral("Show me around (tour)"));
    tourAct->setObjectName(QStringLiteral("help.tour"));
    connect(tourAct, &QAction::triggered, this, [this] {
        beaverOn();
        beaver_->startTour();
    });
    faqAct_ = beaverMenu->addAction(QStringLiteral("Questions && answers"));
    connect(faqAct_, &QAction::triggered, this, [this] {
        beaverOn();
        beaver_->openFaq();
    });
    beaverMenu->addSeparator();
    connect(beaverMenu->addAction(QStringLiteral("Next start as a first-time user")), &QAction::triggered, this,
            &MainWindow::forgetFirstStart);
    help->addSeparator();
    connect(help->addAction(QStringLiteral("Open log folder")), &QAction::triggered, this,
            [] { errors::openLogFolder(); });
    connect(help->addAction(QStringLiteral("Your computer…")), &QAction::triggered, this, &MainWindow::showComputer);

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
    QAction *startupCheck = devMenu->addAction(QStringLiteral("Startup check (starts the program 3 times)…"));
    startupCheck->setToolTip(QStringLiteral("Is the program smooth right after it opens? Measured twice — as it starts "
                                            "now and as it started before V2-20 — then the results"));
    connect(startupCheck, &QAction::triggered, this, &MainWindow::startStartupCheck);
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
    connect(help->addAction(QStringLiteral("About")), &QAction::triggered, this, &MainWindow::showAbout);
    addActions({newAct_, open, saveAct_, saveAs, quit, fit, hudAction_, undo_, redo_, dupAct_, guideAct_});   // (their keys work anywhere, as in 1.x)
}

void MainWindow::rebuildElementsMenu() {
    // the Elements menu (asked for by the assignment): Add, then every element with its actions
    QMenu *m = elementsMenu_;
    m->clear();
    QMenu *add = m->addMenu(QStringLiteral("Add"));
    for (const ElementView &t : elementViews()) {
        QAction *a = add->addAction(elementIcon(t.key, *theme_, 48), t.name + QStringLiteral("…"));
        const QString key = t.key;
        connect(a, &QAction::triggered, this, [this, key] { addElementDialog(key); });
    }
    m->addSeparator();
    const physics::Scene &els = model_->elements();
    m->addAction(els.empty() ? QStringLiteral("No elements — use Add or a preset") : QStringLiteral("Current elements:"))
        ->setEnabled(false);
    for (size_t i = 0; i < els.size(); ++i) {
        const physics::Element &e = els[i];
        const int row = int(i);
        const QString label = QStringLiteral("%1. %2   (%3)%4")
                                  .arg(row + 1)
                                  .arg(elementTitle(e), QString::fromStdString(physics::summary(e)),
                                       e.enabled ? QString() : QStringLiteral("   [hidden]"));
        QMenu *sub = m->addMenu(elementIcon(e, *theme_), label);
        connect(sub->addAction(QStringLiteral("Edit…")), &QAction::triggered, this, [this, row] { editElement(row); });
        connect(sub->addAction(QStringLiteral("Duplicate")), &QAction::triggered, this,
                [this, row] { duplicateElement(row); });
        const bool on = !e.enabled;
        connect(sub->addAction(on ? QStringLiteral("Show") : QStringLiteral("Hide")), &QAction::triggered, this,
                [this, row, on] { model_->setEnabled(row, on); });
        sub->addSeparator();
        connect(sub->addAction(QStringLiteral("Delete")), &QAction::triggered, this, [this, row] { deleteElement(row); });
    }
    m->addSeparator();
    QAction *clear = m->addAction(QStringLiteral("Delete all elements"));
    clear->setEnabled(!els.empty());
    connect(clear, &QAction::triggered, this, &MainWindow::clearAll);
}

// ------------------------------------------------------------------------------------------------ status bar
void MainWindow::buildStatusBar() {
    QStatusBar *sb = statusBar();
    probe_ = new QLabel(QStringLiteral("Move the mouse over the plot"));
    probe_->setObjectName(QStringLiteral("ProbeLabel"));
    issue_ = new QToolButton;                       // (a click lists every issue)
    issue_->setAutoRaise(true);
    issue_->setFocusPolicy(Qt::NoFocus);
    issue_->setCursor(Qt::PointingHandCursor);
    connect(issue_, &QToolButton::clicked, this, &MainWindow::showIssues);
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
    if (!c)
        return QStringLiteral("Move the mouse over the plot");
    const physics::Scene &els = plot()->elements();      // (while an element is dragged: where it is now)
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
    if (const auto vRef = plot()->cpReference())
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
    // the bar: Static · Particles · Pulses (V2-17); Export ▾ = the File menu's three exports (V2-18)
    connect(bar, &CanvasBar::viewModeSelected, this, &MainWindow::setViewMode);
    connect(plot(), &plot::PlotWidget::pausedChanged, pauseAct_, &QAction::setChecked);
    bar->exportMenu()->addAction(QStringLiteral("Figure (PNG / SVG / PDF)…"), this, [this] { exportFigure(); });
    bar->exportMenu()->addAction(QStringLiteral("Animation (GIF / MP4)…"), this, [this] { exportAnimation(); });
    bar->exportMenu()->addAction(QStringLiteral("Data (CSV)…"), this, [this] { exportData(); });
    connect(surfacePanel_, &SurfacePanel::exportRequested, this, [this] { exportSurface(); });
    connect(bar->fitButton(), &QToolButton::clicked, plot(), &plot::PlotWidget::fitView);
    connect(bar, &CanvasBar::modeSelected, this, &MainWindow::setMouseMode);
    // the plot → the window (V2-14)
    plot::PlotWidget *pw = plot();
    pw->setSmoothZoom(true);                                   // (his choice: each wheel notch flows in)
    pw->setFocusPolicy(Qt::ClickFocus);                        // (Delete / Backspace on the plot)
    connect(pw, &plot::PlotWidget::elementClicked, this, &MainWindow::selectElement);
    connect(pw, &plot::PlotWidget::stagnationClicked, this, [this](int index) {
        selectElement(-1);                                      // no element selected: the point shows its details
        plot()->selectStagnation(index);
    });
    connect(pw, &plot::PlotWidget::elementDoubleClicked, this, [this](int row) {
        selectElement(row);
        QTimer::singleShot(0, this, [this, row] { editElement(row); });
    });
    connect(pw, &plot::PlotWidget::elementMoved, this, &MainWindow::moveElement);
    connect(pw, &plot::PlotWidget::elementDropped, this, [this](const QString &key, bool has, double x, double y) {
        addElementDialog(key, has ? std::optional<physics::cplx>(physics::cplx(x, y)) : std::nullopt);
    });
    for (const QKeySequence &k : {QKeySequence(QKeySequence::Delete), QKeySequence(Qt::Key_Backspace)}) {
        auto *sc = new QShortcut(k, pw);
        sc->setContext(Qt::WidgetWithChildrenShortcut);
        connect(sc, &QShortcut::activated, this, [this] { deleteElement(elements_->currentRow()); });
    }
    // Esc: a drag goes back, else the selection goes
    connect(new QShortcut(QKeySequence(Qt::Key_Escape), this), &QShortcut::activated, this, [this] {
        if (!plot()->cancelDrag())
            selectElement(-1);
    });
    // the element list → the model
    connect(elements_, &ElementsPanel::editRequested, this, &MainWindow::editElement);
    connect(elements_, &ElementsPanel::enabledChanged, this, [this](int row, bool on) {
        if (row >= 0 && row < int(model_->elements().size()))
            model_->setEnabled(row, on);
    });
    connect(elements_, &ElementsPanel::duplicateRequested, this, &MainWindow::duplicateElement);
    connect(elements_, &ElementsPanel::deleteRequested, this, &MainWindow::deleteElement);
    connect(elements_, &ElementsPanel::selectionChanged, this, [this](int row) {
        if (row >= 0)
            plot()->selectStagnation(std::nullopt);             // an element is selected now
        plot()->setSelectedElement(row);
        updateEditActions();
    });
    // While dragging (live / hide the features / freeze): a program setting (kept in the settings, not in a scene)
    static const QStringList DRAG_MODES = {QStringLiteral("live"), QStringLiteral("hide"), QStringLiteral("freeze")};
    {
        QSettings st = settings();
        QString mode = st.value(QStringLiteral("plot/drag_mode")).toString();
        if (!DRAG_MODES.contains(mode))           // (V2-14's check box "Live update while dragging": off = hide)
            mode = st.value(QStringLiteral("plot/live_drag"), true).toBool() ? DRAG_MODES[0] : DRAG_MODES[1];
        const int index = int(DRAG_MODES.indexOf(mode));
        settings_->dragMode()->setCurrentIndex(index);
        pw->setDragMode(plot::PlotWidget::DragMode(index));
    }
    connect(settings_, &SettingsPanel::dragModeChanged, this, [this](int index) {
        if (index < 0 || index >= int(DRAG_MODES.size()))
            return;
        plot()->setDragMode(plot::PlotWidget::DragMode(index));
        QSettings st = settings();
        st.setValue(QStringLiteral("plot/drag_mode"), DRAG_MODES[index]);
        st.remove(QStringLiteral("plot/live_drag"));
    });
    // Plot settings → the plot
    connect(settings_, &SettingsPanel::fitRequested, plot(), &plot::PlotWidget::fitView);
    connect(settings_, &SettingsPanel::viewEdited, this, [this](double x0, double x1, double y0, double y1) {
        plot()->setView({x0, x1, y0, y1});
    });
    connect(settings_, &SettingsPanel::settingChanged, this, &MainWindow::applySetting);
    connect(settings_, &SettingsPanel::settingChanged, this,
            [this](const QString &key, double) { tellBeaver(QStringLiteral("setting"), key); });   // (the tour)
    connect(settings_, &SettingsPanel::arrowsChanged, this, [this](bool on) {
        plot::StreamSettings st = plot()->streamSettings();
        st.arrows = on;
        plot()->setStreamSettings(st);
        settings_->slider(QStringLiteral("arrow_density"))->setEnabled(on);
    });
    connect(settings_, &SettingsPanel::layerChanged, this, &MainWindow::layerToggled);
    // Cp's reference speed (V2-16) and the Surface pressure panel
    connect(settings_, &SettingsPanel::cpReferenceChanged, this, [this] {
        plot()->setCpReference(settings_->cpReference());
        probe_->setText(probeText());
        updateCpAvailable();
    });
    connect(plot(), &plot::PlotWidget::cpReferenceRequested, this, &MainWindow::showCpReference);
    connect(surfacePanel_, &SurfacePanel::cpReferenceRequested, this, &MainWindow::showCpReference);
    connect(dockSurface_, &QDockWidget::visibilityChanged, this, [this](bool visible) {
        plot()->setSurfacesWanted(visible);
        if (visible)
            surfacePanel_->refresh();
        else
            plot()->showSurfaceMarker(std::nullopt);
        // opened: as wide as last time (or the default); closed: its width is remembered (1.x). Not while it is
        // dragged to another place (Qt hides and shows it then)
        if (dockSurface_->isFloating() || (QApplication::mouseButtons() & Qt::LeftButton))
            return;
        if (visible) {
            if (!surfaceFitted_)
                QTimer::singleShot(0, this, [this] { fitSurfaceDock(); });
        } else if (surfaceFitted_) {             // (not the hiding while a layout is restored)
            rememberSurfaceWidth();
            surfaceFitted_ = false;
        }
    });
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
    // the GPU box (V2-20): who draws — the start's decision (no start: the card if it can); the user's change is
    // immediate and remembered
    QCheckBox *gpu = header_->plank()->gpu();
    gpu->setToolTip(QStringLiteral("Draw with the graphics card (unticked: the processor draws, slower)"));
    connect(gpu, &QCheckBox::clicked, this, [this](bool on) {
        setDrawOnCard(on);
        tellBeaver(QStringLiteral("gpu"), plot()->drawOnCard());
    });
    const gpu::Startup &start = gpu::startup();
    plot()->setDrawOnCard(start.known ? start.onCard : gpu::onCardWanted());
    updateGpuControls();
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
    else {
        plot::PlotWidget::AnimSettings a = plot()->animSettings();   // (the animations' sliders, V2-17)
        const int v = int(std::lround(value));
        if (key == QLatin1String("particles"))
            a.particles = v;
        else if (key == QLatin1String("anim_speed"))
            a.speed = v;
        else if (key == QLatin1String("trail"))
            a.trail = v;
        else if (key == QLatin1String("pulse_speed"))
            a.pulseSpeed = v;
        else if (key == QLatin1String("pulse_length"))
            a.pulseLength = v;
        else if (key == QLatin1String("pulse_spacing"))
            a.pulseSpacing = v;
        else
            return;
        plot()->setAnimSettings(a);
        return;
    }
    plot()->setStreamSettings(st);
}

void MainWindow::setViewMode(const QString &mode) {
    // Static · Particles · Pulses (the bar's buttons, View menu; 1.x canvas.set_view_mode)
    using M = plot::PlotWidget::AnimMode;
    const M m = mode == QLatin1String("particles") ? M::Particles : mode == QLatin1String("pulses") ? M::Pulses : M::Static;
    plot()->setAnimMode(m);
    const QString key = m == M::Particles ? QStringLiteral("particles") : m == M::Pulses ? QStringLiteral("pulses")
                                                                                       : QStringLiteral("static");
    if (QAction *a = viewModeActions_.value(key))
        a->setChecked(true);
    if (QToolButton *b = card_->bar()->viewButton(key))
        b->setChecked(true);
    pauseAct_->setEnabled(m != M::Static);
    pauseAct_->setChecked(plot()->paused());
    if (beaver_)
        beaver_->modeChanged(key);
}

QString MainWindow::viewMode() const {
    using M = plot::PlotWidget::AnimMode;
    const M m = plot()->animMode();
    return m == M::Particles ? QStringLiteral("particles") : m == M::Pulses ? QStringLiteral("pulses")
                                                                            : QStringLiteral("static");
}

void MainWindow::togglePause() {
    // Space: pause / continue the animation (nothing in Static mode; 1.x _toggle_pause)
    if (!plot()->animated()) {
        pauseAct_->setChecked(false);
        return;
    }
    plot()->setPaused(!plot()->paused());
    flash(plot()->paused() ? QStringLiteral("Animation paused — press Space to continue.") : QString());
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
    else if (key == QLatin1String("surface")) {
        p->setSurfaceShown(on);
        if (on != dockSurface_->isVisible())   // the graph and the forces come and go with the colours (1.x)
            dockSurface_->setVisible(on);
    }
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
void MainWindow::applySceneSettings(const model::SceneDocument &doc) {
    // the plot settings saved with a scene (1.x writes them all): those that 2.0 draws so far
    std::optional<double> cpRef;                  // (missing: V∞ of the uniform flow, as 1.x)
    for (const auto &[key, v] : doc.settings)
        if (key == "cp_reference" && !v.isBool && v.x > 0)
            cpRef = v.x;
    settings_->setCpReference(cpRef);
    plot()->setCpReference(cpRef);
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

void MainWindow::sceneChanged(std::optional<int> select) {
    const physics::Scene &els = model_->elements();
    elements_->setElements(els, select);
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
    if (errors && !hadErrors_ && beaver_)
        beaver_->onError();
    hadErrors_ = errors > 0;
    count_->setText(QStringLiteral("%1 elements (%2 shown)").arg(els.size()).arg(shown));
    updateTitles();
    rebuildElementsMenu();
}

void MainWindow::updateTitles() {
    const bool modified = model_->isModified();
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
    const int n = int(model_->elements().size());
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
    tellBeaver(QStringLiteral("zoom_limit"), closer ? QStringLiteral("in") : QStringLiteral("out"));
}

// ------------------------------------------------------------------------------------------------ editing (V2-14)
void MainWindow::onModelChanged(std::optional<int> focus) {
    // the model changed (any command, undo, redo, load): the list with the row to select, the plot, the rest
    sceneDoc_->elements = model_->elements();
    if (surfacePanel_)
        surfacePanel_->setElements(model_->elements());
    if (recovery_)
        recovery_->changed();                     // (a copy a few seconds later, or none when nothing is unsaved)
    plot()->setElements(model_->elements(), keepFeatures_);
    keepFeatures_ = false;
    updateCpAvailable();                          // (after the plot has the new scene: its V∞ decides)
    sceneChanged(focus);
    plot()->setSelectedElement(elements_->currentRow());
    updateEditActions();
    beaverScene();
}

void MainWindow::updateEditActions() {
    if (!undo_)
        return;
    const SceneModel &m = *model_;
    auto lowerFirst = [](const std::string &t) { return QString::fromStdString(t).toLower(); };
    undo_->setEnabled(m.canUndo());
    undo_->setText(m.canUndo() ? QStringLiteral("Undo ") + lowerFirst(m.undoText()) : QStringLiteral("Undo"));
    redo_->setEnabled(m.canRedo());
    redo_->setText(m.canRedo() ? QStringLiteral("Redo ") + lowerFirst(m.redoText()) : QStringLiteral("Redo"));
    const bool selected = elements_->currentRow() >= 0;
    for (QAction *a : {editAct_, dupAct_, delAct_})
        a->setEnabled(selected);
}

void MainWindow::flashDone() {
    if (model_->canUndo())
        flash(QString::fromStdString(model_->undoText()) + QStringLiteral("   —   ")
              + (shortcuts_.firstKey(QStringLiteral("edit.undo")).isEmpty()
                     ? QStringLiteral("Edit → Undo")
                     : shortcuts_.firstKey(QStringLiteral("edit.undo")) + QStringLiteral(" to undo")));
}

QString MainWindow::statusMessage() const { return statusBar()->currentMessage(); }

std::vector<physics::SceneIssue> MainWindow::previewIssues(const physics::Element &e, std::optional<int> row) const {
    // the problems a change would cause (the dialog's lines); those of OTHER elements get their list number, e.g.
    // "[2] Source / sink is behind the wall"
    auto [cand, issues] = model::previewChange(model_->elements(), e, row);
    const int own = row ? *row : int(cand.size()) - 1;
    for (physics::SceneIssue &s : issues)
        if (s.index && *s.index != own)
            s.issue.message = "[" + std::to_string(*s.index + 1) + "] " + s.issue.message;
    return issues;
}

bool MainWindow::runDialog(ElementDialog &dlg) {
    if (dialogHook)
        return dialogHook(dlg);
    return dlg.exec() == QDialog::Accepted;
}

void MainWindow::addElementDialog(const QString &key, std::optional<physics::cplx> at) {
    // the palette / Elements → Add: the dialog with the default values; the position is `at` (a type dropped on the
    // plot) or the view's centre (rounded to 0.1)
    const ElementView *view = elementView(key);
    if (!view)
        return;
    if (beaver_ && !beaver_->tourAllowsAdd(key))
        return;                                   // the tour: only in its own palette step
    physics::Element e = physics::Element::make(view->type);
    const physics::TypeInfo &info = e.info();
    if (info.posX >= 0 && at) {
        e.v[size_t(info.posX)] = at->real();
        e.v[size_t(info.posY)] = at->imag();
    } else if (info.posX >= 0 && qstrcmp(info.params[size_t(info.posX)].key, "x0") == 0) {
        const plot::Rect v = plot()->view();
        e.v[size_t(info.posX)] = std::round(5.0 * (v.x0 + v.x1)) / 10.0 + 0.0;
        e.v[size_t(info.posY)] = std::round(5.0 * (v.y0 + v.y1)) / 10.0 + 0.0;
    }
    ElementDialog dlg(*view, *theme_, false, e, [this](const physics::Element &x) { return previewIssues(x, std::nullopt); },
                      this);
    dlg.setProperty("tour_row", -1);              // (a new element; the tour reads it)
    bool accepted = false;
    tellBeaver(QStringLiteral("dialog_open"), QStringLiteral("add"), &dlg);
    if (runDialog(dlg)) {
        accepted = true;
        model_->add(dlg.element());
        flashDone();
    }
    tellBeaver(QStringLiteral("dialog_closed"), QVariantList{accepted, accepted});
}

void MainWindow::editElement(int row) {
    if (row < 0 || row >= int(model_->elements().size()))
        return;
    const physics::Element el = model_->elements()[size_t(row)];
    const QString kind = QString::fromLatin1(el.info().key);
    if (beaver_ && !beaver_->tourAllowsEdit(kind))
        return;                                   // the tour: only in its edit step
    ElementDialog dlg(elementView(el.type), *theme_, true, el,
                      [this, row](const physics::Element &x) { return previewIssues(x, row); }, this);
    dlg.setProperty("tour_row", row);             // (the element edited; the tour reads it)
    bool accepted = false, changed = false;
    tellBeaver(QStringLiteral("dialog_open"), QStringLiteral("edit"), &dlg);
    if (runDialog(dlg)) {
        accepted = true;
        const QString title = QString::fromStdString(model::elementTitle(el)).toLower();
        if (!model_->replace(row, dlg.element(), "Edit " + title.toStdString())) {
            flash(QStringLiteral("No change."));
        } else {
            changed = true;
            flashDone();
            tellBeaver(QStringLiteral("edited"), kind);
        }
    }
    tellBeaver(QStringLiteral("dialog_closed"), QVariantList{accepted, changed});
}

void MainWindow::moveElement(int row, const physics::Element &moved) {
    // Move mode: an element dragged to a new place (one undoable step); the features shown stay until the new ones
    if (row < 0 || row >= int(model_->elements().size()))
        return;
    const QString title = QString::fromStdString(model::elementTitle(model_->elements()[size_t(row)])).toLower();
    // live: the features shown stay until the new ones; hidden / frozen: those of the old place are not shown again
    keepFeatures_ = plot()->dragMode() == plot::PlotWidget::DragMode::Live;
    if (!model_->replace(row, moved, "Move " + title.toStdString()))
        plot()->setElements(model_->elements(), keepFeatures_);   // (nothing changed: the model again)
    keepFeatures_ = false;
    tellBeaver(QStringLiteral("moved"), QString::fromLatin1(moved.info().key));
    flashDone();
}

void MainWindow::duplicateElement(int row) {
    if (row >= 0 && row < int(model_->elements().size())) {
        model_->duplicate(row, DUPLICATE_OFFSET);
        flashDone();
    }
}

void MainWindow::deleteElement(int row) {
    if (row >= 0 && row < int(model_->elements().size())) {
        model_->remove(row);
        flashDone();
        tellBeaver(QStringLiteral("deleted"));
    }
}

void MainWindow::clearAll() {
    if (!model_->clear())
        flash(QStringLiteral("Nothing to clear."));
    else {
        flashDone();
        tellBeaver(QStringLiteral("cleared"));
    }
}

void MainWindow::undo() {
    plot()->cancelDrag();
    const std::string text = model_->undoText();
    model_->undo();
    if (!text.empty()) {
        flash(QStringLiteral("Undone: ") + QString::fromStdString(text));
        tellBeaver(QStringLiteral("undo"));
    }
}

void MainWindow::redo() {
    plot()->cancelDrag();
    const std::string text = model_->redoText();
    model_->redo();
    if (!text.empty()) {
        flash(QStringLiteral("Redone: ") + QString::fromStdString(text));
        tellBeaver(QStringLiteral("redo"));
    }
}

void MainWindow::selectElement(int row) {
    // from the plot or code; −1 clears the selection (also of a stagnation point)
    plot()->selectStagnation(std::nullopt);
    elements_->selectRow(row);
}

void MainWindow::setMouseMode(const QString &mode) {
    // the bar's buttons, View → Mouse mode and the keys V / M / H: one mode
    if (QToolButton *b = card_->bar()->modeButton(mode); b && !b->isChecked())
        b->setChecked(true);
    if (QAction *a = modeActions_.value(mode); a && !a->isChecked())
        a->setChecked(true);
    plot()->setMouseMode(mode == QLatin1String("move")  ? plot::PlotWidget::MouseMode::Move
                         : mode == QLatin1String("pan") ? plot::PlotWidget::MouseMode::Pan
                                                        : plot::PlotWidget::MouseMode::Select);
    tellBeaver(QStringLiteral("mouse_mode"), mode);           // (the tour waits for Move)
}

QString MainWindow::mouseMode() const {
    switch (plot()->mouseMode()) {
    case plot::PlotWidget::MouseMode::Move: return QStringLiteral("move");
    case plot::PlotWidget::MouseMode::Pan: return QStringLiteral("pan");
    default: return QStringLiteral("select");
    }
}

void MainWindow::registerShortcuts() {
    // the commands whose key the user can change (Edit → Keyboard shortcuts…; 1.x ids, labels and groups)
    const struct {
        const char *id;
        QAction *action;
        const char *label, *group;
    } rows[] = {{"file.new", newAct_, "New scene", "File"},
                {"file.open", openAct_, "Open…", "File"},
                {"file.save", saveAct_, "Save", "File"},
                {"file.save_as", saveAsAct_, "Save as…", "File"},
                {"file.export_figure", exportFig_, "Export figure…", "File"},
                {"file.export_animation", exportAnim_, "Export animation (GIF / MP4)…", "File"},
                {"file.export_data", exportData_, "Export data (CSV)…", "File"},
                {"file.exit", exitAct_, "Exit", "File"},
                {"edit.undo", undo_, "Undo", "Edit"},
                {"edit.redo", redo_, "Redo", "Edit"},
                {"edit.duplicate", dupAct_, "Duplicate selected element", "Edit"},
                {"view.fit", fitAct_, "Fit view", "View"},
                {"view.static", viewModeActions_.value(QStringLiteral("static")), "View: static streamlines", "View"},
                {"view.particles", viewModeActions_.value(QStringLiteral("particles")), "View: particles (animated)",
                 "View"},
                {"view.pulses", viewModeActions_.value(QStringLiteral("pulses")),
                 "View: pulses along streamlines (animated)", "View"},
                {"view.pause", pauseAct_, "Pause / continue the animation", "View"},
                {"view.fps", hudAction_, "Frame rate meter", "View"},
                {"mode.select", modeActions_.value(QStringLiteral("select")), "Mouse mode: Select", "Plot"},
                {"mode.move", modeActions_.value(QStringLiteral("move")), "Mouse mode: Move elements", "Plot"},
                {"mode.pan", modeActions_.value(QStringLiteral("pan")), "Mouse mode: Pan", "Plot"},
                {"help.guide", guideAct_, "User guide", "Help"},
                {"help.beaver", beaverAct_, "Beaver: his menu", "Help"}};
    for (const auto &r : rows)
        shortcuts_.add(QString::fromLatin1(r.id), r.action, QString::fromUtf8(r.label), QString::fromLatin1(r.group));
    for (const ElementView &t : elementViews())
        shortcuts_.add(QStringLiteral("add.") + t.key, addActions_.value(t.key),
                       QStringLiteral("Add %1…").arg(t.name.toLower()), QStringLiteral("Add element"), QStringList());
    shortcuts_.listeners.push_back([this] {
        QMap<QString, QString> hints;
        for (const QString &m : {QStringLiteral("select"), QStringLiteral("move"), QStringLiteral("pan")})
            hints.insert(m, shortcuts_.firstKey(QStringLiteral("mode.") + m));
        card_->bar()->setShortcutHints(hints);
    });
    shortcuts_.load();
}

void MainWindow::editShortcuts() {
    ShortcutsDialog dlg(shortcuts_, this);
    dlg.exec();
}

bool MainWindow::eventFilter(QObject *obj, QEvent *e) {
    // a mouse click anywhere in this window that is not on an element clears the selection. Not: the plot (it decides
    // itself: a symbol selects, an empty place clears), the element list (an item selects, empty space clears), the
    // Edit / Duplicate / Delete buttons and the menus (they act on the selection), other windows (dialogs)
    if (e->type() != QEvent::MouseButtonPress)
        return false;
    auto *w = qobject_cast<QWidget *>(obj);
    if (!w || w->window() != this)
        return false;
    // (Qt passes a press a child did not take on to its parents: decide by the widget really under the mouse)
    if (QWidget *under = w->childAt(static_cast<QMouseEvent *>(e)->position().toPoint()))
        w = under;
    QTreeWidget *tree = elements_->tree();
    QMenuBar *menus = header_->menuBar();
    if (w == tree->viewport()) {
        if (!tree->itemAt(static_cast<QMouseEvent *>(e)->position().toPoint()))
            QTimer::singleShot(0, this, [this] { selectElement(-1); });
    } else if (w->objectName() == QLatin1String("BeaverSprite") || w->objectName() == QLatin1String("BeaverBubble")) {
        // (grabbing the beaver, his menu)
    } else if (w == plot() || plot()->isAncestorOf(w) || w == menus || menus->isAncestorOf(w)
               || w == elements_->editButton() || w == elements_->duplicateButton() || w == elements_->deleteButton()) {
        // (they decide themselves)
    } else if (w != tree && !tree->isAncestorOf(w)) {
        selectElement(-1);
    }
    return false;
}

// ------------------------------------------------------------------------------------------------ state
void MainWindow::setMeterOn(bool on) {
    hudAction_->setChecked(on);                    // (toggled → the plot's meter)
    plot()->setHudVisible(on);
}

WindowState MainWindow::state() const {
    WindowState s;
    s.theme = theme_->name();
    s.scene = std::make_shared<model::SceneDocument>(*sceneDoc_);
    s.scene->elements = model_->elements();
    s.scenePath = sceneDocPath_;
    s.modified = model_->isModified();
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
    s.cpReference = settings_->cpReference();
    return s;
}

void MainWindow::restoreState(const WindowState &s) {
    applyTheme(Theme::byName(s.theme));
    if (s.scene)
        sceneDoc_ = s.scene;
    sceneDocPath_ = s.scenePath;
    model_->reset(sceneDoc_->elements);           // (the undo history stays with the old window)
    if (s.modified)
        model_->markModified();
    recovery_->changed();
    plot()->setView(s.view);
    plot()->setHudVisible(s.hud);
    hudAction_->setChecked(s.hud);
    settings_->setSliderValue(QStringLiteral("density"), s.density);
    settings_->setSliderValue(QStringLiteral("line_width"), s.lineWidth);
    settings_->setSliderValue(QStringLiteral("arrow_density"), s.arrowDensity);
    settings_->setCpReference(s.cpReference);
    plot()->setCpReference(s.cpReference);
    settings_->arrows()->setChecked(s.arrows);
    for (auto it = s.layers.begin(); it != s.layers.end(); ++it)
        if (QCheckBox *c = settings_->layer(it.key()))
            c->setChecked(it.value());
    if (!s.docks.isEmpty() && QMainWindow::restoreState(s.docks, LAYOUT_STATE_VERSION)) {
        layoutIsDefault_ = false;
        for (QDockWidget *d : {dockElements_, dockSettings_, dockSurface_})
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
        compareWanted_ = true;
        compareLine_ = compareLineNow(true);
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
    {
        try {
            model::SceneDocument doc = *sceneDoc_;                    // (a copy: the open scene stays as it is)
            doc.elements = model_->elements();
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
    WindowChrome::instance().setTheme(&theme);   // (dialogs and message boxes: title bar, icons, main button)
    // Qt draws the "panel will go here" band of a dragged dock in the palette's Highlight colour
    QPalette pal = qApp->palette();
    pal.setColor(QPalette::Highlight, theme.color("accent_strong"));
    pal.setColor(QPalette::HighlightedText, theme.color("accent_text"));
    pal.setColor(QPalette::Link, theme.color("accent"));
    qApp->setPalette(pal);
    header_->applyTheme(theme);
    if (surfacePanel_)
        surfacePanel_->applyTheme(theme);
    if (guide_)
        guide_->applyTheme(theme);
    if (verification_)
        verification_->applyTheme(theme);
    for (QDockWidget *d : {dockElements_, dockSettings_, dockSurface_}) {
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
    if (beaver_)
        beaver_->applyTheme(theme);
    for (QAction *a : themeGroup_->actions())
        a->setChecked(a->data().toString() == theme.name());
    if (model_ && elementsMenu_)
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
    if (!maybeSave()) {                           // (Cancel: the window stays)
        e->ignore();
        return;
    }
    saveLayout();
    recovery_->close();                           // closed normally: no copy to restore next time
    QMainWindow::closeEvent(e);
}

// ------------------------------------------------------------------------------------------------ Help (V2-19)
void MainWindow::showUserGuide(const QString &chapter) {
    if (!guide_)
        guide_ = new help::UserGuideDialog(*theme_, &shortcuts_, this);
    if (!chapter.isEmpty())
        guide_->showKey(chapter);
    guide_->show();
    guide_->raise();
    guide_->activateWindow();
}

void MainWindow::runVerification() {
    // one dialog, kept: a finished report stays (Run again makes a new one)
    if (!verification_) {
        verification_ = new help::VerificationDialog(*theme_, this);
        connect(verification_, &help::VerificationDialog::finished, this, [this](bool) {
            if (!beaver_ || !verification_->report())
                return;
            int ok = 0;
            for (const physics::Check &c : verification_->report()->checks)
                ok += c.ok() ? 1 : 0;
            beaver_->onVerified(ok, int(verification_->report()->checks.size()));
        });
    }
    verification_->show();
    verification_->raise();
    verification_->activateWindow();
    if (!verification_->running() && !verification_->report())
        verification_->start();
}

void MainWindow::showConventions() {
    help::ConventionsDialog dlg(*theme_, this);
    questions.modal(dlg);
}

void MainWindow::showAbout() {
    compareWanted_ = true;
    compareLine_ = compareLineNow(true);
    const QString app = QString::fromUtf8(app_info::APP_NAME);
    QMessageBox box(this);
    box.setWindowTitle(QStringLiteral("About %1").arg(app));
    box.setIconPixmap(windowIcon().pixmap(64, 64));
    box.setTextFormat(Qt::RichText);
    box.setText(QStringLiteral("<b>%1</b> %2 — %3<br>Interactive 2D incompressible, irrotational flow builder.<br><br>"
                               "Aerodynamics semester project, IZTECH Mechanical Engineering.")
                    .arg(app, QString::fromUtf8(app_info::APP_VERSION), QString::fromUtf8(app_info::APP_SUBTITLE)));
    // (while 2.0 is built: the facts of this build, as in the ▾ Graphics card panel)
    box.setInformativeText(QStringLiteral("<span style='font-family: \"%1\"; font-size: 8pt'>%2</span>")
                               .arg(makeFont("mono", 8).family(),
                                    infoText().toHtmlEscaped().replace(QLatin1Char('\n'), QStringLiteral("<br>"))));
    box.addButton(QMessageBox::Ok);
    questions.modal(box);
}

// ------------------------------------------------------------------------------------------------ GPU (V2-20)
void MainWindow::setDrawOnCard(bool on) {
    // the GPU box / View → Draw with the graphics card: at once, remembered for the next start
    const GpuInfo &info = plot()->gpuInfo();
    if (on && plot()->isValid() && !info.ok)
        on = false;                               // (no OpenGL 3.3: the box stays off)
    plot()->setDrawOnCard(on);
    gpu::setOnCardWanted(on);
    updateGpuControls();
    flash(on ? QStringLiteral("The graphics card draws the plot.")
             : QStringLiteral("The processor draws the plot (slower; tick GPU in the header to go back)."));
}

QString MainWindow::drawingText() const {
    const plot::PlotWidget *p = plot();
    const GpuInfo &info = p->gpuInfo();
    if (p->cardDraws())
        return QStringLiteral("The graphics card draws the plot.");
    if (p->isValid() && !info.ok)
        return QStringLiteral("The processor draws the plot: no OpenGL 3.3 here.");
    if (gpu::startup().crashedBefore && !gpu::onCardWanted())
        return QStringLiteral("The processor draws the plot: the last run ended while the graphics card was drawing.");
    return QStringLiteral("The processor draws the plot (the GPU box in the header is off).");
}

void MainWindow::updateGpuControls() {
    // the box, the View menu's switch, the ▾ panel and the crash lock follow who draws now
    const plot::PlotWidget *p = plot();
    const GpuInfo &info = p->gpuInfo();
    const bool possible = !p->isValid() || info.ok;          // (before the first frame: not known yet)
    QCheckBox *box = header_->plank()->gpu();
    const QSignalBlocker b1(box), b2(gpuAct_);
    box->setChecked(p->drawOnCard() && possible);
    box->setEnabled(possible);
    gpuAct_->setChecked(p->drawOnCard() && possible);
    gpuAct_->setEnabled(possible);
    if (!possible)
        box->setToolTip(QStringLiteral("No OpenGL 3.3 here: the processor draws the plot (%1)").arg(info.error.left(120)));
    if (p->isValid()) {
        gpuPanel_->setCard(info, p->cardDraws(), p->cardDraws() ? QString() : drawingText());
        if (p->cardDraws())
            gpu::guard().hold();                  // (a crash while the card draws: the next start on the processor)
        else
            gpu::guard().release();
    }
}

void MainWindow::showComputer() {
    gpu::Startup &start = gpu::startup();
    if (!start.known) {                           // (no start ran: find it now)
        start.facts = hardware::detect();
        start.known = true;
        start.onCard = plot()->drawOnCard();
    }
    help::ComputerDialog dlg(start.facts, drawingText(), this);
    connect(&dlg, &help::ComputerDialog::factsChanged, this,
            [](const hardware::Facts &f) { gpu::startup().facts = f; });
    questions.modal(dlg);
}

void MainWindow::startStartupCheck() {
    // Help → Developer → Startup check: the program closes and starts 3 times by itself (main.cpp --startup-chain)
    QMessageBox box(this);
    box.setWindowTitle(QStringLiteral("Startup check"));
    box.setText(QStringLiteral("The program closes and starts again three times by itself (about 2 minutes):"));
    box.setInformativeText(QStringLiteral(
        "1. as it starts now: right after the loading screen the plot is panned by itself (Static, Pulses, "
        "Particles), and again 25 s later;\n2. the same as the program started before V2-20;\n3. a normal start "
        "with the results — press Copy all and send them.\n\nDo not touch the mouse or the keyboard until the "
        "results appear. Start?"));
    box.setStandardButtons(QMessageBox::Yes | QMessageBox::Cancel);
    box.setDefaultButton(QMessageBox::Yes);
    if (box.exec() != QMessageBox::Yes || !maybeSave())
        return;
    const QString dir = dataFolder(QStringLiteral("startup-check"));
    for (const QString &f : QDir(dir).entryList(QDir::Files))
        QFile::remove(QDir(dir).filePath(f));
    if (!QProcess::startDetached(QCoreApplication::applicationFilePath(), {QStringLiteral("--startup-chain"),
                                                                          QStringLiteral("1")})) {
        questions.notify(true, QStringLiteral("Startup check"), QStringLiteral("The program could not be started again."));
        return;
    }
    model_->markClean();                          // (asked already: closing asks nothing more)
    QCoreApplication::exit(0);
}

void MainWindow::showStartupCheck(const QString &dir) {
    // the end of the startup check: both measurements, to copy
    auto read = [&dir](const char *name) {
        QFile f(QDir(dir).filePath(QLatin1String(name)));
        return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QStringLiteral("(not measured)\n");
    };
    const QString text = QStringLiteral("STARTUP CHECK — %1 %2 (%3)\n\n1) AS IT STARTS NOW (loading screen + warm-up)\n%4\n"
                                        "2) AS BEFORE V2-20 (no warm-up, the 1.x comparison at the start)\n%5")
                             .arg(QString::fromUtf8(app_info::APP_NAME), QString::fromUtf8(app_info::APP_VERSION),
                                  QString::fromUtf8(app_info::STAGE), read("a.txt"), read("b.txt"));
    QDialog dlg(this);
    dlg.setWindowTitle(QStringLiteral("Startup check"));
    auto *lay = new QVBoxLayout(&dlg);
    auto *title = new QLabel(QStringLiteral("Startup check: the results"));
    title->setObjectName(QStringLiteral("DialogTitle"));
    lay->addWidget(title);
    auto *note = new QLabel(QStringLiteral("Press Copy all and paste it into the chat."));
    note->setObjectName(QStringLiteral("Muted"));
    lay->addWidget(note);
    auto *edit = new QPlainTextEdit(text);
    edit->setReadOnly(true);
    edit->setFont(makeFont("mono", 8.5));
    edit->setLineWrapMode(QPlainTextEdit::NoWrap);
    lay->addWidget(edit, 1);
    auto *row = new QHBoxLayout();
    auto *folder = new QPushButton(QStringLiteral("Open folder"));
    connect(folder, &QPushButton::clicked, &dlg, [dir] { QDesktopServices::openUrl(QUrl::fromLocalFile(dir)); });
    auto *copy = new QPushButton(QStringLiteral("Copy all"));
    connect(copy, &QPushButton::clicked, &dlg, [text, copy] {
        QGuiApplication::clipboard()->setText(text);
        copy->setText(QStringLiteral("Copied ✓"));
    });
    auto *close = new QPushButton(QStringLiteral("Close"));
    connect(close, &QPushButton::clicked, &dlg, &QDialog::accept);
    row->addWidget(folder);
    row->addStretch(1);
    row->addWidget(copy);
    row->addWidget(close);
    makePrimary(copy);
    lay->addLayout(row);
    dlg.resize(980, 640);
    questions.modal(dlg);
}

void MainWindow::noteGpuCrash() {
    // the start found that the last run ended while the graphics card was drawing (main.cpp)
    questions.notify(false, QStringLiteral("Drawing with the processor"),
                     QStringLiteral("%1 closed unexpectedly last time while the graphics card was drawing (a graphics "
                                    "driver problem?). This time the processor draws the plot — slower, but safe.\n\n"
                                    "Tick GPU in the header to draw with the graphics card again (updating the "
                                    "graphics driver may help).")
                         .arg(QString::fromUtf8(app_info::APP_NAME)));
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
    updateGpuControls();
    gpuPanel_->setBuildFacts(infoText());
    static bool logged = false;                   // (once per run: a rebuilt window has the same card)
    if (!logged) {
        logged = true;
        errors::log(info.ok ? errors::Level::Info : errors::Level::Warning, QStringLiteral("graphics: ") + gpuLine_);
    }
}

void MainWindow::refreshLive() {
    // the counts in the status bar (with the frame rate while the plot moves), the title block's ⊗ count, the panel
    if (!theme_)
        return;
    plot::FrameMeter &meter = plot()->meter();
    const double fps = meter.fps(plot()->now());
    const physics::Scene &els = model_->elements();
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
    if (const QString line = compareLineNow(compareWanted_); line != compareLine_) {
        compareLine_ = line;
        gpuPanel_->setBuildFacts(infoText());
    }
}

void MainWindow::colourTitleBar() {
    flowy::colourTitleBar(this, *theme_);                // (chrome/window_chrome: every other window gets it when shown)
}

}  // namespace flowy

namespace flowy {

// ------------------------------------------------------------------------------------------------ V2-16 Cp reference
void MainWindow::showCpReference() {
    if (!dockSettings_->isVisible())
        dockSettings_->show();
    settings_->showCpReference();
    flash(QStringLiteral("Enter a reference speed V_ref for Cp (Computation → Cp reference)."));
}

void MainWindow::updateCpAvailable() {
    // the "needs a reference speed V_ref" notes: only when there is something to compute (an empty page has no V∞
    // either, but nothing is missing there)
    bool any = false;
    for (const physics::Element &e : model_->elements())
        any = any || e.enabled;
    settings_->setCpAvailable(!any || plot()->cpReference().has_value());
}

bool MainWindow::surfaceAlone() const {
    // nothing else open on its side: its column's width is its own
    const Qt::DockWidgetArea area = dockWidgetArea(dockSurface_);
    for (QDockWidget *d : {dockElements_, dockSettings_})
        if (d->isVisible() && dockWidgetArea(d) == area)
            return false;
    return true;
}

std::pair<int, int> MainWindow::surfaceWidthRange() const {
    // a remembered width outside [240 px, 45 % of the window] is not used (1.x SURFACE_WIDTH_RANGE)
    const int lo = 240;
    return {lo, std::max(lo + 60, int(0.45 * std::max(width(), 1)))};
}

int MainWindow::surfaceWidth() const {
    // the width it opens with: the remembered one, or the default (LAYOUT surface_panel_width)
    const auto [lo, hi] = surfaceWidthRange();
    const int w = settings().value(QString::fromLatin1(SURFACE_WIDTH_KEY), 0).toInt();
    return lo <= w && w <= hi ? w : int(layoutValue("surface_panel_width"));
}

void MainWindow::rememberSurfaceWidth() {
    const auto [lo, hi] = surfaceWidthRange();
    const int w = dockSurface_->width();
    if (!dockSurface_->isFloating() && surfaceAlone() && lo <= w && w <= hi)
        settings().setValue(QString::fromLatin1(SURFACE_WIDTH_KEY), w);
}

void MainWindow::fitSurfaceDock() {
    // a newly opened Surface pressure panel: as wide as last time (1.x _fit_surface_dock)
    if (!dockSurface_->isVisible() || dockSurface_->isFloating() || (QApplication::mouseButtons() & Qt::LeftButton))
        return;                                   // (where the user drags it, it stays: saveState keeps it)
    if (surfaceAlone())
        resizeDock(dockSurface_, surfaceWidth(), Qt::Horizontal);
    surfaceFitted_ = true;
}

// ------------------------------------------------------------------------------------------------ the beaver (V2-21)
void MainWindow::setBeaverShown(bool on) {
    settings().setValue(QStringLiteral("beaver/enabled"), on);
    if (beaverShown_ && beaverShown_->isChecked() != on)
        beaverShown_->setChecked(on);
    if (beaver_)
        beaver_->setEnabled(on);
}

void MainWindow::startBeaverSession() {
    // a first start (or `Flowy --first-run`): the beaver offers the tour; later starts: no question
    QSettings st = settings();
    const int starts = st.value(QStringLiteral("beaver/starts"), 0).toInt() + 1;
    st.setValue(QStringLiteral("beaver/starts"), starts);
    const bool first = qApp->property("first_run").toBool() ||
                       !st.value(QStringLiteral("beaver/tour_offered"), false).toBool();
    if (first)
        st.setValue(QStringLiteral("beaver/tour_offered"), true);
    QTimer::singleShot(1200, this, [this, first] {
        if (beaver_)
            beaver_->startSession(first);
    });
}

void MainWindow::beaverOn() {
    if (beaver_ && !beaver_->enabled())
        beaverShown_->setChecked(true);           // (toggled → setBeaverShown)
}

void MainWindow::tellBeaver(const QString &event, const QVariant &value, ElementDialog *dialog) {
    if (beaver_)
        beaver_->notify(event, value, dialog);
}

void MainWindow::forgetFirstStart() {
    QSettings st = settings();
    st.setValue(QStringLiteral("beaver/tour_offered"), false);
    st.setValue(QStringLiteral("beaver/starts"), 0);
    flash(QStringLiteral("The next start will be like a first start: the beaver will offer the tour again."));
}

// which element types were added (the tour waits for them; one element added by the user may get a remark) and the
// scene (a cylinder appeared …)
void MainWindow::beaverScene() {
    const physics::Scene &els = model_->elements();
    std::vector<QString> types;
    for (const physics::Element &e : els)
        types.push_back(QString::fromLatin1(e.info().key));
    const std::vector<QString> before = std::exchange(typesBefore_, types);
    if (!beaver_)
        return;
    auto count = [](const std::vector<QString> &v, const QString &t) { return std::count(v.begin(), v.end(), t); };
    QStringList told;
    for (const QString &t : types)
        if (!told.contains(t) && count(types, t) > count(before, t)) {
            told.append(t);
            tellBeaver(QStringLiteral("added"), t);
        }
    if (types.size() == before.size() + 1) {
        for (size_t k = els.size(); k-- > 0;)
            if (count(types, types[k]) > count(before, types[k])) {
                tellBeaver(QStringLiteral("element_added"), elementKind(els[k]));
                break;
            }
    }
    beaver_->notifyScene(els);
}

}  // namespace flowy
