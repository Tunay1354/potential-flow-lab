#include "dev/compare_1x.h"

#include "model/json.h"
#include "model/scene_file.h"
#include "physics/validation.h"
#include "repo_dir.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>

namespace flowy::dev {

using namespace flowy::physics;
using json::Value;

namespace {

std::filesystem::path repoPath() {
    return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t *>(FLOWY_REPO_DIR)));
}

bool readJson(const char *name, Value &out, std::string &error) {
    const auto path = repoPath() / "cpp" / "tests" / "golden" / name;
    std::ifstream f(path, std::ios::binary);
    if (!f) {
        error = std::string("golden data not found: cpp/tests/golden/") + name;
        return false;
    }
    std::stringstream s;
    s << f.rdbuf();
    json::ParseError err;
    if (!json::parse(s.str(), out, err)) {
        error = std::string("golden data damaged: ") + name + " (" + err.msg + ")";
        return false;
    }
    return true;
}

const json::Array &arr(const Value &v, const char *key) {
    static const json::Array empty;
    const Value *x = v.find(key);
    return (x && x->kind == Value::Kind::Array) ? *x->array : empty;
}

cplx cplxOf(const Value &v) {
    return {(*v.array)[0].number, (*v.array)[1].number};
}

Element elementOf(const Value &v) {
    const TypeInfo *t = typeByKey(v.find("type")->text);
    Element e = Element::make(t->type);
    e.enabled = v.find("enabled")->b;
    for (const auto &p : t->params)
        e.set(p.key, v.find(p.key)->number);
    return e;
}

void fail(Comparison &c, const std::string &why) {
    ++c.failed;
    if (c.failures.size() < 8)
        c.failures.push_back(why);
}

std::string sci(double x) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.1e", x);
    return buf;
}

}  // namespace

std::string repoDir() {
    return FLOWY_REPO_DIR;
}

bool Report::ok() const {
    if (!error.empty() || parts.empty())
        return false;
    for (const auto &p : parts)
        if (!p.ok())
            return false;
    return true;
}

std::string Report::text() const {
    if (!error.empty())
        return error;
    std::string out;
    for (const auto &p : parts) {
        out += (p.ok() ? "OK    " : "FAIL  ") + p.what + ": " + std::to_string(p.checked - p.failed) + " / "
               + std::to_string(p.checked) + (p.note.empty() ? "" : "  (" + p.note + ")") + "\n";
        for (const auto &f : p.failures)
            out += "        " + f + "\n";
    }
    return out;
}

std::string Report::oneLine() const {
    if (!error.empty())
        return error;
    int checked = 0, failed = 0;
    for (const auto &p : parts) {
        checked += p.checked;
        failed += p.failed;
    }
    return failed == 0 ? std::to_string(checked) + " results compared: all match 1.x"
                       : std::to_string(failed) + " of " + std::to_string(checked) + " results DIFFER from 1.x";
}

Report compareWith1x() {
    Report r;
    Value phys, files;
    if (!readJson("v203_physics.json", phys, r.error) || !readJson("v203_files.json", files, r.error))
        return r;

    // ---- velocity / potential / fluid region / |V∞| / singular points / summaries
    Comparison fields;
    fields.what = "Velocity w and potential F at sample points (71 scenes)";
    Comparison extras;
    extras.what = "Fluid region, |V∞|, singular points, element summaries";
    double worst = 0.0;
    for (const Value &c : arr(phys, "fields")) {
        const std::string name = c.find("name")->text;
        Scene scene;
        for (const Value &e : arr(c, "elements"))
            scene.push_back(elementOf(e));
        const auto &pts = arr(c, "points");
        for (size_t k = 0; k < pts.size(); ++k) {
            const cplx z = cplxOf(pts[k]);
            const double tw = arr(c, "w_terms")[k].number + 1e-300, tf = arr(c, "F_terms")[k].number + 1e-300;
            const double dw = std::abs(complexVelocity(scene, z) - cplxOf(arr(c, "w")[k])) / tw;
            const double df = std::abs(complexPotential(scene, z) - cplxOf(arr(c, "F")[k])) / tf;
            worst = std::max({worst, dw, df});
            fields.checked += 2;
            if (dw > 1e-12)
                fail(fields, name + ": w at point " + std::to_string(k) + " differs by " + sci(dw));
            if (df > 1e-12)
                fail(fields, name + ": F at point " + std::to_string(k) + " differs by " + sci(df));
            ++extras.checked;
            if (inFluid(scene, z) != arr(c, "fluid")[k].b)
                fail(extras, name + ": fluid region at point " + std::to_string(k));
        }
        const Value *vref = c.find("v_ref");
        const auto mine = referenceSpeed(scene);
        ++extras.checked;
        if (mine.has_value() != (vref->kind != Value::Kind::Null)
            || (mine && std::abs(*mine - vref->number) > 1e-14 * (1 + vref->number)))
            fail(extras, name + ": |V∞|");
        const auto sing = singularPoints(scene);
        ++extras.checked;
        bool same = sing.size() == arr(c, "singular").size();
        for (size_t k = 0; same && k < sing.size(); ++k)
            same = sing[k] == cplxOf(arr(c, "singular")[k]);
        if (!same)
            fail(extras, name + ": singular points");
        const auto &sums = arr(c, "summaries");
        for (size_t k = 0; k < sums.size(); ++k) {
            ++extras.checked;
            if (summary(scene[k]) != sums[k].text)
                fail(extras, name + ": summary \"" + summary(scene[k]) + "\" vs \"" + sums[k].text + "\"");
        }
    }
    fields.note = "largest difference " + sci(worst) + " of the terms' size";
    r.parts.push_back(fields);
    r.parts.push_back(extras);

    // ---- scene check
    Comparison checks;
    checks.what = "Scene check messages (102 scenes)";
    for (const Value &c : arr(phys, "checks")) {
        const std::string name = c.find("name")->text;
        Scene scene;
        for (const Value &e : arr(c, "elements"))
            scene.push_back(elementOf(e));
        const auto got = checkScene(scene);
        const auto &want = arr(c, "issues");
        checks.checked += int(std::max(got.size(), want.size()));
        for (size_t k = 0; k < std::max(got.size(), want.size()); ++k) {
            if (k >= got.size() || k >= want.size()) {
                fail(checks, name + ": a message too many / missing");
                continue;
            }
            const Value *idx = want[k].find("index");
            const bool sameIndex = got[k].index.has_value() == (idx->kind != Value::Kind::Null)
                                   && (!got[k].index || *got[k].index == int(idx->number));
            if (!sameIndex || severityName(got[k].issue.severity) != want[k].find("severity")->text
                || got[k].issue.message != want[k].find("message")->text)
                fail(checks, name + ": \"" + got[k].issue.message + "\"");
        }
    }
    r.parts.push_back(checks);

    // ---- scene files
    const std::string savedWith = files.find("saved_with")->text;
    Comparison presets;
    presets.what = "Presets opened and written back byte for byte";
    for (const Value &c : arr(files, "presets")) {
        const std::string rel = c.find("path")->text;
        ++presets.checked;
        try {
            const auto doc = model::loadScene(repoPath() / std::filesystem::path(std::u8string(
                                                              reinterpret_cast<const char8_t *>(rel.c_str()))));
            if (model::dumps(doc, savedWith) != c.find("dumps")->text || !doc.warnings.empty())
                fail(presets, rel);
        } catch (const std::exception &e) {
            fail(presets, rel + ": " + e.what());
        }
    }
    r.parts.push_back(presets);
    Comparison bad;
    bad.what = "Damaged / unusual files: messages and warnings";
    for (const Value &c : arr(files, "cases")) {
        const std::string name = c.find("name")->text, text = c.find("text")->text;
        ++bad.checked;
        try {
            const auto doc = model::loads(text, name);
            if (c.find("error")) {
                fail(bad, name + ": opened, 1.x refuses it");
                continue;
            }
            bool same = doc.warnings.size() == arr(c, "warnings").size()
                        && model::dumps(doc, savedWith) == c.find("dumps")->text;
            for (size_t k = 0; same && k < doc.warnings.size(); ++k)
                same = doc.warnings[k] == arr(c, "warnings")[k].text;
            if (!same)
                fail(bad, name + ": warnings / text differ");
        } catch (const model::SceneFileError &e) {
            const Value *want = c.find("error");
            if (!want || want->text != e.what())
                fail(bad, name + ": \"" + e.what() + "\"");
        }
    }
    r.parts.push_back(bad);
    return r;
}

}  // namespace flowy::dev
