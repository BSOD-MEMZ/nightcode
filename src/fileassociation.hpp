// NightCode - per-user file associations and file-type icons.
//
// Registration is deliberately per-user (HKCU\Software\Classes); it makes
// NightCode appear in "Open with" and registers a ProgID with its own icon and
// open command. It does not silently steal the default handler for extensions
// where another application is already the default.
#pragma once

#include <windows.h>

#include <string>
#include <vector>

namespace nc {

struct FileAssociation {
    const wchar_t *extension;  // without the dot, lower-case
    const wchar_t *description;
};

const std::vector<FileAssociation> &fileAssociations();

// Returns the lower-case extension of `path` (without the leading dot), or an
// empty string. Handles dotfiles such as ".gitignore" as "gitignore".
std::wstring fileExtension(const std::wstring &path);

// Absolute path of the generated .ico for an extension, or empty when there is
// no type-specific icon.
std::wstring fileIconPath(const std::wstring &assetDir, const std::wstring &extension);

// Loads (and caches) a file-type icon. Returns nullptr when there is no asset.
HICON fileTypeIcon(const std::wstring &assetDir, const std::wstring &extension, int sizePx);

// Writes the per-user associations. `exePath` should be the full path of the
// running NightCode.exe; `assetDir` is the directory containing icons/ and
// fileicons/. Returns false and fills `error` on the first failed registry
// operation.
bool registerFileAssociations(const std::wstring &exePath, const std::wstring &assetDir,
                              std::wstring *error);

}  // namespace nc
