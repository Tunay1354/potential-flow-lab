#include "window/issues_popup.h"

#include "theme/theme.h"
#include "window/panels.h"

#include <QLabel>
#include <QMouseEvent>
#include <QScreen>
#include <QVBoxLayout>

#include <algorithm>

namespace flowy {

namespace {
constexpr int WIDTH = 440;
const char *EXPLAIN = "Error: the scene is not physically consistent (nothing is computed until it is fixed). "
                      "Warning: allowed, but probably not what you meant. Note: just for information.";

class Row : public QFrame {
public:
    Row(bool clickable, std::function<void()> onClick) : clickable_(clickable), onClick_(std::move(onClick)) {
        setObjectName(QStringLiteral("IssueRow"));
        setAttribute(Qt::WA_StyledBackground, true);
        setAttribute(Qt::WA_Hover, true);
        if (clickable)
            setCursor(Qt::PointingHandCursor);
    }

protected:
    void mouseReleaseEvent(QMouseEvent *e) override {
        if (clickable_ && e->button() == Qt::LeftButton && onClick_)
            onClick_();
        QFrame::mouseReleaseEvent(e);
    }

private:
    bool clickable_;
    std::function<void()> onClick_;
};
}  // namespace

IssuesPopup::IssuesPopup(const std::vector<physics::SceneIssue> &issuesIn, const physics::Scene &elements,
                         const Theme &t, QWidget *parent)
    : QFrame(parent, Qt::Popup) {
    setObjectName(QStringLiteral("IssuesPopup"));
    setAttribute(Qt::WA_DeleteOnClose);
    setStyleSheet(QStringLiteral("QFrame#IssuesPopup { background: %1; border: 1px solid %2; }"
                                 "QFrame#IssueRow { border: none; border-top: 1px solid %3; }"
                                 "QFrame#IssueRow:hover { background: %4; }"
                                 "QLabel { color: %5; background: transparent; }")
                      .arg(t.value("panel_bg"), t.value("border"), t.value("border_soft"), t.value("accent_soft"),
                           t.value("text")));
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(10, 8, 10, 8);
    lay->setSpacing(0);
    auto *head = new QLabel(QStringLiteral("<b>Scene check</b>"));
    head->setContentsMargins(0, 0, 0, 6);
    lay->addWidget(head);
    if (issuesIn.empty()) {
        auto *ok = new QLabel(QStringLiteral("No problems found."));
        ok->setContentsMargins(0, 6, 0, 4);
        lay->addWidget(ok);
    }
    auto rank = [](physics::Severity s) {
        return s == physics::Severity::Error ? 0 : s == physics::Severity::Warning ? 1 : 2;
    };
    std::vector<physics::SceneIssue> issues = issuesIn;
    std::stable_sort(issues.begin(), issues.end(), [&](const physics::SceneIssue &a, const physics::SceneIssue &b) {
        return rank(a.issue.severity) < rank(b.issue.severity);
    });
    for (const physics::SceneIssue &s : issues) {
        const char *symbol = "•", *word = "Note", *key = "text_muted";
        if (s.issue.severity == physics::Severity::Error) {
            symbol = "✖";
            word = "Error";
            key = "danger";
        } else if (s.issue.severity == physics::Severity::Warning) {
            symbol = "⚠";
            word = "Warning";
            key = "el_doublet";
        }
        const bool onElement = s.index && *s.index >= 0 && *s.index < int(elements.size());
        const int index = onElement ? *s.index : -1;
        auto *row = new Row(onElement, [this, index] {
            emit select(index);
            close();
        });
        auto *rl = new QVBoxLayout(row);
        rl->setContentsMargins(4, 6, 4, 6);
        rl->setSpacing(2);
        const QString who = onElement ? QStringLiteral("[%1] %2: %3")
                                            .arg(index + 1)
                                            .arg(elementTitle(elements[size_t(index)]).toHtmlEscaped(),
                                                 QString::fromStdString(physics::summary(elements[size_t(index)]))
                                                     .toHtmlEscaped())
                                      : QStringLiteral("The whole scene");
        auto *title = new QLabel(QStringLiteral("<span style='color:%1'><b>%2 %3</b></span>&nbsp;&nbsp;"
                                                "<span style='color:%4'>%5</span>")
                                     .arg(t.value(key), QString::fromUtf8(symbol), QLatin1String(word),
                                          t.value("text_muted"), who));
        auto *msg = new QLabel(QString::fromStdString(s.issue.message));
        msg->setTextFormat(Qt::PlainText);
        msg->setWordWrap(true);
        msg->setFixedWidth(WIDTH);
        rl->addWidget(title);
        rl->addWidget(msg);
        if (onElement)
            row->setToolTip(QStringLiteral("Click: select this element"));
        lay->addWidget(row);
        ++rows_;
    }
    auto *line = new QFrame;
    line->setObjectName(QStringLiteral("IssueRow"));
    line->setFixedHeight(1);
    line->setAttribute(Qt::WA_StyledBackground, true);
    lay->addWidget(line);
    auto *note = new QLabel(QString::fromUtf8(EXPLAIN));
    note->setWordWrap(true);
    note->setFixedWidth(WIDTH);
    note->setStyleSheet(QStringLiteral("color: %1; font-size: 8.5pt;").arg(t.value("text_muted")));
    note->setContentsMargins(0, 6, 0, 0);
    lay->addWidget(note);
}

void IssuesPopup::showAbove(QWidget *anchor) {
    adjustSize();
    const QPoint topRight = anchor->mapToGlobal(QPoint(anchor->width(), 0));
    int x = topRight.x() - width(), y = topRight.y() - height() - 4;
    if (QScreen *screen = anchor->screen()) {
        const QRect g = screen->availableGeometry();
        x = std::max(g.left() + 4, std::min(x, g.right() - width() - 4));
        if (y < g.top())
            y = anchor->mapToGlobal(QPoint(0, anchor->height())).y() + 4;
    }
    move(x, y);
    show();
}

}  // namespace flowy
