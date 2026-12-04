// palette.h — the element palette beside the plot (port of 1.x app/chrome/palette.py, V2-13): a card with the
// double frame, a centred ADD heading, one icon + name button per element type and a short rule before the
// boundaries (walls). Dragged by its heading, the card moves to the other side of the plot (the window places it);
// its size never changes. A button: click = the Add dialog (its action); dragged out = the element type onto the plot
// (V2-14: QDrag with ELEMENT_MIME = the type's key; the plot shows where it goes, the drop opens the dialog there).
#pragma once

#include <QPoint>
#include <optional>
#include <QWidget>

class QAction;
class QLabel;
class QToolButton;
class QVBoxLayout;

namespace flowy {

class Theme;

inline constexpr const char *PALETTE_ELEMENT_MIME = "application/x-flowy-element";   // = plot::PlotWidget::ELEMENT_MIME

class ElementPalette : public QWidget {
    Q_OBJECT
public:
    explicit ElementPalette(QWidget *parent = nullptr);
    QToolButton *addAction(QAction *action, const QString &key);
    void addSeparator();
    void applyTheme(const Theme &theme);

signals:
    void dragMoved(QPoint global);
    void dragFinished(QPoint global);
    void elementDragStarted(const QString &key);   // an element type dragged out (towards the plot) …
    void elementDragFinished(const QString &key);  // … and let go (dropped or not)

protected:
    bool eventFilter(QObject *obj, QEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mouseReleaseEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *e) override;
    void paintEvent(QPaintEvent *e) override;

private:
    bool onHandle(QPoint pos) const;
    void startElementDrag(QToolButton *button);
    std::optional<QPoint> buttonPress_;
    const Theme *theme_ = nullptr;
    QVBoxLayout *lay_ = nullptr;
    QLabel *heading_ = nullptr;
    std::optional<QPoint> press_;
    bool dragging_ = false;
};

}  // namespace flowy
