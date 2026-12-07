#include "help/user_guide.h"

#include "app_info.h"
#include "chrome/window_chrome.h"
#include "help/guide_text.h"
#include "theme/theme.h"
#include "window/shortcuts.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileDialog>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QShortcut>
#include <QStandardPaths>
#include <QTextBrowser>
#include <QTextDocument>
#include <QUrl>
#include <QVBoxLayout>

namespace flowy::help {

QString shortcutTable(const Shortcuts *shortcuts) {
    if (!shortcuts)
        return {};
    QString rows, group;
    bool first = true;
    for (const Shortcuts::Entry &e : shortcuts->entries()) {
        QStringList keys;
        for (const QString &k : shortcuts->keys(e.id))
            if (!k.isEmpty())
                keys << k;
        if (keys.isEmpty())
            continue;
        if (first || e.group != group) {
            group = e.group;
            first = false;
            rows += QStringLiteral("<tr><th colspan='2'>%1</th></tr>").arg(group.toHtmlEscaped());
        }
        rows += QStringLiteral("<tr><td><code>%1</code></td><td>%2</td></tr>")
                    .arg(keys.join(QStringLiteral(", ")).toHtmlEscaped(), e.label.toHtmlEscaped());
    }
    return QStringLiteral("<table>") + rows + QStringLiteral("</table>");
}

QString guideCss(const Theme &t) {
    return QStringLiteral(R"(
        body { color: %1; }
        h2 { font-size: 16pt; margin-bottom: 6px; }
        h3 { font-size: 12pt; margin-top: 14px; margin-bottom: 4px; }
        p, li, td { line-height: 135%; }
        table { border-collapse: collapse; margin-top: 4px; margin-bottom: 8px; }
        td, th { padding: 4px 10px 4px 0px; vertical-align: top; }
        th { text-align: left; color: %2; padding-top: 10px; }
        code { background-color: %3; }
        .warn { color: %4; }
        .err { color: %5; }
    )")
        .arg(t.value(QStringLiteral("text")), t.value(QStringLiteral("text_muted")),
             t.value(QStringLiteral("panel_header")), t.value(QStringLiteral("el_doublet")),
             t.value(QStringLiteral("danger")));
}

QString chapterHtml(const QString &key, const Shortcuts *shortcuts) {
    for (const Chapter &c : chapters())
        if (key == QLatin1String(c.key)) {
            QString text = QString::fromUtf8(c.html);
            if (text.contains(QLatin1String("{keys}")))
                text.replace(QLatin1String("{keys}"), shortcutTable(shortcuts));
            return text.replace(QLatin1String("{app}"), QString::fromUtf8(app_info::APP_NAME))
                .replace(QLatin1String("{beaver}"), QString::fromUtf8(app_info::MASCOT_NAME));
        }
    return {};
}

QString fullHtml(const Theme &t, const Shortcuts *shortcuts) {
    QStringList bodies;
    QString toc;
    for (const Chapter &c : chapters()) {
        bodies << chapterHtml(QLatin1String(c.key), shortcuts);
        toc += QStringLiteral("<li>%1</li>").arg(QString::fromUtf8(c.title).toHtmlEscaped());
    }
    const QString app = QString::fromUtf8(app_info::APP_NAME);
    return QStringLiteral("<!doctype html><html><head><meta charset='utf-8'><title>%1 — User guide</title>"
                          "<style>body { font-family: sans-serif; max-width: 860px; margin: 32px auto; padding: 0 16px; "
                          "background: %2; } %3</style></head><body><h1>%1 — User guide</h1><ol>%4</ol><hr>%5"
                          "</body></html>")
        .arg(app, t.value(QStringLiteral("panel_bg")), guideCss(t), toc, bodies.join(QStringLiteral("\n<hr>\n")));
}

UserGuideDialog::UserGuideDialog(const Theme &theme, const Shortcuts *shortcuts, QWidget *parent)
    : QDialog(parent), theme_(&theme), shortcuts_(shortcuts) {
    setWindowTitle(QStringLiteral("User guide"));
    setModal(false);
    openUrl = [](const QString &path) { QDesktopServices::openUrl(QUrl::fromLocalFile(path)); };
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(18, 14, 18, 12);
    lay->setSpacing(8);
    auto *top = new QHBoxLayout();
    auto *title = new QLabel(QStringLiteral("User guide"));
    title->setObjectName(QStringLiteral("DialogTitle"));
    top->addWidget(title);
    top->addStretch(1);
    find_ = new QLineEdit();
    find_->setPlaceholderText(QStringLiteral("Search the guide…"));
    find_->setClearButtonEnabled(true);
    find_->setFixedWidth(240);
    connect(find_, &QLineEdit::returnPressed, this, &UserGuideDialog::findNext);
    top->addWidget(find_);
    lay->addLayout(top);

    auto *row = new QHBoxLayout();
    row->setSpacing(12);
    toc_ = new QListWidget();
    toc_->setObjectName(QStringLiteral("GuideContents"));
    toc_->setFixedWidth(230);
    for (const Chapter &c : chapters()) {
        toc_->addItem(QString::fromUtf8(c.title));
        toc_->item(toc_->count() - 1)->setSizeHint(QSize(0, 30));
    }
    connect(toc_, &QListWidget::currentRowChanged, this, &UserGuideDialog::showChapter);
    row->addWidget(toc_);
    text_ = new QTextBrowser();
    text_->setObjectName(QStringLiteral("GuideText"));
    text_->setOpenExternalLinks(true);
    row->addWidget(text_, 1);
    lay->addLayout(row, 1);

    auto *bottom = new QHBoxLayout();
    note_ = new QLabel();
    note_->setObjectName(QStringLiteral("Muted"));
    bottom->addWidget(note_, 1);
    auto *web = new QPushButton(QStringLiteral("Save as web page…"));
    web->setToolTip(QStringLiteral("The whole guide as one web page (to read it in the browser or print it)"));
    connect(web, &QPushButton::clicked, this, [this] { saveWebPage(); });
    auto *close = new QPushButton(QStringLiteral("Close"));
    makePrimary(close);
    connect(close, &QPushButton::clicked, this, &QDialog::close);
    for (QPushButton *b : {web, close}) {
        b->setCursor(Qt::PointingHandCursor);
        b->setAutoDefault(false);                // (Enter in the search field searches, nothing else)
        b->setDefault(false);
        bottom->addWidget(b);
    }
    lay->addLayout(bottom);
    auto *findKey = new QShortcut(QKeySequence::Find, this);
    connect(findKey, &QShortcut::activated, this, [this] {
        find_->setFocus();
        find_->selectAll();
    });
    applyTheme(theme);
    resize(980, 680);
    toc_->setCurrentRow(0);
}

void UserGuideDialog::applyTheme(const Theme &t) {
    theme_ = &t;
    setStyleSheet(QStringLiteral(R"(
        QListWidget#GuideContents { background: %1; border: 1px solid %2; padding: 4px; outline: none; }
        QListWidget#GuideContents::item { padding: 0px 8px; color: %3; border-left: 3px solid transparent; }
        QListWidget#GuideContents::item:selected { background: %4; color: %3; border-left: 3px solid %5; }
        QListWidget#GuideContents::item:hover { background: %6; }
        QTextBrowser#GuideText { background: %1; border: 1px solid %2; padding: 10px 16px; }
    )")
                      .arg(t.value(QStringLiteral("panel_bg")), t.value(QStringLiteral("border")),
                           t.value(QStringLiteral("text")), t.value(QStringLiteral("accent_soft")),
                           t.value(QStringLiteral("accent_strong")), t.value(QStringLiteral("panel_header"))));
    text_->document()->setDefaultStyleSheet(guideCss(t));
    showChapter(toc_->currentRow());
}

void UserGuideDialog::showChapter(int row) {
    if (row < 0 || row >= int(chapters().size()))
        return;
    text_->setHtml(chapterHtml(QLatin1String(chapters()[size_t(row)].key), shortcuts_));
    note_->clear();
}

void UserGuideDialog::showKey(const QString &key) {
    for (size_t i = 0; i < chapters().size(); ++i)
        if (key == QLatin1String(chapters()[i].key))
            toc_->setCurrentRow(int(i));
}

QString UserGuideDialog::currentKey() const {
    const int row = toc_->currentRow();
    return row >= 0 && row < int(chapters().size()) ? QLatin1String(chapters()[size_t(row)].key) : QString();
}

QString UserGuideDialog::note() const { return note_->text(); }

void UserGuideDialog::findNext() {
    // the next match in this chapter, then in the following chapters (wrapping round)
    const QString word = find_->text().trimmed();
    if (word.isEmpty())
        return;
    if (text_->find(word)) {
        note_->clear();
        return;
    }
    const int start = toc_->currentRow(), n = int(chapters().size());
    for (int step = 1; step <= n; ++step) {
        const int row = (start + step) % n;
        QTextDocument body;
        body.setHtml(chapterHtml(QLatin1String(chapters()[size_t(row)].key), shortcuts_));
        if (body.toPlainText().contains(word, Qt::CaseInsensitive)) {
            toc_->setCurrentRow(row);
            text_->find(word);
            note_->setText(row != start ? QString() : QStringLiteral("(from the top again)"));
            return;
        }
    }
    note_->setText(QStringLiteral("“%1” is not in the guide.").arg(word));
}

QString UserGuideDialog::saveWebPage(const QString &where) {
    QString path = where;
    if (path.isEmpty()) {
        QString start = QStandardPaths::writableLocation(QStandardPaths::DocumentsLocation);
        if (start.isEmpty())
            start = QDir::homePath();
        path = QFileDialog::getSaveFileName(
            this, QStringLiteral("Save the user guide"),
            QDir(start).filePath(QString::fromUtf8(app_info::APP_NAME) + QStringLiteral(" - User guide.html")),
            QStringLiteral("Web page (*.html)"));
        if (path.isEmpty())
            return {};
    }
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate) || f.write(fullHtml(*theme_, shortcuts_).toUtf8()) < 0) {
        note_->setText(QStringLiteral("Could not save it: ") + f.errorString());
        return {};
    }
    f.close();
    if (openUrl)
        openUrl(path);
    note_->setText(QStringLiteral("Saved as ") + QDir::toNativeSeparators(path));
    return path;
}

}  // namespace flowy::help
