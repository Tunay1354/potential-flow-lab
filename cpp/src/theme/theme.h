// theme.h — ALL visual decisions: colours of the light and dark palettes, font families and sizes, layout sizes.
// The values come from 1.x's app/theme.py through theme_data.inc (cpp/tools/gen_theme.py), so both programs look
// the same while 2.0 is built.
#pragma once

#include <QColor>
#include <QFont>
#include <QHash>
#include <QString>
#include <QStringList>

namespace flowy {

struct ThemeEntry {
    const char *key;
    const char *value;
};

struct FontFamilies {
    const char *key;
    const char *families[8];          // first installed one is used; unused slots are nullptr
};

struct NumberEntry {
    const char *key;
    double value;
};

// an element's symbol on the plot (1.x MARKERS): pyqtgraph symbol name, size in px, filled or a ring
struct MarkerStyle {
    const char *key;              // element type key ("source" …), "stagnation", "default"
    const char *symbol;           // "o", "d", "s", "x", "stagnation"
    double size;
    bool filled;
};

// '#RRGGBB' or '#RRGGBBAA' (CSS order; Qt itself would read 8 digits as #AARRGGBB). Invalid → magenta.
QColor parseColor(const QString &css);

class Theme {
public:
    static const Theme &light();
    static const Theme &dark();
    static const Theme &byName(const QString &name);     // "light" / "dark" (anything else → light)

    QString name() const { return value("name"); }
    bool isDark() const { return name() == QLatin1String("dark"); }
    bool has(const QString &key) const { return values_.contains(key); }
    QString value(const QString &key) const;              // raw string ('#…' for colours)
    QColor color(const QString &key) const;               // missing key → magenta (and a warning)
    QStringList keys() const { return values_.keys(); }

private:
    explicit Theme(const ThemeEntry *entries, int count);
    QHash<QString, QString> values_;
};

double fontSize(const char *key);                         // FONT["…_pt"] of app/theme.py
double layoutValue(const char *key);                      // LAYOUT[…] (numbers; inside tuples "a.0.1")
bool hasLayoutValue(const char *key);
const MarkerStyle &markerStyle(const char *key);          // MARKERS[key], or MARKERS["default"]
QStringList fontFamilies(const char *kind);               // "families", "mono", "heading"
QString firstFamily(const char *kind);                     // the first of them that is installed

// Loads the fonts bundled in the program (assets/fonts, SIL OFL) once; returns the families that were added.
QStringList loadBundledFonts();

// Font of a family list ("families", "mono", "heading"); caps = shown in capitals, spacingPct = letter spacing in
// percent of the normal spacing (like app/chrome/style.font).
QFont makeFont(const char *kind, double pointSize, QFont::Weight weight = QFont::Normal, bool caps = false,
               double spacingPct = 100.0);

}  // namespace flowy
