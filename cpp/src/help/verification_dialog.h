// verification_dialog.h — Help → Run verification… (1.x app/verification_dialog.py): the verification report
// (verify/report) made inside the program.
//
// The checks run on a background thread (the window stays usable), then the figures of the 10 assignment scenes are
// drawn in the GUI thread, one per event-loop turn. The result:
//   - one line: "108 of 108 checks OK"
//   - a tree, folded: the 3 sections with their counts → the cases → the checks (analytic, program, error)
//   - on the right, for the selected row: how it is computed (theory, what the program does, why that tolerance, the
//     numbers), the figure of a scene, the text of a section
//   - Open full report (verification.html in the browser), Open folder, Save report to…, Run again
// The report is written to the program's data folder (verification/), replaced at every run.
#pragma once

#include "verify/report.h"

#include <QDialog>
#include <QThreadPool>

#include <atomic>
#include <functional>
#include <memory>
#include <optional>

class QLabel;
class QProgressBar;
class QPushButton;
class QTextBrowser;
class QTreeWidget;
class QTreeWidgetItem;

namespace flowy {

class Theme;

namespace help {

class VerificationDialog : public QDialog {
    Q_OBJECT
public:
    explicit VerificationDialog(const Theme &theme, QWidget *parent = nullptr);
    ~VerificationDialog() override;
    void applyTheme(const Theme &theme);
    void start();                                // run every check, draw the figures, write the report (again)
    bool running() const { return running_; }
    const std::optional<verify::Report> &report() const { return report_; }
    QString folder() const { return folder_; }
    QString resultText() const;
    QTreeWidget *tree() const { return tree_; }
    QString detailHtml() const;
    std::function<void(const QString &)> openPath;   // (tests: no browser / Explorer)
    void setFiguresWanted(bool on) { figuresWanted_ = on; }   // (tests: the figures take long on the server)

signals:
    void finished(bool ok);                      // the report is written (ok: every check holds)

protected:
    void closeEvent(QCloseEvent *e) override;

private:
    void onChecks(std::vector<physics::Check> checks);
    void onFailed(const QString &message);
    void nextFigure();
    void done();
    void fillTree();
    void showItem(QTreeWidgetItem *item);
    void setBusy(bool busy);
    void setResult(const QString &text, std::optional<bool> ok);
    void saveCopy();

    const Theme *theme_;
    QString folder_;
    std::optional<verify::Report> report_;
    std::vector<verify::SceneCase> scenes_;
    std::vector<QString> paths_;
    QThreadPool pool_;
    std::shared_ptr<std::atomic<bool>> cancel_;   // the running job's flag (a new run gets a new one)
    bool running_ = false, figuresWanted_ = true;
    int jobs_ = 0, figureIndex_ = 0;
    QLabel *result_;
    QProgressBar *progress_;
    QTreeWidget *tree_;
    QTextBrowser *detail_;
    QPushButton *html_, *openFolder_, *save_, *run_;
};

}  // namespace help
}  // namespace flowy
