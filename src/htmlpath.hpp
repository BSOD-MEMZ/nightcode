// NightCode - HTML attribute path completion rules.
//
// VS Code's HTML language service completes filesystem paths inside attribute
// values (`html-language-features` -> `vscode-html-languageservice`,
// services/pathCompletion.ts + languageFacts/dataManager.ts). The rules are
// pure string logic, so they live here and are unit tested; the shell only adds
// the directory enumeration.
#pragma once

#include <string>
#include <vector>

namespace nc {

// True when the attribute takes a URL/path: `src` and `href` on any element,
// plus the tag/attribute table from dataManager.ts (`isPathAttribute`).
bool isPathAttribute(const std::string &tag, const std::string &attribute);

// False for absolute URLs, which never complete from disk: `http...`, `https...`
// and protocol-relative `//...` (pathCompletion.ts isCompletablePath).
bool isCompletablePath(const std::string &value);

// The directory part of the typed value, including its trailing slash. Empty
// when the value has no slash yet. "." and ".." are returned as typed.
std::string pathDirectoryPart(const std::string &valueBeforeCaret);

// The file-name part after the last slash (what the list filters on).
std::string pathFileNamePart(const std::string &valueBeforeCaret);

// Extension priorities for a tag/attribute pair (pathCompletion.ts
// getExtensionFilter): `<img src>` favours images, `<script src>` scripts,
// `<link rel=stylesheet>` stylesheets. Empty means no preference. Matching
// files sort first; non-matching files still appear (VS Code's filter is not
// exclusive).
std::vector<std::string> pathExtensionPriority(const std::string &tag,
                                               const std::string &attribute,
                                               const std::string &rel);

// True when `name` ends with one of `extensions` (case-insensitive).
bool hasExtension(const std::string &name, const std::vector<std::string> &extensions);

}  // namespace nc
