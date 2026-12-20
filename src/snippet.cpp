#include "snippet.hpp"

#include <algorithm>
#include <climits>
#include <cstddef>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace nc {
namespace {

// Guards the recursive parser and emitter against stack overflow on hostile
// templates. Real snippets are nowhere near this deep.
constexpr int kMaxNesting = 256;

struct Node {
    enum class Kind { Text, Placeholder, Choice, Variable };

    Kind kind = Kind::Text;
    std::string text;  // Text value, or the variable name for Kind::Variable.
    int index = 0;     // Placeholder index.
    bool hasDefault = false;  // Variable was written ${NAME:...} (even if empty).
    std::vector<std::unique_ptr<Node>> children;  // Placeholder/variable default.
    std::vector<std::string> options;             // Choice options.
};

using NodePtr = std::unique_ptr<Node>;

bool isDigit(char c) {
    return c >= '0' && c <= '9';
}

bool isVariableStart(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_';
}

bool isVariableChar(char c) {
    return isVariableStart(c) || isDigit(c);
}

void appendText(std::vector<NodePtr> &nodes, const std::string &value) {
    if (value.empty()) return;
    if (!nodes.empty() && nodes.back()->kind == Node::Kind::Text) {
        nodes.back()->text += value;
        return;
    }
    auto node = std::make_unique<Node>();
    node->kind = Node::Kind::Text;
    node->text = value;
    nodes.push_back(std::move(node));
}

// Recursive-descent parser for the TextMate snippet grammar. Unlike VS Code's
// error-tolerant parser (which turns a half-written construct back into literal
// text) this one rejects a construct that started but did not finish, so a
// caller can tell the user why the snippet was not expanded.
class Parser {
public:
    explicit Parser(const std::string &text) : text_(text) {}

    bool parse(std::vector<NodePtr> &nodes) {
        return parseSequence(nodes, false, 0);
    }

    const std::string &error() const { return error_; }

private:
    bool fail(const std::string &message, size_t at) {
        if (error_.empty()) {
            error_ = message + " at byte " + std::to_string(at);
        }
        return false;
    }

    // Parses text until EOF, or until an unescaped '}' when stopAtCloseBrace is
    // set (in which case the '}' is left for the caller to consume). `opener`
    // is the byte offset of the construct whose default is being parsed, used
    // for the "unterminated" message.
    bool parseSequence(std::vector<NodePtr> &nodes, bool stopAtCloseBrace, size_t opener) {
        while (pos_ < text_.size()) {
            const char c = text_[pos_];
            if (c == '}') {
                if (stopAtCloseBrace) return true;
                // A lone '}' outside a construct is ordinary text, as in VS
                // Code. Escaping it is only needed inside a default/choice.
                appendText(nodes, "}");
                ++pos_;
                continue;
            }
            if (c == '\\') {
                if (pos_ + 1 < text_.size()) {
                    const char next = text_[pos_ + 1];
                    if (next == '$' || next == '}' || next == '\\') {
                        appendText(nodes, std::string(1, next));
                        pos_ += 2;
                    } else {
                        // Only those three characters are escapable. Keep the
                        // backslash and let the next byte be parsed normally.
                        appendText(nodes, "\\");
                        ++pos_;
                    }
                } else {
                    appendText(nodes, "\\");
                    ++pos_;
                }
                continue;
            }
            if (c == '$') {
                if (!parseDollar(nodes)) return false;
                continue;
            }
            // Everything else, including all non-ASCII bytes, is literal.
            appendText(nodes, std::string(1, c));
            ++pos_;
        }
        if (stopAtCloseBrace) {
            return fail("unterminated placeholder or variable default (missing '}')", opener);
        }
        return true;
    }

    // pos_ points at '$'.
    bool parseDollar(std::vector<NodePtr> &nodes) {
        const size_t start = pos_;
        if (pos_ + 1 >= text_.size()) {
            appendText(nodes, "$");
            ++pos_;
            return true;
        }
        const char next = text_[pos_ + 1];
        if (isDigit(next)) {
            pos_ = start + 1;
            int index = 0;
            if (!parseIndex(index)) return false;
            auto placeholder = std::make_unique<Node>();
            placeholder->kind = Node::Kind::Placeholder;
            placeholder->index = index;
            nodes.push_back(std::move(placeholder));
            return true;
        }
        if (isVariableStart(next)) {
            pos_ = start + 1;
            std::string name;
            while (pos_ < text_.size() && isVariableChar(text_[pos_])) {
                name.push_back(text_[pos_]);
                ++pos_;
            }
            auto variable = std::make_unique<Node>();
            variable->kind = Node::Kind::Variable;
            variable->text = std::move(name);
            nodes.push_back(std::move(variable));
            return true;
        }
        if (next == '{') {
            pos_ = start + 2;
            return parseBraced(nodes, start);
        }
        // A '$' that does not start a construct is literal text (VS Code's
        // fallback), which also keeps "$$1" working.
        appendText(nodes, "$");
        ++pos_;
        return true;
    }

    // Consumes the digits at pos_ and checks them against INT_MAX.
    bool parseIndex(int &index) {
        const size_t start = pos_;
        long long value = 0;
        while (pos_ < text_.size() && isDigit(text_[pos_])) {
            value = value * 10 + (text_[pos_] - '0');
            if (value > INT_MAX) return fail("tabstop index is too large", start);
            ++pos_;
        }
        if (pos_ == start) return fail("expected a tabstop index", start);
        index = static_cast<int>(value);
        return true;
    }

    // pos_ is just past "${"; `opener` points at the '$'.
    bool parseBraced(std::vector<NodePtr> &nodes, size_t opener) {
        if (pos_ >= text_.size()) {
            return fail("unterminated '${' (expected a tabstop index or variable name)", opener);
        }
        const char first = text_[pos_];
        if (isDigit(first)) {
            int index = 0;
            if (!parseIndex(index)) return false;
            if (pos_ >= text_.size()) {
                return fail("unterminated placeholder (expected '}', ':' or '|')", opener);
            }
            const char delimiter = text_[pos_];
            if (delimiter == '}') {
                ++pos_;
                auto placeholder = std::make_unique<Node>();
                placeholder->kind = Node::Kind::Placeholder;
                placeholder->index = index;
                nodes.push_back(std::move(placeholder));
                return true;
            }
            if (delimiter == ':') {
                ++pos_;
                auto placeholder = std::make_unique<Node>();
                placeholder->kind = Node::Kind::Placeholder;
                placeholder->index = index;
                if (depth_ >= kMaxNesting) {
                    return fail("snippet nesting is deeper than " + std::to_string(kMaxNesting) +
                                    " levels",
                                opener);
                }
                ++depth_;
                const bool ok = parseSequence(placeholder->children, true, opener);
                --depth_;
                if (!ok) return false;
                ++pos_;  // consume the closing '}'
                nodes.push_back(std::move(placeholder));
                return true;
            }
            if (delimiter == '|') {
                if (index == 0) {
                    return fail("a choice is not valid for the final tabstop $0", opener);
                }
                return parseChoice(nodes, index, opener);
            }
            if (delimiter == '/') {
                return fail("snippet transformation syntax (${.../.../...}) is not supported",
                            opener);
            }
            return fail("expected '}', ':' or '|' after tabstop index " + std::to_string(index),
                        pos_);
        }
        if (isVariableStart(first)) {
            std::string name;
            while (pos_ < text_.size() && isVariableChar(text_[pos_])) {
                name.push_back(text_[pos_]);
                ++pos_;
            }
            if (pos_ >= text_.size()) {
                return fail("unterminated variable (expected '}' or ':')", opener);
            }
            const char delimiter = text_[pos_];
            if (delimiter == '}') {
                ++pos_;
                auto variable = std::make_unique<Node>();
                variable->kind = Node::Kind::Variable;
                variable->text = std::move(name);
                nodes.push_back(std::move(variable));
                return true;
            }
            if (delimiter == ':') {
                ++pos_;
                auto variable = std::make_unique<Node>();
                variable->kind = Node::Kind::Variable;
                variable->text = std::move(name);
                variable->hasDefault = true;
                if (depth_ >= kMaxNesting) {
                    return fail("snippet nesting is deeper than " + std::to_string(kMaxNesting) +
                                    " levels",
                                opener);
                }
                ++depth_;
                const bool ok = parseSequence(variable->children, true, opener);
                --depth_;
                if (!ok) return false;
                ++pos_;  // consume the closing '}'
                nodes.push_back(std::move(variable));
                return true;
            }
            if (delimiter == '/') {
                return fail("snippet transformation syntax (${.../.../...}) is not supported",
                            opener);
            }
            return fail("expected '}' or ':' after variable name " + name, pos_);
        }
        return fail("expected a tabstop index or variable name after '${'", pos_);
    }

    // pos_ points at the '|' that opens the choice. The first option is what a
    // static expansion inserts; the others are parsed only to validate them.
    bool parseChoice(std::vector<NodePtr> &nodes, int index, size_t opener) {
        ++pos_;
        std::vector<std::string> options;
        std::string current;
        while (true) {
            if (pos_ >= text_.size()) {
                return fail("unterminated choice (missing '|}')", opener);
            }
            const char c = text_[pos_];
            if (c == '\\') {
                if (pos_ + 1 < text_.size() &&
                    (text_[pos_ + 1] == ',' || text_[pos_ + 1] == '|' ||
                     text_[pos_ + 1] == '\\')) {
                    current.push_back(text_[pos_ + 1]);
                    pos_ += 2;
                } else {
                    // Inside choices only ',', '|' and '\' are escapable; the
                    // backslash stays and the next byte is read normally.
                    current.push_back('\\');
                    ++pos_;
                }
                continue;
            }
            if (c == ',') {
                if (current.empty()) {
                    return fail("empty option in choice", pos_);
                }
                options.push_back(std::move(current));
                current.clear();
                ++pos_;
                continue;
            }
            if (c == '|') {
                if (current.empty()) {
                    return fail("empty option in choice", pos_);
                }
                options.push_back(std::move(current));
                current.clear();
                ++pos_;
                if (pos_ >= text_.size() || text_[pos_] != '}') {
                    return fail("expected '}' after the choice's closing '|'", pos_);
                }
                ++pos_;
                auto placeholder = std::make_unique<Node>();
                placeholder->kind = Node::Kind::Placeholder;
                placeholder->index = index;
                auto choice = std::make_unique<Node>();
                choice->kind = Node::Kind::Choice;
                choice->options = std::move(options);
                placeholder->children.push_back(std::move(choice));
                nodes.push_back(std::move(placeholder));
                return true;
            }
            // Any other byte, including '}' and non-ASCII, is option text.
            current.push_back(c);
            ++pos_;
        }
    }

    const std::string &text_;
    size_t pos_ = 0;
    int depth_ = 0;
    std::string error_;
};

struct MasterTable {
    // First placeholder of each index that has default content (a placeholder
    // default or a choice). Every occurrence of that index mirrors these
    // children. Index 0 is intentionally absent: the final tabstop is not
    // mirrored in VS Code.
    std::map<int, const std::vector<NodePtr> *> byIndex;
    bool anyPlaceholder = false;
    bool hasFinalTabstop = false;
};

void collectMasters(const std::vector<NodePtr> &nodes, MasterTable &table) {
    for (const NodePtr &node : nodes) {
        if (node->kind == Node::Kind::Placeholder) {
            table.anyPlaceholder = true;
            if (node->index == 0) {
                table.hasFinalTabstop = true;
            } else if (!node->children.empty() &&
                       table.byIndex.find(node->index) == table.byIndex.end()) {
                table.byIndex.emplace(node->index, &node->children);
            }
        }
        if (node->kind == Node::Kind::Placeholder || node->kind == Node::Kind::Variable) {
            collectMasters(node->children, table);
        }
    }
}

// Returns std::nullopt when the variable is unset; a default then applies.
// TM_SELECTED_TEXT and TM_CURRENT_WORD are unset when empty, matching VS Code's
// SelectionBasedVariableResolver; the remaining known variables are defined
// even with an empty value.
std::optional<std::string> variableValue(const std::string &name,
                                         const SnippetContext &context) {
    if (name == "TM_SELECTED_TEXT") {
        if (context.selectedText.empty()) return std::nullopt;
        return context.selectedText;
    }
    if (name == "TM_CURRENT_LINE") return context.currentLine;
    if (name == "TM_CURRENT_WORD") {
        if (context.currentWord.empty()) return std::nullopt;
        return context.currentWord;
    }
    if (name == "TM_FILENAME") return context.filename;
    if (name == "TM_FILENAME_BASE") return context.filenameBase;
    if (name == "TM_DIRECTORY") return context.directory;
    if (name == "TM_FILEPATH") return context.filepath;
    if (name == "TM_LINE_INDEX") return std::to_string(context.lineIndex);
    if (name == "TM_LINE_NUMBER") return std::to_string(context.lineNumber);
    return std::nullopt;
}

class Emitter {
public:
    Emitter(const SnippetContext &context, const MasterTable &masters)
        : context_(context), masters_(masters) {}

    bool run(const std::vector<NodePtr> &root) {
        if (!emitNodes(root)) return false;
        // 0 is the final tabstop and always comes last in navigation order.
        const auto zero = std::find(order_.begin(), order_.end(), 0);
        if (zero != order_.end()) {
            order_.erase(zero);
            order_.push_back(0);
        }
        expansion_.tabstopOrder = order_;
        expansion_.finalIndex = 0;
        return true;
    }

    SnippetExpansion take() { return std::move(expansion_); }
    const std::string &error() const { return error_; }

private:
    bool fail(const std::string &message) {
        if (error_.empty()) error_ = message;
        return false;
    }

    bool append(const std::string &value) {
        if (value.empty()) return true;
        if (expansion_.text.size() + value.size() > static_cast<size_t>(INT_MAX)) {
            return fail("expanded snippet exceeds the maximum supported size");
        }
        expansion_.text += value;
        return true;
    }

    int offset() const { return static_cast<int>(expansion_.text.size()); }

    void rememberTabstop(int index) {
        if (std::find(order_.begin(), order_.end(), index) == order_.end()) {
            order_.push_back(index);
        }
    }

    bool emitNodes(const std::vector<NodePtr> &nodes) {
        for (const NodePtr &node : nodes) {
            if (!emitNode(*node)) return false;
        }
        return true;
    }

    bool emitNode(const Node &node) {
        switch (node.kind) {
            case Node::Kind::Text:
                return append(node.text);
            case Node::Kind::Choice:
                return append(node.options.empty() ? std::string() : node.options.front());
            case Node::Kind::Variable: {
                if (const std::optional<std::string> value =
                        variableValue(node.text, context_)) {
                    return append(*value);
                }
                // An unset variable falls back to its default, which may itself
                // contain placeholders and variables.
                if (node.hasDefault) return emitNodes(node.children);
                return true;
            }
            case Node::Kind::Placeholder: {
                if (node.index > 0) {
                    if (std::find(active_.begin(), active_.end(), node.index) != active_.end()) {
                        return fail("recursive placeholder default for tabstop " +
                                    std::to_string(node.index));
                    }
                    if (active_.size() >= static_cast<size_t>(kMaxNesting)) {
                        return fail("snippet expansion is nested too deeply");
                    }
                }
                const std::vector<NodePtr> *children = &node.children;
                if (node.index > 0) {
                    const auto master = masters_.byIndex.find(node.index);
                    if (master != masters_.byIndex.end()) children = master->second;
                }
                if (node.index > 0) active_.push_back(node.index);
                const int start = offset();
                const size_t rangeIndex = expansion_.ranges.size();
                expansion_.ranges.push_back(SnippetRange{node.index, start, start});
                rememberTabstop(node.index);
                const bool ok = emitNodes(*children);
                expansion_.ranges[rangeIndex].end = offset();
                if (node.index > 0) active_.pop_back();
                return ok;
            }
        }
        return false;
    }

    const SnippetContext &context_;
    const MasterTable &masters_;
    SnippetExpansion expansion_;
    std::vector<int> order_;
    std::vector<int> active_;  // Placeholder indexes being expanded (cycle guard).
    std::string error_;
};

bool failExpansion(SnippetExpansion &out, std::string *error, const std::string &message) {
    out = SnippetExpansion{};
    if (error != nullptr) *error = message;
    return false;
}

}  // namespace

bool expandSnippet(const std::string &templateText, const SnippetContext &context,
                   SnippetExpansion &out, std::string *error) {
    Parser parser(templateText);
    std::vector<NodePtr> root;
    if (!parser.parse(root)) {
        return failExpansion(out, error, parser.error());
    }

    MasterTable masters;
    collectMasters(root, masters);

    // VS Code's insertFinalTabstop: placeholders without an explicit $0 get an
    // empty final tabstop at the very end. This happens at parse time, before
    // variables are resolved, so a placeholder hidden in a resolved variable's
    // default still counts.
    if (masters.anyPlaceholder && !masters.hasFinalTabstop) {
        auto finalTabstop = std::make_unique<Node>();
        finalTabstop->kind = Node::Kind::Placeholder;
        finalTabstop->index = 0;
        root.push_back(std::move(finalTabstop));
    }

    Emitter emitter(context, masters);
    if (!emitter.run(root)) {
        return failExpansion(out, error, emitter.error());
    }

    out = emitter.take();
    if (error != nullptr) error->clear();
    return true;
}

}  // namespace nc
