// main_window.h — Flowy 2.0's window (V2-13: the shell of 1.x's app/main_window.py and app/window/): the wooden header
// with the SHEET pill, the GPU box and the menus on the ruler; the element palette and the plot card (bar, plot, title
// block) on the drafting paper; the side panels Elements and Plot settings (movable left / right, stacked, remembered);
// the status bar (the values under the mouse, the scene check, the counts); the Graphics card panel under the arrow
// beside the GPU box.
//
// What the shell already does: open / save as / presets, every layer and streamline setting, the view range, Fit,
// themes, the frame rate, the layout. What comes later is shown disabled with its package in the tooltip: adding and
// editing elements, undo / redo, Move (V2-14), New / Save / recent files (V2-15), Surface pressure (V2-16),
// Particles / Pulses (V2-17), Export (V2-18), the help dialogs (V2-19), the GPU box (V2-20), the beaver (V2-21).
#pragma once

#include "plot/plot_widget.h"
#include "plot/view.h"

#include <QMainWindow>
#include <QMap>

#include <memory>

class QAction;
class QActionGroup;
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
class Theme;
struct GpuInfo;
namespace model {
struct SceneDocument;
}
namespace dev {
class Benchmark;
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
    SettingsPanel *settingsPanel() const { return settings_; }
    ElementsPanel *elementsPanel() const { return elements_; }
    QString infoText() const;                      // what the program runs on (the Graphics card panel, About, tests)
    void openScene(const QString &path);           // File → Open, Presets, the command line
    const model::SceneDocument *scene() const { return sceneDoc_.get(); }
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

private:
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
    void sceneChanged();                           // the list, the scene check, the titles, the Elements menu
    void updateTitles();
    void updateViewTexts();
    void applySceneSettings(const model::SceneDocument &doc);
    void applySetting(const QString &key, double value);
    void layerToggled(const QString &key, bool on);
    void zoomLimit(bool closer);
    void flash(const QString &text, int ms = 5000);

    const Theme *theme_ = nullptr;
    HeaderBar *header_ = nullptr;
    QWidget *desk_ = nullptr;
    ElementPalette *palette_ = nullptr;
    DropIndicator *drop_ = nullptr;
    QString paletteSide_ = QStringLiteral("left");
    PlotCard *card_ = nullptr;
    ElementsPanel *elements_ = nullptr;
    SettingsPanel *settings_ = nullptr;
    QDockWidget *dockElements_ = nullptr, *dockSettings_ = nullptr;
    bool layoutIsDefault_ = true;
    bool shownOnce_ = false;
    GpuPanel *gpuPanel_ = nullptr;
    QLabel *probe_ = nullptr;
    QToolButton *issue_ = nullptr;
    QLabel *count_ = nullptr;
    QMenu *elementsMenu_ = nullptr;
    QActionGroup *themeGroup_ = nullptr;
    QAction *hudAction_ = nullptr;
    QMap<QString, QAction *> layerActions_, sectionActions_, modeActions_;
    QTimer *liveTimer_ = nullptr;
    QString gpuLine_;
    QString compareLine_;
    std::shared_ptr<model::SceneDocument> sceneDoc_;
    QString sceneDocPath_;
    bool modified_ = false;
    plot::Rect shownView_;                     // (the view range the panel and the title block show)                    // unsaved changes (a preset is a new, unsaved scene)
    dev::Benchmark *bench_ = nullptr;
};

}  // namespace flowy
