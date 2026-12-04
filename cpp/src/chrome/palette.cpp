#include "chrome/palette.h"

#include "chrome/cards.h"
#include "theme/theme.h"

#include <QAction>
#include <QApplication>
#include <QDrag>
#include <QMimeData>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QToolButton>
#include <QVBoxLayout>

namespace flowy {

ElementPalette::ElementPalette(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("ElementPalette"));
    setFixedWidth(int(layoutValue("palette_width")));
    setMouseTracking(true);                       // the cursor shows the grip over the heading
    lay_ = new QVBoxLayout(this);
    lay_->setContentsMargins(0, 12, 0, 12);
    lay_->setSpacing(4);
    heading_ = new QLabel(QStringLiteral("Add"), this);
    heading_->setObjectName(QStringLiteral("ToolbarHeading"));
    heading_->setFont(makeFont("heading", fontSize("heading_size_pt"), QFont::Bold, true, 118));
    heading_->setAlignment(Qt::AlignCenter);
    heading_->setAttribute(Qt::WA_TransparentForMouseEvents, true);   // the card itself handles the drag
    setToolTip(QStringLiteral("Drag the heading to move the palette to the other side of the plot"));
    lay_->addWidget(heading_);
    lay_->addSpacing(12);                         // room for the rule under the heading (as in the panels)
    lay_->addStretch(1);
}

QToolButton *ElementPalette::addAction(QAction *action, const QString &key) {
    auto *b = new QToolButton(this);
    b->setDefaultAction(action);
    b->setProperty("element_key", key);
    b->setToolButtonStyle(Qt::ToolButtonTextUnderIcon);
    const int icon = int(layoutValue("toolbar_icon_px"));
    b->setIconSize(QSize(icon, icon));
    b->setFixedSize(int(layoutValue("palette_button.0")), int(layoutValue("palette_button.1")));
    b->setFont(makeFont("mono", 7.5, QFont::Normal, true, 104));
    b->setCursor(Qt::PointingHandCursor);
    b->installEventFilter(this);                  // (dragged out: the element type onto the plot)
    lay_->insertWidget(lay_->count() - 1, b, 0, Qt::AlignHCenter);
    return b;
}

void ElementPalette::addSeparator() {
    auto *rule = new QWidget(this);
    rule->setObjectName(QStringLiteral("PaletteRule"));
    rule->setAttribute(Qt::WA_StyledBackground, true);
    rule->setFixedSize(int(layoutValue("palette_button.0")) - 20, 1);
    lay_->insertSpacing(lay_->count() - 1, 4);
    lay_->insertWidget(lay_->count() - 1, rule, 0, Qt::AlignHCenter);
    lay_->insertSpacing(lay_->count() - 1, 4);
}

void ElementPalette::applyTheme(const Theme &theme) {
    theme_ = &theme;
    update();
}

bool ElementPalette::eventFilter(QObject *obj, QEvent *e) {
    auto *b = qobject_cast<QToolButton *>(obj);
    if (b && b->property("element_key").isValid() && b->isEnabled()) {
        if (e->type() == QEvent::MouseButtonPress && static_cast<QMouseEvent *>(e)->button() == Qt::LeftButton) {
            buttonPress_ = static_cast<QMouseEvent *>(e)->position().toPoint();
        } else if (e->type() == QEvent::MouseMove && (static_cast<QMouseEvent *>(e)->buttons() & Qt::LeftButton)) {
            if (buttonPress_ && (static_cast<QMouseEvent *>(e)->position().toPoint() - *buttonPress_).manhattanLength()
                                    >= QApplication::startDragDistance()) {
                buttonPress_.reset();
                startElementDrag(b);
                return true;
            }
        } else if (e->type() == QEvent::MouseButtonRelease) {
            buttonPress_.reset();
        }
    }
    return QWidget::eventFilter(obj, e);
}

void ElementPalette::startElementDrag(QToolButton *button) {
    const QString key = button->property("element_key").toString();
    auto *mime = new QMimeData;
    mime->setData(QString::fromLatin1(PALETTE_ELEMENT_MIME), key.toUtf8());
    auto *drag = new QDrag(button);
    drag->setMimeData(mime);
    const int size = int(layoutValue("toolbar_icon_px")) + 6;
    drag->setPixmap(button->icon().pixmap(size, size));
    drag->setHotSpot(QPoint(size / 2, size / 2));
    button->setDown(false);
    emit elementDragStarted(key);
    drag->exec(Qt::CopyAction);
    button->setDown(false);                       // no click after a drag
    emit elementDragFinished(key);
}

bool ElementPalette::onHandle(QPoint pos) const {
    return pos.y() <= heading_->geometry().bottom() + 12;
}

void ElementPalette::mousePressEvent(QMouseEvent *e) {
    if (e->button() == Qt::LeftButton && onHandle(e->position().toPoint())) {
        press_ = e->globalPosition().toPoint();
        e->accept();
        return;
    }
    QWidget::mousePressEvent(e);
}

void ElementPalette::mouseMoveEvent(QMouseEvent *e) {
    const QPoint g = e->globalPosition().toPoint();
    if (!press_) {
        setCursor(onHandle(e->position().toPoint()) ? Qt::OpenHandCursor : Qt::ArrowCursor);
        return;
    }
    if (!dragging_ && (g - *press_).manhattanLength() >= 6) {
        dragging_ = true;
        setCursor(Qt::ClosedHandCursor);
    }
    if (dragging_)
        emit dragMoved(g);
}

void ElementPalette::mouseReleaseEvent(QMouseEvent *e) {
    if (press_ && dragging_)
        emit dragFinished(e->globalPosition().toPoint());
    press_.reset();
    dragging_ = false;
    setCursor(onHandle(e->position().toPoint()) ? Qt::OpenHandCursor : Qt::ArrowCursor);
}

void ElementPalette::leaveEvent(QEvent *) {
    if (!press_)
        unsetCursor();
}

void ElementPalette::paintEvent(QPaintEvent *) {
    if (!theme_)
        return;
    QPainter p(this);
    const QRectF r(rect());
    p.fillRect(r, theme_->color("panel_bg"));
    frameLines(p, r, *theme_, true, true);
    p.setPen(QPen(theme_->color("ink"), 1.5));                  // the heading's rule, like PanelTitle
    const double y = heading_->geometry().bottom() + 6.5;
    p.drawLine(QPointF(r.left() + 12, y), QPointF(r.right() - 12, y));
}

}  // namespace flowy
