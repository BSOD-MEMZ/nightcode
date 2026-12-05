#include "links.hpp"

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

#include "htmlpath.hpp"

namespace nc {
namespace {

struct CodePoint {
    uint32_t value = 0;
    size_t offset = 0;
    size_t length = 1;
};

std::vector<CodePoint> decodeUtf8(const std::string &text) {
    std::vector<CodePoint> points;
    points.reserve(text.size());
    size_t i = 0;
    while (i < text.size()) {
        const unsigned char lead = static_cast<unsigned char>(text[i]);
        size_t length = 1;
        uint32_t value = lead;
        if ((lead & 0xE0) == 0xC0) {
            length = 2;
            value = lead & 0x1F;
        } else if ((lead & 0xF0) == 0xE0) {
            length = 3;
            value = lead & 0x0F;
        } else if ((lead & 0xF8) == 0xF0) {
            length = 4;
            value = lead & 0x07;
        } else if (lead >= 0x80) {
            length = 1;  // stray continuation byte: treat as its own character
            value = lead;
        }
        if (length > 1) {
            if (i + length > text.size()) {
                length = 1;
                value = lead;
            } else {
                for (size_t k = 1; k < length; ++k) {
                    value = (value << 6) | (static_cast<unsigned char>(text[i + k]) & 0x3F);
                }
            }
        }
        points.push_back({value, i, length});
        i += length;
    }
    return points;
}

enum class CharClass { None, ForceTermination, CannotEndIn };

bool containsCodepoint(const char32_t *set, uint32_t value) {
    for (const char32_t *p = set; *p; ++p) {
        if (static_cast<uint32_t>(*p) == value) return true;
    }
    return false;
}

CharClass classify(uint32_t value) {
    // linkComputer.ts FORCE_TERMINATION_CHARACTERS / CANNOT_END_WITH_CHARACTERS.
    static const char32_t kForce[] = {
        U' ', U'\t', U'<', U'>', U'\'', U'"', U'\u3001', U'\u3002', U'\uff61', U'\uff64',
        U'\uff0c', U'\uff0e', U'\uff1a', U'\uff1b', U'\u2018', U'\u3008', U'\u300c',
        U'\u300e', U'\u3014', U'\uff08', U'\uff3b', U'\uff5b', U'\uff62', U'\uff63',
        U'\uff5d', U'\uff3d', U'\uff09', U'\u3015', U'\u300f', U'\u300d', U'\u3009',
        U'\u2019', U'\u3000', U'\uff5e', U'\u2026', U'|', 0};
    static const char32_t kCannotEnd[] = {U'.', U',', U';', U':', 0};
    if (containsCodepoint(kForce, value)) return CharClass::ForceTermination;
    if (containsCodepoint(kCannotEnd, value)) return CharClass::CannotEndIn;
    return CharClass::None;
}

enum class State {
    Invalid,
    Start,
    H,
    HT,
    HTT,
    HTTP,
    F,
    FI,
    FIL,
    BeforeColon,
    AfterColon,
    AlmostThere,
    End,
    Accept,
};

uint32_t lower(uint32_t value) {
    if (value >= 'A' && value <= 'Z') return value - 'A' + 'a';
    return value;
}

State nextState(State state, uint32_t value) {
    const uint32_t ch = lower(value);
    switch (state) {
        case State::Start:
            if (ch == 'h') return State::H;
            if (ch == 'f') return State::F;
            return State::Invalid;
        case State::H:
            return ch == 't' ? State::HT : State::Invalid;
        case State::HT:
            return ch == 't' ? State::HTT : State::Invalid;
        case State::HTT:
            return ch == 'p' ? State::HTTP : State::Invalid;
        case State::HTTP:
            if (ch == 's') return State::BeforeColon;
            if (value == ':') return State::AfterColon;
            return State::Invalid;
        case State::F:
            return ch == 'i' ? State::FI : State::Invalid;
        case State::FI:
            return ch == 'l' ? State::FIL : State::Invalid;
        case State::FIL:
            return ch == 'e' ? State::BeforeColon : State::Invalid;
        case State::BeforeColon:
            return value == ':' ? State::AfterColon : State::Invalid;
        case State::AfterColon:
            return value == '/' ? State::AlmostThere : State::Invalid;
        case State::AlmostThere:
            return value == '/' ? State::End : State::Invalid;
        default:
            return State::Invalid;
    }
}

void addLink(const std::string &line, const std::vector<CodePoint> &points, size_t beginIndex,
             size_t endIndex, std::vector<EditorLink> *out) {
    if (beginIndex >= endIndex || endIndex > points.size()) return;
    size_t last = endIndex - 1;
    // "Do not allow to end link in certain characters..."
    while (last > beginIndex && classify(points[last].value) == CharClass::CannotEndIn) --last;
    // A link wrapped in ()/[]/{} must not include the closing bracket.
    if (beginIndex > 0) {
        const uint32_t before = points[beginIndex - 1].value;
        const uint32_t lastValue = points[last].value;
        if ((before == '(' && lastValue == ')') || (before == '[' && lastValue == ']') ||
            (before == '{' && lastValue == '}')) {
            if (last == beginIndex) return;
            --last;
        }
    }
    const size_t start = points[beginIndex].offset;
    const size_t end = points[last].offset + points[last].length;
    if (end <= start) return;
    EditorLink link;
    link.start = start;
    link.end = end;
    link.target = line.substr(start, end - start);
    out->push_back(link);
}

bool isSpace(uint32_t ch) { return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n'; }

bool isNameChar(uint32_t ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') ||
           ch == ':' || ch == '-' || ch == '_' || ch == '.';
}

std::string slice(const std::string &line, const std::vector<CodePoint> &points, size_t begin,
                  size_t end) {
    if (begin >= points.size() || begin >= end) return std::string();
    const size_t start = points[begin].offset;
    const size_t stop = points[end - 1].offset + points[end - 1].length;
    return line.substr(start, stop - start);
}

}  // namespace

std::vector<EditorLink> computeUrlLinks(const std::string &line) {
    std::vector<EditorLink> links;
    const std::vector<CodePoint> points = decodeUtf8(line);
    if (points.empty()) return links;

    State state = State::Start;
    size_t linkBegin = 0;
    uint32_t linkBeginChar = 0;
    bool hasOpenParens = false;
    bool hasOpenSquareBracket = false;
    bool inSquareBrackets = false;
    bool hasOpenCurlyBracket = false;

    size_t j = 0;
    while (j < points.size()) {
        bool reset = false;
        const uint32_t ch = points[j].value;

        if (state == State::Accept) {
            CharClass cls = CharClass::None;
            switch (ch) {
                case '(': hasOpenParens = true; break;
                case ')':
                    cls = hasOpenParens ? CharClass::None : CharClass::ForceTermination;
                    break;
                case '[':
                    inSquareBrackets = true;
                    hasOpenSquareBracket = true;
                    break;
                case ']':
                    inSquareBrackets = false;
                    cls = hasOpenSquareBracket ? CharClass::None : CharClass::ForceTermination;
                    break;
                case '{': hasOpenCurlyBracket = true; break;
                case '}':
                    cls = hasOpenCurlyBracket ? CharClass::None : CharClass::ForceTermination;
                    break;
                case '\'':
                case '"':
                case '`':
                    if (linkBeginChar == ch) {
                        cls = CharClass::ForceTermination;
                    } else if (linkBeginChar == '\'' || linkBeginChar == '"' ||
                               linkBeginChar == '`') {
                        cls = CharClass::None;
                    } else {
                        cls = CharClass::ForceTermination;
                    }
                    break;
                case '*':
                    cls = (linkBeginChar == '*') ? CharClass::ForceTermination : CharClass::None;
                    break;
                case ' ':
                    cls = inSquareBrackets ? CharClass::None : CharClass::ForceTermination;
                    break;
                default:
                    cls = classify(ch);
                    break;
            }
            if (cls == CharClass::ForceTermination) {
                addLink(line, points, linkBegin, j, &links);
                reset = true;
            }
        } else if (state == State::End) {
            CharClass cls;
            if (ch == '[') {
                hasOpenSquareBracket = true;
                cls = CharClass::None;
            } else {
                cls = classify(ch);
            }
            if (cls == CharClass::ForceTermination) {
                reset = true;
            } else {
                state = State::Accept;
            }
        } else {
            state = nextState(state, ch);
            if (state == State::Invalid) reset = true;
        }

        if (reset) {
            state = State::Start;
            hasOpenParens = false;
            hasOpenSquareBracket = false;
            hasOpenCurlyBracket = false;
            linkBegin = j + 1;
            linkBeginChar = ch;
        }
        ++j;
    }

    if (state == State::Accept) addLink(line, points, linkBegin, points.size(), &links);
    return links;
}

std::vector<EditorLink> computeHtmlLinks(const std::string &line) {
    std::vector<EditorLink> links;
    const std::vector<CodePoint> points = decodeUtf8(line);
    const size_t n = points.size();
    size_t i = 0;
    while (i < n) {
        if (points[i].value != '<') {
            ++i;
            continue;
        }
        size_t p = i + 1;
        if (p < n && points[p].value == '/') ++p;
        const size_t nameStart = p;
        while (p < n && isNameChar(points[p].value)) ++p;
        const std::string tag = slice(line, points, nameStart, p);
        if (tag.empty() || tag[0] == '!' || tag[0] == '?') {
            while (p < n && points[p].value != '>') ++p;
            i = p;
            continue;
        }
        // Attributes.
        while (p < n) {
            while (p < n && isSpace(points[p].value)) ++p;
            if (p >= n) break;
            if (points[p].value == '>' || points[p].value == '/') break;
            const size_t attrStart = p;
            while (p < n && isNameChar(points[p].value)) ++p;
            if (p == attrStart) {
                ++p;  // stray character; skip it rather than looping
                continue;
            }
            const std::string attribute = slice(line, points, attrStart, p);
            while (p < n && isSpace(points[p].value)) ++p;
            if (p >= n || points[p].value != '=') continue;
            ++p;
            while (p < n && isSpace(points[p].value)) ++p;
            if (p >= n) break;
            size_t valueBegin = p;
            size_t valueEnd = p;
            if (points[p].value == '"' || points[p].value == '\'') {
                const uint32_t quote = points[p].value;
                valueBegin = ++p;
                while (p < n && points[p].value != quote) ++p;
                valueEnd = p;
                if (p < n) ++p;
            } else {
                while (p < n && !isSpace(points[p].value) && points[p].value != '>') ++p;
                valueEnd = p;
            }
            if (valueEnd <= valueBegin) continue;
            if (!isPathAttribute(tag, attribute)) continue;
            const std::string value = slice(line, points, valueBegin, valueEnd);
            if (value.empty() || value[0] == '#' || value[0] == '$' || value[0] == '{') continue;
            if (!isCompletablePath(value)) continue;  // http(s) links come from the URL scanner
            if (value.rfind("data:", 0) == 0 || value.rfind("mailto:", 0) == 0 ||
                value.rfind("javascript:", 0) == 0 || value.rfind("tel:", 0) == 0) {
                continue;
            }
            EditorLink link;
            link.start = points[valueBegin].offset;
            link.end = points[valueEnd - 1].offset + points[valueEnd - 1].length;
            link.target = value;
            links.push_back(link);
        }
        i = p < n ? p + 1 : n;
    }
    return links;
}

std::vector<EditorLink> computeMarkdownLinks(const std::string &line) {
    std::vector<EditorLink> links;
    size_t i = 0;
    while ((i = line.find("](", i)) != std::string::npos) {
        const size_t open = i + 2;
        const size_t close = line.find(')', open);
        if (close == std::string::npos) break;
        size_t begin = open;
        size_t end = close;
        while (begin < end && (line[begin] == ' ' || line[begin] == '<')) ++begin;
        while (end > begin && (line[end - 1] == ' ' || line[end - 1] == '>')) --end;
        if (end > begin) {
            EditorLink link;
            link.start = begin;
            link.end = end;
            link.target = line.substr(begin, end - begin);
            links.push_back(link);
        }
        i = close + 1;
    }
    return links;
}

}  // namespace nc
