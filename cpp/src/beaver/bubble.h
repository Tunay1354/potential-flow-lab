// bubble.h — the beaver's speech bubble (1.x app/beaver/bubble.py), in the "drafting card" look: a thick ink frame
// with stepped corners, a solid drop shadow and a staircase tail; a header line with the speaker's name (left) and a
// tag such as "MENU" (right); the text in the mono font, typed letter by letter with a block cursor; buttons at the
// bottom right (a plain one with an ink frame, the main one filled in the header's wood colour). Long lines wrap. The
// size is fixed by the whole text, so the bubble does not grow while it types.
//
//   a remark   say(text): types, stays a while, goes away; never takes the mouse
//   a dialog   say(text, {choices…}, sticky): stays until answered; the choices (numbered rows, shown once the text
//              is typed) can be clicked or picked with the keys (the beaver handles the keys); a click elsewhere on
//              it gives clicked(−1)
//   buttons    buttons = {"Close", "More questions ›"}, primary = 1: a click gives buttonClicked(k) — they work while
//              it still types
#pragma once

#include <QColor>
#include <QFont>
#include <QPointF>
#include <QRectF>
#include <QStringList>
#include <QWidget>

#include <optional>

namespace flowy {
class Theme;
}

namespace flowy::beaver {

inline constexpr double BUBBLE_CPS = 38.0;              // characters per second
inline constexpr double BUBBLE_HOLD_S = 1.6;            // shown this long after the last character …
inline constexpr double BUBBLE_HOLD_PER_CHAR_S = 0.035; // … plus this per character
inline constexpr double BUBBLE_READ_S = 0.7;            // never replaced by another line before this (time to read it)
inline constexpr double BUBBLE_READ_PER_CHAR_S = 0.03;

// the lines of `text` (kept "\n" breaks) no wider than `width`, broken between words
QStringList wrapText(const QString &text, const QFontMetricsF &fm, double width);

class SpeechBubble : public QWidget {
    Q_OBJECT
public:
    explicit SpeechBubble(QWidget *parent);
    struct Options {
        bool typed = true;
        QStringList choices;
        QString hint;
        bool sticky = false;
        QStringList buttons;
        std::optional<int> primary;
        QString title, tag;
    };
    void say(const QString &text, const Options &o);
    void say(const QString &text) { say(text, Options{}); }
    void applyTheme(const Theme &theme);
    void clear();
    void advance(double dt);                 // types on / counts the time it stays; a remark hides itself when done
    void finishTyping();
    void moveSelection(int step);

    bool active() const { return !text_.isEmpty(); }
    bool typing() const;
    bool isDialog() const { return !text_.isEmpty() && (sticky_ || !choices_.isEmpty()); }
    // still typing, or typed but not yet readable (a new line would cut it off); a dialog is always busy
    bool busy() const;
    QString text() const { return text_; }
    QString shownText() const;               // what is typed so far
    double shownCount() const { return shown_; }       // characters typed so far
    void setShownCount(double n) { shown_ = n; update(); }
    QRectF boxSize() const { return box_; }  // the card's size (without tail and shadow)
    const QStringList &choices() const { return choices_; }
    const QStringList &buttons() const { return buttons_; }
    int selected() const { return sel_; }
    std::optional<int> primary() const { return primary_; }
    QString tail() const { return tail_; }

    // where the box would be (parent coordinates) for place(anchor, tail, bounds); tail: down / up / left / right
    QRectF boxAt(QPointF anchor, const QString &tail, const QRectF &bounds) const;
    // the tail's tip at `anchor` (parent coordinates), the bubble on the other side of the tail, inside `bounds`
    void place(QPointF anchor, const QString &tail, const QRectF &bounds);
    QRectF buttonRect(int k) const;          // button k in this widget's coordinates (tests)
    QRectF choiceRect(int k) const;          // choice row k in this widget's coordinates (tests)

signals:
    void clicked(int choice);                // a choice (0, 1 …) or −1 (the text) of a dialog
    void buttonClicked(int k);

protected:
    void paintEvent(QPaintEvent *e) override;
    void mouseMoveEvent(QMouseEvent *e) override;
    void mousePressEvent(QMouseEvent *e) override;
    void leaveEvent(QEvent *e) override;

private:
    double px(double n) const;               // n logical px rounded to whole device px (crisp lines at 125 %)
    double snap(double v) const;
    double frameWidth() const { return px(3); }
    int rowAt(QPointF pos) const;
    int buttonAt(QPointF pos) const;
    QString typedText() const { return lines_.join(QLatin1Char('\n')); }
    void card(QPainter &p, const QRectF &r, double t, const QColor &fill, const QColor &ink, const QColor *shadow,
              double s) const;
    void drawTail(QPainter &p, double a, double x0, double y0, double w, double h, const QColor &ink,
                  const QColor &paper) const;

    QFont font_, headFont_, btnFont_, hintFont_;
    QString text_, title_, tag_, hint_;
    QStringList choices_, buttons_, lines_;
    std::optional<int> primary_;
    int hoverBtn_ = -1;
    bool sticky_ = false;
    int sel_ = -1;
    double shown_ = 0.0, after_ = 0.0;
    QString tail_ = QStringLiteral("down");
    struct Colors {
        QColor paper, ink, shadow, muted, sel, name, primary, primaryHover, primaryText;
    } c_;
    std::vector<QRectF> rows_, btns_;
    double textY_ = 0, hintY_ = 0;
    QRectF box_;
    QPointF anchor_, offset_;
};

}  // namespace flowy::beaver
