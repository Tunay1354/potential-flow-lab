#include "export/cli_export.h"

#include "export/data_tables.h"
#include "model/scene_file.h"
#include "plot/plot_widget.h"
#include "plot/pulse_lines.h"
#include "theme/theme.h"

#include <QApplication>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QResizeEvent>
#include <QThread>

#include <cmath>
#include <stdexcept>

namespace flowy::exporting {

namespace {

void resizeTo(plot::PlotWidget &w, QSize size) {
    // (a hidden widget gets its resize event only when shown)
    const QSize old = w.size();
    w.resize(size);
    QResizeEvent e(size, old);
    QApplication::sendEvent(&w, &e);
}

void settle(plot::PlotWidget &w, bool surfaces) {
    // the stagnation points, dividing lines, bodies, the map's bands and the surfaces worked out (at most 2 min)
    QElapsedTimer clock;
    clock.start();
    while ((w.featuresPending() || w.bandsPending() || (surfaces && w.surfacesPending())) && clock.elapsed() < 120000) {
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
}

void showLayers(plot::PlotWidget &w, const std::map<QString, bool> &on) {
    auto is = [&on](const char *key) {
        const auto it = on.find(QLatin1String(key));
        return it != on.end() && it->second;
    };
    w.setStreamlinesShown(is("streamlines"));
    w.setAllDividingShown(is("dividing"));
    w.setStagnationShown(is("stagnation"));
    w.setEquipotentialsShown(is("equipotential"));
    w.setMap(is("speed") ? plot::MapKind::Speed : is("cp") ? plot::MapKind::Cp : plot::MapKind::None);
    w.setMarkersShown(is("markers"));
    w.setWallsShown(is("walls"));
    w.setBodiesShown(is("bodies"));
    w.setSurfaceShown(is("surface"));
    w.setGridShown(is("grid"));
}

// 1.x fit_plot_area: the plot area `width` px wide (or `height` high) in the view's aspect; both given: the view is
// widened to that shape
void fitPlotArea(plot::PlotWidget &w, const plot::Rect &v, std::optional<int> width, std::optional<int> height) {
    const double aspect = v.height() / v.width();
    if (!width && !height)
        width = CLI_PLOT_WIDTH;
    const int dataW = width ? *width : std::max(80, int(std::lround(*height / aspect)));
    const int dataH = (width && height) ? *height : std::max(80, int(std::lround(dataW * aspect)));
    resizeTo(w, {dataW + 80, dataH + 60});
    for (int i = 0; i < 4; ++i) {                // the axes take the rest
        w.setView(v);
        w.prepareFrame();
        const QRectF d = w.dataRect();
        const double dw = dataW - d.width(), dh = dataH - d.height();
        if (std::abs(dw) < 1 && std::abs(dh) < 1)
            break;
        resizeTo(w, {int(std::lround(w.width() + dw)), int(std::lround(w.height() + dh))});
    }
    w.setView(v);
    w.prepareFrame();
}

QString number(double v) { return QString::number(v, 'g', 3); }

}  // namespace

const std::vector<std::pair<const char *, bool>> &layerDefaults() {
    static const std::vector<std::pair<const char *, bool>> layers = {
        {"streamlines", true}, {"dividing", false}, {"stagnation", true}, {"equipotential", false},
        {"speed", false},      {"cp", false},       {"markers", true},    {"walls", true},
        {"bodies", false},     {"surface", false},  {"grid", true}};
    return layers;
}

std::map<QString, bool> parseLayers(const QString &text) {
    QStringList items;
    for (const QString &t : text.split(QLatin1Char(','), Qt::SkipEmptyParts))
        if (!t.trimmed().isEmpty())
            items << t.trimmed();
    QStringList keys;
    for (const auto &[key, on] : layerDefaults())
        keys << QLatin1String(key);
    int signedCount = 0;
    for (const QString &t : items) {
        QString bare = t;
        while (bare.startsWith(QLatin1Char('+')) || bare.startsWith(QLatin1Char('-')))
            bare.remove(0, 1);
        if (!keys.contains(bare))
            throw std::invalid_argument(QStringLiteral("unknown layer '%1' (layers: %2)").arg(bare, keys.join(QStringLiteral(", ")))
                                            .toStdString());
        signedCount += (t.startsWith(QLatin1Char('+')) || t.startsWith(QLatin1Char('-'))) ? 1 : 0;
    }
    if (signedCount && signedCount != items.size())
        throw std::invalid_argument("use either +/− changes or a plain list of layers, not both");
    std::map<QString, bool> out;
    for (const auto &[key, on] : layerDefaults())
        out[QLatin1String(key)] = (!items.isEmpty() && !signedCount) ? items.contains(QLatin1String(key)) : on;
    for (const QString &t : items)
        if (signedCount)
            out[t.mid(1)] = t.startsWith(QLatin1Char('+'));
    return out;
}

QStringList parseTables(const QString &text) {
    QStringList keys;
    for (const DataSet &d : dataSets())
        keys << QLatin1String(d.key);
    if (text.trimmed().compare(QLatin1String("all"), Qt::CaseInsensitive) == 0)
        return keys;
    QStringList items;
    for (const QString &t : text.split(QLatin1Char(','), Qt::SkipEmptyParts)) {
        const QString k = t.trimmed();
        if (k.isEmpty())
            continue;
        if (!keys.contains(k))
            throw std::invalid_argument(
                QStringLiteral("unknown table '%1' (tables: %2)").arg(k, keys.join(QStringLiteral(", "))).toStdString());
        items << k;
    }
    return items;
}

int runCliExport(const CliExport &a, const std::function<void(const QString &)> &log) {
    try {
        QString fmt;
        if (!a.figure.isEmpty()) {
            fmt = QFileInfo(a.figure).suffix().toLower();
            if (fmt != QLatin1String("png") && fmt != QLatin1String("svg") && fmt != QLatin1String("pdf"))
                throw std::invalid_argument("--figure: the file must end in .png, .svg, .pdf");
            if (!(a.scale >= 1.0 && a.scale <= 4.0))
                throw std::invalid_argument("--scale must be between 1 and 4");
        }
        const QStringList tables = a.data.isEmpty() ? QStringList() : parseTables(a.tables);
        const std::map<QString, bool> layers = parseLayers(a.layers);
        if (a.view && ((*a.view)[1] <= (*a.view)[0] || (*a.view)[3] <= (*a.view)[2]))
            throw std::invalid_argument("--view: X0 < X1 and Y0 < Y1");
        model::SceneDocument doc;
        try {
            doc = model::loadScene(std::filesystem::path(a.scene.toStdU16String()));
        } catch (const std::exception &e) {
            throw std::invalid_argument(e.what());
        }
        for (const std::string &w : doc.warnings)
            log(QStringLiteral("  note: ") + QString::fromStdString(w));

        plot::PlotWidget w;
        w.setAttribute(Qt::WA_DontShowOnScreen, true);
        w.applyTheme(a.dark ? Theme::dark() : Theme::light());
        plot::StreamSettings st;
        st.arrows = true;                        // (the window's default; the scene may say otherwise)
        std::optional<double> cpRef = a.vref;
        for (const auto &[key, v] : doc.settings) {
            if (v.isBool && key == "show_arrows")
                st.arrows = v.b;
            else if (!v.isBool && key == "density")
                st.density = v.x;
            else if (!v.isBool && key == "line_width")
                st.lineWidth = v.x;
            else if (!v.isBool && key == "arrow_density")
                st.arrowDensity = v.x;
            else if (!v.isBool && key == "cp_reference" && v.x > 0 && !a.vref)
                cpRef = v.x;
        }
        w.setStreamSettings(st);
        w.setCpReference(cpRef);
        showLayers(w, layers);
        w.setElements(doc.elements);
        plot::Rect view;
        if (a.view)
            view = {(*a.view)[0], (*a.view)[1], (*a.view)[2], (*a.view)[3]};
        else if (doc.view)
            view = {doc.view->x0, doc.view->x1, doc.view->y0, doc.view->y1};
        else {
            resizeTo(w, {CLI_PLOT_WIDTH + 80, 600});
            w.fitView();
            view = w.view();
        }
        fitPlotArea(w, view, a.width, a.height);
        const bool surfaces = layers.at(QStringLiteral("surface")) || tables.contains(QStringLiteral("surface"));
        if (surfaces && !layers.at(QStringLiteral("surface")))
            w.setSurfacesWanted(true);           // (the table: the surfaces as the plot would show them)
        settle(w, surfaces);
        const plot::Rect v = w.view();
        int enabled = 0;
        for (const physics::Element &e : doc.elements)
            enabled += e.enabled ? 1 : 0;
        log(QStringLiteral("%1: %2 elements, view x[%3, %4] y[%5, %6], %7 stagnation points")
                .arg(QFileInfo(a.scene).fileName()).arg(enabled)
                .arg(number(v.x0), number(v.x1), number(v.y0), number(v.y1))
                .arg(w.features().points.size()));
        if (!a.figure.isEmpty()) {
            FigureOptions o;
            o.format = fmt;
            o.scale = a.scale;
            o.background = a.background;
            QString error;
            if (!renderFigure(w, a.figure, o, &error))
                throw std::runtime_error(error.toStdString());
            log(QStringLiteral("  figure  ") + a.figure);
        }
        if (!a.data.isEmpty()) {
            DataInputs in;
            in.elements = doc.elements;
            in.view = v;
            in.stagnation = w.features().points;
            in.vRef = w.cpReference();
            in.gridNx = a.grid;
            in.separator = a.separator;
            if (surfaces && w.surfacesReady())
                in.surfaces = w.surfaces();
            if (tables.contains(QStringLiteral("streamlines")))
                in.streamlines = plot::drawnStreamlines(doc.elements, v, std::max(1, int(w.dataRect().width())),
                                                        w.shownStreamSettings());
            for (const QString &path : exportData(a.data, tables, in))
                log(QStringLiteral("  data    ") + path);
        }
    } catch (const std::exception &e) {
        log(QStringLiteral("error: ") + QString::fromUtf8(e.what()));
        return 2;
    }
    return 0;
}

}  // namespace flowy::exporting
