// computer_dialog.h — Help → Your computer… (1.x app/hardware_dialog.py, V2-20): what the program found about this
// computer (app/hardware): processor, memory, graphics cards, the OpenGL the plot gets, the screens; who draws the
// plot now. Check again finds everything anew (after a driver update, another screen). When OpenGL runs on a weaker
// card than the computer has (a laptop's power-saving graphics), it says so and offers to ask Windows for the strong
// one.
#pragma once

#include "app/hardware.h"

#include <QDialog>

#include <functional>

class QLabel;
class QPushButton;

namespace flowy::help {

class ComputerDialog : public QDialog {
    Q_OBJECT
public:
    // facts: what the start found; drawing: "The graphics card draws" / "The processor draws (why)"
    ComputerDialog(const hardware::Facts &facts, const QString &drawing, QWidget *parent = nullptr);
    void setFacts(const hardware::Facts &facts, const QString &drawing);
    QString text() const;
    QPushButton *strongButton() const { return strong_; }
    std::function<hardware::Facts()> checkAgain;   // (default: hardware::detect)

signals:
    void factsChanged(const flowy::hardware::Facts &facts);

private:
    hardware::Facts facts_;
    QString drawing_;
    QLabel *text_;
    QPushButton *strong_, *again_;
};

}  // namespace flowy::help
