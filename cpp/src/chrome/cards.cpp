#include "chrome/cards.h"

#include "theme/theme.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QStyledItemDelegate>
#include <QPainter>
#include <QVBoxLayout>

namespace flowy {

void paintPaperGrid(QPainter &p, const QRect &rect, const Theme &theme) {
    p.fillRect(rect, theme.color("window_bg"));
    p.setPen(QPen(theme.color("paper_grid"), 1));
    const int step = int(layoutValue("paper_grid_px"));
    for (int x = 0; x < rect.right() + 1; x += step)
        p.drawLine(x, rect.top(), x, rect.bottom());
    for (int y = 0; y < rect.bottom() + 1; y += step)
        p.drawLine(rect.left(), y, rect.right(), y);
}

void frameLines(QPainter &p, const QRectF &r, const Theme &theme, bool top, bool bottom) {
    const std::pair<double, const char *> lines[] = {{0.5, "border"}, {4.5, "border_inner"}};
    for (const auto &[inset, key] : lines) {
        QPen pen(theme.color(key), 0);
        pen.setCosmetic(true);                 // exactly one screen pixel at any display scaling
        p.setPen(pen);
        const double x0 = r.left() + inset, x1 = r.right() - inset;
        const double y0 = r.top() + (top ? inset : 0.0), y1 = r.bottom() - (bottom ? inset : 0.0);
        p.drawLine(QPointF(x0, y0), QPointF(x0, y1));
        p.drawLine(QPointF(x1, y0), QPointF(x1, y1));
        if (top)
            p.drawLine(QPointF(x0, y0), QPointF(x1, y0));
        if (bottom)
            p.drawLine(QPointF(x0, y1), QPointF(x1, y1));
    }
}

QRectF deviceLineRect(const QWidget *w) {
    const double h = 0.5 / w->devicePixelRatioF();
    return QRectF(h, h, w->width() - 2 * h, w->height() - 2 * h);
}

QRectF DockPart::cardRect() const {
    return QRectF(rect()).adjusted(outer_.left(), outer_.top(), -outer_.right(), -outer_.bottom());
}

// ------------------------------------------------------------------------------------------------ panel title
PanelTitle::PanelTitle(const QString &text, QWidget *parent) : DockPart(parent) {
    auto *lay = new QHBoxLayout(this);
    lay->setSpacing(8);
    heading_ = new QLabel(text, this);
    heading_->setObjectName(QStringLiteral("PanelHeading"));
    heading_->setFont(makeFont("heading", fontSize("heading_size_pt"), QFont::Bold, true, 118));
    note_ = new QLabel(this);
    note_->setObjectName(QStringLiteral("PanelNote"));
    lay->addWidget(heading_);
    lay->addStretch(1);
    lay->addWidget(note_);
    setOuter({});
}

void PanelTitle::setOuter(const QMargins &m) {
    outer_ = m;
    layout()->setContentsMargins(m.left() + 16, m.top() + 12, m.right() + 16, 8);
    update();
}

void PanelTitle::paintEvent(QPaintEvent *) {
    if (!theme_)
        return;
    QPainter p(this);
    const QRectF r = cardRect();
    p.fillRect(r, theme_->color("panel_bg"));
    frameLines(p, r, *theme_, true, false);
    p.setPen(QPen(theme_->color("ink"), 1.5));
    const double y = r.bottom() - 1;
    p.drawLine(QPointF(r.left() + 14, y), QPointF(r.right() - 14, y));
}

// ------------------------------------------------------------------------------------------------ panel body
PanelBody::PanelBody(QWidget *inner, QWidget *parent) : DockPart(parent), inner_(inner) {
    auto *lay = new QVBoxLayout(this);
    lay->setSpacing(0);
    lay->addWidget(inner);
    setOuter({});
}

void PanelBody::setOuter(const QMargins &m) {
    outer_ = m;
    layout()->setContentsMargins(m.left() + 6, 2, m.right() + 6, m.bottom() + 6);
    update();
}

void PanelBody::paintEvent(QPaintEvent *) {
    if (!theme_)
        return;
    QPainter p(this);
    const QRectF r = cardRect();
    p.fillRect(r, theme_->color("panel_bg"));
    frameLines(p, r, *theme_, false, true);
}

// ------------------------------------------------------------------------------------------------ title block
TitleBlock::TitleBlock(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("TitleBlock"));
    setAttribute(Qt::WA_StyledBackground, true);
    auto *lay = new QHBoxLayout(this);
    lay->setContentsMargins(0, 0, 0, 0);
    lay->setSpacing(0);
    const struct {
        const char *key, *title;
        int stretch;
    } cells[] = {{"scene", "SCENE", 14}, {"elements", "ELEMENTS", 9}, {"view", "VIEW", 13}, {"file", "FILE", 11}};
    for (size_t i = 0; i < std::size(cells); ++i) {
        auto *cell = new QWidget(this);
        cell->setObjectName(i + 1 == std::size(cells) ? QStringLiteral("TitleCellLast") : QStringLiteral("TitleCell"));
        cell->setAttribute(Qt::WA_StyledBackground, true);
        auto *v = new QVBoxLayout(cell);
        v->setContentsMargins(10, 4, 10, 5);
        v->setSpacing(0);
        auto *k = new QLabel(QString::fromLatin1(cells[i].title), cell);
        k->setObjectName(QStringLiteral("TitleKey"));
        auto *val = new QLabel(QStringLiteral("—"), cell);
        val->setObjectName(QStringLiteral("TitleValue"));
        val->setTextInteractionFlags(Qt::TextSelectableByMouse);
        v->addWidget(k);
        v->addWidget(val);
        lay->addWidget(cell, cells[i].stretch);
        values_.insert(QString::fromLatin1(cells[i].key), val);
    }
}

void TitleBlock::set(const QString &key, const QString &text) {
    if (QLabel *l = values_.value(key))
        l->setText(text);
}

QString TitleBlock::value(const QString &key) const {
    const QLabel *l = values_.value(key);
    return l ? l->text() : QString();
}

// ------------------------------------------------------------------------------------------------ drop indicator
DropIndicator::DropIndicator(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    hide();
}

void DropIndicator::paintEvent(QPaintEvent *) {
    if (!theme_)
        return;
    QPainter p(this);
    QColor fill = theme_->color("accent_strong");
    fill.setAlpha(80);
    p.fillRect(rect(), fill);
    QPen pen(theme_->color("accent"), 0, Qt::DashLine);
    pen.setCosmetic(true);
    p.setPen(pen);
    p.drawRect(deviceLineRect(this));
}

QComboBox *themedCombo(QComboBox *combo) {
    combo->setItemDelegate(new QStyledItemDelegate(combo));
    combo->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    combo->setMinimumContentsLength(8);
    return combo;
}

}  // namespace flowy
