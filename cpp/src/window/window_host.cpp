#include "window/window_host.h"

#include "app_info.h"
#include "window/main_window.h"

#include <QSettings>
#include <QSurfaceFormat>
#include <QTimer>

namespace flowy {

namespace {
QSettings settings() {
    return QSettings(QString::fromUtf8(app_info::ORGANIZATION), QString::fromUtf8(app_info::SETTINGS_NAME));
}
const QString UNLIMITED_KEY = QStringLiteral("plot/unlimited_fps");
}  // namespace

WindowHost::WindowHost(const QString &themeName, QObject *parent) : QObject(parent) {
    window_ = std::make_unique<MainWindow>(themeName);
    adopt();
}

WindowHost::~WindowHost() = default;

void WindowHost::setFrameRate(bool unlimited) {
    QSurfaceFormat fmt;
    fmt.setRenderableType(QSurfaceFormat::OpenGL);
    fmt.setVersion(3, 3);
    fmt.setProfile(QSurfaceFormat::CoreProfile);
    fmt.setSwapInterval(unlimited ? 0 : 1);
    QSurfaceFormat::setDefaultFormat(fmt);
}

bool WindowHost::unlimitedNow() {
    return QSurfaceFormat::defaultFormat().swapInterval() == 0;
}

bool WindowHost::savedUnlimited() {
    return settings().value(UNLIMITED_KEY, false).toBool();
}

void WindowHost::adopt() {
    // (queued: the old window is deleted after the menu that asked for it has closed)
    connect(window_.get(), &MainWindow::reopenRequested, this,
            [this](bool unlimited) { reopen(unlimited); }, Qt::QueuedConnection);
}

void WindowHost::reopen(bool unlimited, bool remember) {
    if (remember)
        settings().setValue(UNLIMITED_KEY, unlimited);
    const WindowState state = window_->state();
    const bool shown = window_->isVisible();
    window_.reset();
    setFrameRate(unlimited);
    window_ = std::make_unique<MainWindow>(state.theme);
    adopt();
    window_->restoreState(state);
    if (shown) {
        if (state.maximized)
            window_->showMaximized();
        else
            window_->show();
    }
}

}  // namespace flowy
