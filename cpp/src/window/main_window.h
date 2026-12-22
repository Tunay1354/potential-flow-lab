// main_window.h — Flowy 2.0's window (V2-13: the shell of 1.x's app/main_window.py and app/window/): the wooden header
// with the SHEET pill, the GPU box and the menus on the ruler; the element palette and the plot card (bar, plot, title
// block) on the drafting paper; the side panels Elements and Plot settings (movable left / right, stacked, remembered);
// the status bar (the values under the mouse, the scene check, the counts); the Graphics card panel under the arrow
// beside the GPU box.
//
// What the shell already does: open / save as / presets, every layer and streamline setting, the view range, Fit,
// themes, the frame rate, the layout; since V2-14 the scene model with undo / redo (every change of the elements is a
// command: the palette, the Elements panel and menu, the plot's Move mode, presets) and the keyboard shortcuts the user
// can change; since V2-15 the scene as a file (main_files.cpp), the scene check's list, autosave + recovery. What comes
// later is shown disabled with its package in the tooltip: Surface pressure (V2-16),
// Particles / Pulses (V2-17), Export (V2-18), the help dialogs (V2-19), the GPU box (V2-20), the beaver (V2-21).
#pragma once

#include "physics/validation.h"
#include "plot/plot_widget.h"
#include "plot/view.h"
#include "app/recent_files.h"
#include "app/recovery.h"
#include "window/shortcuts.h"

#include <QMainWindow>
#include <QMap>

#include <functional>
#include <memory>
#include <optional>

class QAction;
class QDragEnterEvent;
class QDropEvent;
class QMimeData;
class QActionGroup;
class QDialog;
class QDockWidget;
class QLabel;
class QMenu;
class QTimer;
class QToolButton;

namespace flowy {

class DropIndicator;
class ElementPalette;
class ElementsPanel;
class GpuPanel;
class HeaderBar;
class PlotCard;
class SettingsPanel;
class SurfacePanel;
class Theme;
namespace help {
class UserGuideDialog;
class VerificationDialog;
}  // namespace help

QString safeFileName(const QString &text, const QString &fallback);   // without the characters Windows forbids
struct GpuInfo;
class ElementDialog;
namespace model {
struct SceneDocument;
class SceneModel;
}
namespace dev {
class Benchmark;
}
namespace beaver {
class Beaver;
}

// what a reopened window takes over (View → Frame rate needs a new window: see window_host)
struct WindowState {
    QString theme;
    std::shared_ptr<model::SceneDocument> scene;
    QString scenePath;
    bool modified = false;
    plot::Rect view;
    bool hud = false;
    double density = 1.0, lineWidth = 1.4, arrowDensity = 1.0;   // the sliders' values (1.x)
    bool arrows = true;
    QMap<QString, bool> layers;                // Plot settings → Layers
    bool maximized = true;
    QRect geometry;
    QByteArray docks;                          // QMainWindow::saveState
    QString paletteSide = QStringLiteral("left");
    QStringList hiddenSections;
    std::optional<double> cpReference;         // Computation → Cp reference (custom V_ref)
};

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(const QString &themeName = QStringLiteral("light"), QWidget *parent = nullptr);
    ~MainWindow() override;
    void applyTheme(const Theme &theme);
    const Theme &theme() const { return *theme_; }
    plot::PlotWidget *plot() const;
    PlotCard *card() const { return card_; }
    HeaderBar *header() const { return header_; }
    beaver::Beaver *beaver() const { return beaver_; }   // the mascot (V2-21)
    void setBeaverShown(bool on);                  // View → Beaver (remembered)
    void startBeaverSession();                     // (main.cpp, the window ready) counts the start; a first start:
                                                   // the beaver offers the tour
    void forgetFirstStart();                       // Help → Beaver → Next start as a first-time user
    SettingsPanel *settingsPanel() const { return settings_; }
    ElementsPanel *elementsPanel() const { return elements_; }
    SurfacePanel *surfacePanel() const { return surfacePanel_; }
    QDockWidget *surfaceDock() const { return dockSurface_; }
    QDockWidget *settingsDock() const { return dockSettings_; }
    QDockWidget *elementsDock() const { return dockElements_; }
    ElementPalette *palette() const { return palette_; }
    void setMouseMode(const QString &mode);    // select, move, pan (the bar's buttons, View → Mouse mode, V / M / H)
    QString mouseMode() const;
    void setViewMode(const QString &mode);     // static, particles, pulses (V2-17: the bar's buttons, View menu)
    QString viewMode() const;
    void togglePause();                        // Space: pause / continue the animation
    QAction *pauseAction() const { return pauseAct_; }
    void showCpReference();                        // "set V_ref…" (a note card, the panels): the V_ref field in view
    QString infoText() const;                      // what the program runs on (the Graphics card panel, About, tests)
    // ---- the scene as a file (V2-15; 1.x app/window/files.py). Each returns false when cancelled or failed.
    bool newScene();                               // File → New: empty scene, default view, empty undo history
    bool openScene(const QString &path = QString());   // File → Open (asks when empty), recent, a drop, the command
                                                       // line; a preset's file → loadPreset
    bool loadPreset(const QString &path);          // Presets: a new, unsaved scene in ONE undoable step
    bool saveScene();                              // File → Save (asks for a name the first time)
    bool saveSceneAs();
    bool maybeSave();                              // unsaved changes: Save / Don't save / Cancel (false = cancelled)
    model::SceneDocument currentDocument() const;  // the scene as it is saved: elements, title, view, plot settings
    QString scenePath() const { return sceneDocPath_; }
    bool offerRecovery();                          // at start: a scene left by a crash → "Restore it?" (true: restored)
    // the questions the file commands ask (tests replace them)
    struct Questions {
        std::function<QString()> saveChanges;                           // "save" | "discard" | "cancel"
        std::function<QString(const QString &start)> openPath;          // "" = cancelled
        std::function<QString(const QString &suggested)> savePath;      // "" = cancelled
        std::function<void(bool warning, const QString &title, const QString &text)> notify;
        std::function<QString(const recovery::RecoveredScene &)> restore;   // "restore" | "discard" | "later"
        std::function<bool(QDialog &)> exportOptions;                   // an export dialog: true = Export…
        std::function<void(QDialog &)> modal;                           // Sign conventions, About (tests: no exec)
        std::function<QString(const QString &suggested, const QString &filter)> exportPath;   // "" = cancelled
    } questions;
    recovery::SessionRecovery *sessionRecovery() const { return recovery_; }
    void showIssues();                             // the status bar's scene check clicked: every issue
    // ---- Help (V2-19; 1.x menus._build_help_menu): the user guide (not modal, kept: F1 again brings it up at the
    // chapter it shows), the verification dialog (kept: its report stays until Run again), sign conventions, About
    void showUserGuide(const QString &chapter = QString());
    void runVerification();
    void showConventions();
    void showAbout();
    // ---- who draws (V2-20): the GPU box / View → Draw with the graphics card; Help → Your computer…
    void setDrawOnCard(bool on);
    QString drawingText() const;                  // "The graphics card draws the plot." / "The processor … (why)"
    void showComputer();
    void noteGpuCrash();                          // (main.cpp: the last run ended while the card drew)
    // Help → Developer → Startup check (V2-20a): 3 starts by itself, then the results (main.cpp --startup-chain)
    void startStartupCheck();
    void showStartupCheck(const QString &dir);
    help::UserGuideDialog *userGuide() const { return guide_; }
    help::VerificationDialog *verificationDialog() const { return verification_; }
    // ---- File → Export (V2-18; 1.x app/window/exporting.py, main_export.cpp): options dialog, where to save, write
    bool exportFigure();
    bool exportAnimation();                        // the plot switches to the chosen animation and stays there
    bool exportData();
    bool exportSurface();                          // the Surface pressure panel's Export CSV…: Cp along all surfaces
    const model::SceneDocument *scene() const { return sceneDoc_.get(); }
    model::SceneModel &sceneModel() { return *model_; }
    Shortcuts &shortcuts() { return shortcuts_; }

    // ---- editing the scene (V2-14; 1.x MainWindow's element commands): every change goes through the model
    void addElementDialog(const QString &key, std::optional<physics::cplx> at = std::nullopt);
    void editElement(int row);
    void moveElement(int row, const physics::Element &moved);   // a drag on the plot let go
    void duplicateElement(int row);
    void deleteElement(int row);
    void clearAll();
    void undo();
    void redo();
    void selectElement(int row);                   // −1: nothing (also no stagnation point)
    void editShortcuts();
    // (tests) instead of a modal exec(): the hook fills the dialog and answers (true = Apply); nullptr = exec()
    std::function<bool(ElementDialog &)> dialogHook;
    QString statusMessage() const;                 // the status bar's message now
    QString probeText() const;                     // the status bar's values under the mouse
    QString issueText() const;                     // the status bar's scene check

    void setMeterOn(bool on);                      // View → Frame rate meter (F3)
    WindowState state() const;
    void restoreState(const WindowState &s);
    void resetLayout();                            // View → Panels → Reset layout
    void setPaletteSide(const QString &side);      // "left" / "right" of the plot
    QString paletteSide() const { return paletteSide_; }
    void setGpuPanelShown(bool on);

    // the smoothness benchmark (dev/benchmark.h): results to `file` (empty: next to the program); a window with the
    // table at the end unless quitAfter (then the program closes: command line)
    void runBenchmark(const QString &file, double secondsPerRow, bool quitAfter);
    // the field layers as the check boxes set them (the command line's --layers)
    void setFieldLayers(bool streamlines, bool equipotentials, plot::MapKind map, bool stagnation = true,
                        bool dividing = false, bool arrows = true, bool bodies = false);
    // Help → Developer → Save a GPU report (V2-06e): the scene with this view (scene.pflow) + the plot's report
    plot::PlotWidget::GpuReport saveGpuReport(const QString &dir);

signals:
    void reopenRequested(bool unlimited);          // View → Frame rate changed: window_host builds a new window

protected:
    void paintEvent(QPaintEvent *e) override;
    void resizeEvent(QResizeEvent *e) override;
    void showEvent(QShowEvent *e) override;
    void closeEvent(QCloseEvent *e) override;
    void dragEnterEvent(QDragEnterEvent *e) override;   // a .pflow file dropped on the window opens it
    void dropEvent(QDropEvent *e) override;

private:
    QString exportSuggestion(const QString &extension) const;   // the last export folder + the scene's name
    QString askExportPath(const QString &extension, const QString &filter);   // with the extension added if missing
    QDockWidget *makeDock(const QString &title, QWidget *body);
    void placeDockCard(QDockWidget *d);
    void defaultDockLayout();
    void defaultHeights();
    void resizeDock(QDockWidget *d, int size, Qt::Orientation o);
    void saveLayout();
    void restoreLayout();
    void buildPalette();
    void buildMenus();
    void buildStatusBar();
    void connectPanels();
    void rebuildElementsMenu();
    void placeGpuPanel();
    void onGpuReady(const GpuInfo &info);
    void refreshLive();
    void colourTitleBar();
    // the list (its selection afterwards: −1 none, nullopt keep), the scene check, the titles, the Elements menu
    void sceneChanged(std::optional<int> select = std::nullopt);
    void updateTitles();
    void updateViewTexts();
    void applySceneSettings(const model::SceneDocument &doc);
    void applySetting(const QString &key, double value);
    void layerToggled(const QString &key, bool on);
    void zoomLimit(bool closer);
    void flash(const QString &text, int ms = 5000);
    void onModelChanged(std::optional<int> focus);
    void updateEditActions();
    void flashDone();
    std::vector<physics::SceneIssue> previewIssues(const physics::Element &e, std::optional<int> row) const;
    bool runDialog(ElementDialog &dlg);
    void registerShortcuts();
    bool eventFilter(QObject *obj, QEvent *e) override;   // a click elsewhere in the window clears the selection

    const Theme *theme_ = nullptr;
    HeaderBar *header_ = nullptr;
    QWidget *desk_ = nullptr;
    ElementPalette *palette_ = nullptr;
    DropIndicator *drop_ = nullptr;
    QString paletteSide_ = QStringLiteral("left");
    PlotCard *card_ = nullptr;
    ElementsPanel *elements_ = nullptr;
    SettingsPanel *settings_ = nullptr;
    QDockWidget *dockElements_ = nullptr, *dockSettings_ = nullptr, *dockSurface_ = nullptr;
    bool layoutIsDefault_ = true;
    bool shownOnce_ = false;
    GpuPanel *gpuPanel_ = nullptr;
    QLabel *probe_ = nullptr;
    QToolButton *issue_ = nullptr;
    QLabel *count_ = nullptr;
    QMenu *elementsMenu_ = nullptr;
    QActionGroup *themeGroup_ = nullptr;
    QAction *hudAction_ = nullptr;
    QMap<QString, QAction *> layerActions_, sectionActions_, modeActions_, viewModeActions_, addActions_;
    std::unique_ptr<model::SceneModel> model_;
    Shortcuts shortcuts_;
    QAction *newAct_ = nullptr, *openAct_ = nullptr, *saveAct_ = nullptr, *saveAsAct_ = nullptr, *exportFig_ = nullptr,
            *exportAnim_ = nullptr, *exportData_ = nullptr, *exitAct_ = nullptr, *undo_ = nullptr, *redo_ = nullptr,
            *editAct_ = nullptr, *dupAct_ = nullptr, *delAct_ = nullptr, *fitAct_ = nullptr, *pauseAct_ = nullptr,
            *guideAct_ = nullptr, *beaverAct_ = nullptr;
    bool keepFeatures_ = false;                    // the next model change is a drag let go (the features stay till new)
    QTimer *liveTimer_ = nullptr;
    QString gpuLine_;
    QString compareLine_;
    bool compareWanted_ = false;                  // the 1.x comparison runs only once asked (V2-20)
    QAction *gpuAct_ = nullptr;
    void updateGpuControls();
    std::shared_ptr<model::SceneDocument> sceneDoc_;
    QString sceneDocPath_;
    RecentFiles recent_;
    SurfacePanel *surfacePanel_ = nullptr;
    help::UserGuideDialog *guide_ = nullptr;
    help::VerificationDialog *verification_ = nullptr;
    void updateCpAvailable();
    void fitSurfaceDock();
    bool surfaceAlone() const;
    std::pair<int, int> surfaceWidthRange() const;
    int surfaceWidth() const;
    void rememberSurfaceWidth();
    bool surfaceFitted_ = false;                   // opened and set to its width (a hiding after it remembers it)
    recovery::SessionRecovery *recovery_ = nullptr;
    QMenu *recentMenu_ = nullptr;
    bool writeScene(const QString &path);
    void applyDocument(const model::SceneDocument &doc, bool settings);   // the view (+ the plot settings)
    void rebuildRecentMenu();
    static QString droppedScene(const QMimeData *mime);
    plot::Rect shownView_;                     // (the view range the panel and the title block show)
    dev::Benchmark *bench_ = nullptr;
    beaver::Beaver *beaver_ = nullptr;
    QAction *beaverShown_ = nullptr, *faqAct_ = nullptr;
    std::vector<QString> typesBefore_;             // the element types before the last change (the beaver's remarks)
    bool hadErrors_ = false;
    void tellBeaver(const QString &event, const QVariant &value = {}, ElementDialog *dialog = nullptr);
    void beaverScene();
    void beaverOn();                               // (his menu / questions asked for: switch him on if he was off)
};

}  // namespace flowy
