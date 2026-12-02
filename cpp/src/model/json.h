// json.h — a small JSON reader / writer that behaves like Python's json module, so scene files written by 2.0 are
// byte for byte those of 1.x (and its messages the same): object keys keep their file order, integers and floats
// stay apart (a file version must be an integer), numbers are written like Python's repr (1.0, 1e-05, 1e+16),
// strings like json.dumps(ensure_ascii=False). No Qt.
#pragma once

#include <map>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace flowy::json {

struct Value;
using Array = std::vector<Value>;
using Object = std::vector<std::pair<std::string, Value>>;   // in file order (a repeated key keeps its place)

struct Value {
    enum class Kind { Null, Bool, Int, Float, String, Array, Object };
    Kind kind = Kind::Null;
    bool b = false;
    double number = 0.0;         // Int and Float (an Int also as a double)
    std::string text;            // String; for Int / Float the number as written in the file
    std::shared_ptr<Array> array;
    std::shared_ptr<Object> object;

    bool isNumber() const { return kind == Kind::Int || kind == Kind::Float; }
    const Value *find(std::string_view key) const;       // objects; nullptr if missing
};

struct ParseError {
    std::string msg;             // Python's message, e.g. "Expecting ',' delimiter"
    int line = 1;                // 1-based line of the error position
    size_t pos = 0;
};

// Parses text (UTF-8, without a BOM). On failure returns false and fills err.
bool parse(std::string_view text, Value &out, ParseError &err);

// Python's repr() of a JSON value, for messages ("must be a number (found 'abc')").
std::string pyRepr(const Value &v);

// ---- writing
std::string floatRepr(double x);           // Python repr(float): 1.0, 0.1, 1e-05, 1e+16, -0.0 (x must be finite)
std::string quote(std::string_view s);     // json.dumps(s, ensure_ascii=False)
bool isValidUtf8(std::string_view s);

}  // namespace flowy::json
