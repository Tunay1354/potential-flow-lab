#include "theme/theme.h"

#include <QDirIterator>
#include <QFontDatabase>
#include <QLoggingCategory>
#include <QSet>

#include <iterator>

namespace flowy {

#include "theme/theme_data.inc"

Q_LOGGING_CATEGORY(lcTheme, "flowy.theme")

QColor parseColor(const QString &css) {
    if (!css.startsWith(QLatin1Char('#')) || (css.size() != 7 && css.size() != 9))
        return QColor(255, 0, 255);
    bool ok = true;
    const int r = css.mid(1, 2).toInt(&ok, 16);
    const int g = ok ? css.mid(3, 2).toInt(&ok, 16) : 0;
    const int b = ok ? css.mid(5, 2).toInt(&ok, 16) : 0;
    const int a = (ok && css.size() == 9) ? css.mid(7, 2).toInt(&ok, 16) : 255;
    return ok ? QColor(r, g, b, a) : QColor(255, 0, 255);
}

Theme::Theme(const ThemeEntry *entries, int count) {
    for (int i = 0; i < count; ++i)
        values_.insert(QString::fromUtf8(entries[i].key), QString::fromUtf8(entries[i].value));
}

const Theme &Theme::light() {
    static const Theme t(LIGHT_ENTRIES, int(std::size(LIGHT_ENTRIES)));
    return t;
}

const Theme &Theme::dark() {
    static const Theme t(DARK_ENTRIES, int(std::size(DARK_ENTRIES)));
    return t;
}

const Theme &Theme::byName(const QString &name) {
    return name == QLatin1String("dark") ? dark() : light();
}

QString Theme::value(const QString &key) const {
    const auto it = values_.constFind(key);
    if (it == values_.constEnd()) {
        qCWarning(lcTheme) << "theme" << name() << "has no key" << key;
        return {};
    }
    return *it;
}

QColor Theme::color(const QString &key) const {
    return parseColor(value(key));
}

double fontSize(const char *key) {
    for (const auto &e : FONT_SIZES)
        if (qstrcmp(e.key, key) == 0)
            return e.value;
    qCWarning(lcTheme) << "no font size" << key;
    return 10.0;
}

double layoutValue(const char *key) {
    for (const auto &e : LAYOUT_NUMBERS)
        if (qstrcmp(e.key, key) == 0)
            return e.value;
    qCWarning(lcTheme) << "no layout number" << key;
    return 0.0;
}

bool hasLayoutValue(const char *key) {
    for (const auto &e : LAYOUT_NUMBERS)
        if (qstrcmp(e.key, key) == 0)
            return true;
    return false;
}

const MarkerStyle &markerStyle(const char *key) {
    for (const auto &m : MARKER_STYLES)
        if (qstrcmp(m.key, key) == 0)
            return m;
    for (const auto &m : MARKER_STYLES)
        if (qstrcmp(m.key, "default") == 0)
            return m;
    return MARKER_STYLES[0];
}

QStringList fontFamilies(const char *kind) {
    for (const auto &e : FONT_FAMILIES) {
        if (qstrcmp(e.key, kind) != 0)
            continue;
        QStringList out;
        for (const char *f : e.families)
            if (f)
                out << QString::fromUtf8(f);
        return out;
    }
    return {};
}

QStringList loadBundledFonts() {
    static QStringList added;
    static bool done = false;
    if (done)
        return added;
    done = true;
    QDirIterator it(QStringLiteral(":/fonts"), {QStringLiteral("*.ttf"), QStringLiteral("*.otf")}, QDir::Files,
                    QDirIterator::Subdirectories);
    while (it.hasNext()) {
        const int id = QFontDatabase::addApplicationFont(it.next());
        if (id < 0) {
            qCWarning(lcTheme) << "could not load font" << it.filePath();
            continue;
        }
        for (const QString &fam : QFontDatabase::applicationFontFamilies(id))
            if (!added.contains(fam))
                added << fam;
    }
    return added;
}

static QString firstFamily(const char *kind) {
    const QStringList wanted = fontFamilies(kind);
    const QStringList have = QFontDatabase::families();
    const QSet<QString> haveSet(have.begin(), have.end());
    for (const QString &f : wanted)
        if (haveSet.contains(f))
            return f;
    return wanted.isEmpty() ? QString() : wanted.last();
}

QFont makeFont(const char *kind, double pointSize, QFont::Weight weight, bool caps, double spacingPct) {
    QFont f(firstFamily(kind));
    f.setPointSizeF(pointSize);
    f.setWeight(weight);
    if (caps)
        f.setCapitalization(QFont::AllUppercase);
    if (spacingPct != 100.0)
        f.setLetterSpacing(QFont::PercentageSpacing, spacingPct);
    return f;
}

}  // namespace flowy
