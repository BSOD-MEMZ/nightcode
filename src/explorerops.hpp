// NightCode - Explorer file operations.
//
// The pure filesystem half of VS Code's explorer actions (`explorer.newFile`,
// `explorer.newFolder`, `renameFile`, `moveFileToTrash`): name validation,
// creating files/folders, renaming and deleting. The recycle-bin move lives in
// main.cpp because SHFileOperationW is a shell call and the tests link only the
// filesystem half (tests/explorerops_test.cpp).
#pragma once

#include <string>

namespace nc {

enum class ExplorerNameStatus {
    Ok,
    Empty,
    StartsWithSlash,
    Exists,
    Invalid,
    WarningWhitespace,
};

// Mirrors fileActions.ts validateFileName(): trim tabs, drop trailing slashes,
// reject empty names and a leading slash, reject a child that already exists
// (unless it is the item being renamed), reject a segment with Windows-invalid
// characters or a reserved device name. Relative paths with '/' or '\' are
// allowed (VS Code lets "sub/file.txt" create a nested file). `status` receives
// WarningWhitespace when the name is otherwise valid but has leading/trailing
// whitespace.
ExplorerNameStatus validateExplorerName(const std::wstring &name, const std::wstring &parentDir,
                                        const std::wstring &currentPath,
                                        std::wstring *normalized = nullptr);

// Joins without resolving; the caller has validated the name. Accepts either
// slash style in `name` and stores the result with backslashes.
std::wstring explorerJoinPath(const std::wstring &parentDir, const std::wstring &name);

// Creates the target and (for a nested path) its intermediate folders. Refuses
// an existing target. `error` is an English diagnostic for the notification.
bool createExplorerItem(const std::wstring &parentDir, const std::wstring &name, bool folder,
                        std::wstring &outPath, std::wstring &error);

// Renames/moves `oldPath` to `parentDir\name` with MoveFileExW (no overwrite).
bool renameExplorerItem(const std::wstring &oldPath, const std::wstring &name,
                        std::wstring &outPath, std::wstring &error);

// Deletes a file or directory tree without using the recycle bin.
bool deleteExplorerItem(const std::wstring &path, std::wstring &error);

}  // namespace nc
