// issues_popup.h — the scene check in the status bar ("⚠ 2 warnings · 1 note") is a button: a click opens a small
// panel above it that lists every error, warning and note with the element it is about; clicking a line selects that
// element (in the list and on the plot). Port of 1.x app/window/issues_popup.py (V2-15).
#pragma once

#include "physics/validation.h"

#include <QFrame>

namespace flowy {

class Theme;

class IssuesPopup : public QFrame {
    Q_OBJECT
public:
    IssuesPopup(const std::vector<physics::SceneIssue> &issues, const physics::Scene &elements, const Theme &theme,
                QWidget *parent = nullptr);
    void showAbove(QWidget *anchor);              // just above the status bar button, right edges aligned, on screen
    int rows() const { return rows_; }            // (tests) issue lines shown

signals:
    void select(int row);

private:
    int rows_ = 0;
};

}  // namespace flowy
