// scene_file.h — saving and opening scenes (.pflow), port of 1.x model/scene_file.py. No Qt.
//
// The same format as 1.x (UTF-8 JSON, "format": "pflow-scene", "version": 1): 1.x and 2.0 open each other's files,
// and 2.0 writes a scene byte for byte as 1.x does (only "saved_with" differs). A saved and reopened scene is
// exactly the same (the assignment's verification case 5). Problems that make a file unusable throw
// SceneFileError (a message for the user); small ones are collected in SceneDocument::warnings.
#pragma once

#include "physics/field.h"

#include <filesystem>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace flowy::model {

inline constexpr const char *FORMAT = "pflow-scene";
inline constexpr const char *OLD_FORMAT = "potential-flow-lab-scene";     // still opened
inline constexpr int VERSION = 1;
inline constexpr const char *EXTENSION = ".pflow";

class SceneFileError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct View {
    double x0, x1, y0, y1;
    bool operator==(const View &) const = default;
};

struct SettingValue {
    bool isBool = false;
    bool b = false;
    double x = 0.0;
    bool operator==(const SettingValue &) const = default;
};

// the plot settings stored with a scene (1.x model/plot_settings.py): name, kind, may it be 0
struct SettingSpec {
    const char *key;
    bool isBool;
    bool zeroAllowed;
};
const std::vector<SettingSpec> &settingSpecs();

struct SceneDocument {
    physics::Scene elements;
    std::string title;
    std::optional<View> view;
    std::vector<std::pair<std::string, SettingValue>> settings;   // in file order
    std::vector<std::string> warnings;                            // filled when a file is opened
};

// JSON text as 1.x writes it (one line per setting group and per element). savedWith: "Flowy 2.0.0-dev".
std::string dumps(const SceneDocument &doc, const std::string &savedWith = {});
SceneDocument loads(std::string_view text, const std::string &name = "the file");

SceneDocument loadScene(const std::filesystem::path &path);
void saveScene(const std::filesystem::path &path, const SceneDocument &doc);   // via a temporary file

}  // namespace flowy::model
