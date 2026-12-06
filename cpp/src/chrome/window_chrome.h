// window_chrome.h — every window of the program in its own look (V2-15a): the title bar in the plank's colours
// (Windows 11; the main window, dialogs, message boxes — not the system's own file dialogs), message boxes with the
// program's icons (a disc in the theme's colour: ? question, i information, ! warning, ✕ error) instead of Windows'
// blue / yellow ones, and their main button in the plank colour (the stylesheet's QPushButton#Primary).
#pragma once

#include <QMessageBox>
#include <QObject>
#include <QPixmap>

namespace flowy {

class Theme;

void colourTitleBar(QWidget *window, const Theme &theme);     // (no-op outside Windows)
QPixmap dialogIcon(QMessageBox::Icon kind, const Theme &theme, int size = 40);
void makePrimary(class QPushButton *button);                    // the plank-coloured main button (re-polished)

// on qApp: styles each window when it is shown (WindowChrome::instance().setTheme from the main window)
class WindowChrome : public QObject {
    Q_OBJECT
public:
    static WindowChrome &instance();
    void setTheme(const Theme *theme);
    const Theme &theme() const;                 // (light until a window sets one)
    void style(QWidget *window);                // (also on demand: tests, a window already shown)

protected:
    bool eventFilter(QObject *obj, QEvent *e) override;

private:
    const Theme *theme_ = nullptr;
    bool installed_ = false;
};

}  // namespace flowy
