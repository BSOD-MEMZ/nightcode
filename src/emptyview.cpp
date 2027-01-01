// NightCode - Explorer EmptyView content (see emptyview.hpp).
#include "emptyview.hpp"

#include <cwctype>

#include "i18n.hpp"

namespace nc {
namespace {

bool isSpace(wchar_t ch) {
    return ch == L' ' || ch == L'\t' || ch == L'\r' || ch == L'\n';
}

std::wstring trim(const std::wstring &text) {
    size_t start = 0;
    size_t end = text.size();
    while (start < end && isSpace(text[start])) ++start;
    while (end > start && isSpace(text[end - 1])) --end;
    return text.substr(start, end - start);
}

// parseLinkedText() from src/vs/base/common/linkedText.ts: scan for `[`, take
// the text up to the matching `]`, then require `(href)` or `(href 'title')`.
// Anything that does not match stays in the plain-text run.
void parseInto(const std::wstring &line, std::vector<LinkedTextNode> *out) {
    std::wstring text;
    size_t i = 0;
    const size_t n = line.size();
    auto flush = [&] {
        if (!text.empty()) {
            LinkedTextNode node;
            node.text = std::move(text);
            out->push_back(std::move(node));
            text.clear();
        }
    };
    while (i < n) {
        if (line[i] != L'[') {
            text.push_back(line[i++]);
            continue;
        }
        const size_t closeBracket = line.find(L']', i + 1);
        if (closeBracket == std::wstring::npos || closeBracket + 1 >= n ||
            line[closeBracket + 1] != L'(') {
            text.push_back(line[i++]);
            continue;
        }
        const size_t closeParen = line.find(L')', closeBracket + 2);
        if (closeParen == std::wstring::npos) {
            text.push_back(line[i++]);
            continue;
        }
        const std::wstring label = line.substr(i + 1, closeBracket - i - 1);
        const std::wstring inner = trim(line.substr(closeBracket + 2, closeParen - closeBracket - 2));
        if (label.empty() || inner.empty()) {
            text.push_back(line[i++]);
            continue;
        }
        // `href 'title'` or `href "title"`.
        std::wstring href = inner;
        std::wstring title;
        const size_t space = inner.find_first_of(L" \t'\"");
        if (space != std::wstring::npos) {
            href = inner.substr(0, space);
            std::wstring rest = trim(inner.substr(space));
            if (rest.size() >= 2 && (rest.front() == L'\'' || rest.front() == L'"') &&
                rest.back() == rest.front()) {
                title = rest.substr(1, rest.size() - 2);
            }
        }
        if (href.empty()) {
            text.push_back(line[i++]);
            continue;
        }
        flush();
        LinkedTextNode node;
        node.link = true;
        node.text = label;
        node.href = href;
        node.title = title;
        out->push_back(std::move(node));
        i = closeParen + 1;
    }
    flush();
}

// One content string -> its rendered lines, exactly as
// ViewWelcomeController.render() walks `content.split('\n')`.
void appendContent(const wchar_t *content, std::vector<WelcomeItem> *out) {
    const std::wstring text = content;
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find(L'\n', start);
        if (end == std::wstring::npos) end = text.size();
        const std::wstring line = trim(text.substr(start, end - start));
        if (!line.empty()) {
            std::vector<LinkedTextNode> nodes;
            parseInto(line, &nodes);
            WelcomeItem item;
            if (nodes.size() == 1 && nodes[0].link) {
                item.kind = WelcomeItemKind::Button;
                item.label = nodes[0].text;
                item.href = nodes[0].href;
                item.title = nodes[0].title;
            } else {
                item.kind = WelcomeItemKind::Paragraph;
                item.nodes = std::move(nodes);
            }
            out->push_back(std::move(item));
        }
        if (end == text.size()) break;
        start = end + 1;
    }
}

}  // namespace

std::vector<LinkedTextNode> parseLinkedText(const std::wstring &line) {
    std::vector<LinkedTextNode> nodes;
    parseInto(line, &nodes);
    return nodes;
}

std::wstring expandPlaceholders(const std::wstring &templateText,
                                const std::vector<std::wstring> &values) {
    std::wstring out = templateText;
    for (size_t i = 0; i < values.size(); ++i) {
        const std::wstring slot = L"{" + std::to_wstring(i) + L"}";
        const size_t at = out.find(slot);
        if (at != std::wstring::npos) out.replace(at, slot.size(), values[i]);
    }
    return out;
}

std::vector<WelcomeItem> explorerEmptyWelcome(bool editorsOpen, bool hasRepository) {
    std::vector<WelcomeItem> items;
    const std::wstring openFolder = L"[" + std::wstring(T(Str::EmptyViewOpenFolder)) +
                                    L"](command:vscode.openFolder)";
    const std::wstring addFolder = L"[" + std::wstring(T(Str::EmptyViewAddFolder)) +
                                   L"](command:workbench.action.addRootFolder)";
    const std::wstring core =
        editorsOpen
            ? expandPlaceholders(T(Str::EmptyViewNoFolderEditorsHelp), {openFolder, addFolder})
            : expandPlaceholders(T(Str::EmptyViewNoFolderHelp), {openFolder});
    appendContent(core.c_str(), &items);
    // ext:git/package.json viewsWelcome for the `explorer` view: both have
    // `when: config.git.enabled && git.state == initialized && scm.providerCount == 0`.
    if (!hasRepository) {
        appendContent(T(Str::EmptyViewCloneRepositoryContent), &items);
        appendContent(T(Str::EmptyViewLearnMoreContent), &items);
        appendContent(T(Str::EmptyViewDotnetContent), &items);
    }
    return items;
}

}  // namespace nc
