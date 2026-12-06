// cards.h — the drafting-paper look of the window (port of 1.x app/chrome/cards.py, V2-13): the paper grid, the framed
// side-panel cards (double line like a title block), the title block under the plot, and the band that shows where
// a dragged card will land.
#pragma once

#include <QLabel>
#include <QMap>
#include <QWidget>

class QComboBox;

namespace flowy {

class Theme;

// the paper: the window colour with a faint square grid
void paintPaperGrid(QPainter &p, const QRect &rect, const Theme &theme);
// a panel's double frame (outer line + inner line 4 px inside), top / bottom open or closed, so a dock's title bar and
// body look like one card
void frameLines(QPainter &p, const QRectF &r, const Theme &theme, bool top, bool bottom);
// the rectangle whose 1 px cosmetic border lies on the outermost DEVICE pixels of the widget (also at 125 %)
QRectF deviceLineRect(const QWidget *w);
// a drop-down list whose items follow the style sheet (padding, hover colour; Fusion's menu-like delegate would ignore
// it) and whose field may be narrower than its longest item: 8 characters at least, the open list shows the whole text
// (1.x themed_combo). Every QComboBox of the program goes through it.
QComboBox *themedCombo(QComboBox *combo);

// a dock's parts know the paper left around the card (to the window edge)
class DockPart : public QWidget {
public:
    using QWidget::QWidget;
    void setTheme(const Theme *t) {
        theme_ = t;
        update();
    }
    virtual void setOuter(const QMargins &m) = 0;
    QRectF cardRect() const;

protected:
    const Theme *theme_ = nullptr;
    QMargins outer_;
};

// a dock's title bar: the heading in capitals over a strong rule; dragging it moves the panel. `note`: a small text on
// the right ("3 ITEMS")
class PanelTitle : public DockPart {
    Q_OBJECT
public:
    explicit PanelTitle(const QString &text, QWidget *parent = nullptr);
    void setOuter(const QMargins &m) override;
    QLabel *note() const { return note_; }

protected:
    void paintEvent(QPaintEvent *) override;

private:
    QLabel *heading_ = nullptr;
    QLabel *note_ = nullptr;
};

// a dock's body: the panel inside the lower part of the double frame
class PanelBody : public DockPart {
    Q_OBJECT
public:
    explicit PanelBody(QWidget *inner, QWidget *parent = nullptr);
    void setOuter(const QMargins &m) override;
    QWidget *inner() const { return inner_; }

protected:
    void paintEvent(QPaintEvent *) override;

private:
    QWidget *inner_ = nullptr;
};

// the strip under the plot like the title block of a drawing: SCENE | ELEMENTS | VIEW | FILE
class TitleBlock : public QWidget {
    Q_OBJECT
public:
    explicit TitleBlock(QWidget *parent = nullptr);
    void set(const QString &key, const QString &text);
    QString value(const QString &key) const;

private:
    QMap<QString, QLabel *> values_;
};

// where a dragged card will land: a translucent wood band with a dashed outline
class DropIndicator : public QWidget {
public:
    explicit DropIndicator(QWidget *parent = nullptr);
    void setTheme(const Theme *t) { theme_ = t; }

protected:
    void paintEvent(QPaintEvent *) override;

private:
    const Theme *theme_ = nullptr;
};

}  // namespace flowy
