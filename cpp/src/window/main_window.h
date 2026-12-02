// main_window.h — Flowy 2.0's window. At V2-02 it holds the wooden header with the menus and one card, the
// "engine room": what the program runs on (Qt, compiler, graphics card, screen) and a live OpenGL view with its
// frame rate. The real window (panels, plot, status bar) replaces the card from V2-13 on.
#pragma once

#include <QMainWindow>

#include <memory>

class QLabel;
class QActionGroup;
class QTimer;

namespace flowy {

class GlTestView;
class HeaderBar;
class PaperArea;
class Theme;
struct GpuInfo;
namespace model {
struct SceneDocument;
}

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(const QString &themeName = QStringLiteral("light"), QWidget *parent = nullptr);
    void applyTheme(const Theme &theme);
    const Theme &theme() const { return *theme_; }
    GlTestView *glView() const { return glView_; }
    QString infoText() const;          // the card's facts as plain text (tests, the log)
    void openScene(const QString &path);           // File → Open (V2-03: listed, not drawn yet)
    const model::SceneDocument *scene() const { return sceneDoc_.get(); }
    ~MainWindow() override;

private:
    void buildMenus();
    void onGpuReady(const GpuInfo &info);
    void refreshLive();
    void colourTitleBar();
    void showScene();

    const Theme *theme_ = nullptr;
    PaperArea *paper_ = nullptr;
    HeaderBar *header_ = nullptr;
    QWidget *card_ = nullptr;
    QLabel *cardTitle_ = nullptr;
    QLabel *info_ = nullptr;
    QLabel *live_ = nullptr;
    QLabel *status_ = nullptr;
    GlTestView *glView_ = nullptr;
    QActionGroup *themeGroup_ = nullptr;
    QTimer *liveTimer_ = nullptr;
    QString gpuLine_;
    QString compareLine_;
    QLabel *scene_ = nullptr;
    std::unique_ptr<model::SceneDocument> sceneDoc_;
    QString sceneDocPath_;
};

}  // namespace flowy
