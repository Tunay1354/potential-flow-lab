// report.h — the verification report: every check of the program in one place (V2-12; port of 1.x app/cli/report.py).
// `Flowy --verify [DIR]` and Help → Write the verification report… use it.
//
//   1  Analytic formulas            physics/verification: the velocity formulas against the closed-form solutions of
//                                   the course (exact to round-off)
//   2  The verification scenes      the assignment's scenes (presets/1 Verification cases): what the program draws and
//                                   computes for each (verify/program_checks), the scene saved and opened again (the
//                                   same elements, the same streamlines), and its figure
//   3  Accuracy                     the numerical methods on their own (ψ along the drawn lines, the stagnation point
//                                   search, body shapes, lift from the pressure integral)
//
// Every check carries `how`: the theory, what the program computes and why the tolerance is what it is. Written to the
// output folder: verification.html (for a browser: the figures inside the page, under every check its explanation,
// folded), verification.md (Markdown, the same tables), verification.csv (one row per check) and figures/*.png.
//
// The checks are pure computation (checkJobs: any thread); the figures need the GUI thread (sceneFigure).
#pragma once

#include "model/scene_file.h"
#include "physics/verification.h"

#include <QImage>
#include <QString>

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace flowy::verify {

inline constexpr const char *ANALYTIC = "Analytic formulas";
inline constexpr const char *ASSIGNMENT_DIR = "1 Verification cases (assignment)";

struct SceneCase {
    std::string name;            // file name (01_uniform_alpha_0.pflow)
    std::string title;
    model::SceneDocument doc;
    std::string stem() const;
};

struct Report {
    std::vector<physics::Check> checks;
    std::vector<SceneCase> scenes;
    std::map<std::string, QString> figures;      // scene title → figure path
    double seconds = 0.0;
    bool ok() const;
    std::vector<physics::Check> section(const std::string &name) const;
};

std::vector<SceneCase> assignmentScenes();      // presets/1 Verification cases (assignment)/*.pflow, in order
// the scene written to a file and read back: the same elements with the same parameters, the same title, view and
// settings, and the same drawing of the streamlines
std::vector<physics::Check> roundtripChecks(const std::string &title, const model::SceneDocument &doc);

using Job = std::pair<std::string, std::function<std::vector<physics::Check>()>>;
std::vector<Job> checkJobs(const std::vector<SceneCase> &scenes);   // (label, the checks): any thread

// the figure of a scene (GUI thread): the plot 900 px wide at 2× with its layers, bodies filled
QImage sceneFigure(const SceneCase &scene);

using Log = std::function<void(const std::string &)>;
// every check (and with figuresDir, the figure of each verification scene written there)
Report collect(const QString &figuresDir, const Log &log);

std::string num(double v);                      // 1.x report.num
// the report's three sections (ANALYTIC, the scenes, accuracy), their titles and texts, and a check's "how" as HTML
// (theory, program, tolerance, the result): the report and Help → Run verification… show the same words
const std::vector<std::string> &sections();
std::string sectionTitle(const std::string &section);
std::string sectionText(const std::string &section);
std::string howHtml(const physics::Check &c);
std::string summary(const Report &rep);         // "108 of 108 checks OK"
std::string htmlReport(const Report &rep);
std::string markdown(const Report &rep, const QString &outDir);
std::string csv(const std::vector<physics::Check> &checks);
// verification.html / .md / .csv into outDir (the figures are already there): their paths
std::vector<QString> write(const Report &rep, const QString &outDir);
// the whole report into outDir: exit code 0 if every check holds, 1 otherwise
int run(const QString &outDir, bool figures, const Log &log);

}  // namespace flowy::verify
