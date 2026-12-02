#include "model/json.h"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <limits>

namespace flowy::json {

const Value *Value::find(std::string_view key) const {
    if (kind != Kind::Object || !object)
        return nullptr;
    for (const auto &[k, v] : *object)
        if (k == key)
            return &v;
    return nullptr;
}

// ------------------------------------------------------------------------------------------------ reading
namespace {

struct Parser {
    std::string_view s;
    size_t i = 0;
    ParseError err;
    bool failed = false;

    bool fail(const char *msg, size_t pos) {
        if (!failed) {
            failed = true;
            err.msg = msg;
            err.pos = pos;
            err.line = 1;
            for (size_t k = 0; k < pos && k < s.size(); ++k)
                if (s[k] == '\n')
                    ++err.line;
        }
        return false;
    }

    void ws() {
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r'))
            ++i;
    }

    static int hex(char c) {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    }

    static void putUtf8(std::string &out, unsigned cp) {
        if (cp < 0x80) {
            out += char(cp);
        } else if (cp < 0x800) {
            out += char(0xC0 | (cp >> 6));
            out += char(0x80 | (cp & 0x3F));
        } else if (cp < 0x10000) {
            out += char(0xE0 | (cp >> 12));
            out += char(0x80 | ((cp >> 6) & 0x3F));
            out += char(0x80 | (cp & 0x3F));
        } else {
            out += char(0xF0 | (cp >> 18));
            out += char(0x80 | ((cp >> 12) & 0x3F));
            out += char(0x80 | ((cp >> 6) & 0x3F));
            out += char(0x80 | (cp & 0x3F));
        }
    }

    bool readHex4(size_t at, unsigned &cp) {
        if (at + 4 > s.size())
            return false;
        cp = 0;
        for (size_t k = 0; k < 4; ++k) {
            const int h = hex(s[at + k]);
            if (h < 0)
                return false;
            cp = cp * 16 + unsigned(h);
        }
        return true;
    }

    // s[i] == '"'
    bool string(std::string &out) {
        const size_t start = i;
        ++i;
        while (true) {
            if (i >= s.size())
                return fail("Unterminated string starting at", start);
            const unsigned char c = static_cast<unsigned char>(s[i]);
            if (c == '"') {
                ++i;
                return true;
            }
            if (c < 0x20)
                return fail("Invalid control character at", i);
            if (c != '\\') {
                out += char(c);
                ++i;
                continue;
            }
            if (i + 1 >= s.size())
                return fail("Unterminated string starting at", start);
            const char e = s[i + 1];
            switch (e) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                unsigned cp = 0;
                if (!readHex4(i + 2, cp))
                    return fail("Invalid \\uXXXX escape", i + 1);
                size_t next = i + 6;
                if (cp >= 0xD800 && cp <= 0xDBFF && next + 1 < s.size() && s[next] == '\\' && s[next + 1] == 'u') {
                    unsigned lo = 0;
                    if (!readHex4(next + 2, lo))
                        return fail("Invalid \\uXXXX escape", next + 1);
                    if (lo >= 0xDC00 && lo <= 0xDFFF) {
                        cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                        next += 6;
                    }
                }
                putUtf8(out, cp);
                i = next;
                continue;
            }
            default:
                return fail("Invalid \\escape", i);
            }
            i += 2;
        }
    }

    bool number(Value &out) {
        const size_t start = i;
        size_t k = i;
        if (k < s.size() && s[k] == '-')
            ++k;
        if (k >= s.size() || !(s[k] >= '0' && s[k] <= '9'))
            return fail("Expecting value", start);
        if (s[k] == '0')
            ++k;
        else
            while (k < s.size() && s[k] >= '0' && s[k] <= '9')
                ++k;
        bool isFloat = false;
        if (k + 1 < s.size() && s[k] == '.' && s[k + 1] >= '0' && s[k + 1] <= '9') {
            isFloat = true;
            k += 2;
            while (k < s.size() && s[k] >= '0' && s[k] <= '9')
                ++k;
        }
        if (k < s.size() && (s[k] == 'e' || s[k] == 'E')) {
            size_t m = k + 1;
            if (m < s.size() && (s[m] == '+' || s[m] == '-'))
                ++m;
            if (m < s.size() && s[m] >= '0' && s[m] <= '9') {
                isFloat = true;
                k = m;
                while (k < s.size() && s[k] >= '0' && s[k] <= '9')
                    ++k;
            }
        }
        out.kind = isFloat ? Value::Kind::Float : Value::Kind::Int;
        out.text = std::string(s.substr(start, k - start));
        double d = 0.0;
        const auto res = std::from_chars(s.data() + start, s.data() + k, d);
        if (res.ec == std::errc::result_out_of_range) {
            // too large → ±inf (as Python's float()); too small → ±0
            const bool neg = s[start] == '-';
            const bool huge = out.text.find_first_of("eE") == std::string::npos
                              || out.text[out.text.find_first_of("eE") + 1] != '-';
            d = huge ? (neg ? -std::numeric_limits<double>::infinity() : std::numeric_limits<double>::infinity())
                     : (neg ? -0.0 : 0.0);
        }
        out.number = d;
        i = k;
        return true;
    }

    bool literal(std::string_view word) {
        return s.substr(i, word.size()) == word;
    }

    bool value(Value &out) {
        if (i >= s.size())
            return fail("Expecting value", i);
        const char c = s[i];
        if (c == '"') {
            out.kind = Value::Kind::String;
            return string(out.text);
        }
        if (c == '{')
            return object(out);
        if (c == '[')
            return array(out);
        if (literal("null")) {
            out.kind = Value::Kind::Null;
            i += 4;
            return true;
        }
        if (literal("true")) {
            out.kind = Value::Kind::Bool;
            out.b = true;
            i += 4;
            return true;
        }
        if (literal("false")) {
            out.kind = Value::Kind::Bool;
            out.b = false;
            i += 5;
            return true;
        }
        // NaN / Infinity: Python accepts them (the scene file then refuses them), like json.loads
        for (std::string_view word : {"NaN", "Infinity", "-Infinity"})
            if (literal(word)) {
                out.kind = Value::Kind::Float;
                out.text = std::string(word);
                out.number = word == "NaN" ? std::numeric_limits<double>::quiet_NaN()
                             : word[0] == '-' ? -std::numeric_limits<double>::infinity()
                                              : std::numeric_limits<double>::infinity();
                i += word.size();
                return true;
            }
        if (c == '-' || (c >= '0' && c <= '9'))
            return number(out);
        return fail("Expecting value", i);
    }

    bool object(Value &out) {
        out.kind = Value::Kind::Object;
        out.object = std::make_shared<Object>();
        ++i;
        ws();
        if (i < s.size() && s[i] == '}') {
            ++i;
            return true;
        }
        while (true) {
            if (i >= s.size() || s[i] != '"')
                return fail("Expecting property name enclosed in double quotes", i);
            std::string key;
            if (!string(key))
                return false;
            ws();
            if (i >= s.size() || s[i] != ':')
                return fail("Expecting ':' delimiter", i);
            ++i;
            ws();
            Value v;
            if (!value(v))
                return false;
            bool replaced = false;
            for (auto &[k, old] : *out.object)
                if (k == key) {
                    old = std::move(v);
                    replaced = true;
                    break;
                }
            if (!replaced)
                out.object->emplace_back(std::move(key), std::move(v));
            ws();
            if (i < s.size() && s[i] == '}') {
                ++i;
                return true;
            }
            if (i >= s.size() || s[i] != ',')
                return fail("Expecting ',' delimiter", i);
            const size_t comma = i;
            ++i;
            ws();
            if (i < s.size() && s[i] == '}')
                return fail("Illegal trailing comma before end of object", comma);
        }
    }

    bool array(Value &out) {
        out.kind = Value::Kind::Array;
        out.array = std::make_shared<Array>();
        ++i;
        ws();
        if (i < s.size() && s[i] == ']') {
            ++i;
            return true;
        }
        while (true) {
            Value v;
            if (!value(v))
                return false;
            out.array->push_back(std::move(v));
            ws();
            if (i < s.size() && s[i] == ']') {
                ++i;
                return true;
            }
            if (i >= s.size() || s[i] != ',')
                return fail("Expecting ',' delimiter", i);
            const size_t comma = i;
            ++i;
            ws();
            if (i < s.size() && s[i] == ']')
                return fail("Illegal trailing comma before end of array", comma);
        }
    }
};

}  // namespace

bool parse(std::string_view text, Value &out, ParseError &err) {
    Parser p;
    p.s = text;
    p.ws();
    bool ok = p.value(out);
    if (ok) {
        p.ws();
        if (p.i != text.size())
            ok = p.fail("Extra data", p.i);
    }
    if (!ok)
        err = p.err;
    return ok;
}

// ------------------------------------------------------------------------------------------------ repr
std::string floatRepr(double x) {
    if (x == 0.0)
        return std::signbit(x) ? "-0.0" : "0.0";
    char buf[64];
    const auto res = std::to_chars(buf, buf + sizeof buf, x, std::chars_format::scientific);
    std::string sci(buf, res.ptr);                     // shortest round trip: "-1.2345e+16"
    const bool neg = sci[0] == '-';
    if (neg)
        sci.erase(0, 1);
    const size_t e = sci.find('e');
    std::string digits = sci.substr(0, e);
    digits.erase(std::remove(digits.begin(), digits.end(), '.'), digits.end());
    while (digits.size() > 1 && digits.back() == '0')
        digits.pop_back();
    const int exp10 = std::stoi(sci.substr(e + 1));
    const int decpt = exp10 + 1;                       // value = 0.DIGITS × 10^decpt
    std::string out;
    if (decpt <= -4 || decpt > 16) {                  // Python's repr switches to the exponent form here
        out = digits.substr(0, 1);
        if (digits.size() > 1)
            out += "." + digits.substr(1);
        const int ex = decpt - 1;
        char eb[16];
        std::snprintf(eb, sizeof eb, "e%c%02d", ex < 0 ? '-' : '+', ex < 0 ? -ex : ex);
        out += eb;
    } else if (decpt <= 0) {
        out = "0." + std::string(size_t(-decpt), '0') + digits;
    } else if (decpt >= int(digits.size())) {
        out = digits + std::string(size_t(decpt) - digits.size(), '0') + ".0";
    } else {
        out = digits.substr(0, size_t(decpt)) + "." + digits.substr(size_t(decpt));
    }
    return neg ? "-" + out : out;
}

std::string quote(std::string_view s) {
    std::string out = "\"";
    for (const char ch : s) {
        const unsigned char c = static_cast<unsigned char>(ch);
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        case '\b': out += "\\b"; break;
        case '\f': out += "\\f"; break;
        default:
            if (c < 0x20) {
                char buf[8];
                std::snprintf(buf, sizeof buf, "\\u%04x", c);
                out += buf;
            } else {
                out += ch;
            }
        }
    }
    return out + "\"";
}

namespace {
std::string pyStringRepr(const std::string &s) {
    const bool useDouble = s.find('\'') != std::string::npos && s.find('"') == std::string::npos;
    const char q = useDouble ? '"' : '\'';
    std::string out(1, q);
    for (const char ch : s) {
        const unsigned char c = static_cast<unsigned char>(ch);
        if (ch == q || ch == '\\')
            out += std::string("\\") + ch;
        else if (ch == '\n')
            out += "\\n";
        else if (ch == '\r')
            out += "\\r";
        else if (ch == '\t')
            out += "\\t";
        else if (c < 0x20 || c == 0x7f) {
            char buf[8];
            std::snprintf(buf, sizeof buf, "\\x%02x", c);
            out += buf;
        } else
            out += ch;
    }
    return out + q;
}
}  // namespace

std::string pyRepr(const Value &v) {
    switch (v.kind) {
    case Value::Kind::Null: return "None";
    case Value::Kind::Bool: return v.b ? "True" : "False";
    case Value::Kind::Int: {
        std::string t = v.text;                         // Python prints the integer itself (-0 → 0)
        if (t == "-0")
            t = "0";
        return t;
    }
    case Value::Kind::Float:
        if (std::isnan(v.number)) return "nan";
        if (std::isinf(v.number)) return v.number > 0 ? "inf" : "-inf";
        return floatRepr(v.number);
    case Value::Kind::String: return pyStringRepr(v.text);
    case Value::Kind::Array: {
        std::string out = "[";
        for (size_t k = 0; k < v.array->size(); ++k)
            out += (k ? ", " : "") + pyRepr((*v.array)[k]);
        return out + "]";
    }
    case Value::Kind::Object: {
        std::string out = "{";
        bool first = true;
        for (const auto &[key, val] : *v.object) {
            out += (first ? "" : ", ") + pyStringRepr(key) + ": " + pyRepr(val);
            first = false;
        }
        return out + "}";
    }
    }
    return "?";
}

bool isValidUtf8(std::string_view s) {
    size_t i = 0;
    while (i < s.size()) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        int n = 0;
        unsigned cp = 0;
        if (c < 0x80) {
            ++i;
            continue;
        } else if ((c >> 5) == 0x6) {
            n = 1;
            cp = c & 0x1F;
        } else if ((c >> 4) == 0xE) {
            n = 2;
            cp = c & 0x0F;
        } else if ((c >> 3) == 0x1E) {
            n = 3;
            cp = c & 0x07;
        } else {
            return false;
        }
        for (int k = 1; k <= n; ++k) {
            if (i + k >= s.size())
                return false;
            const unsigned char cc = static_cast<unsigned char>(s[i + k]);
            if ((cc >> 6) != 0x2)
                return false;
            cp = (cp << 6) | (cc & 0x3F);
        }
        if ((n == 1 && cp < 0x80) || (n == 2 && cp < 0x800) || (n == 3 && cp < 0x10000) || cp > 0x10FFFF
            || (cp >= 0xD800 && cp <= 0xDFFF))
            return false;
        i += size_t(n) + 1;
    }
    return true;
}

}  // namespace flowy::json
