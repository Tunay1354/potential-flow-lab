// panels.h — the side panels (port of 1.x app/panels.py, V2-13): Elements (the list of the scene's elements) and Plot
// settings (view range, streamlines, layers, the animations, computation), with their parts: the wrapped list rows
// (ElementRowDelegate) and the view range boxes (ViewSpinBox).
//
// What the panels show is complete; what they change comes package by package: the list's tick boxes and Edit /
// Duplicate / Delete with the scene model and undo (V2-14), the Particles / Pulses sliders with the animation (V2-17),
// the Cp reference with the Surface pressure panel (V2-16). Until then those controls are shown disabled, with the
// package in their tooltip.
#pragma once

#include "physics/field.h"

#include <QDoubleSpinBox>
#include <QMap>
#include <QScrollArea>
#include <QStyledItemDelegate>
#include <QWidget>

#include <optional>

class QCheckBox;
class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QGroupBox;
class QLabel;
class QPushButton;
class QSlider;
class QTreeWidget;
class QVBoxLayout;

namespace flowy {

class Theme;

QString elementTitle(const physics::Element &e);     // "Source", "Sink", "Wall", "Uniform flow" …
// a view limit as text: decimals so that width / parts shows (2 … 8); beyond that (or ≥ 10 million) the 1.5e-05 form
QString viewNumber(double v, double width, double parts = 1000.0);

class ElementRowDelegate : public QStyledItemDelegate {
public:
    explicit ElementRowDelegate(QTreeWidget *tree);
    QSize sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const override;
    void paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const override;

private:
    struct Layout {
        QRect text;
        QString title;
        int paramX = 0;
        QStringList lines;
        bool below = false;
    };
    Layout layoutFor(const QStyleOptionViewItem &option, const QModelIndex &index, const QRect &row) const;
    QTreeWidget *tree_;
};

class ElementsPanel : public QWidget {
    Q_OBJECT
public:
    // the list never changes elements itself: it asks (signals), the window turns the requests into undoable commands.
    // The requests are emitted LATER (the next turn of the event loop): one rebuilds this list, and deleting the item
    // whose own click / tick signal is still running would crash Qt (1.x)
    explicit ElementsPanel(QWidget *parent = nullptr);
    void applyTheme(const Theme &theme);
    // select: the row selected afterwards (−1: none; nullopt: keep the current one)
    void setElements(const physics::Scene &elements, std::optional<int> select = std::nullopt);
    int currentRow() const;
    void selectRow(int row);                     // (< 0 or out of range: none)
    QTreeWidget *tree() const { return tree_; }
    QPushButton *editButton() const { return edit_; }
    QPushButton *duplicateButton() const { return duplicate_; }
    QPushButton *deleteButton() const { return delete_; }

signals:
    void selectionChanged(int row);              // −1 = nothing selected
    void editRequested(int row);
    void enabledChanged(int row, bool on);
    void duplicateRequested(int row);
    void deleteRequested(int row);

private:
    void selectionMoved();
    void later(void (ElementsPanel::*signal)(int), int row);
    const Theme *theme_ = nullptr;
    physics::Scene elements_;
    QTreeWidget *tree_ = nullptr;
    QPushButton *edit_ = nullptr, *duplicate_ = nullptr, *delete_ = nullptr;
};

class ViewSpinBox : public QDoubleSpinBox {
public:
    explicit ViewSpinBox(double value, QWidget *parent = nullptr);
    void setResolution(double width);            // the view's width decides the decimals
    QString textFromValue(double v) const override;
    double valueFromText(const QString &text) const override;
    QValidator::State validate(QString &text, int &pos) const override;
    void fixup(QString &text) const override;
    QSize sizeHint() const override;
    QSize minimumSizeHint() const override;
    double widthShown = 10.0;

private:
    QSize shortHint(QSize hint) const;
};

// a Plot settings slider: value = offset + step × position (1.x app/canvas/settings.py SLIDERS)
struct SliderSpec {
    const char *key, *section, *label;
    int lo, hi;
    const char *tip;
    double offset, step;
    double initial;                              // (the default value: model/plot_settings.py)
    double value(int position) const { return std::round((offset + step * position) * 1e9) / 1e9; }
    int position(double v) const;
};
const std::vector<SliderSpec> &sliderSpecs();
const SliderSpec &sliderSpec(const QString &key);

class SettingsPanel : public QScrollArea {
    Q_OBJECT
public:
    explicit SettingsPanel(QWidget *parent = nullptr);
    QSize minimumSizeHint() const override;

    void setView(double x0, double x1, double y0, double y1);   // shown without signals
    QSlider *slider(const QString &key) const { return sliders_.value(key); }
    double sliderValue(const QString &key) const;
    void setSliderValue(const QString &key, double value);      // (emits settingChanged)
    QCheckBox *arrows() const { return arrows_; }
    // Computation → While dragging (a program setting): 0 everything live, 1 hide the features, 2 freeze
    QComboBox *dragMode() const { return dragMode_; }
    QCheckBox *layer(const QString &key) const { return layers_.value(key); }
    // Computation → Cp reference (V2-16): "From uniform flow (V∞)" (none) or a custom V_ref; set without a signal
    std::optional<double> cpReference() const;
    void setCpReference(std::optional<double> vRef);
    QComboBox *cpReferenceBox() const { return cpRef_; }
    QDoubleSpinBox *vRefBox() const { return vRef_; }
    // the Cp layers' "needs a reference speed V_ref: set V_ref…" notes (no V∞ and no custom V_ref)
    void setCpAvailable(bool available);
    bool cpNoteShown(const QString &key) const;
    void showCpReference();                    // the V_ref field in view: Computation shown, Custom chosen, focused
    QStringList layerKeys() const { return layerOrder_; }

    // the sections the user can hide (right-click on the panel's title, or View → Panels)
    QStringList sectionKeys() const { return sectionOrder_; }
    QString sectionTitle(const QString &key) const;
    void setSectionVisible(const QString &key, bool on);
    bool sectionVisible(const QString &key) const;
    QStringList hiddenSections() const;

signals:
    void viewEdited(double x0, double x1, double y0, double y1);
    void fitRequested();
    void settingChanged(const QString &key, double value);
    void arrowsChanged(bool on);
    void dragModeChanged(int index);
    void cpReferenceChanged();                 // (cpReference() has the new value)
    void layerChanged(const QString &key, bool on);
    void sectionsChanged();
    void message(const QString &text);

protected:
    bool eventFilter(QObject *obj, QEvent *e) override;

private:
    QSlider *addSlider(QFormLayout *form, const QString &key);
    void addSection(const QString &key, const QString &title, QGroupBox *group, QVBoxLayout *lay);
    void viewTyped();
    ViewSpinBox *xmin_ = nullptr, *xmax_ = nullptr, *ymin_ = nullptr, *ymax_ = nullptr;
    QCheckBox *arrows_ = nullptr;
    QComboBox *dragMode_ = nullptr, *cpRef_ = nullptr;
    QDoubleSpinBox *vRef_ = nullptr;
    QMap<QString, QLabel *> cpNotes_;
    QMap<QString, QSlider *> sliders_;
    QMap<QString, QCheckBox *> layers_;
    QStringList layerOrder_;
    QMap<QString, QPair<QString, QGroupBox *>> sections_;
    QStringList sectionOrder_;
};

}  // namespace flowy
