// main_window.h — Flowy 2.0's window. At V2-02 it holds the wooden header with the menus and one card, the
// "engine room": what the program runs on (Qt, compiler, graphics card, screen) and a live OpenGL view with its
// frame rate. The real window (panels, plot, status bar) replaces the card from V2-13 on.
#pragma once

#include <QMainWindow>

class QLabel;
class QActionGroup;
class QTimer;

namespace flowy {

class GlTestView;
class HeaderBar;
class PaperArea;
class Theme;
struct GpuInfo;

class MainWindow : public QMainWindow {
    Q_OBJECT
public:
    explicit MainWindow(const QString &themeName = QStringLiteral("light"), QWidget *parent = nullptr);
    void applyTheme(const Theme &theme);
    const Theme &theme() const { return *theme_; }
    GlTestView *glView() const { return glView_; }
    QString infoText() const;          // the card's facts as plain text (tests, the log)

private:
    void buildMenus();
    void onGpuReady(const GpuInfo &info);
    void refreshLive();
    void colourTitleBar();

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
};

}  // namespace flowy
