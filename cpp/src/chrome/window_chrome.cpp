#include "chrome/window_chrome.h"

#include "theme/theme.h"

#include <QAbstractButton>
#include <QApplication>
#include <QEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPushButton>
#include <QStyle>
#include <QTimer>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>   // (before dwmapi.h)
#include <dwmapi.h>
#endif

namespace flowy {

void colourTitleBar(QWidget *window, const Theme &theme) {
#ifdef Q_OS_WIN
    // Windows 11: caption colour 35, caption text 36, border 34 (older Windows ignores them)
    auto ref = [](const QColor &c) { return COLORREF(c.red() | (c.green() << 8) | (c.blue() << 16)); };
    const HWND hwnd = reinterpret_cast<HWND>(window->winId());
    const std::pair<DWORD, const char *> attrs[] = {{35, "plank"}, {36, "plank_text"}, {34, "plank_edge"}};
    for (const auto &[attr, key] : attrs) {
        const COLORREF c = ref(theme.color(key));
        DwmSetWindowAttribute(hwnd, attr, &c, sizeof(c));
    }
#else
    (void)window;
    (void)theme;
#endif
}

QPixmap dialogIcon(QMessageBox::Icon kind, const Theme &t, int size) {
    // a disc in the kind's colour with an ink rim and a bold sign (the scene check's colours: warning = the doublet's
    // orange, error = danger; a question or a note = the plank's brown, like the main button)
    QColor fill = t.color("accent_strong"), sign = t.color("accent_text");
    QString text = QStringLiteral("?");
    if (kind == QMessageBox::Information) {
        text = QStringLiteral("i");
    } else if (kind == QMessageBox::Warning) {
        fill = t.color("el_doublet");
        sign = QColor(255, 255, 255);
        text = QStringLiteral("!");
    } else if (kind == QMessageBox::Critical) {
        fill = t.color("danger");
        sign = QColor(255, 255, 255);
        text = QStringLiteral("✕");
    }
    const qreal dpr = 2.0;                         // (sharp on a 125 % / 200 % screen)
    QPixmap pm(int(size * dpr), int(size * dpr));
    pm.setDevicePixelRatio(dpr);
    pm.fill(Qt::transparent);
    QPainter p(&pm);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    const QRectF disc(2.0, 2.0, size - 4.0, size - 4.0);
    p.setPen(QPen(t.color("ink"), 1.6));
    p.setBrush(fill);
    p.drawEllipse(disc);
    QFont f = makeFont("heading", 0.5 * size, QFont::Bold);
    f.setPixelSize(int(0.56 * size));
    p.setFont(f);
    p.setPen(sign);
    p.drawText(disc.adjusted(0, -0.02 * size, 0, 0), Qt::AlignCenter, text);
    return pm;
}

void makePrimary(QPushButton *b) {
    if (!b)
        return;
    b->setObjectName(QStringLiteral("Primary"));
    b->style()->unpolish(b);                       // (the stylesheet's #Primary rule is read again)
    b->style()->polish(b);
    b->update();
}

WindowChrome &WindowChrome::instance() {
    static WindowChrome w;
    return w;
}

void WindowChrome::setTheme(const Theme *theme) {
    theme_ = theme;
    if (!installed_ && qApp) {
        qApp->installEventFilter(this);
        installed_ = true;
    }
    for (QWidget *w : QApplication::topLevelWidgets())   // (the windows already open take the new colours)
        if (w->isVisible())
            style(w);
}

const Theme &WindowChrome::theme() const { return theme_ ? *theme_ : Theme::light(); }

void WindowChrome::style(QWidget *w) {
    if (!w || !w->isWindow())
        return;
    const Qt::WindowType type = w->windowType();
    if (type != Qt::Window && type != Qt::Dialog && type != Qt::Sheet)
        return;                                  // (menus, tooltips, popups have no title bar)
    colourTitleBar(w, theme());
    auto *box = qobject_cast<QMessageBox *>(w);
    if (!box)
        return;
    // the program's icon instead of the system's (the kind is kept in a property: setIconPixmap clears icon())
    if (!box->property("flowy_icon").isValid())
        box->setProperty("flowy_icon", int(box->icon()));
    const auto kind = QMessageBox::Icon(box->property("flowy_icon").toInt());
    if (kind != QMessageBox::NoIcon)
        box->setIconPixmap(dialogIcon(kind, theme()));
    // the main button in the plank colour: the default one, or the only one; no system pictures on the buttons
    QPushButton *main = box->defaultButton();
    const QList<QAbstractButton *> buttons = box->buttons();
    for (QAbstractButton *b : buttons)
        b->setIcon(QIcon());
    if (!main && buttons.size() == 1)
        main = qobject_cast<QPushButton *>(buttons.front());
    if (main && main->objectName() != QLatin1String("Primary") && main->objectName() != QLatin1String("DangerPrimary"))
        makePrimary(main);
}

bool WindowChrome::eventFilter(QObject *obj, QEvent *e) {
    if (e->type() == QEvent::Show && obj->isWidgetType()) {
        auto *w = static_cast<QWidget *>(obj);
        if (w->isWindow()) {
            style(w);
            if (qobject_cast<QMessageBox *>(w))    // (a box adds its OK button in its own show: once more after it)
                QTimer::singleShot(0, w, [this, w] { style(w); });
        }
    }
    return QObject::eventFilter(obj, e);
}

}  // namespace flowy
