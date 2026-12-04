// element_specs.h — how each element type is presented (port of 1.x app/element_specs.py, V2-14): texts, the
// complex potential, units, decimals and the sign radio buttons of the dialog. The parameter KEYS, order and defaults
// are the physics' (physics/element.h); tests check they match.
#pragma once

#include "physics/element.h"

#include <QString>
#include <QStringList>
#include <vector>

namespace flowy {

struct ParamView {
    QString key;             // the physics key ("m", "Gamma" …)
    QString symbol;          // rich text, e.g. "|m|", "x<sub>0</sub>"
    QString name;            // "Strength"
    QString unit;            // "m²/s", "°"
    double defaultValue = 0.0, minimum = -1e9, maximum = 1e9;
    int decimals = 3;
    double step = 0.1;
    QString tooltip;
    QStringList choices;     // 2: radio buttons, more: a combo box
    QStringList signLabels;  // a signed parameter: the magnitude here + two radio buttons for its sign
    QString signTitle;       // the label of the radio row ("Type", "Rotation" …)
};

struct ElementView {
    physics::ElementType type;
    QString key, name, shortName;      // "source", "Source / sink", "Source" (the palette)
    QString description;
    QString formula;                   // rich text
    std::vector<ParamView> params;
};

const std::vector<ElementView> &elementViews();     // in the palette's order
const ElementView &elementView(physics::ElementType t);
const ElementView *elementView(const QString &key);

}  // namespace flowy
