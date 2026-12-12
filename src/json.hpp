// NightCode - minimal JSON parser (header only)
// Supports the subset needed for VS Code theme files:
// objects, arrays, strings (with escapes), numbers, true/false/null, // and /* */ comments.
#pragma once

#include <cstdint>
#include <cstdio>
#include <cstdlib>  // strtod in parseNumber
#include <cstring>  // char_traits
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace nc {

class Json {
public:
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type = Type::Null;
    bool boolValue = false;
    double numberValue = 0.0;
    std::string stringValue;
    std::vector<Json> arrayValue;
    std::map<std::string, Json> objectValue;

    bool isObject() const { return type == Type::Object; }
    bool isArray() const { return type == Type::Array; }
    bool isString() const { return type == Type::String; }

    const Json *find(const std::string &key) const {
        if (type != Type::Object) return nullptr;
        auto it = objectValue.find(key);
        return it == objectValue.end() ? nullptr : &it->second;
    }

    std::string asString(const std::string &def = {}) const {
        return type == Type::String ? stringValue : def;
    }

    // Parses `text`. On failure returns a Null value and sets `error`.
    static Json parse(const std::string &text, std::string *error = nullptr) {
        Parser p{text, 0};
        Json v;
        p.skipSpace();
        if (!p.parseValue(v)) {
            if (error) *error = p.error.empty() ? "parse error" : p.error;
            return Json{};
        }
        return v;
    }

    // Serialises the value back to JSON. Object keys come out in map order, which
    // is fine for protocol messages (order is not significant to the receiver).
    std::string dump() const {
        std::string out;
        writeTo(out);
        return out;
    }

    static Json makeObject() {
        Json v;
        v.type = Type::Object;
        return v;
    }
    static Json makeArray() {
        Json v;
        v.type = Type::Array;
        return v;
    }
    static Json makeString(const std::string &text) {
        Json v;
        v.type = Type::String;
        v.stringValue = text;
        return v;
    }
    static Json makeNumber(double number) {
        Json v;
        v.type = Type::Number;
        v.numberValue = number;
        return v;
    }
    static Json makeBool(bool value) {
        Json v;
        v.type = Type::Bool;
        v.boolValue = value;
        return v;
    }
    Json &set(const std::string &key, Json value) {
        type = Type::Object;
        objectValue[key] = std::move(value);
        return *this;
    }
    // Embeds an already-serialised JSON value under `key`. Used where a reply is
    // produced as text (the LSP server-request answers) and must be spliced into an
    // envelope without being re-parsed.
    Json &setRaw(const std::string &key, const std::string &raw) {
        type = Type::Object;
        objectValue[key] = parse(raw);
        return *this;
    }
    Json &push(Json value) {
        type = Type::Array;
        arrayValue.push_back(std::move(value));
        return *this;
    }

private:
    static void escapeTo(const std::string &text, std::string &out) {
        out.push_back('"');
        for (unsigned char c : text) {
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
                        char buffer[8];
                        std::snprintf(buffer, sizeof(buffer), "\\u%04x", c);
                        out += buffer;
                    } else {
                        out.push_back(static_cast<char>(c));
                    }
            }
        }
        out.push_back('"');
    }

    void writeTo(std::string &out) const {
        switch (type) {
            case Type::Null: out += "null"; break;
            case Type::Bool: out += boolValue ? "true" : "false"; break;
            case Type::Number: {
                char buffer[32];
                if (numberValue == static_cast<double>(static_cast<long long>(numberValue))) {
                    std::snprintf(buffer, sizeof(buffer), "%lld",
                                  static_cast<long long>(numberValue));
                } else {
                    std::snprintf(buffer, sizeof(buffer), "%.6f", numberValue);
                }
                out += buffer;
                break;
            }
            case Type::String: escapeTo(stringValue, out); break;
            case Type::Array: {
                out.push_back('[');
                bool first = true;
                for (const Json &item : arrayValue) {
                    if (!first) out.push_back(',');
                    first = false;
                    item.writeTo(out);
                }
                out.push_back(']');
                break;
            }
            case Type::Object: {
                out.push_back('{');
                bool first = true;
                for (const auto &entry : objectValue) {
                    if (!first) out.push_back(',');
                    first = false;
                    escapeTo(entry.first, out);
                    out.push_back(':');
                    entry.second.writeTo(out);
                }
                out.push_back('}');
                break;
            }
        }
    }

    struct Parser {
        const std::string &s;
        size_t i = 0;
        std::string error;

        bool eof() const { return i >= s.size(); }
        char peek() const { return eof() ? '\0' : s[i]; }

        void skipSpace() {
            while (!eof()) {
                char c = s[i];
                if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                    ++i;
                } else if (c == '/' && i + 1 < s.size() && s[i + 1] == '/') {
                    while (!eof() && s[i] != '\n') ++i;
                } else if (c == '/' && i + 1 < s.size() && s[i + 1] == '*') {
                    i += 2;
                    while (i + 1 < s.size() && !(s[i] == '*' && s[i + 1] == '/')) ++i;
                    if (i + 1 < s.size()) i += 2;
                } else {
                    break;
                }
            }
        }

        bool fail(const char *msg) {
            // The offset turns "expected string" into something actionable when a
            // real theme/settings file has a syntax error far from the file head.
            if (error.empty()) error = std::string(msg) + " at offset " + std::to_string(i);
            return false;
        }

        bool parseValue(Json &out) {
            skipSpace();
            if (eof()) return fail("unexpected end");
            char c = peek();
            if (c == '{') return parseObject(out);
            if (c == '[') return parseArray(out);
            if (c == '"') {
                out.type = Json::Type::String;
                return parseString(out.stringValue);
            }
            if (c == 't') return literal("true", out, true);
            if (c == 'f') return literal("false", out, false);
            if (c == 'n') return literalNull(out);
            return parseNumber(out);
        }

        bool literal(const char *word, Json &out, bool value) {
            size_t n = std::char_traits<char>::length(word);
            if (s.compare(i, n, word) != 0) return fail("bad literal");
            i += n;
            out.type = Json::Type::Bool;
            out.boolValue = value;
            return true;
        }

        bool literalNull(Json &out) {
            if (s.compare(i, 4, "null") != 0) return fail("bad literal");
            i += 4;
            out.type = Json::Type::Null;
            return true;
        }

        bool parseNumber(Json &out) {
            size_t start = i;
            if (peek() == '-') ++i;
            while (!eof() && (std::isdigit(static_cast<unsigned char>(s[i])) || s[i] == '.' ||
                              s[i] == 'e' || s[i] == 'E' || s[i] == '+' || s[i] == '-')) {
                ++i;
            }
            if (start == i) return fail("expected value");
            out.type = Json::Type::Number;
            out.numberValue = std::strtod(s.substr(start, i - start).c_str(), nullptr);
            return true;
        }

        bool parseString(std::string &out) {
            if (peek() != '"') return fail("expected string");
            ++i;
            out.clear();
            while (!eof()) {
                char c = s[i++];
                if (c == '"') return true;
                if (c != '\\') {
                    out.push_back(c);
                    continue;
                }
                if (eof()) break;
                char e = s[i++];
                switch (e) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        if (i + 4 > s.size()) return fail("bad \\u escape");
                        unsigned cp = 0;
                        for (int k = 0; k < 4; ++k) {
                            char h = s[i + k];
                            cp <<= 4;
                            if (h >= '0' && h <= '9') cp |= static_cast<unsigned>(h - '0');
                            else if (h >= 'a' && h <= 'f') cp |= static_cast<unsigned>(h - 'a' + 10);
                            else if (h >= 'A' && h <= 'F') cp |= static_cast<unsigned>(h - 'A' + 10);
                            else return fail("bad \\u hex");
                        }
                        i += 4;
                        appendUtf8(out, cp);
                        break;
                    }
                    default: return fail("bad escape");
                }
            }
            return fail("unterminated string");
        }

        static void appendUtf8(std::string &out, unsigned cp) {
            if (cp < 0x80) {
                out.push_back(static_cast<char>(cp));
            } else if (cp < 0x800) {
                out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            } else {
                out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
                out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
                out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
            }
        }

        bool parseArray(Json &out) {
            ++i;  // [
            out.type = Json::Type::Array;
            skipSpace();
            if (peek() == ']') {
                ++i;
                return true;
            }
            while (true) {
                Json item;
                if (!parseValue(item)) return false;
                out.arrayValue.push_back(std::move(item));
                skipSpace();
                if (peek() == ',') {
                    ++i;
                    // VS Code's own JSON files are JSONC: a trailing comma before
                    // the closing bracket is legal there ("[\"a\",]"), so it is
                    // accepted here too.
                    skipSpace();
                    if (peek() == ']') {
                        ++i;
                        return true;
                    }
                    continue;
                }
                if (peek() == ']') {
                    ++i;
                    return true;
                }
                return fail("expected , or ]");
            }
        }

        bool parseObject(Json &out) {
            ++i;  // {
            out.type = Json::Type::Object;
            skipSpace();
            if (peek() == '}') {
                ++i;
                return true;
            }
            while (true) {
                skipSpace();
                std::string key;
                if (!parseString(key)) return false;
                skipSpace();
                if (peek() != ':') return fail("expected :");
                ++i;
                Json value;
                if (!parseValue(value)) return false;
                out.objectValue.emplace(std::move(key), std::move(value));
                skipSpace();
                if (peek() == ',') {
                    ++i;
                    // JSONC trailing comma, see parseArray.
                    skipSpace();
                    if (peek() == '}') {
                        ++i;
                        return true;
                    }
                    continue;
                }
                if (peek() == '}') {
                    ++i;
                    return true;
                }
                return fail("expected , or }");
            }
        }
    };
};

}  // namespace nc
