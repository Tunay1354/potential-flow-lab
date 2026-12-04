// plot_card.h — the plot card in the middle of the window (port of 1.x app/canvas/bar.py and the card of
// app/canvas/canvas.py, V2-13): a thin ink frame around the bar (view mode Static · Particles · Pulses, mouse mode
// Select · Move · Pan, Fit, Export), the red strip of a scene with errors, the plot and the title block
// (SCENE | ELEMENTS | VIEW | FILE).
#pragma once

#include <QMap>
#include <QWidget>

class QLabel;
class QMenu;
class QToolButton;

namespace flowy {

class Theme;
class TitleBlock;
namespace plot {
class PlotWidget;
}

class CanvasBar : public QWidget {
    Q_OBJECT
public:
    explicit CanvasBar(QWidget *parent = nullptr);
    void applyTheme(const Theme &theme);
    QToolButton *viewButton(const QString &mode) const { return views_.value(mode); }   // static, particles, pulses
    QToolButton *modeButton(const QString &mode) const { return modes_.value(mode); }   // select, move, pan
    QToolButton *fitButton() const { return fit_; }
    QToolButton *exportButton() const { return export_; }
    QMenu *exportMenu() const { return exportMenu_; }
    void setShortcutHints(const QMap<QString, QString> &keys);   // the mode buttons' tooltips with their keys

signals:
    void modeSelected(const QString &mode);
    void viewModeSelected(const QString &mode);

private:
    QToolButton *tool(const QString &text, const QString &tip, bool checkable, const QString &icon = {});
    QMap<QString, QToolButton *> views_, modes_;
    QMap<QString, QString> modeTips_;
    QToolButton *fit_ = nullptr;
    QToolButton *export_ = nullptr;
    QMenu *exportMenu_ = nullptr;
};

class PlotCard : public QWidget {
    Q_OBJECT
public:
    explicit PlotCard(QWidget *parent = nullptr);
    void applyTheme(const Theme &theme);
    CanvasBar *bar() const { return bar_; }
    plot::PlotWidget *plot() const { return plot_; }
    TitleBlock *titleBlock() const { return titleBlock_; }
    void setBanner(const QString &text);         // the red strip above the plot (empty: hidden)
    QString banner() const;

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    const Theme *theme_ = nullptr;
    CanvasBar *bar_ = nullptr;
    QLabel *banner_ = nullptr;
    plot::PlotWidget *plot_ = nullptr;
    TitleBlock *titleBlock_ = nullptr;
};

}  // namespace flowy
