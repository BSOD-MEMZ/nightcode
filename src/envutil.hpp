// NightCode - process environment and install-location helpers.
//
// chatsessions, editorstate and extensions each carried private copies of
// these. Header-only on purpose: pulling shellutil.cpp into a test binary
// would drag the font/Seti machinery with it, and these two helpers need
// nothing but the Win32 API.
#pragma once

#include <windows.h>
#include <shlwapi.h>

#include <filesystem>
#include <string>

namespace nc {
namespace envutil {

// The value of an environment variable, trusting only the count the second
// call reports (the editorstate variant, which was the robust one).
inline std::wstring envString(const wchar_t *name) {
    const DWORD needed = GetEnvironmentVariableW(name, nullptr, 0);
    if (needed == 0) return {};
    std::wstring value(needed, L'\0');
    const DWORD written = GetEnvironmentVariableW(name, value.data(), needed);
    if (written == 0) return {};
    value.resize(written);
    return value;
}

// The directory the exe runs from.
inline std::filesystem::path executableDirectory() {
    wchar_t module[MAX_PATH]{};
    GetModuleFileNameW(nullptr, module, MAX_PATH);
    PathRemoveFileSpecW(module);
    return std::filesystem::path(module);
}

}  // namespace envutil
}  // namespace nc
