#include "emmet.hpp"

#include <algorithm>
#include <cctype>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace nc {
namespace {

constexpr size_t kMaxRepeat = 20;

bool isNameChar(char c) {
    return std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_' || c == ':';
}

bool isVoidTag(const std::string &tag) {
    static const char *const kVoid[] = {"area", "base", "br", "col", "embed", "hr", "img",
                                        "input", "link", "meta", "param", "source", "track",
                                        "wbr"};
    for (const char *name : kVoid) {
        if (tag == name) return true;
    }
    return false;
}

struct Attr {
    std::string name;
    std::string value;
    bool hasValue = false;
};

struct Node {
    std::string tag;
    std::vector<std::string> classes;
    std::string id;
    std::vector<Attr> attributes;
    std::string text;
    int repeat = 1;
    std::vector<std::unique_ptr<Node>> children;
    Node *parent = nullptr;
};

std::string indentUnit(int tabSize, bool insertSpaces) {
    const int tab = tabSize > 0 ? tabSize : 4;
    return insertSpaces ? std::string(static_cast<size_t>(tab), ' ') : std::string(1, '\t');
}

class Parser {
public:
    explicit Parser(const std::string &text) : text_(text) {}

    std::unique_ptr<Node> parse() {
        auto root = std::make_unique<Node>();
        Node *last = nullptr;
        char op = 0;
        while (i_ < text_.size()) {
            std::unique_ptr<Node> item = parseItem();
            if (!item) return nullptr;
            Node *parent = root.get();
            if (last) {
                if (op == '>') {
                    parent = last;
                } else if (op == '^') {
                    Node *up = last->parent ? last->parent : root.get();
                    parent = up->parent ? up->parent : root.get();
                } else {
                    parent = last->parent ? last->parent : root.get();
                }
            }
            item->parent = parent;
            Node *raw = item.get();
            parent->children.push_back(std::move(item));
            last = raw;
            if (i_ >= text_.size()) break;
            const char c = text_[i_];
            if (c == '>' || c == '+' || c == '^') {
                op = c;
                ++i_;
                if (i_ >= text_.size()) return nullptr;
                continue;
            }
            return nullptr;
        }
        if (root->children.empty()) return nullptr;
        applyDefaults(*root);
        return root;
    }

private:
    void applyDefaults(Node &node) {
        auto has = [&node](const char *name) {
            for (const Attr &attribute : node.attributes) {
                if (attribute.name == name) return true;
            }
            return false;
        };
        auto add = [&node](const char *name, const char *value) {
            node.attributes.push_back(Attr{name, value, true});
        };
        if (node.tag == "a" && !has("href")) {
            add("href", "");
        } else if (node.tag == "img") {
            if (!has("src")) add("src", "");
            if (!has("alt")) add("alt", "");
        } else if (node.tag == "input" && !has("type")) {
            add("type", "text");
        } else if (node.tag == "link") {
            if (!has("rel")) add("rel", "stylesheet");
            if (!has("href")) add("href", "");
        } else if (node.tag == "script" && !has("src")) {
            add("src", "");
        } else if (node.tag == "form" && !has("action")) {
            add("action", "");
        } else if (node.tag == "iframe") {
            if (!has("src")) add("src", "");
            if (!has("frameborder")) add("frameborder", "0");
        }
        for (auto &child : node.children) applyDefaults(*child);
    }

    std::string readIdent() {
        const size_t start = i_;
        while (i_ < text_.size()) {
            const char c = text_[i_];
            if (std::isalnum(static_cast<unsigned char>(c)) || c == '-' || c == '_') {
                ++i_;
            } else {
                break;
            }
        }
        return text_.substr(start, i_ - start);
    }

    int readNumber() {
        int value = 0;
        const size_t start = i_;
        while (i_ < text_.size() && std::isdigit(static_cast<unsigned char>(text_[i_]))) {
            value = value * 10 + (text_[i_] - '0');
            ++i_;
        }
        if (i_ == start) return 0;
        return value;
    }

    bool parseAttributes(Node *node) {
        ++i_;  // '['
        while (i_ < text_.size() && text_[i_] != ']') {
            while (i_ < text_.size() &&
                   (std::isspace(static_cast<unsigned char>(text_[i_])) || text_[i_] == ',')) {
                ++i_;
            }
            if (i_ >= text_.size() || text_[i_] == ']') break;
            const size_t start = i_;
            while (i_ < text_.size() && (std::isalnum(static_cast<unsigned char>(text_[i_])) ||
                                         text_[i_] == '-' || text_[i_] == '_' ||
                                         text_[i_] == ':' || text_[i_] == '.')) {
                ++i_;
            }
            if (i_ == start) return false;
            std::string name = text_.substr(start, i_ - start);
            std::string value;
            bool hasValue = false;
            if (i_ < text_.size() && text_[i_] == '=') {
                hasValue = true;
                ++i_;
                if (i_ < text_.size() && (text_[i_] == '"' || text_[i_] == '\'')) {
                    const char quote = text_[i_++];
                    while (i_ < text_.size() && text_[i_] != quote) value.push_back(text_[i_++]);
                    if (i_ >= text_.size()) return false;
                    ++i_;
                } else {
                    while (i_ < text_.size() &&
                           !std::isspace(static_cast<unsigned char>(text_[i_])) &&
                           text_[i_] != ']') {
                        value.push_back(text_[i_++]);
                    }
                }
            }
            node->attributes.push_back(Attr{std::move(name), std::move(value), hasValue});
        }
        if (i_ >= text_.size() || text_[i_] != ']') return false;
        ++i_;
        return true;
    }

    bool parseText(Node *node) {
        ++i_;  // '{'
        const size_t start = i_;
        while (i_ < text_.size() && text_[i_] != '}') ++i_;
        if (i_ >= text_.size()) return false;
        node->text = text_.substr(start, i_ - start);
        ++i_;
        return true;
    }

    std::unique_ptr<Node> parseItem() {
        auto node = std::make_unique<Node>();
        const size_t start = i_;
        while (i_ < text_.size() && isNameChar(text_[i_])) ++i_;
        if (i_ > start) node->tag = text_.substr(start, i_ - start);

        while (i_ < text_.size()) {
            const char c = text_[i_];
            if (c == '.') {
                ++i_;
                std::string name = readIdent();
                if (name.empty()) return nullptr;
                node->classes.push_back(std::move(name));
            } else if (c == '#') {
                ++i_;
                node->id = readIdent();
                if (node->id.empty()) return nullptr;
            } else if (c == '[') {
                if (!parseAttributes(node.get())) return nullptr;
            } else if (c == '*') {
                ++i_;
                const int count = readNumber();
                if (count <= 0) return nullptr;
                node->repeat = std::min(count, static_cast<int>(kMaxRepeat));
            } else if (c == '{') {
                if (!parseText(node.get())) return nullptr;
            } else {
                break;
            }
        }
        if (node->tag.empty()) {
            if (node->classes.empty() && node->id.empty()) return nullptr;
            node->tag = "div";
        }
        return node;
    }

    const std::string &text_;
    size_t i_ = 0;
};

struct RenderState {
    std::string out;
    std::vector<size_t> emptyElements;
};

std::string attributesFor(const Node &node) {
    std::string attrs;
    if (!node.id.empty()) attrs += " id=\"" + node.id + "\"";
    if (!node.classes.empty()) {
        std::string classes;
        for (const std::string &name : node.classes) {
            if (!classes.empty()) classes.push_back(' ');
            classes += name;
        }
        attrs += " class=\"" + classes + "\"";
    }
    for (const Attr &attribute : node.attributes) {
        attrs += " " + attribute.name;
        if (attribute.hasValue) attrs += "=\"" + attribute.value + "\"";
    }
    return attrs;
}

void renderNode(const Node &node, int depth, bool leadingNewline, const std::string &unit,
                const std::string &baseIndent, RenderState &state) {
    for (int repetition = 0; repetition < node.repeat; ++repetition) {
        if (leadingNewline || repetition > 0) {
            state.out.push_back('\n');
            state.out += baseIndent;
            for (int level = 0; level < depth; ++level) state.out += unit;
        }
        const std::string attrs = attributesFor(node);
        if (isVoidTag(node.tag)) {
            state.out += "<" + node.tag + attrs + ">";
            continue;
        }
        state.out += "<" + node.tag + attrs + ">";
        const bool hasContent = !node.children.empty() || !node.text.empty();
        if (!hasContent) {
            state.emptyElements.push_back(state.out.size());
            state.out += "</" + node.tag + ">";
            continue;
        }
        if (!node.text.empty() && node.children.empty()) {
            state.out += node.text;
            state.out += "</" + node.tag + ">";
            continue;
        }
        if (!node.text.empty()) state.out += node.text;
        for (size_t i = 0; i < node.children.size(); ++i) {
            renderNode(*node.children[i], depth + 1, true, unit, baseIndent, state);
        }
        state.out.push_back('\n');
        state.out += baseIndent;
        for (int level = 0; level < depth; ++level) state.out += unit;
        state.out += "</" + node.tag + ">";
    }
}

EmmetExpansion boilerplate(const std::string &indent, int tabSize, bool insertSpaces) {
    const std::string unit = indentUnit(tabSize, insertSpaces);
    EmmetExpansion result;
    result.ok = true;
    std::string &out = result.text;
    out += "<!DOCTYPE html>";
    out += "\n" + indent + "<html lang=\"en\">";
    out += "\n" + indent + unit + "<head>";
    out += "\n" + indent + unit + unit + "<meta charset=\"UTF-8\">";
    out += "\n" + indent + unit + unit +
           "<meta name=\"viewport\" content=\"width=device-width, initial-scale=1.0\">";
    out += "\n" + indent + unit + unit + "<title>Document</title>";
    out += "\n" + indent + unit + "</head>";
    out += "\n" + indent + unit + "<body>";
    out += "\n" + indent + unit + unit;
    result.caret = out.size();
    out += "\n" + indent + unit + "</body>";
    out += "\n" + indent + "</html>";
    return result;
}

}  // namespace

bool looksLikeEmmetAbbreviation(const std::string &text) {
    if (text.empty() || text.size() > 200) return false;
    if (text.find('\n') != std::string::npos || text.find('\r') != std::string::npos ||
        text.find('\t') != std::string::npos || text.find(' ') != std::string::npos) {
        return false;
    }
    const char first = text.front();
    if (!std::isalpha(static_cast<unsigned char>(first)) && first != '.' && first != '#' &&
        first != '!') {
        return false;
    }
    return true;
}

EmmetExpansion expandEmmet(const std::string &abbreviation, const std::string &lineIndent,
                           int tabSize, bool insertSpaces) {
    EmmetExpansion result;
    std::string text = abbreviation;
    while (!text.empty() && (text.back() == ' ' || text.back() == '\t')) text.pop_back();
    if (text.empty()) return result;
    if (text == "!") return boilerplate(lineIndent, tabSize, insertSpaces);
    if (!looksLikeEmmetAbbreviation(text)) return result;

    Parser parser(text);
    std::unique_ptr<Node> root = parser.parse();
    if (!root || root->children.empty()) return result;

    const std::string unit = indentUnit(tabSize, insertSpaces);
    RenderState state;
    for (size_t i = 0; i < root->children.size(); ++i) {
        renderNode(*root->children[i], 0, i > 0, unit, lineIndent, state);
    }
    if (state.out.empty()) return result;
    result.ok = true;
    result.text = std::move(state.out);
    result.caret = state.emptyElements.empty() ? result.text.size()
                                               : state.emptyElements.back();
    return result;
}

}  // namespace nc
