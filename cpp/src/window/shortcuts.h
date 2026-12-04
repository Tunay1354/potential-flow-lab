// shortcuts.h — keyboard shortcuts the user can see and change (Edit → Keyboard shortcuts…; port of 1.x
// app/shortcuts.py, V2-14). Every command with a key is registered once with its default key(s); a changed key is
// kept in the program's settings ("shortcuts/<id>", portable text such as "Ctrl+Shift+S"), so it is the same after a
// restart; "Reset all" goes back to the defaults.
#pragma once

#include <QDialog>
#include <QMap>
#include <QStringList>

#include <functional>
#include <optional>
#include <vector>

class QAction;
class QKeySequenceEdit;

namespace flowy {

class Shortcuts {
public:
    struct Entry {
        QString id;
        QAction *action;
        QString label, group;
        QStringList defaults;
    };
    // defaults: the keys the action has now when not given
    void add(const QString &id, QAction *action, const QString &label, const QString &group,
             std::optional<QStringList> defaults = std::nullopt);
    const std::vector<Entry> &entries() const { return entries_; }
    const Entry *entry(const QString &id) const;
    QStringList keys(const QString &id) const;
    QString firstKey(const QString &id) const;           // as shown to the user (native text), or ""
    void setKeys(const QString &id, const QStringList &keys, bool save = true);
    void load();                                          // the keys changed earlier
    void resetAll();
    void apply(const QMap<QString, QStringList> &changes);
    // keys given to more than one command: (key, [ids])
    static std::vector<std::pair<QString, QStringList>> conflicts(const QMap<QString, QStringList> &assignment);
    std::vector<std::function<void()>> listeners;         // called after any change (tooltips with keys …)

private:
    void notify();
    std::vector<Entry> entries_;
};

class ShortcutsDialog : public QDialog {
    Q_OBJECT
public:
    explicit ShortcutsDialog(Shortcuts &shortcuts, QWidget *parent = nullptr);
    QMap<QString, QStringList> assignment() const;       // the keys as typed now (an empty list: no key)
    QKeySequenceEdit *edit(const QString &id) const { return edits_.value(id); }
    void resetFields();
    bool save();                                          // false: a key is used twice (the dialog says which)
    std::function<void(const QString &, const QString &)> warn;   // (title, text): a message box; tests replace it

private:
    Shortcuts &shortcuts_;
    QMap<QString, QKeySequenceEdit *> edits_;
};

}  // namespace flowy
