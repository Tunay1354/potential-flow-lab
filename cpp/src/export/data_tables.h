// data_tables.h — File → Export data (CSV) (1.x app/export/data.py): the elements, the stagnation points, the
// streamlines in view, u, v, |V|, Cp, φ, ψ on a grid over the view, and Cp along the surfaces. Written as 1.x writes
// them: UTF-8 with a BOM (Excel shows Γ, μ), numbers as Python's repr(round(x, 10)), empty for not-a-number;
// separator ',' (decimal point) or ';' (decimal comma, Excel with Turkish settings) or a tab.
#pragma once

#include "physics/element.h"
#include "physics/stagnation.h"
#include "physics/surface.h"
#include "plot/view.h"

#include <QString>
#include <QStringList>

#include <optional>
#include <vector>

namespace flowy::exporting {

struct Table {
    QStringList header;
    std::vector<QStringList> rows;
};

struct DataSet {
    const char *key;
    const char *text;
};
const std::vector<DataSet> &dataSets();          // elements, stagnation, streamlines, field, surface (1.x DATASETS)

QString pyNumber(double v);                      // Python's repr(round(v, 10)); "" for nan / inf

Table elementTable(const physics::Scene &elements);
Table stagnationTable(const std::vector<physics::StagnationPoint> &points);
Table streamlineTable(const std::vector<std::vector<physics::cplx>> &lines, const plot::Rect &view);
// nx points across the view, the same spacing up; solid / singular points empty; vRef: Cp's reference (none: V∞)
Table fieldTable(const physics::Scene &elements, const plot::Rect &view, int nx, std::optional<double> vRef);
Table surfaceTable(const physics::Scene &elements, const std::vector<physics::Surface> &surfaces,
                   std::optional<double> vRef);

// false: the file cannot be written (error)
bool writeCsv(const QString &path, const Table &t, QChar separator, QString *error = nullptr);

struct DataInputs {
    physics::Scene elements;
    plot::Rect view;
    std::vector<physics::StagnationPoint> stagnation;
    std::vector<std::vector<physics::cplx>> streamlines;
    std::optional<double> vRef;
    int gridNx = 101;
    QChar separator = QLatin1Char(',');
    std::optional<std::vector<physics::Surface>> surfaces;   // as on the plot; none: worked out here
};
// the chosen tables: one → path; several → <stem>_<key>.csv. Returns the written paths; throws std::runtime_error.
QStringList exportData(const QString &path, const QStringList &tables, const DataInputs &in);

}  // namespace flowy::exporting
