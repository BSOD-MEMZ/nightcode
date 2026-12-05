// NightCode - a small Emmet implementation for HTML.
//
// VS Code bundles Emmet ("Emmet: Expand Abbreviation"). NightCode expands the
// most-used HTML subset on Tab:
//
//   !                     -> HTML5 boilerplate
//   div                   -> <div></div>
//   div.card#main         -> <div id="main" class="card"></div>
//   ul>li*3               -> nested list with three items
//   a[href="/x"]          -> attributes from brackets
//   p{hello}              -> text content
//   div>p+span            -> sibling, div>p>span child
//
// The parser and renderer are pure (no Win32) so tests/emmet_test.cpp covers the
// expansion and the caret position.
#pragma once

#include <cstddef>
#include <string>

namespace nc {

struct EmmetExpansion {
    bool ok = false;
    // The replacement text. The caller deletes the abbreviation and inserts this.
    std::string text;
    // Byte offset inside `text` where the caret belongs (inside the last empty
    // element, like Emmet's implicit $0).
    size_t caret = 0;
};

// True when `text` looks like something Emmet could parse (used to decide whether
// Tab should expand instead of inserting a tab).
bool looksLikeEmmetAbbreviation(const std::string &text);

// Expands one abbreviation. `lineIndent` is the indentation of the line the
// abbreviation sits on; nested lines are indented one `tabSize` step deeper.
EmmetExpansion expandEmmet(const std::string &abbreviation, const std::string &lineIndent,
                           int tabSize, bool insertSpaces);

}  // namespace nc
