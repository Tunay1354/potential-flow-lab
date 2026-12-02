// header.h — the wooden header (port of 1.x app/chrome/header.py): the logo, the plank with the program name, and
// the ruler that carries the menus. The SHEET pill and the GPU box come with the window shell (V2-13).
#pragma once

#include <QWidget>

class QLabel;
class QMenuBar;
class QPainter;

namespace flowy {

class Theme;

// Program mark: a square paper tile with streamlines passing a rust-coloured cylinder (40 × 40 design).
void drawLogo(QPainter &p, const QRectF &rect, const Theme &theme);
QPixmap logoPixmap(const Theme &theme, int size, qreal dpr);

class Plank : public QWidget {
    Q_OBJECT
public:
    explicit Plank(QWidget *parent = nullptr);
    void applyTheme(const Theme &theme);

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    const Theme *theme_ = nullptr;
    QLabel *logo_ = nullptr;
    QLabel *title_ = nullptr;
    QLabel *subtitle_ = nullptr;
    QLabel *stage_ = nullptr;
};

class Ruler : public QWidget {
    Q_OBJECT
public:
    explicit Ruler(QWidget *parent = nullptr);
    void applyTheme(const Theme &theme);
    QMenuBar *menuBar() const { return menuBar_; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    const Theme *theme_ = nullptr;
    QMenuBar *menuBar_ = nullptr;
    QLabel *scale_ = nullptr;
};

// Plank + ruler + a strip of paper under them (gap to the content).
class HeaderBar : public QWidget {
    Q_OBJECT
public:
    explicit HeaderBar(QWidget *parent = nullptr);
    void applyTheme(const Theme &theme);
    QMenuBar *menuBar() const { return ruler_->menuBar(); }

private:
    Plank *plank_ = nullptr;
    Ruler *ruler_ = nullptr;
};

}  // namespace flowy
