#include "window/element_dialog.h"

#include "chrome/icons.h"
#include "theme/theme.h"

#include <QButtonGroup>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QRadioButton>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QVBoxLayout>

#include <cmath>

namespace flowy {

using physics::Element;

namespace {

// two mutually exclusive radio buttons; one is always selected
QWidget *radioPair(const QStringList &labels, int selected, QButtonGroup *&group) {
    auto *w = new QWidget;
    auto *lay = new QHBoxLayout(w);
    lay->setContentsMargins(0, 2, 0, 2);
    lay->setSpacing(18);
    group = new QButtonGroup(w);
    group->setExclusive(true);
    for (int i = 0; i < labels.size(); ++i) {
        auto *b = new QRadioButton(labels[i]);
        b->setCursor(Qt::PointingHandCursor);
        group->addButton(b, i);
        lay->addWidget(b);
    }
    lay->addStretch(1);
    group->button(selected)->setChecked(true);
    return w;
}

QString signedText(double x) { return QStringLiteral("%1%2").arg(x >= 0 ? QStringLiteral("+") : QString()).arg(x, 0, 'f', 3); }

QString g4(double x) { return QString::number(x, 'g', 4); }

}  // namespace

ElementDialog::ElementDialog(const ElementView &view, const Theme &theme, bool editing, const Element &values,
                             Validator validator, QWidget *parent)
    : QDialog(parent), view_(view), theme_(theme), validator_(std::move(validator)), base_(values) {
    setWindowTitle((editing ? QStringLiteral("Edit — ") : QStringLiteral("Add — ")) + view.name);
    setMinimumWidth(440);
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(18, 16, 18, 14);
    lay->setSpacing(10);
    auto *head = new QHBoxLayout;
    icon_ = new QLabel;
    head->addWidget(icon_);
    auto *title = new QLabel((editing ? QStringLiteral("Edit ") : QStringLiteral("Add ")) + view.name.toLower());
    title->setObjectName(QStringLiteral("DialogTitle"));
    head->addWidget(title, 1);
    lay->addLayout(head);
    auto *desc = new QLabel(view.description);
    desc->setObjectName(QStringLiteral("Muted"));
    desc->setWordWrap(true);
    lay->addWidget(desc);
    auto *formula = new QLabel(view.formula);
    formula->setObjectName(QStringLiteral("Formula"));
    formula->setTextFormat(Qt::RichText);
    formula->setAlignment(Qt::AlignCenter);
    formula->setVisible(!view.formula.isEmpty());
    lay->addWidget(formula);

    auto *form = new QFormLayout;
    form->setLabelAlignment(Qt::AlignRight | Qt::AlignVCenter);
    form->setHorizontalSpacing(14);
    form->setVerticalSpacing(8);
    for (const ParamView &p : view.params) {
        QWidget *w = nullptr;
        if (p.choices.size() == 2) {
            QButtonGroup *g = nullptr;
            w = radioPair(p.choices, int(p.defaultValue), g);
            radios_.insert(p.key, g);
            connect(g, &QButtonGroup::idToggled, this, [this] { updateInfo(); });
        } else if (!p.choices.isEmpty()) {
            auto *c = new QComboBox;
            c->setItemDelegate(new QStyledItemDelegate(c));
            c->addItems(p.choices);
            c->setCurrentIndex(int(p.defaultValue));
            connect(c, &QComboBox::currentIndexChanged, this, [this] { updateInfo(); });
            w = c;
        } else {
            auto *s = new QDoubleSpinBox;
            s->setRange(p.minimum, p.maximum);
            s->setDecimals(p.decimals);
            s->setSingleStep(p.step);
            s->setValue(p.signLabels.isEmpty() ? p.defaultValue : std::abs(p.defaultValue));
            s->setMinimumWidth(150);
            if (!p.unit.isEmpty())
                s->setSuffix((p.unit == QStringLiteral("°") ? QString() : QStringLiteral(" ")) + p.unit);
            connect(s, &QDoubleSpinBox::valueChanged, this, [this] { updateInfo(); });
            w = s;
        }
        if (!p.tooltip.isEmpty())
            w->setToolTip(p.tooltip);
        fields_.insert(p.key, w);
        const QString sym = p.symbol.isEmpty() ? QString() : QStringLiteral("<b>%1</b>&nbsp;&nbsp;").arg(p.symbol);
        auto *label = new QLabel(QStringLiteral("%1<span>%2</span>").arg(sym, p.name));
        label->setTextFormat(Qt::RichText);
        form->addRow(label, w);
        if (!p.signLabels.isEmpty()) {
            QButtonGroup *g = nullptr;
            QWidget *pair = radioPair(p.signLabels, p.defaultValue >= 0 ? 0 : 1, g);
            signs_.insert(p.key, g);
            connect(g, &QButtonGroup::idToggled, this, [this] { updateInfo(); });
            form->addRow(new QLabel(p.signTitle), pair);
        }
    }
    lay->addLayout(form);
    info_ = new QLabel;
    info_->setTextFormat(Qt::RichText);
    info_->setWordWrap(true);
    lay->addWidget(info_);
    issues_ = new QLabel;
    issues_->setObjectName(QStringLiteral("IssueBox"));
    issues_->setTextFormat(Qt::RichText);
    issues_->setWordWrap(true);
    issues_->setVisible(false);
    lay->addWidget(issues_);
    lay->addSpacing(4);
    auto *row = new QHBoxLayout;
    row->addStretch(1);
    auto *cancel = new QPushButton(QStringLiteral("Cancel"));
    apply_ = new QPushButton(QStringLiteral("Apply"));
    apply_->setObjectName(QStringLiteral("Primary"));
    apply_->setDefault(true);
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    connect(apply_, &QPushButton::clicked, this, &QDialog::accept);
    row->addWidget(cancel);
    row->addWidget(apply_);
    lay->addLayout(row);
    setElement(values);
}

Element ElementDialog::element() const {
    Element e = base_;
    for (const ParamView &p : view_.params) {
        double val = 0.0;
        if (QButtonGroup *g = radios_.value(p.key)) {
            val = g->checkedId();
        } else if (auto *c = qobject_cast<QComboBox *>(fields_.value(p.key))) {
            val = c->currentIndex();
        } else if (auto *s = qobject_cast<QDoubleSpinBox *>(fields_.value(p.key))) {
            val = s->value();
            if (QButtonGroup *sg = signs_.value(p.key); sg && sg->checkedId() == 1)
                val = -val;
            if (original_.contains(p.key)) {
                const double orig = original_.value(p.key);
                const double q = std::pow(10.0, p.decimals);
                if (std::abs(val - std::round(orig * q) / q) < 0.5 / q)
                    val = orig;                  // untouched: the exact original value
            }
        }
        e.set(p.key.toStdString(), val);
    }
    return e;
}

void ElementDialog::setElement(const Element &e) {
    base_ = e;
    for (const ParamView &p : view_.params) {
        double val = e.get(p.key.toStdString());
        original_.insert(p.key, val);
        if (QButtonGroup *g = radios_.value(p.key)) {
            if (QAbstractButton *b = g->button(int(val)))
                b->setChecked(true);
        } else if (auto *c = qobject_cast<QComboBox *>(fields_.value(p.key))) {
            c->setCurrentIndex(int(val));
        } else if (auto *s = qobject_cast<QDoubleSpinBox *>(fields_.value(p.key))) {
            if (QButtonGroup *sg = signs_.value(p.key)) {
                sg->button(val >= 0 ? 0 : 1)->setChecked(true);
                val = std::abs(val);
            }
            s->blockSignals(true);
            s->setValue(val);
            s->blockSignals(false);
        }
    }
    updateInfo();
}

QString ElementDialog::infoText() const { return info_->isHidden() ? QString() : info_->text(); }
QString ElementDialog::issuesText() const { return issues_->isHidden() ? QString() : issues_->text(); }

void ElementDialog::updateInfo() {
    // the header icon follows the chosen sign; small live hints (the full check comes from the physics)
    const QString ok = theme_.value("el_sector"), bad = theme_.value("danger");
    const Element v = element();
    bool negative = false;
    for (QButtonGroup *g : signs_)
        negative = negative || g->checkedId() == 1;
    icon_->setPixmap(elementIcon(view_.key, theme_, 96, negative ? -1 : 1).pixmap(40, 40));
    QString text;
    using physics::ElementType;
    namespace P = physics::P;
    if (view_.type == ElementType::Source) {
        const double m = v.v[P::S_M];
        text = m == 0 ? QStringLiteral("<span style='color:%1'>|m| = 0 has no effect</span>").arg(bad)
               : m > 0 ? QStringLiteral("→ <b>source</b>: fluid comes out, m = %1").arg(signedText(m))
                       : QStringLiteral("→ <b>sink</b>: fluid goes in, m = %1").arg(signedText(m));
    } else if (view_.type == ElementType::Vortex) {
        const double g = v.v[P::VX_GAMMA];
        text = g == 0 ? QStringLiteral("<span style='color:%1'>|Γ| = 0 has no effect</span>").arg(bad)
               : g > 0 ? QStringLiteral("→ rotates <b>counter-clockwise</b>, Γ = %1").arg(signedText(g))
                       : QStringLiteral("→ rotates <b>clockwise</b>, Γ = %1").arg(signedText(g));
    } else if (view_.type == ElementType::Sector) {
        double beta = std::fmod(v.v[P::SEC_T2] - v.v[P::SEC_T1], 360.0);   // physics' rule: β in (0°, 360°]
        if (beta < 0)
            beta += 360.0;
        if (beta <= 1e-9)
            beta = 360.0;
        const double n = 180.0 / beta, kInt = std::round(n);
        const double V = v.v[P::SEC_V];
        const QString flow = V > 0   ? QStringLiteral("fluid comes in along the θ₂ wall and leaves along the θ₁ wall")
                             : V < 0 ? QStringLiteral("fluid comes in along the θ₁ wall and leaves along the θ₂ wall")
                                     : QStringLiteral("<span style='color:%1'>|V| = 0 has no effect</span>").arg(bad);
        text = QStringLiteral("β = <b>%1°</b>,&nbsp; n = π/β = <b>%2</b>&nbsp; → %3").arg(g4(beta), g4(n), flow);
        if (beta >= 360.0 - 1e-9)
            text += QStringLiteral("<br>β = 360°: flow around the tip of a semi-infinite plate (velocity → ∞ at the tip)");
        else if (beta > 180.0)
            text += QStringLiteral("<br>β &gt; 180°: flow around a corner (velocity → ∞ at the vertex); other elements "
                                   "cannot be added to it");
        else if (std::abs(n - kInt) < 1e-9)
            text += QStringLiteral("<br><span style='color:%1'>β = 180°/%2 → sources, vortices and doublets can be "
                                   "added inside the wedge (exact wall images)</span>")
                        .arg(ok)
                        .arg(int(kInt));
        else
            text += QStringLiteral("<br>β is not 180°/k → other elements cannot be added inside the wedge");
    } else if (view_.type == ElementType::Uniform && v.v[P::U_V] == 0) {
        text = QStringLiteral("<span style='color:%1'>V∞ = 0 has no effect</span>").arg(bad);
    }
    info_->setText(text);
    info_->setVisible(!text.isEmpty());
    updateIssues();
}

void ElementDialog::updateIssues() {
    std::vector<physics::SceneIssue> problems;
    if (validator_) {
        try {
            problems = validator_(element());
        } catch (const std::exception &e) {           // (never let validation break the dialog)
            problems.push_back({std::nullopt, {physics::Severity::Error, std::string("Invalid values: ") + e.what()}});
        }
    }
    QStringList lines;
    int errors = 0;
    for (physics::Severity sev : {physics::Severity::Error, physics::Severity::Warning, physics::Severity::Info})
        for (const physics::SceneIssue &s : problems) {
            if (s.issue.severity != sev)
                continue;
            const QString msg = QString::fromStdString(s.issue.message).toHtmlEscaped();
            if (sev == physics::Severity::Error) {
                ++errors;
                lines << QStringLiteral("<span style='color:%1'>✖ %2</span>").arg(theme_.value("danger"), msg);
            } else if (sev == physics::Severity::Warning) {
                lines << QStringLiteral("<span style='color:%1'>⚠ %2</span>").arg(theme_.value("el_doublet"), msg);
            } else {
                lines << QStringLiteral("<span style='color:%1'>• %2</span>").arg(theme_.value("text_muted"), msg);
            }
        }
    issues_->setText(lines.join(QStringLiteral("<br>")));
    issues_->setVisible(!lines.isEmpty());
    hasErrors_ = errors > 0;
    apply_->setText(hasErrors_ ? QStringLiteral("Apply anyway") : QStringLiteral("Apply"));
    apply_->setObjectName(hasErrors_ ? QStringLiteral("DangerPrimary") : QStringLiteral("Primary"));
    apply_->setToolTip(hasErrors_ ? QStringLiteral("This change makes the scene physically inconsistent (see the red "
                                                   "message).")
                                  : QString());
    apply_->style()->unpolish(apply_);
    apply_->style()->polish(apply_);
}

}  // namespace flowy
