#include "window/plot_card.h"

#include "chrome/cards.h"
#include "chrome/icons.h"
#include "plot/plot_widget.h"
#include "theme/theme.h"

#include <QButtonGroup>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QToolButton>
#include <QVBoxLayout>

namespace flowy {

// ------------------------------------------------------------------------------------------------ bar
CanvasBar::CanvasBar(QWidget *parent) : QWidget(parent) {
    setObjectName(QStringLiteral("CanvasBar"));
    setAttribute(Qt::WA_StyledBackground, true);
    setFixedHeight(46);
    auto *lay = new QHBoxLayout(this);
    lay->setContentsMargins(12, 0, 12, 0);
    lay->setSpacing(8);

    const std::pair<const char *, const char *> views[] = {
        {"Static", "Streamlines with direction arrows"},
        {"Particles", "Animated: tracer particles moving with the flow, colored by speed   [Space: pause]"},
        {"Pulses", "Animated: bright pulses running along the streamlines at the local speed, colored by speed   "
                   "[Space: pause]"}};
    auto *viewGroup = new QButtonGroup(this);
    viewGroup->setExclusive(true);
    for (const auto &[text, tip] : views) {
        const QString key = QString::fromLatin1(text).toLower();
        QToolButton *b = tool(QString::fromLatin1(text), QString::fromUtf8(tip), true);
        views_.insert(key, b);
        viewGroup->addButton(b);
        lay->addWidget(b);
        connect(b, &QToolButton::clicked, this, [this, key] { emit viewModeSelected(key); });
    }
    views_.value(QStringLiteral("static"))->setChecked(true);

    auto *sep = new QFrame(this);
    sep->setFrameShape(QFrame::VLine);
    sep->setFixedWidth(14);
    sep->setStyleSheet(QStringLiteral("color: transparent;"));
    lay->addWidget(sep);
    modeTips_ = {{QStringLiteral("select"), QStringLiteral("Select: click an element or a stagnation point (elements "
                                                           "cannot be dragged here)")},
                 {QStringLiteral("move"), QStringLiteral("Move: drag an element to a new place (hold Shift to snap to "
                                                         "the grid, Esc cancels)")},
                 {QStringLiteral("pan"), QStringLiteral("Pan: drag anywhere to move the view (nothing is selected)")}};
    auto *modeGroup = new QButtonGroup(this);
    modeGroup->setExclusive(true);
    for (const char *name : {"Select", "Move", "Pan"}) {
        const QString key = QString::fromLatin1(name).toLower();
        QToolButton *b = tool(QString::fromLatin1(name), QString(), true, key);
        modes_.insert(key, b);
        modeGroup->addButton(b);
        lay->addWidget(b);
        connect(b, &QToolButton::clicked, this, [this, key] { emit modeSelected(key); });
    }
    modes_.value(QStringLiteral("select"))->setChecked(true);
    setShortcutHints({});
    fit_ = tool(QStringLiteral("Fit"), QStringLiteral("Fit plot limits to the elements   [F]"), false,
                QStringLiteral("fit"));
    lay->addWidget(fit_);
    lay->addStretch(1);
    export_ = tool(QStringLiteral("Export"), QStringLiteral("Save the plot as a figure (PNG / SVG / PDF), the animation "
                                                            "as a GIF / MP4, or the data as CSV"),
                   false, QStringLiteral("export"));
    export_->setObjectName(QStringLiteral("Export"));
    export_->setPopupMode(QToolButton::InstantPopup);
    exportMenu_ = new QMenu(export_);
    export_->setMenu(exportMenu_);
    lay->addWidget(export_);
}

QToolButton *CanvasBar::tool(const QString &text, const QString &tip, bool checkable, const QString &icon) {
    auto *b = new QToolButton(this);
    b->setText(text);
    b->setToolTip(tip);
    b->setCheckable(checkable);
    b->setCursor(Qt::PointingHandCursor);
    b->setFont(makeFont("heading", fontSize("button_size_pt"), QFont::DemiBold, true, 108));
    b->setFixedHeight(30);
    if (!icon.isEmpty()) {
        b->setProperty("tool_icon", icon);
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setIconSize(QSize(15, 15));
    }
    return b;
}

void CanvasBar::setShortcutHints(const QMap<QString, QString> &keys) {
    for (auto it = modes_.begin(); it != modes_.end(); ++it) {
        const QString key = keys.value(it.key());
        it.value()->setToolTip(modeTips_.value(it.key()) + (key.isEmpty() ? QString() : QStringLiteral("   [%1]").arg(key))
                               + QStringLiteral("\nScroll: zoom · drag an empty place: pan"));
    }
}

void CanvasBar::applyTheme(const Theme &theme) {
    // the icons in each button's text colour (rust for Export, paper on a checked button)
    for (QToolButton *b : findChildren<QToolButton *>()) {
        const QString name = b->property("tool_icon").toString();
        if (name.isEmpty())
            continue;
        const QColor col = theme.color(b == export_ ? "accent" : "text");
        QIcon icon = toolIcon(name, col);
        icon.addPixmap(toolIcon(name, theme.color("toggle_on_text")).pixmap(32, 32), QIcon::Normal, QIcon::On);
        icon.addPixmap(toolIcon(name, theme.color("text_disabled")).pixmap(32, 32), QIcon::Disabled, QIcon::Off);
        b->setIcon(icon);
    }
}

// ------------------------------------------------------------------------------------------------ card
PlotCard::PlotCard(QWidget *parent) : QWidget(parent) {
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(2, 2, 2, 2);            // children never cover the frame (also at 125 %)
    lay->setSpacing(0);
    bar_ = new CanvasBar(this);
    lay->addWidget(bar_);
    banner_ = new QLabel(this);                     // red strip while the scene has errors
    banner_->setObjectName(QStringLiteral("ErrorBanner"));
    banner_->setWordWrap(true);
    banner_->setVisible(false);
    lay->addWidget(banner_);
    plot_ = new plot::PlotWidget(this);
    plot_->setMinimumSize(200, 150);
    plot_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    lay->addWidget(plot_, 1);
    titleBlock_ = new TitleBlock(this);
    lay->addWidget(titleBlock_);
}

void PlotCard::applyTheme(const Theme &theme) {
    theme_ = &theme;
    bar_->applyTheme(theme);
    plot_->applyTheme(theme);
    update();
}

void PlotCard::setBanner(const QString &text) {
    banner_->setText(text);
    banner_->setVisible(!text.isEmpty());
}

QString PlotCard::banner() const {
    return banner_->isHidden() ? QString() : banner_->text();
}

void PlotCard::paintEvent(QPaintEvent *) {
    // one thin ink line on the outermost screen pixels, all four sides (cosmetic pen: the same at any scaling)
    if (!theme_)
        return;
    QPainter p(this);
    p.fillRect(rect(), theme_->color("plot_bg"));
    QPen pen(theme_->color("ink"), 0);
    pen.setCosmetic(true);
    p.setPen(pen);
    p.drawRect(deviceLineRect(this));
}

}  // namespace flowy
