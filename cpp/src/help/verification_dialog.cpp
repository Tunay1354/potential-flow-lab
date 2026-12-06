#include "help/verification_dialog.h"

#include "app/errors.h"
#include "app_settings.h"
#include "chrome/window_chrome.h"
#include "theme/theme.h"
#include "verify/program_checks.h"

#include <QCloseEvent>
#include <QDesktopServices>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QSplitter>
#include <QTextBrowser>
#include <QTimer>
#include <QTreeWidget>
#include <QUrl>
#include <QVBoxLayout>

#include <set>

namespace flowy::help {

namespace {

const char *HINT = "<p>Select a row on the left.</p><p><b>Section</b>: what it checks. <b>Scene</b>: its figure. "
                   "<b>Check</b>: how it is computed — the theory, what the program does, why the tolerance is what it "
                   "is — and the numbers.</p>";

constexpr int ROLE = Qt::UserRole + 1;           // what a row is: "section|<name>", "case|<section>|<case>", "check|<i>"

QString esc(const std::string &s) { return QString::fromStdString(s).toHtmlEscaped(); }

// the explanation pane: figures (src="fig:<path>") scaled smoothly to the pane's width (Qt's own scaling of an <img>
// drops the thin streamlines)
class Detail : public QTextBrowser {
public:
    QVariant loadResource(int type, const QUrl &url) override {
        if (type == QTextDocument::ImageResource && url.scheme() == QLatin1String("fig")) {
            const QImage img(url.path());
            if (img.isNull())
                return img;
            const double dpr = devicePixelRatioF();
            const int w = std::max(200, viewport()->width() - 28);
            QImage out = img.scaledToWidth(int(w * dpr), Qt::SmoothTransformation);
            out.setDevicePixelRatio(dpr);
            return out;
        }
        return QTextBrowser::loadResource(type, url);
    }
};

bool copyTree(const QString &from, const QString &to) {
    QDir().mkpath(to);
    QDirIterator it(from, QDir::Files, QDirIterator::Subdirectories);
    bool ok = true;
    while (it.hasNext()) {
        const QString src = it.next();
        const QString dst = QDir(to).filePath(QDir(from).relativeFilePath(src));
        QDir().mkpath(QFileInfo(dst).absolutePath());
        QFile::remove(dst);
        ok = QFile::copy(src, dst) && ok;
    }
    return ok;
}

}  // namespace

VerificationDialog::VerificationDialog(const Theme &theme, QWidget *parent)
    : QDialog(parent), theme_(&theme), folder_(dataFolder(QStringLiteral("verification"))) {
    setWindowTitle(QStringLiteral("Verification"));
    pool_.setMaxThreadCount(1);
    openPath = [](const QString &path) { QDesktopServices::openUrl(QUrl::fromLocalFile(path)); };
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(18, 16, 18, 14);
    lay->setSpacing(10);
    auto *title = new QLabel(QStringLiteral("Verification"));
    title->setObjectName(QStringLiteral("DialogTitle"));
    lay->addWidget(title);
    auto *note = new QLabel(QStringLiteral("Every check of the program against the theory: (1) the analytic formulas, "
                                           "(2) the assignment's 10 verification scenes — what the program draws and "
                                           "computes, and saving / reopening — and (3) the accuracy of the numerical "
                                           "methods."));
    note->setObjectName(QStringLiteral("Muted"));
    note->setWordWrap(true);
    lay->addWidget(note);

    auto *row = new QHBoxLayout();
    result_ = new QLabel();
    result_->setObjectName(QStringLiteral("VerificationResult"));
    row->addWidget(result_, 1);
    progress_ = new QProgressBar();
    progress_->setTextVisible(false);
    progress_->setFixedHeight(8);
    progress_->setMaximumWidth(260);
    row->addWidget(progress_);
    lay->addLayout(row);

    auto *split = new QSplitter(Qt::Horizontal);
    tree_ = new QTreeWidget();
    tree_->setColumnCount(5);
    tree_->setHeaderLabels({QStringLiteral("Check"), QStringLiteral("Analytic"), QStringLiteral("Program"),
                            QStringLiteral("Error"), QString()});
    tree_->setUniformRowHeights(false);
    QHeaderView *h = tree_->header();
    h->setStretchLastSection(false);
    h->setSectionResizeMode(0, QHeaderView::Stretch);
    for (int col = 1; col <= 4; ++col)
        h->setSectionResizeMode(col, QHeaderView::ResizeToContents);
    connect(tree_, &QTreeWidget::currentItemChanged, this, [this](QTreeWidgetItem *it) { showItem(it); });
    split->addWidget(tree_);
    detail_ = new Detail();
    detail_->setObjectName(QStringLiteral("VerificationDetail"));
    detail_->setOpenExternalLinks(true);
    detail_->document()->setDefaultStyleSheet(QStringLiteral("p { margin-top: 4px; margin-bottom: 6px; }"));
    detail_->setHtml(QString::fromUtf8(HINT));
    split->addWidget(detail_);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    split->setSizes({640, 400});
    lay->addWidget(split, 1);

    auto *buttons = new QHBoxLayout();
    html_ = new QPushButton(QStringLiteral("Open full report"));
    html_->setToolTip(QStringLiteral("verification.html in the browser: every check with its explanation (folded), the "
                                     "figures"));
    connect(html_, &QPushButton::clicked, this, [this] {
        if (!paths_.empty() && QFile::exists(paths_[0]))
            openPath(paths_[0]);
    });
    openFolder_ = new QPushButton(QStringLiteral("Open folder"));
    openFolder_->setToolTip(QStringLiteral("verification.html / .md / .csv and figures/*.png"));
    connect(openFolder_, &QPushButton::clicked, this, [this] { openPath(folder_); });
    save_ = new QPushButton(QStringLiteral("Save report to…"));
    save_->setToolTip(QStringLiteral("Copy the report (HTML, Markdown, CSV, figures) to a folder of your choice"));
    connect(save_, &QPushButton::clicked, this, &VerificationDialog::saveCopy);
    run_ = new QPushButton(QStringLiteral("Run again"));
    connect(run_, &QPushButton::clicked, this, &VerificationDialog::start);
    auto *close = new QPushButton(QStringLiteral("Close"));
    makePrimary(close);
    connect(close, &QPushButton::clicked, this, &QDialog::close);
    for (QPushButton *b : {html_, openFolder_, save_})
        buttons->addWidget(b);
    buttons->addStretch(1);
    buttons->addWidget(run_);
    buttons->addWidget(close);
    lay->addLayout(buttons);
    applyTheme(theme);
    setBusy(false);
    resize(1080, 700);
}

VerificationDialog::~VerificationDialog() {
    if (cancel_)
        *cancel_ = true;
    pool_.waitForDone(30000);                    // (a running check finishes first: its result goes nowhere)
}

void VerificationDialog::applyTheme(const Theme &t) {
    theme_ = &t;
    setStyleSheet(QStringLiteral("QTextBrowser#VerificationDetail { background: %1; color: %2; border: 1px solid %3; "
                                 "padding: 6px; } QTreeWidget { border: 1px solid %3; } "
                                 "QLabel#VerificationResult { font-weight: 600; font-size: 11pt; }")
                      .arg(t.value(QStringLiteral("panel_bg")), t.value(QStringLiteral("text")),
                           t.value(QStringLiteral("border_soft"))));
    if (report_)
        fillTree();
}

// ------------------------------------------------------------------------------------------------ running
void VerificationDialog::start() {
    if (running_)
        return;
    report_.reset();
    paths_.clear();
    tree_->clear();
    detail_->setHtml(QString::fromUtf8(HINT));
    scenes_ = verify::assignmentScenes();
    std::vector<verify::Job> jobs = verify::checkJobs(scenes_);
    jobs_ = int(jobs.size());
    progress_->setRange(0, jobs_ + (figuresWanted_ ? int(scenes_.size()) : 0) + 1);
    progress_->setValue(0);
    setResult(QStringLiteral("Running the checks…"), std::nullopt);
    running_ = true;
    setBusy(true);
    auto cancel = cancel_ = std::make_shared<std::atomic<bool>>(false);
    QPointer<VerificationDialog> self(this);
    pool_.start([self, cancel, jobs = std::move(jobs)] {
        std::vector<physics::Check> out;
        try {
            for (size_t k = 0; k < jobs.size(); ++k) {
                if (*cancel)
                    return;
                const QString label = QString::fromStdString(jobs[k].first);
                QMetaObject::invokeMethod(self, [self, cancel, k, label, n = jobs.size()] {
                    if (!self || *cancel)
                        return;
                    self->progress_->setValue(int(k));
                    self->setResult(QStringLiteral("Checking: %1  (%2 / %3)").arg(label).arg(k + 1).arg(n), std::nullopt);
                }, Qt::QueuedConnection);
                for (physics::Check &c : jobs[k].second())
                    out.push_back(std::move(c));
            }
        } catch (const std::exception &e) {
            const QString msg = QString::fromUtf8(e.what());
            errors::error(QStringLiteral("verification failed: ") + msg);
            QMetaObject::invokeMethod(self, [self, cancel, msg] {
                if (self && !*cancel)
                    self->onFailed(msg);
            }, Qt::QueuedConnection);
            return;
        }
        QMetaObject::invokeMethod(self, [self, cancel, out = std::move(out)]() mutable {
            if (self && !*cancel)
                self->onChecks(std::move(out));
        }, Qt::QueuedConnection);
    });
}

void VerificationDialog::onFailed(const QString &message) {
    running_ = false;
    setBusy(false);
    setResult(QStringLiteral("The verification stopped with an error."), false);
    detail_->setHtml(QStringLiteral("<p><b>Error</b></p><pre>%1</pre>").arg(message.toHtmlEscaped()));
}

void VerificationDialog::onChecks(std::vector<physics::Check> checks) {
    report_.emplace();
    report_->checks = std::move(checks);
    report_->scenes = scenes_;
    fillTree();
    figureIndex_ = 0;
    QDir(folder_ + QStringLiteral("/figures")).removeRecursively();   // (the last run's figures)
    QTimer::singleShot(0, this, &VerificationDialog::nextFigure);
}

void VerificationDialog::nextFigure() {
    // one figure per event-loop turn (the window keeps reacting in between)
    if (!running_ || !report_)
        return;
    const auto &scenes = report_->scenes;
    const int k = figureIndex_;
    if (figuresWanted_ && k < int(scenes.size())) {
        setResult(QStringLiteral("Drawing the figures  (%1 / %2)").arg(k + 1).arg(scenes.size()), std::nullopt);
        progress_->setValue(jobs_ + k);
        const QString dir = folder_ + QStringLiteral("/figures");
        QDir().mkpath(dir);
        const QString path = dir + QLatin1Char('/') + QString::fromStdString(scenes[size_t(k)].stem()) +
                             QStringLiteral(".png");
        try {
            if (verify::sceneFigure(scenes[size_t(k)]).save(path))
                report_->figures[scenes[size_t(k)].title] = path;
        } catch (const std::exception &e) {   // (a missing figure is no failure)
            errors::warning(QStringLiteral("verification figure: ") + QString::fromUtf8(e.what()));
        }
        ++figureIndex_;
        if (QTreeWidgetItem *it = tree_->currentItem())
            showItem(it);                        // (the figure of the selected scene, as soon as it is there)
        QTimer::singleShot(0, this, &VerificationDialog::nextFigure);
        return;
    }
    done();
}

void VerificationDialog::done() {
    paths_ = verify::write(*report_, folder_);
    if (paths_.empty() || !QFile::exists(paths_[0])) {
        paths_.clear();
        QMessageBox::warning(this, QStringLiteral("Verification"),
                             QStringLiteral("Cannot write the report into\n") + QDir::toNativeSeparators(folder_));
    }
    progress_->setValue(progress_->maximum());
    running_ = false;
    setBusy(false);
    setResult(QString::fromStdString(verify::summary(*report_)), report_->ok());
    showItem(tree_->currentItem());
    emit finished(report_->ok());
}

void VerificationDialog::setBusy(bool busy) {
    progress_->setVisible(busy);
    run_->setEnabled(!busy);
    const bool have = !paths_.empty() && !busy;
    for (QPushButton *b : {html_, openFolder_, save_})
        b->setEnabled(have);
}

void VerificationDialog::setResult(const QString &text, std::optional<bool> ok) {
    const QString colour = !ok ? theme_->value(QStringLiteral("text_muted"))
                               : theme_->value(*ok ? QStringLiteral("el_sector") : QStringLiteral("danger"));
    result_->setText((ok ? (*ok ? QStringLiteral("✓  ") : QStringLiteral("✗  ")) : QString()) + text);
    result_->setStyleSheet(QStringLiteral("color: %1;").arg(colour));
}

QString VerificationDialog::resultText() const { return result_->text(); }
QString VerificationDialog::detailHtml() const { return detail_->toHtml(); }

// ------------------------------------------------------------------------------------------------ the tree
void VerificationDialog::fillTree() {
    // (the rows that were open and the selected one stay so after a theme change)
    std::set<QString> expanded;
    QString current = tree_->currentItem() ? tree_->currentItem()->data(0, ROLE).toString() : QString();
    for (QTreeWidgetItemIterator it(tree_); *it; ++it)
        if ((*it)->isExpanded())
            expanded.insert((*it)->data(0, ROLE).toString());
    tree_->clear();
    const QColor okC = theme_->color(QStringLiteral("el_sector")), badC = theme_->color(QStringLiteral("danger"));
    const auto &checks = report_->checks;
    QTreeWidgetItem *select = nullptr;
    int k = 0;
    for (const std::string &sec : verify::sections()) {
        ++k;
        std::vector<size_t> rows;
        for (size_t i = 0; i < checks.size(); ++i)
            if (checks[i].section == sec)
                rows.push_back(i);
        int nOk = 0;
        for (size_t i : rows)
            nOk += checks[i].ok() ? 1 : 0;
        auto *top = new QTreeWidgetItem({QStringLiteral("%1. %2").arg(k).arg(QString::fromStdString(verify::sectionTitle(sec))),
                                         QString(), QString(), QString(), QStringLiteral("%1 / %2").arg(nOk).arg(rows.size())});
        top->setData(0, ROLE, QStringLiteral("section|") + QString::fromStdString(sec));
        QFont f = top->font(0);
        f.setBold(true);
        top->setFont(0, f);
        top->setForeground(4, nOk == int(rows.size()) ? okC : badC);
        tree_->addTopLevelItem(top);
        std::vector<std::string> cases;
        for (size_t i : rows)
            if (std::find(cases.begin(), cases.end(), checks[i].caseName) == cases.end())
                cases.push_back(checks[i].caseName);
        for (const std::string &cs : cases) {
            std::vector<size_t> group;
            for (size_t i : rows)
                if (checks[i].caseName == cs)
                    group.push_back(i);
            int gOk = 0;
            for (size_t i : group)
                gOk += checks[i].ok() ? 1 : 0;
            auto *it = new QTreeWidgetItem({QString::fromStdString(cs), QString(), QString(), QString(),
                                            QStringLiteral("%1 / %2").arg(gOk).arg(group.size())});
            it->setData(0, ROLE, QStringLiteral("case|%1|%2").arg(QString::fromStdString(sec), QString::fromStdString(cs)));
            it->setForeground(4, gOk == int(group.size()) ? okC : badC);
            top->addChild(it);
            for (size_t i : group) {
                const physics::Check &c = checks[i];
                auto *ch = new QTreeWidgetItem({QString::fromStdString(c.quantity),
                                                QString::fromStdString(verify::num(c.analytic)),
                                                QString::fromStdString(verify::num(c.numerical)),
                                                QString::number(c.error(), 'e', 1), c.ok() ? QStringLiteral("OK")
                                                                                           : QStringLiteral("FAIL")});
                ch->setData(0, ROLE, QStringLiteral("check|%1").arg(i));
                ch->setToolTip(0, QString::fromStdString(c.quantity));
                ch->setForeground(4, c.ok() ? okC : badC);
                if (!c.ok()) {                   // a failing check is shown at once
                    top->setExpanded(true);
                    it->setExpanded(true);
                }
                it->addChild(ch);
            }
        }
    }
    for (QTreeWidgetItemIterator it(tree_); *it; ++it) {
        const QString key = (*it)->data(0, ROLE).toString();
        if (expanded.count(key))
            (*it)->setExpanded(true);
        if (!current.isEmpty() && key == current)
            select = *it;
    }
    if (select)
        tree_->setCurrentItem(select);
}

void VerificationDialog::showItem(QTreeWidgetItem *item) {
    if (!item || !report_) {
        detail_->setHtml(QString::fromUtf8(HINT));
        return;
    }
    const QStringList d = item->data(0, ROLE).toString().split(QLatin1Char('|'));
    const auto &checks = report_->checks;
    if (d.value(0) == QLatin1String("section")) {
        const std::string sec = d.value(1).toStdString();
        int n = 0, ok = 0;
        for (const physics::Check &c : checks)
            if (c.section == sec) {
                ++n;
                ok += c.ok() ? 1 : 0;
            }
        detail_->setHtml(QStringLiteral("<h3>%1</h3><p>%2</p><p><b>%3 of %4 checks OK.</b> Open a case and select a "
                                        "check to see how it is computed.</p>")
                             .arg(esc(verify::sectionTitle(sec)), esc(verify::sectionText(sec))).arg(ok).arg(n));
    } else if (d.value(0) == QLatin1String("case")) {
        const std::string sec = d.value(1).toStdString(), cs = d.value(2).toStdString();
        int n = 0, ok = 0;
        for (const physics::Check &c : checks)
            if (c.section == sec && c.caseName == cs) {
                ++n;
                ok += c.ok() ? 1 : 0;
            }
        QString html = QStringLiteral("<h3>%1</h3><p>%2 of %3 checks OK.</p>").arg(esc(cs)).arg(ok).arg(n);
        const auto sc = std::find_if(report_->scenes.begin(), report_->scenes.end(),
                                     [&](const verify::SceneCase &s) { return s.title == cs; });
        if (sec == verify::SCENES && sc != report_->scenes.end()) {
            html += QStringLiteral("<p>Scene file: <code>%1</code> (Presets → 1 Verification cases)</p>").arg(esc(sc->name));
            const auto fig = report_->figures.find(cs);
            if (fig != report_->figures.end() && QFile::exists(fig->second)) {
                QUrl url;
                url.setScheme(QStringLiteral("fig"));
                url.setPath(QUrl::fromLocalFile(fig->second).path());
                html += QStringLiteral("<p><img src='%1'></p>").arg(url.toString());
            } else if (running_) {
                html += QStringLiteral("<p><i>The figure is being drawn…</i></p>");
            }
        }
        detail_->setHtml(html);
    } else if (d.value(0) == QLatin1String("check")) {
        const physics::Check &c = checks.at(size_t(d.value(1).toInt()));
        detail_->setHtml(QStringLiteral("<h3>%1</h3><p><i>%2</i></p>").arg(esc(c.quantity), esc(c.caseName)) +
                         QString::fromStdString(verify::howHtml(c)));
    } else {
        detail_->setHtml(QString::fromUtf8(HINT));
    }
}

// ------------------------------------------------------------------------------------------------ files
void VerificationDialog::saveCopy() {
    const QString target = QFileDialog::getExistingDirectory(this, QStringLiteral("Save the verification report to"));
    if (target.isEmpty())
        return;
    const QString dest = QDir(target).filePath(QStringLiteral("verification"));
    if (!copyTree(folder_, dest)) {
        QMessageBox::warning(this, QStringLiteral("Verification"),
                             QStringLiteral("Cannot copy the report to\n") + QDir::toNativeSeparators(dest));
        return;
    }
    QMessageBox::information(this, QStringLiteral("Verification"),
                             QStringLiteral("Saved to\n") + QDir::toNativeSeparators(dest));
}

void VerificationDialog::closeEvent(QCloseEvent *e) {
    // closing while it runs stops it (the result would be incomplete)
    if (running_) {
        if (cancel_)
            *cancel_ = true;
        running_ = false;
        setBusy(false);
        setResult(QStringLiteral("Stopped."), std::nullopt);
    }
    QDialog::closeEvent(e);
}

}  // namespace flowy::help
