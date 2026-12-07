// loading_screen.h — the loading screen (1.x app/splash.py, V2-20): the wooden header with the logo, what is being
// done ("Looking at this computer…"), what was found about the computer, a progress bar. It stays on top until the
// window is ready to run at full speed: main.cpp closes it after the plot's warm-up (PlotWidget::warmUp) and the first
// frames on the screen.
//
// A first start (this version on this computer / graphics driver: startup/prepared) shows a box above the bar: the
// graphics card prepares the program's drawing once, later starts are quicker.
#pragma once

#include <QElapsedTimer>
#include <QStringList>
#include <QWidget>

class QTimer;

namespace flowy {

class Theme;

class LoadingScreen : public QWidget {
    Q_OBJECT
public:
    // parent = nullptr: its own window (the splash); else a card inside a widget (the window's curtain)
    explicit LoadingScreen(const Theme &theme, bool firstStart, QWidget *parent = nullptr);
    void copyFrom(const LoadingScreen &other);   // the same step, bar, lines, first-start box and seconds
    void setStep(const QString &text, double fraction);
    void creepTo(double fraction);               // a running step: the bar eases towards (never up to) this
    void addLine(const QString &text);
    void pump();                                 // paint now (between the steps done in the GUI thread)
    QString step() const { return step_; }
    double fraction() const { return fraction_; }
    bool firstStart() const { return first_; }
    void setFirstStart(bool on) {
        first_ = on;
        update();
    }

    static QString signature(const QString &renderer, const QString &glVersion);   // what "prepared" depends on
    static bool isFirstStart(const QString &sig);
    static void markPrepared(const QString &sig);

protected:
    void paintEvent(QPaintEvent *e) override;

private:
    const Theme &t_;
    QString step_ = QStringLiteral("Starting…");
    double fraction_ = 0.0, target_ = 0.0;
    QStringList lines_;
    bool first_;
    QElapsedTimer clock_;
    qint64 clockOffsetMs_ = 0;
    QTimer *timer_;
};

// the loading screen inside the main window (V2-20a): drafting paper over the whole window with the loading card in
// the middle. The window is open and its plot warms up underneath (the curtain is not opaque to Qt's painting, so
// the plot keeps drawing); the user sees only the loading screen. Mouse and keys do nothing meanwhile.
class LoadingCurtain : public QWidget {
    Q_OBJECT
public:
    LoadingCurtain(QWidget *window, const Theme &theme, const LoadingScreen *from = nullptr);
    ~LoadingCurtain() override;
    LoadingScreen *card() const { return card_; }

protected:
    void paintEvent(QPaintEvent *e) override;
    bool eventFilter(QObject *o, QEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;

private:
    void place();
    const Theme &t_;
    LoadingScreen *card_;
};

}  // namespace flowy
