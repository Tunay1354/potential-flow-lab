// element_dialog.h — the Add / Edit dialog of an element (port of 1.x app/dialogs.py, V2-14), made from its
// ElementView: a number → a spin box; a signed number → the magnitude + two radio buttons for the sign (Source /
// Sink, Counter-clockwise / Clockwise); 2 choices → radio buttons; more → a combo box. A field the user did not touch
// keeps its exact value (no rounding to the decimals shown). Under the fields: small live hints (β and n of a sector,
// source or sink …) and what the change would do to the scene (the validator: model::previewChange); with errors the
// Apply button says "Apply anyway" — a scene may be built step by step, knowingly.
#pragma once

#include "physics/validation.h"
#include "window/element_specs.h"

#include <QDialog>
#include <QMap>

#include <functional>

class QButtonGroup;
class QComboBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;

namespace flowy {

class Theme;

class ElementDialog : public QDialog {
    Q_OBJECT
public:
    using Validator = std::function<std::vector<physics::SceneIssue>(const physics::Element &)>;
    ElementDialog(const ElementView &view, const Theme &theme, bool editing, const physics::Element &values,
                  Validator validator, QWidget *parent = nullptr);
    physics::Element element() const;           // the values as the physics wants them (signed, choice indices)
    void setElement(const physics::Element &e);
    bool hasErrors() const { return hasErrors_; }
    QPushButton *applyButton() const { return apply_; }
    // (tests) a field's widget by its key: QDoubleSpinBox, QComboBox, or a radio pair's QButtonGroup
    QWidget *field(const QString &key) const { return fields_.value(key); }
    QButtonGroup *signGroup(const QString &key) const { return signs_.value(key); }
    QString infoText() const;
    QString issuesText() const;

private:
    void updateInfo();
    void updateIssues();
    const ElementView &view_;
    const Theme &theme_;
    Validator validator_;
    physics::Element base_;                      // its enabled flag and type
    QMap<QString, double> original_;            // the exact values given (untouched fields keep them)
    QMap<QString, QWidget *> fields_;           // spin box / combo box / the radio pair's widget
    QMap<QString, QButtonGroup *> radios_;      // 2-choice fields
    QMap<QString, QButtonGroup *> signs_;       // the sign of a signed field
    QLabel *icon_ = nullptr, *info_ = nullptr, *issues_ = nullptr;
    QPushButton *apply_ = nullptr;
    bool hasErrors_ = false;
};

}  // namespace flowy
