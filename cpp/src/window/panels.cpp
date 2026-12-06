#include "window/panels.h"

#include "chrome/cards.h"
#include "chrome/icons.h"
#include "theme/theme.h"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QEvent>
#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPainter>
#include <QPushButton>
#include <QScrollBar>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSlider>
#include <QStyledItemDelegate>
#include <QTimer>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <cmath>

namespace flowy {

using physics::Element;
using physics::ElementType;

namespace {
constexpr int SUMMARY_ROLE = Qt::UserRole + 1;   // the element's parameter text (physics::summary)
const QString SUMMARY_SEP = QStringLiteral(",  ");
constexpr int PARAM_COLUMN = 150, GAP = 8, MIN_COLUMN = 90;

QFont buttonFont() { return makeFont("heading", fontSize("button_size_pt"), QFont::DemiBold, true, 108); }

// break a parameter summary into lines no wider than `width`, only between its parts (a value is never split); a
// single part still too wide is elided (its full text is in the tooltip)
QStringList wrapSummary(const QString &text, const QFontMetrics &fm, int width) {
    QStringList parts;
    for (const QString &p : text.split(SUMMARY_SEP))
        if (!p.isEmpty())
            parts << p;
    if (parts.isEmpty())
        parts << QString();
    QStringList lines;
    for (const QString &part : parts) {
        if (!lines.isEmpty() && fm.horizontalAdvance(lines.last() + SUMMARY_SEP + part) <= width)
            lines.last() += SUMMARY_SEP + part;
        else
            lines << part;
    }
    for (QString &l : lines)
        if (fm.horizontalAdvance(l) > width)
            l = fm.elidedText(l, Qt::ElideRight, std::max(width, 1));
    return lines;
}

// re-measures the rows when the list's width changes (the parameters wrap to the new width)
class RelayoutOnWidth : public QObject {
public:
    explicit RelayoutOnWidth(QTreeWidget *tree) : QObject(tree), tree_(tree) {}
    bool eventFilter(QObject *, QEvent *e) override {
        if (e->type() == QEvent::Resize && tree_->viewport()->width() != width_) {
            width_ = tree_->viewport()->width();
            QTimer::singleShot(0, tree_, [t = tree_] { t->doItemsLayout(); });
        }
        return false;
    }

private:
    QTreeWidget *tree_;
    int width_ = -1;
};

QString later(const char *package) {
    return QStringLiteral("Comes with %1 (Flowy 2.0 is built package by package)").arg(QLatin1String(package));
}
}  // namespace

QString elementTitle(const Element &e) {
    if (e.type == ElementType::Source)
        return e.v[physics::P::S_M] < 0 ? QStringLiteral("Sink") : QStringLiteral("Source");
    if (e.type == ElementType::Wall)
        return QStringLiteral("Wall");
    return QString::fromUtf8(e.info().name);
}

QString viewNumber(double v, double width, double parts) {
    const int places = width > 0 && std::isfinite(width) ? int(std::ceil(-std::log10(width / parts))) : 2;
    const double a = std::abs(v);
    if (a >= 1e7 || places > 8) {
        if (a == 0)
            return QStringLiteral("0");
        const int sig = places + int(std::floor(std::log10(a))) + 1;
        return QString::number(v, 'g', std::clamp(sig, 4, 15));
    }
    return QString::number(v, 'f', std::clamp(places, 2, 8));
}

// ------------------------------------------------------------------------------------------------ list rows
ElementRowDelegate::ElementRowDelegate(QTreeWidget *tree) : QStyledItemDelegate(tree), tree_(tree) {}

ElementRowDelegate::Layout ElementRowDelegate::layoutFor(const QStyleOptionViewItem &option, const QModelIndex &index,
                                                        const QRect &row) const {
    QStyleOptionViewItem opt(option);
    initStyleOption(&opt, index);
    opt.rect = row;
    const QStyle *style = opt.widget ? opt.widget->style() : tree_->style();
    Layout l;
    l.text = style->subElementRect(QStyle::SE_ItemViewItemText, &opt, opt.widget);
    const QFontMetrics fm(opt.font);
    l.title = opt.text;
    const QString summary = index.data(SUMMARY_ROLE).toString();
    const int colX = row.left() + PARAM_COLUMN + 2;                 // (+ the item's 2 px side padding)
    const int colW = l.text.right() + 1 - colX;
    const bool beside = l.text.left() + fm.horizontalAdvance(l.title) + GAP <= colX && colW >= MIN_COLUMN;
    if (summary.isEmpty()) {
        l.paramX = colX;
        return l;
    }
    if (beside) {
        l.paramX = colX;
        l.lines = wrapSummary(summary, fm, colW);
    } else {
        l.paramX = l.text.left();
        l.lines = wrapSummary(summary, fm, l.text.width());
        l.below = true;
    }
    return l;
}

QSize ElementRowDelegate::sizeHint(const QStyleOptionViewItem &option, const QModelIndex &index) const {
    const QSize base = QStyledItemDelegate::sizeHint(option, index);
    const int width = std::max(tree_->viewport()->width(), 1);
    const Layout l = layoutFor(option, index, QRect(0, 0, width, base.height()));
    const int n = int(l.lines.size()) + (l.below ? 1 : 0);
    return QSize(base.width(), base.height() + std::max(0, n - 1) * QFontMetrics(option.font).lineSpacing());
}

void ElementRowDelegate::paint(QPainter *painter, const QStyleOptionViewItem &option, const QModelIndex &index) const {
    QStyleOptionViewItem opt(option);
    initStyleOption(&opt, index);
    const QStyle *style = opt.widget ? opt.widget->style() : tree_->style();
    const Layout l = layoutFor(option, index, option.rect);
    opt.text.clear();
    style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);   // background, check box, icon
    const QFontMetrics fm(opt.font);
    const int ls = fm.lineSpacing();
    const int n = std::max(1, int(l.lines.size()) + (l.below ? 1 : 0));
    int y = l.text.top() + std::max(0, (l.text.height() - n * ls) / 2);
    painter->save();
    painter->setFont(opt.font);
    painter->setPen(opt.palette.color(opt.state & QStyle::State_Enabled ? QPalette::Normal : QPalette::Disabled,
                                      QPalette::Text));
    const int flags = Qt::AlignLeft | Qt::AlignVCenter;
    painter->drawText(QRect(l.text.left(), y, l.text.width(), ls), flags,
                      fm.elidedText(l.title, Qt::ElideRight, l.text.width()));
    if (l.below)
        y += ls;
    for (const QString &line : l.lines) {
        painter->drawText(QRect(l.paramX, y, l.text.right() + 1 - l.paramX, ls), flags, line);
        y += ls;
    }
    painter->restore();
}

// ------------------------------------------------------------------------------------------------ Elements
ElementsPanel::ElementsPanel(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("DockBody"));
    setAttribute(Qt::WA_StyledBackground, true);
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(8, 2, 8, 8);
    lay->setSpacing(10);
    tree_ = new QTreeWidget(this);
    tree_->setHeaderLabels({QStringLiteral("Element"), QStringLiteral("Parameters")});
    tree_->setHeaderHidden(true);
    tree_->setRootIsDecorated(false);
    tree_->setColumnHidden(1, true);
    tree_->header()->setSectionResizeMode(0, QHeaderView::Stretch);
    tree_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    tree_->setUniformRowHeights(false);
    tree_->setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
    tree_->setItemDelegate(new ElementRowDelegate(tree_));
    tree_->viewport()->installEventFilter(new RelayoutOnWidth(tree_));
    tree_->setToolTip(QStringLiteral("Untick an element to hide it temporarily without deleting it.\n"
                                     "Double-click or Enter: edit   ·   Delete: remove   ·   Ctrl+D: duplicate"));
    connect(tree_, &QTreeWidget::currentItemChanged, this, [this] { selectionMoved(); });
    connect(tree_, &QTreeWidget::itemSelectionChanged, this, [this] { selectionMoved(); });
    connect(tree_, &QTreeWidget::itemDoubleClicked, this,
            [this](QTreeWidgetItem *it) { later(&ElementsPanel::editRequested, tree_->indexOfTopLevelItem(it)); });
    connect(tree_, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem *it, int column) {
        if (column != 0)
            return;
        const int row = tree_->indexOfTopLevelItem(it);
        const bool on = it->checkState(0) == Qt::Checked;
        QTimer::singleShot(0, this, [this, row, on] { emit enabledChanged(row, on); });
    });
    // keys that act only while the list has the focus (Delete in a number field never deletes an element)
    auto key = [this](const QKeySequence &k, void (ElementsPanel::*signal)(int)) {
        auto *sc = new QShortcut(k, tree_);
        sc->setContext(Qt::WidgetWithChildrenShortcut);
        connect(sc, &QShortcut::activated, this, [this, signal] {
            if (currentRow() >= 0)
                later(signal, currentRow());
        });
    };
    key(QKeySequence::Delete, &ElementsPanel::deleteRequested);
    key(QKeySequence(Qt::Key_Backspace), &ElementsPanel::deleteRequested);
    key(QKeySequence(Qt::Key_Return), &ElementsPanel::editRequested);
    key(QKeySequence(Qt::Key_Enter), &ElementsPanel::editRequested);
    lay->addWidget(tree_, 1);
    auto *row = new QHBoxLayout;
    edit_ = new QPushButton(QStringLiteral("Edit…"), this);
    duplicate_ = new QPushButton(QStringLiteral("Duplicate"), this);
    delete_ = new QPushButton(QStringLiteral("Delete"), this);
    delete_->setObjectName(QStringLiteral("Danger"));
    for (QPushButton *b : {edit_, duplicate_, delete_}) {
        b->setCursor(Qt::PointingHandCursor);
        b->setFont(buttonFont());
        b->setEnabled(false);
        row->addWidget(b);
    }
    edit_->setToolTip(QStringLiteral("Edit the selected element (or double-click it)"));
    duplicate_->setToolTip(QStringLiteral("Copy the selected element, shifted by (0.5, 0.5)   [Ctrl+D]"));
    delete_->setToolTip(QStringLiteral("Remove the selected element   [Delete]  —  Ctrl+Z brings it back"));
    const std::pair<QPushButton *, void (ElementsPanel::*)(int)> buttons[] = {
        {edit_, &ElementsPanel::editRequested},
        {duplicate_, &ElementsPanel::duplicateRequested},
        {delete_, &ElementsPanel::deleteRequested}};
    for (const auto &[b, signal] : buttons)
        connect(b, &QPushButton::clicked, this, [this, signal] {
            if (currentRow() >= 0)
                later(signal, currentRow());
        });
    lay->addLayout(row);
}

void ElementsPanel::later(void (ElementsPanel::*signal)(int), int row) {
    QTimer::singleShot(0, this, [this, signal, row] { emit(this->*signal)(row); });
}

void ElementsPanel::applyTheme(const Theme &theme) {
    theme_ = &theme;
    setElements(elements_);
}

void ElementsPanel::setElements(const physics::Scene &elements, std::optional<int> select) {
    elements_ = elements;
    const int current = select ? *select : currentRow();
    tree_->blockSignals(true);
    tree_->clear();
    for (size_t k = 0; k < elements.size(); ++k) {
        const Element &e = elements[k];
        const QString summary = QString::fromStdString(physics::summary(e));
        auto *it = new QTreeWidgetItem({QStringLiteral("%1. %2").arg(k + 1).arg(elementTitle(e)), summary});
        if (theme_)
            it->setIcon(0, elementIcon(e, *theme_));
        it->setCheckState(0, e.enabled ? Qt::Checked : Qt::Unchecked);
        it->setData(0, Qt::UserRole, QString::fromLatin1(e.info().key));
        it->setData(0, SUMMARY_ROLE, summary);
        it->setToolTip(0, summary);
        tree_->addTopLevelItem(it);
    }
    if (!elements.empty() && current >= 0) {                    // keep / set the selection (none stays none)
        QTreeWidgetItem *item = tree_->topLevelItem(std::min(current, int(elements.size()) - 1));
        tree_->setCurrentItem(item);
        item->setSelected(true);
    }
    tree_->blockSignals(false);
    selectionMoved();
}

void ElementsPanel::selectRow(int row) {
    if (row >= 0 && row < tree_->topLevelItemCount()) {
        tree_->setCurrentItem(tree_->topLevelItem(row));
        tree_->topLevelItem(row)->setSelected(true);
    } else {
        tree_->blockSignals(true);
        tree_->clearSelection();
        tree_->setCurrentIndex(QModelIndex());
        tree_->blockSignals(false);
    }
    selectionMoved();
}

int ElementsPanel::currentRow() const {
    QTreeWidgetItem *it = tree_->currentItem();
    return it && it->isSelected() ? tree_->indexOfTopLevelItem(it) : -1;
}

void ElementsPanel::selectionMoved() {
    const int row = currentRow();
    for (QPushButton *b : {edit_, duplicate_, delete_})
        b->setEnabled(row >= 0);
    emit selectionChanged(row);
}

// ------------------------------------------------------------------------------------------------ view boxes
ViewSpinBox::ViewSpinBox(double value, QWidget *parent) : QDoubleSpinBox(parent) {
    setDecimals(15);
    setRange(-1e12, 1e12);
    setSingleStep(0.5);
    setKeyboardTracking(false);
    setValue(value);
}

void ViewSpinBox::setResolution(double width) {
    if (width > 0 && std::isfinite(width)) {
        widthShown = width;
        setSingleStep(QString::number(width / 10, 'g', 1).toDouble());
        lineEdit()->setText(textFromValue(value()));
    }
}

QString ViewSpinBox::textFromValue(double v) const { return viewNumber(v, widthShown); }

double ViewSpinBox::valueFromText(const QString &text) const {
    bool ok = false;
    const double v = text.trimmed().replace(QLatin1Char(','), QLatin1Char('.')).toDouble(&ok);
    return ok ? v : value();
}

QValidator::State ViewSpinBox::validate(QString &text, int &) const {
    const QString t = text.trimmed().replace(QLatin1Char(','), QLatin1Char('.'));
    bool ok = false;
    const double v = t.toDouble(&ok);
    if (ok)
        return std::abs(v) <= 1e12 ? QValidator::Acceptable : QValidator::Invalid;
    static const QStringList partial{QString(), QStringLiteral("-"), QStringLiteral("+"), QStringLiteral("."),
                                     QStringLiteral("-."), QStringLiteral("+.")};
    if (partial.contains(t))
        return QValidator::Intermediate;
    if (!t.isEmpty() && QStringLiteral("eE+-").contains(t.back())) {
        QString head = t;
        while (!head.isEmpty() && QStringLiteral("eE+-").contains(head.back()))
            head.chop(1);
        bool numberOk = false;
        head.toDouble(&numberOk);
        if (numberOk)
            return QValidator::Intermediate;
    }
    return QValidator::Invalid;
}

void ViewSpinBox::fixup(QString &text) const { text = textFromValue(value()); }

QSize ViewSpinBox::shortHint(QSize hint) const {
    const QFontMetrics fm = fontMetrics();
    return QSize(fm.horizontalAdvance(QStringLiteral("-10000.00"))
                     + (hint.width() - fm.horizontalAdvance(textFromValue(maximum()))),
                 hint.height());
}

QSize ViewSpinBox::sizeHint() const { return shortHint(QDoubleSpinBox::sizeHint()); }
QSize ViewSpinBox::minimumSizeHint() const { return shortHint(QDoubleSpinBox::minimumSizeHint()); }

// ------------------------------------------------------------------------------------------------ sliders
int SliderSpec::position(double v) const {
    return std::clamp(int(std::lround((v - offset) / step)), lo, hi);
}

const std::vector<SliderSpec> &sliderSpecs() {
    static const std::vector<SliderSpec> specs{
        {"density", "streamlines", "Density", 1, 10, "Number of streamlines", 0.0, 0.2, 1.0},
        {"line_width", "streamlines", "Line width", 1, 5, "", 0.6, 0.4, 1.4},
        {"arrow_density", "streamlines", "Arrow density", 1, 5, "", 0.5, 0.5, 1.0},
        {"particles", "particles", "Count", 200, 5000, "Number of tracer particles", 0.0, 1.0, 1500},
        {"anim_speed", "particles", "Speed", 1, 10, "How fast the particles move (5: a typical one crosses the view in 6 s)",
         0.0, 1.0, 5},
        {"trail", "particles", "Trail length", 0, 10, "How long the particles' trails are (0: dots only)", 0.0, 1.0, 4},
        {"pulse_speed", "pulses", "Speed", 1, 10,
         "How fast the pulses run (5: at the typical speed they cross the view in 6 s)", 0.0, 1.0, 5},
        {"pulse_length", "pulses", "Pulse length", 0, 10, "How long each pulse is (0: short dashes, 10: long comets)", 0.0,
         1.0, 4},
        {"pulse_spacing", "pulses", "Spacing", 1, 10,
         "How far apart the pulses are (4: four streamline spacings at the typical speed)", 0.0, 1.0, 4},
    };
    return specs;
}

const SliderSpec &sliderSpec(const QString &key) {
    for (const SliderSpec &s : sliderSpecs())
        if (key == QLatin1String(s.key))
            return s;
    return sliderSpecs().front();
}

// ------------------------------------------------------------------------------------------------ Plot settings
SettingsPanel::SettingsPanel(QWidget *parent) : QScrollArea(parent) {
    setWidgetResizable(true);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    auto *body = new QWidget;
    body->setObjectName(QStringLiteral("DockBody"));
    body->setAttribute(Qt::WA_StyledBackground, true);
    setWidget(body);
    body->installEventFilter(this);
    auto *lay = new QVBoxLayout(body);
    lay->setContentsMargins(10, 0, 10, 10);
    lay->setSpacing(2);

    // --- View range
    auto *g = new QGroupBox(QStringLiteral("VIEW RANGE"));
    auto *grid = new QGridLayout(g);
    xmin_ = new ViewSpinBox(-4.0);
    xmax_ = new ViewSpinBox(4.0);
    ymin_ = new ViewSpinBox(-2.6);
    ymax_ = new ViewSpinBox(2.6);
    grid->addWidget(new QLabel(QStringLiteral("x")), 0, 0);
    grid->addWidget(xmin_, 0, 1);
    grid->addWidget(new QLabel(QStringLiteral("to")), 0, 2);
    grid->addWidget(xmax_, 0, 3);
    grid->addWidget(new QLabel(QStringLiteral("y")), 1, 0);
    grid->addWidget(ymin_, 1, 1);
    grid->addWidget(new QLabel(QStringLiteral("to")), 1, 2);
    grid->addWidget(ymax_, 1, 3);
    auto *fit = new QPushButton(QStringLiteral("Fit to elements"));
    fit->setFont(buttonFont());
    connect(fit, &QPushButton::clicked, this, &SettingsPanel::fitRequested);
    grid->addWidget(fit, 2, 0, 1, 4);
    for (ViewSpinBox *sp : {xmin_, xmax_, ymin_, ymax_})
        connect(sp, &QDoubleSpinBox::editingFinished, this, &SettingsPanel::viewTyped);
    addSection(QStringLiteral("view"), QStringLiteral("View range"), g, lay);

    // --- Streamlines
    g = new QGroupBox(QStringLiteral("STREAMLINES"));
    auto *f = new QFormLayout(g);
    addSlider(f, QStringLiteral("density"));
    addSlider(f, QStringLiteral("line_width"));
    arrows_ = new QCheckBox(QStringLiteral("Direction arrows"));
    arrows_->setChecked(true);
    connect(arrows_, &QCheckBox::toggled, this, &SettingsPanel::arrowsChanged);
    f->addRow(arrows_);
    addSlider(f, QStringLiteral("arrow_density"));
    addSection(QStringLiteral("streamlines"), QStringLiteral("Streamlines"), g, lay);

    // --- Layers (1.x app/canvas/canvas.py LAYERS, in its order)
    g = new QGroupBox(QStringLiteral("LAYERS"));
    auto *v = new QVBoxLayout(g);
    const struct {
        const char *key, *text;
        bool on;
        const char *package;
    } layers[] = {{"streamlines", "Streamlines", true, nullptr},
                  {"dividing", "All dividing streamlines", false, nullptr},
                  {"stagnation", "Stagnation points", true, nullptr},
                  {"equipotential", "Equipotential lines (φ)", false, nullptr},
                  {"speed", "Speed |V| (color bands)", false, nullptr},
                  {"cp", "Pressure coefficient Cp (color bands)", false, nullptr},
                  {"markers", "Element markers", true, nullptr},
                  {"walls", "Walls", true, nullptr},
                  {"bodies", "Solid bodies (filled)", false, nullptr},
                  {"surface", "Surface pressure (Cp on surfaces)", false, nullptr},
                  {"grid", "Background grid", true, nullptr}};
    for (const auto &l : layers) {
        const QString key = QString::fromLatin1(l.key);
        auto *c = new QCheckBox(QString::fromUtf8(l.text));
        c->setChecked(l.on);
        if (l.package) {
            c->setEnabled(false);
            c->setToolTip(later(l.package));
        }
        connect(c, &QCheckBox::toggled, this, [this, key](bool on) { emit layerChanged(key, on); });
        v->addWidget(c);
        layers_.insert(key, c);
        layerOrder_ << key;
        if (key == QLatin1String("cp") || key == QLatin1String("surface")) {
            // under the box, not in its text: a longer text would make the panel wider than it is (1.x)
            auto *note = new QLabel(QStringLiteral("needs a reference speed V_ref: <a href=\"vref\">set V_ref…</a>"));
            note->setObjectName(QStringLiteral("LayerNote"));
            note->setWordWrap(true);
            note->setTextFormat(Qt::RichText);
            connect(note, &QLabel::linkActivated, this, [this] { showCpReference(); });
            note->setVisible(false);
            v->addWidget(note);
            cpNotes_.insert(key, note);
        }
    }
    addSection(QStringLiteral("layers"), QStringLiteral("Layers"), g, lay);

    // --- the animations
    for (const auto &[key, title] : {std::pair{"particles", "Particles"}, std::pair{"pulses", "Pulses"}}) {
        g = new QGroupBox(QString::fromLatin1(title).toUpper());
        g->setToolTip(QStringLiteral("Settings of the %1 view (button above the plot) — %2")
                          .arg(QLatin1String(title), later("V2-17")));
        f = new QFormLayout(g);
        for (const SliderSpec &s : sliderSpecs())
            if (qstrcmp(s.section, key) == 0)
                addSlider(f, QString::fromLatin1(s.key))->setEnabled(false);
        addSection(QString::fromLatin1(key), QString::fromLatin1(title), g, lay);
    }

    // --- Computation
    g = new QGroupBox(QStringLiteral("COMPUTATION"));
    f = new QFormLayout(g);
    auto *quality = new QComboBox;
    themedCombo(quality);
    quality->addItems({QStringLiteral("Low (fast)"), QStringLiteral("Medium"), QStringLiteral("High (export quality)")});
    quality->setCurrentIndex(2);
    quality->setEnabled(false);
    quality->setToolTip(QStringLiteral("2.0 draws the φ lines and the |V| / Cp color bands in every pixel: always the "
                                       "highest quality"));
    f->addRow(QStringLiteral("Grid quality"), quality);
    cpRef_ = new QComboBox;
    themedCombo(cpRef_);
    cpRef_->addItems({QStringLiteral("From uniform flow (V∞)"), QStringLiteral("Custom")});
    cpRef_->setToolTip(QStringLiteral("Cp = 1 − (V / V_ref)²  (probe, Cp color bands, Cp on surfaces, exported data)"));
    f->addRow(QStringLiteral("Cp reference"), cpRef_);
    vRef_ = new QDoubleSpinBox;
    vRef_->setRange(0.001, 1e6);
    vRef_->setDecimals(3);
    vRef_->setValue(1.0);
    vRef_->setSuffix(QStringLiteral("  m/s"));
    vRef_->setEnabled(false);
    f->addRow(QStringLiteral("V_ref"), vRef_);
    connect(cpRef_, &QComboBox::currentIndexChanged, this, [this] {
        vRef_->setEnabled(cpRef_->currentIndex() == 1);
        emit cpReferenceChanged();
    });
    connect(vRef_, &QDoubleSpinBox::editingFinished, this, [this] {
        if (cpRef_->currentIndex() == 1)
            emit cpReferenceChanged();
    });
    dragMode_ = new QComboBox;
    themedCombo(dragMode_);
    dragMode_->addItems({QStringLiteral("Everything live"), QStringLiteral("Hide stagnation & bodies"),
                         QStringLiteral("Freeze until released")});
    dragMode_->setToolTip(QStringLiteral(
        "What follows an element while you drag it (Move mode):\n"
        "•  Everything live — streamlines, φ lines and color bands every frame; stagnation points, dividing "
        "streamlines and solid bodies as fast as they are computed.\n"
        "•  Hide stagnation & bodies — streamlines, φ lines and color bands every frame; stagnation points, "
        "dividing streamlines and solid bodies hidden, drawn when you release it (the smoothest).\n"
        "•  Freeze until released — the plot stays as it is (a faint symbol shows where the element goes); "
        "everything is drawn when you release it."));
    connect(dragMode_, &QComboBox::currentIndexChanged, this, &SettingsPanel::dragModeChanged);
    f->addRow(QStringLiteral("While dragging"), dragMode_);
    addSection(QStringLiteral("computation"), QStringLiteral("Computation"), g, lay);
    lay->addStretch(1);
}

QSlider *SettingsPanel::addSlider(QFormLayout *form, const QString &key) {
    const SliderSpec &spec = sliderSpec(key);
    auto *s = new QSlider(Qt::Horizontal);
    s->setRange(spec.lo, spec.hi);
    s->setValue(spec.position(spec.initial));
    s->setToolTip(QString::fromUtf8(spec.tip));
    connect(s, &QSlider::valueChanged, this, [this, key](int pos) { emit settingChanged(key, sliderSpec(key).value(pos)); });
    form->addRow(QString::fromLatin1(spec.label), s);
    sliders_.insert(key, s);
    return s;
}

double SettingsPanel::sliderValue(const QString &key) const {
    const QSlider *s = sliders_.value(key);
    return s ? sliderSpec(key).value(s->value()) : 0.0;
}

void SettingsPanel::setSliderValue(const QString &key, double value) {
    if (QSlider *s = sliders_.value(key))
        s->setValue(sliderSpec(key).position(value));
}

void SettingsPanel::addSection(const QString &key, const QString &title, QGroupBox *group, QVBoxLayout *lay) {
    sections_.insert(key, {title, group});
    sectionOrder_ << key;
    lay->addWidget(group);
}

QString SettingsPanel::sectionTitle(const QString &key) const { return sections_.value(key).first; }

std::optional<double> SettingsPanel::cpReference() const {
    return cpRef_->currentIndex() == 1 ? std::optional<double>(vRef_->value()) : std::nullopt;
}

void SettingsPanel::setCpReference(std::optional<double> vRef) {
    QSignalBlocker a(cpRef_), b(vRef_);
    cpRef_->setCurrentIndex(vRef ? 1 : 0);
    if (vRef)
        vRef_->setValue(*vRef);
    vRef_->setEnabled(bool(vRef));
}

void SettingsPanel::setCpAvailable(bool available) {
    // the Cp layers (colour bands, surface pressure) need a reference speed: V∞ of a uniform flow, or a custom V_ref
    for (auto it = cpNotes_.begin(); it != cpNotes_.end(); ++it) {
        it.value()->setVisible(!available);
        layers_.value(it.key())->setToolTip(available ? QString()
                                                      : QStringLiteral("This scene has no uniform flow (V∞): set a "
                                                                       "custom V_ref in Computation → Cp reference"));
    }
}

bool SettingsPanel::cpNoteShown(const QString &key) const {
    QLabel *n = cpNotes_.value(key);
    return n && !n->isHidden();
}

void SettingsPanel::showCpReference() {
    setSectionVisible(QStringLiteral("computation"), true);
    if (cpRef_->currentIndex() != 1)
        cpRef_->setCurrentIndex(1);            // (emits cpReferenceChanged with the current V_ref)
    ensureWidgetVisible(vRef_);
    vRef_->setFocus();
    vRef_->selectAll();
}

void SettingsPanel::setSectionVisible(const QString &key, bool on) {
    QGroupBox *g = sections_.value(key).second;
    if (g && g->isHidden() == on) {
        g->setVisible(on);
        emit sectionsChanged();
    }
}

bool SettingsPanel::sectionVisible(const QString &key) const {
    const QGroupBox *g = sections_.value(key).second;
    return g && !g->isHidden();
}

QStringList SettingsPanel::hiddenSections() const {
    QStringList out;
    for (const QString &k : sectionOrder_)
        if (!sectionVisible(k))
            out << k;
    return out;
}

QSize SettingsPanel::minimumSizeHint() const {
    // at least as wide as the content PLUS the scrollbar (it would cover a slider's end otherwise)
    const QSize hint = QScrollArea::minimumSizeHint();
    const int body = widget() ? widget()->minimumSizeHint().width() : 0;
    const int bar = verticalScrollBar()->sizeHint().width();
    return QSize(std::max(hint.width(), body + bar + 2 * frameWidth()), hint.height());
}

bool SettingsPanel::eventFilter(QObject *obj, QEvent *e) {
    if (obj == widget() && e->type() == QEvent::LayoutRequest)
        updateGeometry();                         // (a wider content: the dock lays out again)
    return QScrollArea::eventFilter(obj, e);
}

void SettingsPanel::setView(double x0, double x1, double y0, double y1) {
    const double width = std::max(x1 - x0, y1 - y0);
    const std::pair<ViewSpinBox *, double> boxes[] = {{xmin_, x0}, {xmax_, x1}, {ymin_, y0}, {ymax_, y1}};
    for (const auto &[sp, value] : boxes) {
        if (sp->hasFocus())
            continue;
        sp->blockSignals(true);
        if (width > 0 && std::isfinite(width))
            sp->widthShown = width;
        sp->setValue(value);
        sp->setResolution(sp->widthShown);
        sp->blockSignals(false);
    }
}

void SettingsPanel::viewTyped() {
    const double x0 = xmin_->value(), x1 = xmax_->value(), y0 = ymin_->value(), y1 = ymax_->value();
    if (x0 < x1 && y0 < y1)
        emit viewEdited(x0, x1, y0, y1);
    else
        emit message(QStringLiteral("View range: minimum must be smaller than maximum."));
}

}  // namespace flowy
