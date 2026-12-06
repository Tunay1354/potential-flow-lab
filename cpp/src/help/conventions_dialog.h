// conventions_dialog.h — Help → Sign conventions (1.x app/conventions_dialog.py): how the program reads every sign
// and angle — one card per element (a small figure drawn in code, the complex potential, what + and − mean), the
// general definitions above and pressure / forces below. Colours from the theme (the element colours of the plot).
#pragma once

#include <QDialog>
#include <QWidget>

class QPainter;

namespace flowy {

class Theme;

namespace help {

inline constexpr int CONVENTION_FIG = 112;      // px: the square figure of a card
inline constexpr int CONVENTION_COLUMNS = 3;    // cards side by side (two rows: all of it on a 1536 × 864 screen)

class ConventionFigure : public QWidget {
    Q_OBJECT
public:
    ConventionFigure(const QString &key, const Theme &theme, QWidget *parent = nullptr);
    QSize sizeHint() const override { return {CONVENTION_FIG, CONVENTION_FIG}; }

protected:
    void paintEvent(QPaintEvent *) override;

private:
    QString key_;
    const Theme &t_;
};

class ConventionsDialog : public QDialog {
    Q_OBJECT
public:
    explicit ConventionsDialog(const Theme &theme, QWidget *parent = nullptr);
};

}  // namespace help
}  // namespace flowy
