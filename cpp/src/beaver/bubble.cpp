#include "beaver/bubble.h"

#include "theme/theme.h"

#include <QFontMetricsF>
#include <QMouseEvent>
#include <QPainter>

#include <cmath>

namespace flowy::beaver {

namespace {
constexpr int TEXT_PX = 14;          // body text (mono)
constexpr int HEAD_PX = 11;          // header: name and tag (mono, capitals)
constexpr int BTN_PX = 12;           // button labels (mono)
constexpr int HINT_PX = 11;
constexpr double PAD = 13;           // margin inside the frame (logical px)
constexpr double HEAD_GAP = 7;       // header → text
constexpr double TAIL = 10;          // tail length (logical px)
constexpr double MAX_TEXT_W = 370;   // longer lines wrap
constexpr double ROW_GAP = 4;
constexpr double BTN_PAD_X = 11, BTN_PAD_Y = 5;   // text margin inside a button
constexpr double BTN_GAP = 10;       // between two buttons
constexpr double BTN_TOP = 12;       // text / choices → buttons

QFont bubbleFont(int px, QFont::Weight weight = QFont::Medium, bool caps = false, double spacing = 100.0) {
    QFont f(firstFamily("mono"));
    f.setPixelSize(px);
    f.setWeight(weight);
    if (caps) {
        f.setCapitalization(QFont::AllUppercase);
        f.setLetterSpacing(QFont::PercentageSpacing, spacing);
    }
    f.setHintingPreference(QFont::PreferFullHinting);
    return f;
}
}  // namespace

QStringList wrapText(const QString &text, const QFontMetricsF &fm, double width) {
    QStringList out;
    for (const QString &para : text.split(QLatin1Char('\n'))) {
        QString line;
        for (const QString &w : para.split(QLatin1Char(' '))) {
            const QString trial = line.isEmpty() ? w : line + QLatin1Char(' ') + w;
            if (!line.isEmpty() && fm.horizontalAdvance(trial) > width) {
                out.append(line);
                line = w;
            } else {
                line = trial;
            }
        }
        out.append(line);
    }
    return out;
}

SpeechBubble::SpeechBubble(QWidget *parent) : QWidget(parent) {
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAttribute(Qt::WA_NoSystemBackground, true);
    setMouseTracking(true);
    setObjectName(QStringLiteral("BeaverBubble"));
    hide();
    font_ = bubbleFont(TEXT_PX);
    headFont_ = bubbleFont(HEAD_PX, QFont::DemiBold, true, 108);
    btnFont_ = bubbleFont(BTN_PX, QFont::DemiBold);
    hintFont_ = bubbleFont(HINT_PX, QFont::Normal);
    applyTheme(Theme::light());
}

void SpeechBubble::applyTheme(const Theme &t) {
    const bool dark = t.isDark();
    c_.paper = t.color(QStringLiteral("panel_bg"));
    c_.ink = t.color(QStringLiteral("ink"));
    c_.shadow = QColor(0, 0, 0, dark ? 120 : 55);
    c_.muted = t.color(QStringLiteral("text_muted"));
    c_.sel = t.color(QStringLiteral("accent_soft"));
    c_.name = t.color(QStringLiteral("accent"));
    c_.primary = t.color(QStringLiteral("accent_strong"));
    c_.primaryHover = t.color(QStringLiteral("accent_hover"));
    c_.primaryText = t.color(QStringLiteral("accent_text"));
    update();
}

bool SpeechBubble::typing() const { return shown_ < double(typedText().size()); }

bool SpeechBubble::busy() const {
    if (text_.isEmpty())
        return false;
    if (isDialog())
        return true;
    return typing() || after_ < BUBBLE_READ_S + BUBBLE_READ_PER_CHAR_S * double(text_.size());
}

QString SpeechBubble::shownText() const { return typedText().left(int(shown_)); }

double SpeechBubble::px(double n) const {
    const double dpr = devicePixelRatioF() > 0 ? devicePixelRatioF() : 1.0;
    return std::max(1.0, std::nearbyint(n * dpr)) / dpr;
}

double SpeechBubble::snap(double v) const {
    const double a = px(1);
    return std::nearbyint(v / a) * a;
}

void SpeechBubble::say(const QString &text, const Options &o) {
    text_ = text;
    title_ = o.title, tag_ = o.tag;
    choices_ = o.choices;
    hint_ = o.hint;
    buttons_ = o.buttons;
    primary_ = o.primary;
    hoverBtn_ = -1;
    sticky_ = o.sticky;
    sel_ = choices_.isEmpty() ? -1 : 0;
    after_ = 0.0;
    const QFontMetricsF fm(font_), hm(headFont_), bm(btnFont_), im(hintFont_);
    lines_ = wrapText(text, fm, MAX_TEXT_W);
    shown_ = o.typed ? 0.0 : double(typedText().size());
    double w = 0;
    for (const QString &l : lines_)
        w = std::max(w, fm.horizontalAdvance(l));
    double y = PAD;
    if (!title_.isEmpty() || !tag_.isEmpty()) {
        w = std::max(w, hm.horizontalAdvance(title_) + hm.horizontalAdvance(tag_) + 28);
        y += hm.height() + HEAD_GAP;
    }
    textY_ = y;
    y += fm.lineSpacing() * double(lines_.size());
    rows_.clear();
    if (!choices_.isEmpty()) {
        y += 6;
        for (int k = 0; k < choices_.size(); ++k) {
            const QString label = QStringLiteral("%1  %2").arg((k + 1) % 10).arg(choices_[k]);
            w = std::max(w, fm.horizontalAdvance(label) + 14);
            rows_.push_back(QRectF(PAD - 5, y, 0, fm.lineSpacing() + ROW_GAP));
            y += fm.lineSpacing() + ROW_GAP;
        }
    }
    if (!hint_.isEmpty()) {
        y += 5;
        hintY_ = y;
        y += im.lineSpacing();
        w = std::max(w, im.horizontalAdvance(hint_));
    }
    std::vector<double> widths;
    for (const QString &b : buttons_)
        widths.push_back(bm.horizontalAdvance(b) + 2 * BTN_PAD_X);
    const double bh = bm.height() + 2 * BTN_PAD_Y;
    if (!buttons_.isEmpty()) {
        y += BTN_TOP;
        double sum = 0;
        for (double bw : widths)
            sum += bw;
        w = std::max(w, sum + BTN_GAP * double(widths.size() - 1));
    }
    w += 2 * PAD;
    const double h = y + (buttons_.isEmpty() ? 0.0 : bh) + PAD;
    const double a = px(1);
    box_ = QRectF(0, 0, std::ceil(w / a) * a, std::ceil(h / a) * a);
    for (QRectF &r : rows_)
        r.setWidth(box_.width() - 2 * (PAD - 5));
    btns_.assign(widths.size(), QRectF());                 // right-aligned at the bottom
    double x = box_.width() - PAD;
    for (int k = int(widths.size()) - 1; k >= 0; --k) {
        x -= widths[size_t(k)];
        btns_[size_t(k)] = QRectF(snap(x), snap(y), snap(widths[size_t(k)]), snap(bh));
        x -= BTN_GAP;
    }
    setAttribute(Qt::WA_TransparentForMouseEvents, !isDialog());
    update();
}

void SpeechBubble::finishTyping() {
    shown_ = double(typedText().size());
    update();
}

void SpeechBubble::clear() {
    text_.clear();
    title_.clear();
    tag_.clear();
    lines_.clear();                       // (otherwise `typing` would still see the old text)
    shown_ = 0.0;
    choices_.clear();
    buttons_.clear();
    btns_.clear();
    rows_.clear();
    sticky_ = false;
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    hide();
}

void SpeechBubble::advance(double dt) {
    if (text_.isEmpty())
        return;
    if (typing()) {
        shown_ = std::min(double(typedText().size()), shown_ + BUBBLE_CPS * dt);
    } else {
        after_ += dt;
        if (!isDialog() && after_ > BUBBLE_HOLD_S + BUBBLE_HOLD_PER_CHAR_S * double(text_.size())) {
            clear();
            return;
        }
    }
    update();
}

void SpeechBubble::moveSelection(int step) {
    if (choices_.isEmpty())
        return;
    const int n = int(choices_.size());
    sel_ = ((sel_ + step) % n + n) % n;
    update();
}

// ------------------------------------------------------------------------------------------------ mouse (dialogs)
int SpeechBubble::rowAt(QPointF pos) const {
    if (typing())
        return -1;
    const QPointF p = pos - offset_;
    for (size_t k = 0; k < rows_.size(); ++k)
        if (rows_[k].contains(p))
            return int(k);
    return -1;
}

int SpeechBubble::buttonAt(QPointF pos) const {
    const QPointF p = pos - offset_;
    for (size_t k = 0; k < btns_.size(); ++k)
        if (btns_[k].contains(p))
            return int(k);
    return -1;
}

QRectF SpeechBubble::buttonRect(int k) const { return btns_.at(size_t(k)).translated(offset_); }
QRectF SpeechBubble::choiceRect(int k) const { return rows_.at(size_t(k)).translated(offset_); }

void SpeechBubble::mouseMoveEvent(QMouseEvent *e) {
    const int k = rowAt(e->position());
    if (k >= 0 && k != sel_) {
        sel_ = k;
        update();
    }
    const int b = buttonAt(e->position());
    if (b != hoverBtn_) {
        hoverBtn_ = b;
        update();
    }
    setCursor(k >= 0 || b >= 0 || sticky_ ? Qt::PointingHandCursor : Qt::ArrowCursor);
}

void SpeechBubble::leaveEvent(QEvent *) {
    if (hoverBtn_ >= 0) {
        hoverBtn_ = -1;
        update();
    }
}

void SpeechBubble::mousePressEvent(QMouseEvent *e) {
    if (e->button() == Qt::LeftButton && isDialog()) {
        const int b = buttonAt(e->position());
        if (b >= 0)
            emit buttonClicked(b);
        else if (typing())
            finishTyping();
        else
            emit clicked(rowAt(e->position()));
    }
    e->accept();
}

// ------------------------------------------------------------------------------------------------ placement
QRectF SpeechBubble::boxAt(QPointF anchor, const QString &tail, const QRectF &bounds) const {
    const double bw = box_.width(), bh = box_.height();
    double x, y;
    if (tail == QLatin1String("down"))
        x = anchor.x() - 26, y = anchor.y() - bh - TAIL;
    else if (tail == QLatin1String("up"))
        x = anchor.x() - 26, y = anchor.y() + TAIL;
    else if (tail == QLatin1String("left"))
        x = anchor.x() + TAIL, y = anchor.y() - bh / 2;
    else
        x = anchor.x() - bw - TAIL, y = anchor.y() - bh / 2;
    x = std::min(std::max(x, bounds.left() + 2), bounds.right() - bw - 10);
    y = std::min(std::max(y, bounds.top() + 2), bounds.bottom() - bh - 10);
    return QRectF(x, y, bw, bh);
}

void SpeechBubble::place(QPointF anchor, const QString &tail, const QRectF &bounds) {
    if (text_.isEmpty())
        return;
    tail_ = tail;
    const QRectF box = boxAt(anchor, tail, bounds);
    const double m = TAIL + 8;
    anchor_ = anchor - QPointF(box.x() - m, box.y() - m);          // the tail's tip in widget coordinates
    setGeometry(int(box.x() - m), int(box.y() - m), int(box.width() + 2 * m), int(box.height() + 2 * m));
    offset_ = QPointF(m, m);
    if (!isVisible())
        show();
    raise();
}

// ------------------------------------------------------------------------------------------------ drawing
// a card with stepped corners: its shadow (offset s), body, a frame of thickness t
void SpeechBubble::card(QPainter &p, const QRectF &r, double t, const QColor &fill, const QColor &ink,
                        const QColor *shadow, double s) const {
    const double x0 = r.x(), y0 = r.y(), w = r.width(), h = r.height();
    if (shadow && s > 0) {
        p.fillRect(QRectF(x0 + t + s, y0 + s, w - 2 * t, h), *shadow);
        p.fillRect(QRectF(x0 + s, y0 + t + s, w, h - 2 * t), *shadow);
    }
    p.fillRect(QRectF(x0 + t, y0, w - 2 * t, h), fill);
    p.fillRect(QRectF(x0, y0 + t, w, h - 2 * t), fill);
    for (const QRectF &rr : {QRectF(x0 + t, y0, w - 2 * t, t), QRectF(x0 + t, y0 + h - t, w - 2 * t, t),
                             QRectF(x0, y0 + t, t, h - 2 * t), QRectF(x0 + w - t, y0 + t, t, h - 2 * t)})
        p.fillRect(rr, ink);
    for (const QPointF &c : {QPointF(x0 + t, y0 + t), QPointF(x0 + w - 2 * t, y0 + t), QPointF(x0 + t, y0 + h - 2 * t),
                             QPointF(x0 + w - 2 * t, y0 + h - 2 * t)})
        p.fillRect(QRectF(c.x(), c.y(), t, t), ink);               // the inner step of each corner
}

void SpeechBubble::paintEvent(QPaintEvent *) {
    if (text_.isEmpty())
        return;
    const double t = frameWidth();
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    const QColor ink = c_.ink, paper = c_.paper;
    const QPointF o = offset_;
    const QRectF r = box_.translated(o);
    const double x0 = r.x(), y0 = r.y(), w = r.width(), h = r.height();
    card(p, r, t, paper, ink, &c_.shadow, px(5));
    drawTail(p, t, x0, y0, w, h, ink, paper);
    // header: name left, tag right
    if (!title_.isEmpty() || !tag_.isEmpty()) {
        const QFontMetricsF hm(headFont_);
        p.setFont(headFont_);
        const double base = y0 + PAD + hm.ascent();
        if (!title_.isEmpty()) {
            p.setPen(c_.name);
            p.drawText(QPointF(x0 + PAD, base), title_);
        }
        if (!tag_.isEmpty()) {
            p.setPen(c_.muted);
            p.drawText(QPointF(x0 + w - PAD - hm.horizontalAdvance(tag_), base), tag_);
        }
    }
    // the text typed so far + a block cursor
    p.setFont(font_);
    p.setPen(ink);
    const QFontMetricsF fm(font_);
    int n = int(shown_);
    double y = y0 + textY_ + fm.ascent();
    const bool isTyping = typing();
    for (const QString &line : lines_) {
        const QString part = line.left(std::max(0, n));
        p.drawText(QPointF(x0 + PAD, y), part);
        if (isTyping && n >= 0 && n <= line.size()) {
            const double cx = x0 + PAD + fm.horizontalAdvance(part) + 1;
            p.fillRect(QRectF(snap(cx), snap(y - fm.ascent() + 1), px(7), snap(fm.ascent())), ink);
        }
        n -= int(line.size()) + 1;
        y += fm.lineSpacing();
    }
    // choices: numbered rows, the selected one marked (clickable once the text is typed)
    for (int k = 0; k < choices_.size() && k < int(rows_.size()); ++k) {
        const QRectF row = rows_[size_t(k)].translated(o);
        if (k == sel_ && !isTyping) {
            p.fillRect(row.adjusted(0, 0, 0, -1), c_.sel);
            p.fillRect(QRectF(row.left(), row.top(), px(3), row.height() - 1), c_.name);
        }
        p.setPen(ink);
        p.drawText(QPointF(row.left() + 9, row.top() + ROW_GAP / 2 + fm.ascent()),
                   QStringLiteral("%1  %2").arg((k + 1) % 10).arg(choices_[k]));
    }
    if (!hint_.isEmpty()) {
        const QFontMetricsF im(hintFont_);
        p.setFont(hintFont_);
        p.setPen(c_.muted);
        p.drawText(QPointF(x0 + PAD, y0 + hintY_ + im.ascent()), hint_);
    }
    // buttons: an ink frame on paper; the main one filled in the header's wood colour
    const QFontMetricsF bm(btnFont_);
    p.setFont(btnFont_);
    const double bt = px(2);
    for (int k = 0; k < buttons_.size() && k < int(btns_.size()); ++k) {
        const QRectF br = btns_[size_t(k)].translated(o);
        const bool main = primary_ && *primary_ == k;
        const bool hover = k == hoverBtn_;
        const QColor fill = main ? (hover ? c_.primaryHover : c_.primary) : (hover ? c_.sel : paper);
        card(p, br, bt, fill, ink, nullptr, 0);
        const QColor shade = fill.darker(118);                     // a little 3-D: a darker bottom edge
        p.fillRect(QRectF(br.left() + bt, br.bottom() - 2 * bt, br.width() - 2 * bt, bt), shade);
        p.setPen(main ? c_.primaryText : ink);
        p.drawText(QPointF(br.left() + (br.width() - bm.horizontalAdvance(buttons_[k])) / 2,
                           br.top() + BTN_PAD_Y + bm.ascent() - bt / 2),
                   buttons_[k]);
    }
}

void SpeechBubble::drawTail(QPainter &p, double a, double x0, double y0, double w, double h, const QColor &ink,
                            const QColor &paper) const {
    const QPointF tip = anchor_;
    constexpr int steps = 4;
    if (tail_ == QLatin1String("down") || tail_ == QLatin1String("up")) {
        const int sgn = tail_ == QLatin1String("down") ? 1 : -1;
        const double baseY = sgn > 0 ? y0 + h - a : y0;
        const double bx = std::min(std::max(tip.x() - 3 * a, x0 + 3 * a), x0 + w - 7 * a);
        for (int k = 0; k < steps; ++k) {
            const double yy = baseY + sgn * k * a;
            const double xl = bx + k * a * 0.5;
            const double width = std::max(a, 3 * a - k * a * 0.5);
            p.fillRect(QRectF(std::nearbyint(xl / a) * a, yy, std::nearbyint(width / a) * a, a), paper);
            p.fillRect(QRectF(std::nearbyint(xl / a) * a - a, yy, a, a), ink);
            p.fillRect(QRectF(std::nearbyint((xl + width) / a) * a, yy, a, a), ink);
        }
        p.fillRect(QRectF(std::nearbyint((bx + steps * a * 0.5) / a) * a - a, baseY + sgn * steps * a, 2 * a, a), ink);
    } else {
        const int sgn = tail_ == QLatin1String("left") ? -1 : 1;
        const double ex = sgn < 0 ? x0 : x0 + w - a;
        const double cy = std::nearbyint((y0 + h / 2) / a) * a;
        for (int k = 0; k < steps; ++k) {
            const double xx = ex + sgn * k * a;
            const double half = (steps - k) * a;
            p.fillRect(QRectF(xx, cy - half + a, a, 2 * half - 2 * a), paper);
            p.fillRect(QRectF(xx, cy - half, a, a), ink);
            p.fillRect(QRectF(xx, cy + half - a, a, a), ink);
        }
        p.fillRect(QRectF(ex + sgn * steps * a, cy - a, a, a), ink);
    }
}

}  // namespace flowy::beaver
