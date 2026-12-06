// cli_export.h — the command line's figure / data of a scene (1.x app/cli: `main.py scene.pflow --figure out.png
// --data out.csv`): the scene on a hidden plot (its plot settings, its view or --view, the layers), then File → Export
// figure / Export data without a window.
#pragma once

#include "export/figure.h"

#include <QString>
#include <QStringList>
#include <array>
#include <functional>
#include <map>
#include <optional>
#include <vector>

namespace flowy::exporting {

inline constexpr int CLI_PLOT_WIDTH = 900;      // the plot area's width (screen px) by default (1.x PLOT_WIDTH)

struct CliExport {
    QString scene;                               // the .pflow file
    QString figure;                              // .png / .svg / .pdf (empty: none)
    QString data;                                // .csv (empty: none)
    QString tables = QStringLiteral("all");      // all, or a list of elements, stagnation, streamlines, field, surface
    std::optional<std::array<double, 4>> view;   // x0, x1, y0, y1
    QString layers;                              // "+bodies,-markers" (the defaults changed) or "streamlines,bodies"
    std::optional<int> width, height;            // the plot area in screen px
    double scale = 2.0;                          // PNG: 1 … 4
    Background background = Background::White;
    bool dark = false;
    std::optional<double> vref;
    int grid = 101;
    QChar separator = QLatin1Char(',');
};

const std::vector<std::pair<const char *, bool>> &layerDefaults();   // 1.x LAYERS: key, on by default
// "+bodies,-markers" → the defaults changed; "streamlines,bodies" → exactly these; throws std::invalid_argument
std::map<QString, bool> parseLayers(const QString &text);
QStringList parseTables(const QString &text);    // "all" or a list; throws std::invalid_argument

// writes what was asked; log gets one line per file. Exit code: 0 done, 2 wrong arguments / a file cannot be read or
// written (the reason in log)
int runCliExport(const CliExport &args, const std::function<void(const QString &)> &log);

}  // namespace flowy::exporting
