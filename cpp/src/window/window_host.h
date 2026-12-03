// window_host.h — owns the main window. A window presents its frames with the frame-rate setting it was made with
// (OpenGL swap interval: 1 = in step with the screen, 0 = unlimited), so View → Frame rate builds the window again:
// the same scene, view, theme and meter, made with the new setting (a blink, no restart).
#pragma once

#include <QObject>
#include <QString>

#include <memory>

namespace flowy {

class MainWindow;

class WindowHost : public QObject {
    Q_OBJECT
public:
    explicit WindowHost(const QString &themeName, QObject *parent = nullptr);
    ~WindowHost() override;
    MainWindow *window() const { return window_.get(); }

    // the default surface format of every OpenGL view: 3.3 core, vsync on / off
    static void setFrameRate(bool unlimited);
    static bool unlimitedNow();
    static bool savedUnlimited();                 // the user's choice (settings)

    // a new window with the other setting; remember = keep the choice for the next start (not in tests)
    void reopen(bool unlimited, bool remember = true);

private:
    void adopt();
    std::unique_ptr<MainWindow> window_;
};

}  // namespace flowy
