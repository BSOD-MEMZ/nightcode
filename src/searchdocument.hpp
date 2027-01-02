// NightCode - Search Editor result document.
//
// VS Code's Search Editor is not an untitled list of "path:line: preview"
// strings. Its results model is produced by searchEditorSerialization.ts:
//
//   N results - M files
//
//   <workspace-relative file>:
//     <line>: matching source line
//     <line>  context line
//
// The matching line uses ": " after a right-aligned source line number, while
// surrounding context uses two spaces. File headers are relative to the
// workspace and every file block is separated by a blank line. This module is
// Win32-free and keeps that format (plus the byte ranges to highlight) in one
// place so the shell and tests cannot drift from it.
#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include "searchview.hpp"

namespace nc {

constexpr int kSearchEditorDefaultContextLines = 1;

struct SearchDocumentOptions {
    // Workspace root used to make file headers relative. Empty keeps the full
    // path, matching VS Code's label service when no workspace is open.
    std::wstring root;
    int contextLines = kSearchEditorDefaultContextLines;
    bool limitHit = false;
};

struct SearchDocumentMatch {
    size_t offset = 0;  // byte offset in `text`
    size_t length = 0;
};

struct SearchDocument {
    std::string text;
    std::vector<SearchDocumentMatch> matches;
};

// Returns the UTF-8 contents of a result file. The shell passes open editors'
// buffers and a disk/encoding reader for everything else.
using SearchDocumentReader = std::function<bool(const std::wstring &, std::string *)>;

// Builds the search editor's result document. Files with no matches are
// skipped; every match's line is shown, with `contextLines` surrounding lines.
SearchDocument buildSearchDocument(const std::vector<SearchFileResult> &files,
                                   const SearchDocumentOptions &options,
                                   const SearchDocumentReader &reader);

// "Search: <query>" with VS Code's 12-character input truncation, or "Search"
// while the editor has no query yet.
std::wstring searchEditorTitle(const std::wstring &query);

// Workspace-relative path with Windows separators, as VS Code's file label
// formatter renders it.
std::wstring searchEditorLocationLabel(const std::wstring &root, const std::wstring &path);

// Parses one result/context line using the search-result extension's
// RESULT_LINE_REGEX (`  <n>: ` for a match, `  <n>  ` for context). Returns the
// source line and the byte offset where the source text starts; false for file
// headers, the summary, and blank lines.
bool parseSearchEditorResultLine(const std::string &line, int *sourceLine,
                                 int *metadataOffset);

}  // namespace nc
