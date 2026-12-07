// header.h — the wooden header (port of 1.x app/chrome/header.py): the logo, the plank with the program name, the
// SHEET pill (the open file) and the GPU box, and the ruler that carries the menus.
#pragma once

#include <QWidget>

class QCheckBox;
class QLabel;
class QMenuBar;
class QPainter;
class QToolButton;

namespace flowy {

class Theme;

// Program mark: a square paper tile with streamlines passing a rust-coloured cylinder (40 × 40 design).
void drawLogo(QPainter &p, const QRectF &rect, const Theme &theme);
QPixmap logoPixmap(const Theme &theme, int size, qreal dpr);

// the open file on the plank: a dark pill "SHEET  name" — "untitled" (italic) for a scene never saved, a dot at the
// end while there are unsaved changes
class SheetTag : public QWidget {
    Q_OBJECT
public:
    explicit SheetTag(QWidget *parent = nullptr);
    void setSheet(const QString &name, bool modified);     // name = the file's name, empty = never saved
    void applyTheme(const Theme &theme);
    QString name() const { return name_; }
    bool modified() const { return modified_; }
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    const Theme *theme_ = nullptr;
    QString name_;
    bool modified_ = false;
};

// the wooden band: logo, the program's name and what it is, the open file, the GPU box (+ the arrow that opens the
// Graphics card panel)
class Plank : public QWidget {
    Q_OBJECT
public:
    explicit Plank(QWidget *parent = nullptr);
    void applyTheme(const Theme &theme);
    SheetTag *sheet() const { return sheet_; }
    QCheckBox *gpu() const { return gpu_; }
    QToolButton *gpuMore() const { return gpuMore_; }

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    const Theme *theme_ = nullptr;
    QLabel *logo_ = nullptr;
    QLabel *title_ = nullptr;
    QLabel *subtitle_ = nullptr;
    SheetTag *sheet_ = nullptr;
    QCheckBox *gpu_ = nullptr;
    QToolButton *gpuMore_ = nullptr;
};

class Ruler : public QWidget {
    Q_OBJECT
public:
    explicit Ruler(QWidget *parent = nullptr);
    void applyTheme(const Theme &theme);
    QMenuBar *menuBar() const { return menuBar_; }
    QWidget *perch() const { return perch_; }      // the free space right of Help where the beaver sits (V2-21)

protected:
    void paintEvent(QPaintEvent *event) override;

private:
    const Theme *theme_ = nullptr;
    QMenuBar *menuBar_ = nullptr;
    QWidget *perch_ = nullptr;
    QLabel *scale_ = nullptr;
};

// Plank + ruler + a strip of paper under them (gap to the content).
class HeaderBar : public QWidget {
    Q_OBJECT
public:
    explicit HeaderBar(QWidget *parent = nullptr);
    void applyTheme(const Theme &theme);
    QMenuBar *menuBar() const { return ruler_->menuBar(); }
    Plank *plank() const { return plank_; }
    Ruler *ruler() const { return ruler_; }

private:
    Plank *plank_ = nullptr;
    Ruler *ruler_ = nullptr;
};

}  // namespace flowy
