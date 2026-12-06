// user_guide.h — Help → User guide (F1; 1.x app/user_guide.py): the chapters of help/guide_text in a window that can
// stay open beside the program (not modal): chapters on the left, the text on the right, a search field (Enter = the
// next match, in this chapter then the following ones), and "Save as web page…" (the whole guide as one HTML page,
// e.g. to print it).
#pragma once

#include <QDialog>

#include <functional>

class QLabel;
class QLineEdit;
class QListWidget;
class QTextBrowser;

namespace flowy {

class Shortcuts;
class Theme;

namespace help {

QString shortcutTable(const Shortcuts *shortcuts);   // the keys as they are set now, grouped (HTML table)
QString guideCss(const Theme &t);                  // the guide's CSS (QTextBrowser's subset)
QString chapterHtml(const QString &key, const Shortcuts *shortcuts);
QString fullHtml(const Theme &t, const Shortcuts *shortcuts);   // every chapter on one page

class UserGuideDialog : public QDialog {
    Q_OBJECT
public:
    UserGuideDialog(const Theme &theme, const Shortcuts *shortcuts, QWidget *parent = nullptr);
    void applyTheme(const Theme &theme);
    void showKey(const QString &key);
    QString currentKey() const;
    void findNext();                                  // the search field's Enter
    QLineEdit *findField() const { return find_; }
    QTextBrowser *text() const { return text_; }
    QString note() const;
    // the whole guide into `path` (empty: ask where, Documents by default), then opened in the browser
    QString saveWebPage(const QString &path = QString());
    std::function<void(const QString &)> openUrl;     // (tests: no browser)

private:
    void showChapter(int row);
    const Theme *theme_;
    const Shortcuts *shortcuts_;
    QListWidget *toc_;
    QTextBrowser *text_;
    QLineEdit *find_;
    QLabel *note_;
};

}  // namespace help
}  // namespace flowy
