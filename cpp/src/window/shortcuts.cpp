#include "window/shortcuts.h"

#include "app_info.h"
#include "app_settings.h"
#include "theme/theme.h"

#include <QAction>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QScrollArea>
#include <QSettings>
#include <QToolButton>
#include <QVBoxLayout>

namespace flowy {

namespace {
QSettings settings() {
    return appSettings();
}
QString portable(const QKeySequence &s) { return s.toString(QKeySequence::PortableText); }
}  // namespace

void Shortcuts::add(const QString &id, QAction *action, const QString &label, const QString &group,
                    std::optional<QStringList> defaults) {
    QStringList d;
    if (defaults) {
        d = *defaults;
    } else {
        for (const QKeySequence &s : action->shortcuts())
            d << portable(s);
    }
    d.removeAll(QString());
    d.removeDuplicates();
    entries_.push_back({id, action, label, group, d});
    QList<QKeySequence> seqs;
    for (const QString &k : d)
        seqs << QKeySequence(k);
    action->setShortcuts(seqs);
}

const Shortcuts::Entry *Shortcuts::entry(const QString &id) const {
    for (const Entry &e : entries_)
        if (e.id == id)
            return &e;
    return nullptr;
}

QStringList Shortcuts::keys(const QString &id) const {
    QStringList out;
    if (const Entry *e = entry(id))
        for (const QKeySequence &s : e->action->shortcuts())
            out << portable(s);
    return out;
}

QString Shortcuts::firstKey(const QString &id) const {
    const Entry *e = entry(id);
    if (!e || e->action->shortcuts().isEmpty())
        return {};
    return e->action->shortcuts().first().toString(QKeySequence::NativeText);
}

void Shortcuts::setKeys(const QString &id, const QStringList &keys, bool save) {
    const Entry *e = entry(id);
    if (!e)
        return;
    QList<QKeySequence> seqs;
    for (const QString &k : keys)
        if (!k.isEmpty())
            seqs << QKeySequence(k);
    e->action->setShortcuts(seqs);
    if (save) {
        QSettings s = settings();
        if (keys == e->defaults)
            s.remove(QStringLiteral("shortcuts/") + id);
        else
            s.setValue(QStringLiteral("shortcuts/") + id, keys.join(QLatin1Char(';')));
    }
}

void Shortcuts::load() {
    QSettings s = settings();
    for (const Entry &e : entries_) {
        const QVariant v = s.value(QStringLiteral("shortcuts/") + e.id);
        if (v.isValid()) {
            QStringList keys = v.toString().split(QLatin1Char(';'));
            keys.removeAll(QString());
            setKeys(e.id, keys, false);
        }
    }
    notify();
}

void Shortcuts::resetAll() {
    for (const Entry &e : entries_)
        setKeys(e.id, e.defaults);
    notify();
}

void Shortcuts::apply(const QMap<QString, QStringList> &changes) {
    for (auto it = changes.begin(); it != changes.end(); ++it)
        setKeys(it.key(), it.value());
    notify();
}

std::vector<std::pair<QString, QStringList>> Shortcuts::conflicts(const QMap<QString, QStringList> &assignment) {
    QMap<QString, QStringList> used;
    QStringList order;
    for (auto it = assignment.begin(); it != assignment.end(); ++it) {
        QStringList ks = it.value();
        ks.removeDuplicates();
        for (const QString &k : ks) {
            if (!used.contains(k))
                order << k;
            used[k] << it.key();
        }
    }
    std::vector<std::pair<QString, QStringList>> out;
    for (const QString &k : order)
        if (used[k].size() > 1)
            out.emplace_back(k, used[k]);
    return out;
}

void Shortcuts::notify() {
    for (const auto &fn : listeners)
        fn();
}

// ------------------------------------------------------------------------------------------------ dialog
ShortcutsDialog::ShortcutsDialog(Shortcuts &shortcuts, QWidget *parent) : QDialog(parent), shortcuts_(shortcuts) {
    setWindowTitle(QStringLiteral("Keyboard shortcuts"));
    resize(560, 640);
    warn = [this](const QString &title, const QString &text) { QMessageBox::warning(this, title, text); };
    auto *lay = new QVBoxLayout(this);
    lay->setContentsMargins(18, 16, 18, 14);
    lay->setSpacing(10);
    auto *title = new QLabel(QStringLiteral("Keyboard shortcuts"));
    title->setObjectName(QStringLiteral("DialogTitle"));
    lay->addWidget(title);
    auto *hint = new QLabel(QStringLiteral("Click a field and press the new key combination. × removes the shortcut."));
    hint->setObjectName(QStringLiteral("Muted"));
    hint->setWordWrap(true);
    lay->addWidget(hint);
    auto *body = new QWidget;
    body->setObjectName(QStringLiteral("DockBody"));
    body->setAttribute(Qt::WA_StyledBackground, true);
    auto *grid = new QGridLayout(body);
    grid->setContentsMargins(10, 4, 10, 10);
    grid->setHorizontalSpacing(12);
    grid->setVerticalSpacing(6);
    int row = 0;
    QString group;
    for (const Shortcuts::Entry &e : shortcuts.entries()) {
        if (e.group != group) {
            group = e.group;
            auto *h = new QLabel(group);
            h->setFont(makeFont("heading", fontSize("heading_size_pt"), QFont::Bold, true, 118));
            h->setContentsMargins(0, row ? 10 : 2, 0, 2);
            grid->addWidget(h, row++, 0, 1, 3);
        }
        grid->addWidget(new QLabel(e.label), row, 0);
        auto *edit = new QKeySequenceEdit;
        const QStringList keys = shortcuts.keys(e.id);
        if (!keys.isEmpty())
            edit->setKeySequence(QKeySequence(keys.first()));
        edit->setMaximumSequenceLength(1);          // one key combination (no "Ctrl+K, Ctrl+S")
        edit->setToolTip(QStringLiteral("Default: %1").arg(e.defaults.isEmpty() ? QStringLiteral("none")
                                                                                 : e.defaults.join(QStringLiteral(", "))));
        grid->addWidget(edit, row, 1);
        auto *clear = new QToolButton;
        clear->setText(QStringLiteral("×"));
        clear->setToolTip(QStringLiteral("Remove this shortcut"));
        connect(clear, &QToolButton::clicked, edit, &QKeySequenceEdit::clear);
        grid->addWidget(clear, row, 2);
        edits_.insert(e.id, edit);
        ++row;
    }
    grid->setColumnStretch(0, 1);
    grid->setRowStretch(row, 1);
    auto *scroll = new QScrollArea;
    scroll->setWidgetResizable(true);
    scroll->setWidget(body);
    lay->addWidget(scroll, 1);
    auto *buttons = new QHBoxLayout;
    auto *reset = new QPushButton(QStringLiteral("Reset all to defaults"));
    connect(reset, &QPushButton::clicked, this, &ShortcutsDialog::resetFields);
    buttons->addWidget(reset);
    buttons->addStretch(1);
    auto *cancel = new QPushButton(QStringLiteral("Cancel"));
    connect(cancel, &QPushButton::clicked, this, &QDialog::reject);
    auto *saveButton = new QPushButton(QStringLiteral("Save"));
    saveButton->setObjectName(QStringLiteral("Primary"));
    saveButton->setDefault(true);
    connect(saveButton, &QPushButton::clicked, this, [this] {
        if (save())
            accept();
    });
    buttons->addWidget(cancel);
    buttons->addWidget(saveButton);
    lay->addLayout(buttons);
}

QMap<QString, QStringList> ShortcutsDialog::assignment() const {
    // a command with several default keys keeps its extra ones while the first is unchanged
    QMap<QString, QStringList> out;
    for (auto it = edits_.begin(); it != edits_.end(); ++it) {
        const QString typed = portable(it.value()->keySequence());
        const QStringList current = shortcuts_.keys(it.key());
        const QStringList defaults = shortcuts_.entry(it.key())->defaults;
        if (!current.isEmpty() && typed == current.first())
            out.insert(it.key(), current);
        else if (!defaults.isEmpty() && typed == defaults.first())
            out.insert(it.key(), defaults);
        else
            out.insert(it.key(), typed.isEmpty() ? QStringList() : QStringList{typed});
    }
    return out;
}

void ShortcutsDialog::resetFields() {
    for (auto it = edits_.begin(); it != edits_.end(); ++it) {
        const QStringList d = shortcuts_.entry(it.key())->defaults;
        it.value()->setKeySequence(d.isEmpty() ? QKeySequence() : QKeySequence(d.first()));
    }
}

bool ShortcutsDialog::save() {
    const QMap<QString, QStringList> a = assignment();
    const auto clashes = Shortcuts::conflicts(a);
    if (!clashes.empty()) {
        QStringList lines;
        for (const auto &[key, ids] : clashes) {
            QStringList names;
            for (const QString &id : ids)
                names << shortcuts_.entry(id)->label;
            lines << QStringLiteral("%1:  %2").arg(QKeySequence(key).toString(QKeySequence::NativeText),
                                                   names.join(QStringLiteral(",  ")));
        }
        warn(QStringLiteral("The same key is used more than once"),
             QStringLiteral("Give each command its own key:\n\n") + lines.join(QLatin1Char('\n')));
        return false;
    }
    shortcuts_.apply(a);
    return true;
}

}  // namespace flowy
