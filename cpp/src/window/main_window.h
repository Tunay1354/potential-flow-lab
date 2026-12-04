// main_window.h — Flowy 2.0's window while it is built. V2-04: the wooden header with the menus and the "engine room"
// card: what the program runs on, the new OpenGL plot (pan / zoom / Fit, grid, axes, the elements' symbols and walls),
// a preset picker and the opened scene's elements with the scene check. The real window (panels, plot card, status
// bar) replaces the card from V2-13 on.
#pragma once

#include "plot/plot_widget.h"
#include "plot/view.h"

#include <QMainWindow>

#include <memory>

class QCheckBox;
class QComboBox;
class QSlider;
class QLabel;
class QActionGroup;
class QAction;
class QTimer;

namespace flowy {

class HeaderBar;
class PaperArea;
class Theme;
struct GpuInfo;
namespace model {
struct SceneDocument;
}
namespace plot {
class PlotWidget;
}
namespace dev {
class Benchmark;
}

// what a reopened window takes over (View → Frame rate needs a new window: see main.cpp)
struct WindowState {
    QString theme;
    std::shared_ptr<model::SceneDocument> scene;
    QString scenePath;
    plot::Rect view;
    bool hud = false;
    int density = 5, lineWidth = 2;           // slider positions (1.x)
    bool arrows = true;                        // V2-09
    int arrowDensity = 1;                      // (slider position)
    bool streamlines = true;
    bool equipotentials = false;               // V2-07
    bool stagnation = true, dividing = false;  // V2-08
    bool bodies = false;                       // V2-10
    int map = 0;                              // plot::MapKind
    bool maximized = true;
    QRect geometry;
};

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(const QString &themeName = QStringLiteral("light"), QWidget *parent = nullptr);
    ~MainWindow() override;
    void applyTheme(const Theme &theme);
    const Theme &theme() const { return *theme_; }
    plot::PlotWidget *plot() const { return plot_; }
    QString infoText() const;                      // the card's facts as plain text (tests, the log)
    void openScene(const QString &path);           // File → Open, the preset picker, the command line
    const model::SceneDocument *scene() const { return sceneDoc_.get(); }
    QString liveText() const;                      // the line under the plot (fps, view, cursor)

    void setMeterOn(bool on);                      // View → Frame rate meter (F3)
    WindowState state() const;
    void restoreState(const WindowState &s);

    // the smoothness benchmark (dev/benchmark.h): results to `file` (empty: next to the program); a window with the
    // table at the end unless quitAfter (then the program closes: command line)
    void runBenchmark(const QString &file, double secondsPerRow, bool quitAfter);
    // the field layers as the check boxes set them (the command line's --layers)
    void setFieldLayers(bool streamlines, bool equipotentials, plot::MapKind map, bool stagnation = true,
                        bool dividing = false, bool arrows = true, bool bodies = false);
    // Help → Save a GPU report (V2-06e): the scene with this view (scene.pflow) + the plot's report into dir
    plot::PlotWidget::GpuReport saveGpuReport(const QString &dir);

signals:
    void reopenRequested(bool unlimited);          // View → Frame rate changed: main.cpp builds a new window

private:
    void buildMenus();
    void onGpuReady(const GpuInfo &info);
    void refreshLive();
    void colourTitleBar();
    void showScene();
    void fillPresets();
    QWidget *buildStreamControls(QWidget *parent);
    QWidget *buildLayerControls(QWidget *parent);   // V2-07 / V2-08: dividing lines, stagnation points, φ, |V| / Cp
    void applySceneSettings(const model::SceneDocument &doc);
    void zoomLimit(bool closer);

    const Theme *theme_ = nullptr;
    PaperArea *paper_ = nullptr;
    HeaderBar *header_ = nullptr;
    QWidget *card_ = nullptr;
    QLabel *cardTitle_ = nullptr;
    QLabel *info_ = nullptr;
    QLabel *live_ = nullptr;
    QLabel *status_ = nullptr;
    QComboBox *presets_ = nullptr;
    QCheckBox *showLines_ = nullptr;
    QCheckBox *showPhi_ = nullptr, *showSpeed_ = nullptr, *showCp_ = nullptr;
    QCheckBox *showStagnation_ = nullptr, *showDividing_ = nullptr, *showBodies_ = nullptr;
    QSlider *density_ = nullptr, *width_ = nullptr, *arrowDensity_ = nullptr;
    QLabel *densityValue_ = nullptr, *widthValue_ = nullptr, *arrowDensityValue_ = nullptr;
    QCheckBox *arrows_ = nullptr;
    plot::PlotWidget *plot_ = nullptr;
    QActionGroup *themeGroup_ = nullptr;
    QAction *hudAction_ = nullptr;
    QTimer *liveTimer_ = nullptr;
    QString gpuLine_;
    QString compareLine_;
    QLabel *scene_ = nullptr;
    std::shared_ptr<model::SceneDocument> sceneDoc_;
    QString sceneDocPath_;
    dev::Benchmark *bench_ = nullptr;
};

}  // namespace flowy
