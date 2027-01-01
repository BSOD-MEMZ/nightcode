// NightCode - the Explorer's "No Folder Opened" view (VS Code's EmptyView).
//
// VS Code registers the welcome content of `workbench.explorer.emptyView` in
// src/vs/workbench/contrib/files/browser/explorerViewlet.ts (1.148.0, lines
// 287-350) and every other provider contributes `viewsWelcome` entries for the
// `explorer` view. `ViewWelcomeController.render()` (parts/views/viewPane.ts
// 205-280) turns each non-empty line of a content string into either a button
// (a line that is a single [label](href) link) or a paragraph whose inline
// links stay clickable.
//
// This module holds that content model with no Win32 dependency so the parsing
// and the block order are unit tested (tests/emptyview_test.cpp):
//   - core EmptyView: noFolderHelp / noFolderButEditorsHelp
//   - built-in Git extension: cloneRepository, learnMore
//   - the C# DevKit explorer welcome (captured from the reference screenshot)
#ifndef NIGHTCODE_EMPTYVIEW_HPP
#define NIGHTCODE_EMPTYVIEW_HPP

#include <string>
#include <vector>

namespace nc {

// One node of VS Code's parseLinkedText() (base/common/linkedText.ts):
// either plain text or `[label](href 'title')`.
struct LinkedTextNode {
    bool link = false;
    std::wstring text;   // displayed label, or the plain text
    std::wstring href;   // command:... or https://..., empty for text
    std::wstring title;  // optional tooltip in quotes after the href
};

// Splits one line into text and link nodes. Unbalanced brackets stay literal.
std::vector<LinkedTextNode> parseLinkedText(const std::wstring &line);

// Renders `{0}` style placeholders in `templateText`.
std::wstring expandPlaceholders(const std::wstring &templateText,
                                const std::vector<std::wstring> &values);

enum class WelcomeItemKind { Paragraph, Button };

// One rendered line of the welcome content (ViewWelcomeController.render):
// a button when the line is a single link, otherwise a paragraph with runs.
struct WelcomeItem {
    WelcomeItemKind kind = WelcomeItemKind::Paragraph;
    std::vector<LinkedTextNode> nodes;  // paragraph runs
    std::wstring label;                 // button label
    std::wstring href;                  // button target
    std::wstring title;                 // button tooltip
};

// The complete content list for the Explorer EmptyView. `editorsOpen` is
// VS Code's `editorIsOpen` context key: the welcome page itself is an editor, so
// a default launch uses the longer noFolderButEditorsHelp variant.
std::vector<WelcomeItem> explorerEmptyWelcome(bool editorsOpen, bool hasRepository);

}  // namespace nc

#endif
