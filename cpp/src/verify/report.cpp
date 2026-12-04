#include "verify/report.h"

#include "app_info.h"
#include "dev/compare_1x.h"
#include "plot/plot_widget.h"
#include "plot/stream_field.h"
#include "system_info.h"
#include "theme/theme.h"
#include "verify/program_checks.h"

#include <QApplication>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QPainter>
#include <QResizeEvent>
#include <QSysInfo>
#include <QThread>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <limits>

namespace flowy::verify {

using physics::Check;

namespace {

constexpr int FIGURE_WIDTH = 900;                // the plot area of a figure (logical px; 1.x headless PLOT_WIDTH) …
constexpr double FIGURE_SCALE = 2.0;             // … at 2× in the PNG
constexpr double FIGURE_MARGIN = 12.0;           // logical px round the plot
const plot::Rect DEFAULT_VIEW{-4.0, 4.0, -3.0, 3.0};

const std::vector<std::string> &sections() {
    static const std::vector<std::string> s{ANALYTIC, SCENES, ACCURACY};
    return s;
}

std::string sectionTitle(const std::string &s) {
    if (s == SCENES)
        return "The verification scenes of the assignment";
    return s;                                    // "Analytic formulas", "Accuracy of the numerical methods"
}

std::string fmt(const char *f, double x) {
    char buf[64];
    std::snprintf(buf, sizeof buf, f, x);
    return buf;
}

std::string sectionText(const std::string &s) {
    if (s == ANALYTIC)
        return "The velocity formulas of the program against the closed-form solutions of the course, at sample points: "
               "velocity components, flux and circulation around circles, the cylinder (velocity, Cp, forces), walls "
               "and the method of images, sector flows. These are exact up to round-off: tolerance " +
               fmt("%g", physics::VERIFY_TOLERANCE) + ".";
    if (s == SCENES)
        return "Each scene as the program opens it (Presets → 1 Verification cases). The checks compare what the "
               "program draws and finds — the streamlines as drawn (every pixel evaluates the stream function; nothing "
               "is traced), the stagnation points from the search (Newton), the body surface as traced, Cp on it and "
               "the force from the pressure integral — with the theory. Saved → reopened: the scene written to a "
               ".pflow file and opened again gives the same elements and the same streamlines (assignment, "
               "verification case 5).";
    return "Scenes with a known answer beyond the assignment's: ψ along the drawn streamlines (constant on a streamline; "
           "the error in units of the ψ step between two drawn lines), stagnation points from the search (also double "
           "and triple roots), body shapes from the traced surfaces, and the lift from the surface pressure for several "
           "Γ (Kutta–Joukowski).";
}

const char *ROUNDTRIP_ELEMENTS =
    "Theory: saving and opening must give the same scene (assignment, verification case 5).\n"
    "Program: the scene is written in the program's file format (model/scene_file: dumps — JSON with every parameter "
    "in full precision) and read back (loads); every parameter of every element is compared.";
const char *ROUNDTRIP_SETTINGS =
    "Program: the same save → open; the scene title, the view and the plot settings are compared.";
const char *ROUNDTRIP_LINES =
    "Program: the streamlines of the original and of the reopened scene, set up for the saved view as the plot sets "
    "them up for the graphics card (plot/stream_field: prepareStream — every number the shader reads: the elements, "
    "the series, the tiles, ψ_ref and the level tables); every number is compared (they must be the same to the last "
    "bit: then every pixel is the same).";

std::string html(const std::string &s) {         // html.escape (quote=True)
    std::string out;
    for (char c : s) {
        switch (c) {
        case '&': out += "&amp;"; break;
        case '<': out += "&lt;"; break;
        case '>': out += "&gt;"; break;
        case '"': out += "&quot;"; break;
        case '\'': out += "&#x27;"; break;
        default: out += c;
        }
    }
    return out;
}

std::string pyRepr(double v) {                   // Python's repr of a float (shortest round trip)
    if (std::isnan(v))
        return "nan";
    if (std::isinf(v))
        return v > 0 ? "inf" : "-inf";
    char buf[64];
    const auto r = std::to_chars(buf, buf + sizeof buf, v);
    std::string s(buf, r.ptr);
    if (s.find_first_of(".e") == std::string::npos)
        s += ".0";
    return s;
}

std::vector<std::pair<std::string, std::string>> howParts(const std::string &how) {
    std::vector<std::pair<std::string, std::string>> out;
    size_t start = 0;
    while (start <= how.size()) {
        size_t end = how.find('\n', start);
        if (end == std::string::npos)
            end = how.size();
        std::string line = how.substr(start, end - start);
        start = end + 1;
        const auto b = line.find_first_not_of(" \t"), e = line.find_last_not_of(" \t");
        if (b == std::string::npos)
            continue;
        line = line.substr(b, e - b + 1);
        const size_t sep = line.find(": ");
        const std::string head = sep == std::string::npos ? "" : line.substr(0, sep);
        if (head == "Theory" || head == "Program" || head == "Tolerance")
            out.emplace_back(head, line.substr(sep + 2));
        else
            out.emplace_back("", line);
    }
    return out;
}

std::string howHtml(const Check &c) {
    std::string out;
    for (const auto &[k, t] : howParts(c.how))
        out += (k.empty() ? "<p>" + html(t) + "</p>" : "<p><b>" + html(k) + ":</b> " + html(t) + "</p>") + "\n";
    out += "<p><b>Result:</b> analytic " + html(num(c.analytic)) + ", program " + html(num(c.numerical)) +
           " → error |program − analytic| = " + fmt("%.3g", c.error()) + (c.ok() ? " &lt;" : " ≥") + " tolerance " +
           fmt("%g", c.tolerance) + " → <b>" + (c.ok() ? "OK" : "FAIL") + "</b></p>";
    return out;
}

std::string versions() {
    return std::string(app_info::APP_NAME) + " " + app_info::APP_VERSION + " · " +
           QDateTime::currentDateTime().toString(QStringLiteral("yyyy-MM-dd HH:mm")).toStdString() + " · Qt " +
           qtVersions().toStdString() + ", " + compilerName().toStdString() + " " + buildType().toStdString() + " · " +
           QSysInfo::prettyProductName().toStdString();
}

std::string md(const std::string &text) {
    std::string out;
    for (char c : text)
        out += c == '|' ? std::string("\\|") : std::string(1, c);
    return out;
}

std::vector<std::string> mdTable(const std::vector<Check> &checks, bool withCase) {
    std::vector<std::string> head;
    if (withCase)
        head.push_back("Case");
    for (const char *h : {"Quantity", "Analytic", "Program", "Error", "Tolerance", ""})
        head.emplace_back(h);
    std::string top = "|", rule = "|";
    for (size_t i = 0; i < head.size(); ++i) {
        top += " " + head[i] + " |";
        rule += std::string(i ? "|" : "") + "---";
    }
    std::vector<std::string> out{top, rule + "|"};
    for (const Check &c : checks) {
        std::string row = "| ";
        if (withCase)
            row += md(c.caseName) + " | ";
        row += md(c.quantity) + " | " + num(c.analytic) + " | " + num(c.numerical) + " | " + fmt("%.1e", c.error()) +
               " | " + fmt("%g", c.tolerance) + " | " + (c.ok() ? "OK" : "**FAIL**") + " |";
        out.push_back(row);
    }
    return out;
}

const char *CSS = R"(
body{font-family:"Segoe UI",system-ui,sans-serif;max-width:1100px;margin:24px auto;padding:0 16px;color:#222;
background:#fbfaf6;line-height:1.45}
h1{font-size:1.6em;margin-bottom:.2em} h2{margin-top:1.8em;border-bottom:2px solid #c9c2ad;padding-bottom:.2em}
h3{margin-top:1.4em} .meta{color:#666;font-size:.9em} .muted{color:#555}
.result{font-size:1.15em;padding:.5em .8em;border-radius:6px;display:inline-block}
.pass{background:#e2f0dc;color:#1f5e1a} .fail{background:#f6dcd8;color:#8a1c12}
table{border-collapse:collapse;width:100%;font-size:.92em;margin:.6em 0}
th,td{border-bottom:1px solid #ddd6c4;padding:5px 8px;text-align:left;vertical-align:top}
th{background:#efeadb} td.n{font-family:Consolas,monospace;white-space:nowrap}
td.ok{color:#1f6e1a;font-weight:600} td.bad{color:#a01c10;font-weight:700}
summary{cursor:pointer} summary::marker{color:#9a8f73}
details .how{background:#fff;border-left:3px solid #c9c2ad;margin:.4em 0 .3em;padding:.2em .8em;font-size:.95em}
details .how p{margin:.35em 0}
img{max-width:min(100%,760px);border:1px solid #ddd6c4}
)";

std::vector<std::string> htmlTable(const std::vector<Check> &checks, bool withCase) {
    std::string head = "<table><tr>";
    if (withCase)
        head += "<th>Case</th>";
    head += "<th>Quantity <span class='muted'>(click: how it is computed)</span></th><th>Analytic</th><th>Program</th>"
            "<th>Error</th><th>Tolerance</th><th></th></tr>";
    std::vector<std::string> out{head};
    for (const Check &c : checks)
        out.push_back("<tr>" + (withCase ? "<td>" + html(c.caseName) + "</td>" : std::string()) +
                      "<td><details><summary>" + html(c.quantity) + "</summary><div class='how'>" + howHtml(c) +
                      "</div></details></td><td class='n'>" + num(c.analytic) + "</td><td class='n'>" +
                      num(c.numerical) + "</td><td class='n'>" + fmt("%.1e", c.error()) + "</td><td class='n'>" +
                      fmt("%g", c.tolerance) + "</td><td class='" + (c.ok() ? "ok" : "bad") + "'>" +
                      (c.ok() ? "OK" : "FAIL") + "</td></tr>");
    out.emplace_back("</table>");
    return out;
}

std::string inlinePng(const QString &path) {      // the figure inside the page (data: URL)
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly))
        return {};
    return "data:image/png;base64," + f.readAll().toBase64().toStdString();
}

std::string joinLines(const std::vector<std::string> &lines) {
    std::string out;
    for (size_t i = 0; i < lines.size(); ++i)
        out += (i ? "\n" : "") + lines[i];
    return out;
}

bool writeText(const QString &path, const std::string &text, bool bom = false) {
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    if (bom)
        f.write("\xEF\xBB\xBF");                  // (Excel reads the BOM as UTF-8)
    f.write(text.data(), qint64(text.size()));
    return true;
}

// the largest difference between two frames' numbers (∞: not the same shape)
double frameDifference(const plot::StreamFrame &a, const plot::StreamFrame &b, size_t &count) {
    double worst = 0.0;
    count = 0;
    auto cmp = [&](const auto &x, const auto &y) {
        if (x.size() != y.size()) {
            worst = std::numeric_limits<double>::infinity();
            return;
        }
        count += x.size();
        for (size_t i = 0; i < x.size(); ++i) {
            const double dx = double(x[i]), dy = double(y[i]);
            if (std::isnan(dx) && std::isnan(dy))
                continue;
            if (dx != dy)                         // (inf == inf: no difference)
                worst = std::max(worst, std::isfinite(dx - dy) ? std::abs(dx - dy) : std::numeric_limits<double>::infinity());
        }
    };
    cmp(a.elements, b.elements);
    cmp(a.tiles, b.tiles);
    cmp(a.tables, b.tables);
    cmp(a.refHi, b.refHi);
    cmp(a.refLo, b.refLo);
    const std::vector<double> sa{double(a.draw), double(a.count), double(a.records), a.halfW, a.halfH, a.tileW, a.tileH,
                                 a.q, a.base, a.upp, a.sminPx, a.slowFloor, a.lineWidthPx, double(a.masked), double(a.kN),
                                 a.jumpUnit, double(a.jumpsWhole), a.norm, a.quantum, a.cx, a.cy};
    const std::vector<double> sb{double(b.draw), double(b.count), double(b.records), b.halfW, b.halfH, b.tileW, b.tileH,
                                 b.q, b.base, b.upp, b.sminPx, b.slowFloor, b.lineWidthPx, double(b.masked), double(b.kN),
                                 b.jumpUnit, double(b.jumpsWhole), b.norm, b.quantum, b.cx, b.cy};
    cmp(sa, sb);
    return worst;
}

plot::Rect viewOf(const model::SceneDocument &doc) {
    if (!doc.view)
        return DEFAULT_VIEW;
    return {doc.view->x0, doc.view->x1, doc.view->y0, doc.view->y1};
}

}  // namespace

std::string SceneCase::stem() const {
    const size_t dot = name.rfind('.');
    return dot == std::string::npos ? name : name.substr(0, dot);
}

bool Report::ok() const {
    return std::all_of(checks.begin(), checks.end(), [](const Check &c) { return c.ok(); });
}

std::vector<Check> Report::section(const std::string &name) const {
    std::vector<Check> out;
    for (const Check &c : checks)
        if (c.section == name)
            out.push_back(c);
    return out;
}

std::vector<SceneCase> assignmentScenes() {
    const QDir dir(QString::fromUtf8(dev::repoDir().c_str()) + QStringLiteral("/presets/") +
                   QString::fromUtf8(ASSIGNMENT_DIR));
    std::vector<SceneCase> out;
    for (const QFileInfo &fi : dir.entryInfoList({QStringLiteral("*.pflow")}, QDir::Files, QDir::Name)) {
        SceneCase sc;
        sc.name = fi.fileName().toStdString();
        sc.doc = model::loadScene(std::filesystem::path(fi.absoluteFilePath().toStdWString()));
        sc.title = sc.doc.title.empty() ? sc.stem() : sc.doc.title;
        out.push_back(std::move(sc));
    }
    return out;
}

std::vector<Check> roundtripChecks(const std::string &title, const model::SceneDocument &doc) {
    const model::SceneDocument back = model::loads(model::dumps(doc), "the saved scene");
    std::vector<Check> rows;
    auto add = [&](const std::string &q, double numerical, double tol, const char *how) {
        Check k;
        k.section = SCENES;
        k.caseName = title;
        k.quantity = q;
        k.analytic = 0.0;
        k.numerical = numerical;
        k.tolerance = tol;
        k.how = how;
        rows.push_back(std::move(k));
    };
    const size_t na = doc.elements.size(), nb = back.elements.size();
    double differing = double(na > nb ? na - nb : nb - na);
    for (size_t i = 0; i < std::min(na, nb); ++i)
        differing += doc.elements[i] == back.elements[i] ? 0 : 1;
    add("saved → reopened: elements that differ (of " + std::to_string(na) + ", every parameter compared)", differing,
        0.5, ROUNDTRIP_ELEMENTS);
    const int same = int(back.title == doc.title) + int(back.view == doc.view) + int(back.settings == doc.settings);
    add("saved → reopened: title, view, plot settings that differ (of 3)", double(3 - same), 0.5, ROUNDTRIP_SETTINGS);
    const plot::Rect v = viewOf(doc);
    plot::View view;
    view.setPixelSize(LINES_PX, std::max(2.0, std::round(LINES_PX * v.height() / v.width())));
    view.setTarget(v);
    const plot::StreamFrame a = plot::prepareStream(doc.elements, view, {}), b = plot::prepareStream(back.elements, view, {});
    size_t count = 0;
    const double diff = frameDifference(a, b, count);
    add("saved → reopened: the drawing of the streamlines (its " + std::to_string(count) +
            " numbers), largest difference between them",
        diff, 1e-12, ROUNDTRIP_LINES);
    return rows;
}

std::vector<Job> checkJobs(const std::vector<SceneCase> &scenes) {
    std::vector<Job> jobs{{ANALYTIC, [] { return physics::verificationChecks(); }}};
    for (const SceneCase &sc : scenes)
        jobs.emplace_back(sc.name, [sc] {
            std::vector<Check> rows = sceneChecks(sc.title, sc.doc.elements, viewOf(sc.doc));
            for (Check &c : roundtripChecks(sc.title, sc.doc))
                rows.push_back(std::move(c));
            return rows;
        });
    jobs.emplace_back(ACCURACY, [] { return accuracyChecks(); });
    return jobs;
}

QImage sceneFigure(const SceneCase &scene) {
    plot::PlotWidget w;
    w.setAttribute(Qt::WA_DontShowOnScreen, true);
    w.applyTheme(Theme::light());
    plot::StreamSettings st;
    st.arrows = true;                            // (1.x's default layers + the bodies filled)
    for (const auto &[key, v] : scene.doc.settings) {
        if (v.isBool && key == "show_arrows")
            st.arrows = v.b;
        else if (!v.isBool && key == "density")
            st.density = v.x;
        else if (!v.isBool && key == "line_width")
            st.lineWidth = v.x;
        else if (!v.isBool && key == "arrow_density")
            st.arrowDensity = v.x;
    }
    w.setStreamSettings(st);
    w.setStagnationShown(true);
    w.setBodiesShown(true);
    w.setElements(scene.doc.elements);
    const plot::Rect v = viewOf(scene.doc);
    const double aspect = v.height() / v.width();
    const int dataW = FIGURE_WIDTH, dataH = std::max(80, int(std::lround(FIGURE_WIDTH * aspect)));
    auto resizeTo = [&w](QSize size) {           // (a hidden widget gets its resize event only when shown)
        const QSize old = w.size();
        w.resize(size);
        QResizeEvent e(size, old);
        QApplication::sendEvent(&w, &e);
    };
    resizeTo({dataW + 80, dataH + 60});
    for (int i = 0; i < 4; ++i) {                // the axes take the rest (1.x headless.fit_plot_area)
        w.setView(v);
        w.prepareFrame();
        const QRectF d = w.dataRect();
        const double dw = dataW - d.width(), dh = dataH - d.height();
        if (std::abs(dw) < 1 && std::abs(dh) < 1)
            break;
        resizeTo({int(std::lround(w.width() + dw)), int(std::lround(w.height() + dh))});
    }
    w.setView(v);
    QElapsedTimer clock;
    clock.start();
    while (w.featuresPending() && clock.elapsed() < 60000) {   // the stagnation points, dividing lines, bodies
        QApplication::processEvents(QEventLoop::AllEvents, 20);
        QThread::msleep(5);
    }
    const QImage plot = w.renderImage(FIGURE_SCALE);
    // a margin round it (the top axis number would touch the edge)
    const int m = int(std::lround(FIGURE_MARGIN * FIGURE_SCALE));
    QImage out(plot.width() + 2 * m, plot.height() + 2 * m, QImage::Format_ARGB32_Premultiplied);
    out.setDevicePixelRatio(FIGURE_SCALE);
    out.fill(Theme::light().color("plot_bg"));
    {
        QPainter p(&out);
        p.drawImage(QPointF(FIGURE_MARGIN, FIGURE_MARGIN), plot);
    }
    return out;
}

Report collect(const QString &figuresDir, const Log &log) {
    QElapsedTimer all;
    all.start();
    Report rep;
    rep.scenes = assignmentScenes();
    for (const Job &job : checkJobs(rep.scenes)) {
        QElapsedTimer t;
        t.start();
        std::vector<Check> rows = job.second();
        char line[160];
        std::snprintf(line, sizeof line, "  %-34s %3d checks   %5.1f s", job.first.c_str(), int(rows.size()),
                      double(t.elapsed()) / 1000.0);
        log(line);
        for (Check &c : rows)
            rep.checks.push_back(std::move(c));
    }
    if (!figuresDir.isEmpty()) {
        QElapsedTimer t;
        t.start();
        QDir().mkpath(figuresDir);
        for (const SceneCase &sc : rep.scenes) {
            const QString path = figuresDir + QLatin1Char('/') + QString::fromStdString(sc.stem()) + QStringLiteral(".png");
            if (sceneFigure(sc).save(path))
                rep.figures[sc.title] = path;
        }
        char line[160];
        std::snprintf(line, sizeof line, "  %-34s %3d          %5.1f s", "figures", int(rep.figures.size()),
                      double(t.elapsed()) / 1000.0);
        log(line);
    }
    rep.seconds = double(all.elapsed()) / 1000.0;
    return rep;
}

std::string num(double v) {
    if (!std::isfinite(v))
        return std::isnan(v) ? "nan" : (v > 0 ? "inf" : "-inf");
    if (v == 0.0)
        return "0";
    return std::abs(v) >= 1e-4 && std::abs(v) < 1e6 ? fmt("%.10g", v) : fmt("%.6e", v);
}

std::string summary(const Report &rep) {
    const int n = int(rep.checks.size());
    const int ok = int(std::count_if(rep.checks.begin(), rep.checks.end(), [](const Check &c) { return c.ok(); }));
    return std::to_string(ok) + " of " + std::to_string(n) + " checks OK" +
           (ok == n ? "" : " — " + std::to_string(n - ok) + " FAILED");
}

std::string csv(const std::vector<Check> &checks) {
    auto field = [](const std::string &s) {      // Python's csv: quoted when needed
        if (s.find_first_of(",\"\r\n") == std::string::npos)
            return s;
        std::string q = "\"";
        for (char c : s)
            q += c == '"' ? std::string("\"\"") : std::string(1, c);
        return q + "\"";
    };
    std::string out = "section,case,quantity,analytic,numerical,error,tolerance,ok,how\r\n";
    for (const Check &c : checks) {
        std::string how = c.how;
        std::replace(how.begin(), how.end(), '\n', ' ');
        out += field(c.section) + "," + field(c.caseName) + "," + field(c.quantity) + "," + pyRepr(c.analytic) + "," +
               pyRepr(c.numerical) + "," + fmt("%.3e", c.error()) + "," + fmt("%g", c.tolerance) + "," +
               (c.ok() ? "OK" : "FAIL") + "," + field(how) + "\r\n";
    }
    return out;
}

std::string markdown(const Report &rep, const QString &outDir) {
    std::vector<std::string> lines{std::string("# ") + app_info::APP_NAME + " — verification report", "", versions(), "",
                                   "**Result: " + summary(rep) + ".**", "",
                                   "Error = |program − analytic|; a row is OK when the error is below its tolerance. "
                                   "How each check is computed (theory, program, tolerance) is in verification.html and "
                                   "in the last column of verification.csv.",
                                   ""};
    int k = 0;
    for (const std::string &sec : sections()) {
        ++k;
        lines.insert(lines.end(), {"## " + std::to_string(k) + ". " + sectionTitle(sec), "", sectionText(sec), ""});
        const std::vector<Check> rows = rep.section(sec);
        if (sec == SCENES) {
            int j = 0;
            for (const SceneCase &sc : rep.scenes) {
                ++j;
                lines.insert(lines.end(), {"### " + std::to_string(k) + "." + std::to_string(j) + " " + sc.title, "",
                                           "Scene file: `" + sc.name + "`", ""});
                if (const auto it = rep.figures.find(sc.title); it != rep.figures.end())
                    lines.insert(lines.end(),
                                 {"![" + md(sc.title) + "](" + QDir(outDir).relativeFilePath(it->second).toStdString() + ")", ""});
                std::vector<Check> mine;
                for (const Check &c : rows)
                    if (c.caseName == sc.title)
                        mine.push_back(c);
                for (std::string &l : mdTable(mine, false))
                    lines.push_back(std::move(l));
                lines.emplace_back("");
            }
        } else {
            for (std::string &l : mdTable(rows, true))
                lines.push_back(std::move(l));
            lines.emplace_back("");
        }
    }
    return joinLines(lines);
}

std::string htmlReport(const Report &rep) {
    std::vector<std::string> lines{
        "<!doctype html><html lang='en'><head><meta charset='utf-8'>",
        "<meta name='viewport' content='width=device-width, initial-scale=1'>",
        "<title>Verification report</title>",
        std::string("<style>") + CSS + "</style></head><body>",
        std::string("<h1>") + app_info::APP_NAME + " — verification report</h1>",
        "<p class='meta'>" + html(versions()) + "</p>",
        std::string("<p class='result ") + (rep.ok() ? "pass" : "fail") + "'>" + html(summary(rep)) + "</p>",
        "<p class='muted'>Error = |program − analytic|; a row is OK when the error is below its tolerance. Click a "
        "quantity to see how it is computed: the theory, what the program does, and why the tolerance is what it is.</p>"};
    int k = 0;
    for (const std::string &sec : sections()) {
        ++k;
        const std::vector<Check> rows = rep.section(sec);
        const int ok = int(std::count_if(rows.begin(), rows.end(), [](const Check &c) { return c.ok(); }));
        lines.push_back("<h2>" + std::to_string(k) + ". " + html(sectionTitle(sec)) + " <span class='muted'>(" +
                        std::to_string(ok) + " / " + std::to_string(rows.size()) + " OK)</span></h2>");
        lines.push_back("<p>" + html(sectionText(sec)) + "</p>");
        if (sec == SCENES) {
            int j = 0;
            for (const SceneCase &sc : rep.scenes) {
                ++j;
                lines.push_back("<h3>" + std::to_string(k) + "." + std::to_string(j) + " " + html(sc.title) + "</h3>");
                lines.push_back("<p class='muted'>Scene file: <code>" + html(sc.name) + "</code></p>");
                if (const auto it = rep.figures.find(sc.title); it != rep.figures.end())
                    lines.push_back("<p><img src='" + inlinePng(it->second) + "' alt='" + html(sc.title) +
                                    "' loading='lazy'></p>");
                std::vector<Check> mine;
                for (const Check &c : rows)
                    if (c.caseName == sc.title)
                        mine.push_back(c);
                for (std::string &l : htmlTable(mine, false))
                    lines.push_back(std::move(l));
            }
        } else {
            for (std::string &l : htmlTable(rows, true))
                lines.push_back(std::move(l));
        }
    }
    lines.emplace_back("</body></html>");
    return joinLines(lines);
}

std::vector<QString> write(const Report &rep, const QString &outDir) {
    QDir().mkpath(outDir);
    const QString base = outDir + QStringLiteral("/verification.");
    std::vector<QString> paths{base + QStringLiteral("html"), base + QStringLiteral("md"), base + QStringLiteral("csv")};
    writeText(paths[0], htmlReport(rep));
    writeText(paths[1], markdown(rep, outDir));
    writeText(paths[2], csv(rep.checks), true);
    return paths;
}

int run(const QString &outDir, bool figures, const Log &log) {
    log("Verification → " + QDir(outDir).absolutePath().toStdString());
    const Report rep = collect(figures ? outDir + QStringLiteral("/figures") : QString(), log);
    const std::vector<QString> paths = write(rep, outDir);
    for (const Check &c : rep.checks)
        if (!c.ok())
            log("  FAIL  " + c.caseName + ": " + c.quantity + "  (error " + fmt("%.2e", c.error()) + " ≥ " +
                fmt("%g", c.tolerance) + ")");
    log(summary(rep) + "  (" + fmt("%.1f", rep.seconds) + " s)");
    for (const QString &p : paths)
        log("  " + p.toStdString());
    if (!rep.figures.empty())
        log("  " + std::to_string(rep.figures.size()) + " figures in " + (outDir + QStringLiteral("/figures")).toStdString());
    return rep.ok() ? 0 : 1;
}

}  // namespace flowy::verify
