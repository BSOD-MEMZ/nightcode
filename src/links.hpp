// NightCode - editor link detection.
//
// VS Code underlines links while Ctrl is held and opens them on Ctrl+Click.
// Two sources feed that:
//   * the URL scanner every editor has (editor/common/languages/linkComputer.ts),
//     which recognises http://, https:// and file:// URLs;
//   * document links from the language service: for HTML/XML that is the value of
//     src/href/... attributes, for Markdown `[text](target)`.
//
// This module is pure string work (no Win32) so it is unit tested; the shell
// fills indicators and opens the result.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

namespace nc {

struct EditorLink {
    size_t start = 0;  // byte offset into the line, inclusive
    size_t end = 0;    // byte offset into the line, exclusive
    std::string target;  // URL or path exactly as written
};

// Port of VS Code's LinkComputer state machine for one line of UTF-8 text.
std::vector<EditorLink> computeUrlLinks(const std::string &line);

// Attribute values that name a file: `<img src="...">`, `<a href="...">`.
// Only the value's own byte range is reported; resolution is the caller's job.
std::vector<EditorLink> computeHtmlLinks(const std::string &line);

// Markdown inline links: `[label](target)` and `<target>` autolinks. The range
// covers the target, not the label.
std::vector<EditorLink> computeMarkdownLinks(const std::string &line);

}  // namespace nc
