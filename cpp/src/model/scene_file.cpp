#include "model/scene_file.h"

#include "app_info.h"
#include "model/json.h"

#include <cctype>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <sstream>
#include <system_error>

namespace flowy::model {

using physics::Element;
using physics::TypeInfo;
using json::Value;

namespace {

const char *IGNORED_SETTINGS[] = {"anim_style"};      // older settings, not saved any more (no warning)

std::string g(double x) {                             // f"{x:g}"
    char buf[64];
    std::snprintf(buf, sizeof buf, "%g", x);
    return buf;
}

std::string q(const std::string &name) {              // “name”
    return "“" + name + "”";
}

std::string appName() {
    return app_info::APP_NAME;
}

}  // namespace

const std::vector<SettingSpec> &settingSpecs() {
    static const std::vector<SettingSpec> specs = {
        {"density", false, false},      {"arrow_density", false, false}, {"show_arrows", true, false},
        {"line_width", false, false},   {"field_quality", false, false}, {"cp_reference", false, false},
        {"particles", false, false},    {"anim_speed", false, false},    {"trail", false, true},
        {"pulse_speed", false, false},  {"pulse_length", false, true},   {"pulse_spacing", false, false},
    };
    return specs;
}

static const SettingSpec *settingSpec(const std::string &key) {
    for (const auto &s : settingSpecs())
        if (key == s.key)
            return &s;
    return nullptr;
}

// ------------------------------------------------------------------------------------------------ writing
static std::string number(double x) {
    if (!std::isfinite(x))
        throw SceneFileError("The scene contains a value that is not a finite number (infinity or NaN) and "
                             "cannot be saved.");
    return json::floatRepr(x);
}

static std::string elementLine(const Element &e) {
    const TypeInfo &t = e.info();
    std::string out = "{\"type\": " + json::quote(t.key) + ", \"enabled\": " + (e.enabled ? "true" : "false");
    for (size_t i = 0; i < t.params.size(); ++i) {
        out += ", " + json::quote(t.params[i].key) + ": ";
        if (!t.params[i].choices.empty()) {
            if (!std::isfinite(e.v[i]))
                number(e.v[i]);                         // throws
            out += std::to_string(static_cast<long long>(e.v[i]));
        } else {
            out += number(e.v[i]);
        }
    }
    return out + "}";
}

std::string dumps(const SceneDocument &doc, const std::string &savedWith) {
    const std::string saved = savedWith.empty()
                                  ? std::string(app_info::APP_NAME) + " " + app_info::APP_VERSION
                                  : savedWith;
    std::vector<std::string> parts;
    parts.push_back("  \"format\": " + json::quote(FORMAT));
    parts.push_back("  \"version\": " + std::to_string(VERSION));
    parts.push_back("  \"saved_with\": " + json::quote(saved));
    parts.push_back("  \"title\": " + json::quote(doc.title));
    if (doc.view) {
        const View &v = *doc.view;
        parts.push_back("  \"view\": {\"x\": [" + number(v.x0) + ", " + number(v.x1) + "], \"y\": [" + number(v.y0)
                        + ", " + number(v.y1) + "]}");
    }
    std::string settings;
    for (const auto &[key, val] : doc.settings) {
        const SettingSpec *spec = settingSpec(key);
        if (!spec)
            continue;
        settings += (settings.empty() ? "" : ", ") + json::quote(key) + ": ";
        if (spec->isBool)
            settings += (val.isBool ? val.b : val.x != 0.0) ? "true" : "false";
        else
            settings += number(val.isBool ? double(val.b) : val.x);
    }
    if (!settings.empty())
        parts.push_back("  \"settings\": {" + settings + "}");
    if (doc.elements.empty()) {
        parts.push_back("  \"elements\": []");
    } else {
        std::string rows;
        for (size_t k = 0; k < doc.elements.size(); ++k)
            rows += (k ? ",\n" : "") + std::string("    ") + elementLine(doc.elements[k]);
        parts.push_back("  \"elements\": [\n" + rows + "\n  ]");
    }
    std::string out = "{\n";
    for (size_t k = 0; k < parts.size(); ++k)
        out += parts[k] + (k + 1 < parts.size() ? ",\n" : "\n");
    return out + "}\n";
}

static std::string fileName(const std::filesystem::path &path) {
    const auto u8 = path.filename().u8string();
    return std::string(reinterpret_cast<const char *>(u8.c_str()), u8.size());
}

void saveScene(const std::filesystem::path &path, const SceneDocument &doc) {
    const std::string text = dumps(doc);                 // (throws before anything is written)
    std::filesystem::path tmp = path;
    tmp += ".tmp";
    std::error_code ec;
    {
        std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
        if (f)
            f.write(text.data(), std::streamsize(text.size()));
        if (!f) {
            const std::string why = std::generic_category().message(errno);
            f.close();
            std::filesystem::remove(tmp, ec);
            throw SceneFileError("Could not save " + q(fileName(path)) + ": " + why);
        }
    }
    std::filesystem::rename(tmp, path, ec);           // an existing file is never left half-written
    if (ec) {
        const std::string why = ec.message();
        std::filesystem::remove(tmp, ec);
        throw SceneFileError("Could not save " + q(fileName(path)) + ": " + why);
    }
}

// ------------------------------------------------------------------------------------------------ reading
static bool isNumber(const Value &v) {
    return v.isNumber();
}

static Element elementFromData(const Value &item, int number, std::vector<std::string> &warnings) {
    std::string where = "Element " + std::to_string(number);
    if (item.kind != Value::Kind::Object)
        throw SceneFileError(where + " in the file is not a valid element.");
    const Value *kind = item.find("type");
    const TypeInfo *t = (kind && kind->kind == Value::Kind::String) ? physics::typeByKey(kind->text) : nullptr;
    if (!t) {
        const std::string shown = !kind ? "None" : kind->kind == Value::Kind::String ? kind->text : json::pyRepr(*kind);
        throw SceneFileError(where + " has an unknown type " + q(shown)
                             + ". It may have been saved by a newer version of the program.");
    }
    where += std::string(" (") + t->name + ")";
    Element e = Element::make(t->type);
    for (size_t i = 0; i < t->params.size(); ++i) {
        const auto &p = t->params[i];
        const Value *v = item.find(p.key);
        if (!v) {
            warnings.push_back(where + ": " + q(p.name) + " was missing; the default " + g(p.defaultValue)
                               + " is used.");
            continue;
        }
        if (!isNumber(*v))
            throw SceneFileError(where + ": " + q(p.name) + " must be a number (found " + json::pyRepr(*v) + ").");
        if (!std::isfinite(v->number))
            throw SceneFileError(where + ": " + q(p.name) + " must be a finite number.");
        if (!p.choices.empty()) {
            if (v->number != std::trunc(v->number) || v->number < 0 || v->number >= double(p.choices.size()))
                throw SceneFileError(where + ": " + q(p.name) + " must be one of 0 … "
                                     + std::to_string(p.choices.size() - 1) + ".");
            e.v[i] = std::trunc(v->number);
        } else {
            e.v[i] = v->number;
        }
    }
    const Value *enabled = item.find("enabled");
    if (enabled && enabled->kind != Value::Kind::Bool) {
        warnings.push_back(where + ": " + q("enabled") + " is not true / false; the element is shown.");
        e.enabled = true;
    } else {
        e.enabled = enabled ? enabled->b : true;
    }
    for (const auto &[key, val] : *item.object) {
        if (key == "type" || key == "enabled")
            continue;
        bool known = false;
        for (const auto &p : t->params)
            known = known || key == p.key;
        if (!known)
            warnings.push_back(where + ": unknown parameter " + q(key) + " was ignored.");
    }
    return e;
}

static std::optional<View> viewFromData(const Value &v) {
    const Value *x = v.find("x"), *y = v.find("y");
    if (!x || !y)
        return std::nullopt;
    auto pair = [](const Value &a) -> std::optional<std::pair<const Value *, const Value *>> {
        if (a.kind == Value::Kind::Array && a.array->size() == 2)
            return std::make_pair(&(*a.array)[0], &(*a.array)[1]);
        return std::nullopt;
    };
    const auto px = pair(*x), py = pair(*y);
    if (!px || !py)
        return std::nullopt;
    const Value *nums[] = {px->first, px->second, py->first, py->second};
    for (const Value *n : nums)
        if (!isNumber(*n) || !std::isfinite(n->number))
            return std::nullopt;
    const View view{px->first->number, px->second->number, py->first->number, py->second->number};
    if (!(view.x0 < view.x1 && view.y0 < view.y1))
        return std::nullopt;
    return view;
}

SceneDocument loads(std::string_view text, const std::string &name) {
    Value data;
    json::ParseError err;
    if (!json::parse(text, data, err))
        throw SceneFileError(q(name) + " is damaged or not a scene file (JSON error in line " + std::to_string(err.line)
                             + ": " + err.msg + ").");
    // NaN / Infinity (json.loads with parse_constant): refused
    std::function<void(const Value &)> noConstants = [&](const Value &v) {
        if (v.kind == Value::Kind::Float && !std::isfinite(v.number) && !v.text.empty() && !std::isdigit(
                static_cast<unsigned char>(v.text.back())))
            throw SceneFileError(q(name) + ": the value " + v.text + " is not allowed (numbers must be finite)");
        if (v.kind == Value::Kind::Array)
            for (const auto &a : *v.array)
                noConstants(a);
        if (v.kind == Value::Kind::Object)
            for (const auto &[k, a] : *v.object)
                noConstants(a);
    };
    noConstants(data);

    const Value *format = data.find("format");
    if (data.kind != Value::Kind::Object || !format || format->kind != Value::Kind::String
        || (format->text != FORMAT && format->text != OLD_FORMAT))
        throw SceneFileError(q(name) + " is not a " + appName() + " scene file.");
    const Value *version = data.find("version");
    if (!version || version->kind != Value::Kind::Int || version->number < 1)
        throw SceneFileError(q(name) + " has an invalid format version (" + (version ? json::pyRepr(*version) : "None")
                             + ").");
    if (version->number > VERSION)
        throw SceneFileError(q(name) + " was saved by a newer version of the program (file format " + version->text
                             + ", this program reads up to " + std::to_string(VERSION) + "). Please update "
                             + appName() + ".");
    // (no migrations yet: VERSION is 1)

    SceneDocument doc;
    if (const Value *title = data.find("title")) {
        if (title->kind == Value::Kind::String)
            doc.title = title->text;
        else
            doc.warnings.push_back("The scene title is not text and was ignored.");
    }
    const Value *raw = data.find("elements");
    if (!raw || raw->kind != Value::Kind::Array)
        throw SceneFileError(q(name) + " has no element list.");
    for (size_t k = 0; k < raw->array->size(); ++k)
        doc.elements.push_back(elementFromData((*raw->array)[k], int(k) + 1, doc.warnings));
    if (const Value *view = data.find("view")) {
        doc.view = viewFromData(*view);
        if (!doc.view)
            doc.warnings.push_back("The saved view range is invalid and was ignored.");
    }
    if (const Value *settings = data.find("settings")) {
        if (settings->kind != Value::Kind::Object) {
            doc.warnings.push_back("The saved plot settings are invalid and were ignored.");
        } else {
            for (const auto &[key, value] : *settings->object) {
                bool ignored = false;
                for (const char *ig : IGNORED_SETTINGS)
                    ignored = ignored || key == ig;
                if (ignored)
                    continue;
                const SettingSpec *spec = settingSpec(key);
                if (!spec) {
                    doc.warnings.push_back("Unknown plot setting " + q(key) + " was ignored.");
                } else if (spec->isBool && value.kind == Value::Kind::Bool) {
                    doc.settings.emplace_back(key, SettingValue{true, value.b, 0.0});
                } else if (!spec->isBool && isNumber(value) && std::isfinite(value.number)
                           && (value.number > 0 || (value.number == 0 && spec->zeroAllowed))) {
                    doc.settings.emplace_back(key, SettingValue{false, false, value.number});
                } else {
                    doc.warnings.push_back("Plot setting " + q(key) + " has an invalid value and was ignored.");
                }
            }
        }
    }
    return doc;
}

SceneDocument loadScene(const std::filesystem::path &path) {
    const std::string name = fileName(path);
    std::ifstream f(path, std::ios::binary);
    if (!f)
        throw SceneFileError("Could not open " + q(name) + ": " + std::generic_category().message(errno));
    std::stringstream buf;
    buf << f.rdbuf();
    std::string text = buf.str();
    if (text.rfind("\xEF\xBB\xBF", 0) == 0)              // utf-8-sig
        text.erase(0, 3);
    if (!json::isValidUtf8(text))
        throw SceneFileError(q(name) + " is not a " + appName() + " scene file (not a text file).");
    return loads(text, name);
}

}  // namespace flowy::model
