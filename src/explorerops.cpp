#include "explorerops.hpp"

#include <windows.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <vector>

namespace nc {
namespace {

std::wstring lowerCase(std::wstring text) {
    for (wchar_t &c : text) c = static_cast<wchar_t>(std::towlower(c));
    return text;
}

bool samePath(const std::wstring &a, const std::wstring &b) {
    if (a.empty() || b.empty()) return false;
    return lowerCase(a) == lowerCase(b);
}

std::wstring trimTabs(std::wstring text) {
    size_t first = 0;
    while (first < text.size() && text[first] == L'\t') ++first;
    size_t last = text.size();
    while (last > first && text[last - 1] == L'\t') --last;
    return text.substr(first, last - first);
}

std::wstring normalizeName(const std::wstring &name) {
    std::wstring trimmed = trimTabs(name);
    while (!trimmed.empty() && (trimmed.back() == L'/' || trimmed.back() == L'\\')) {
        trimmed.pop_back();
    }
    for (wchar_t &c : trimmed) {
        if (c == L'/') c = L'\\';
    }
    return trimmed;
}

std::vector<std::wstring> splitName(const std::wstring &name) {
    std::vector<std::wstring> parts;
    size_t start = 0;
    for (size_t i = 0; i <= name.size(); ++i) {
        if (i == name.size() || name[i] == L'\\' || name[i] == L'/') {
            if (i > start) parts.push_back(name.substr(start, i - start));
            start = i + 1;
        }
    }
    return parts;
}

bool invalidSegmentChar(wchar_t c) {
    if (c < 32) return true;
    switch (c) {
        case L'<':
        case L'>':
        case L':':
        case L'"':
        case L'|':
        case L'?':
        case L'*':
        case L'/':
        case L'\\':
            return true;
        default:
            return false;
    }
}

bool reservedDeviceName(const std::wstring &segment) {
    std::wstring stem = segment;
    const size_t dot = stem.find(L'.');
    if (dot != std::wstring::npos) stem.resize(dot);
    stem = lowerCase(stem);
    while (!stem.empty() && stem.back() == L' ') stem.pop_back();
    if (stem == L"con" || stem == L"prn" || stem == L"aux" || stem == L"nul") return true;
    if (stem.size() == 4 &&
        (stem.rfind(L"com", 0) == 0 || stem.rfind(L"lpt", 0) == 0) &&
        stem[3] >= L'1' && stem[3] <= L'9') {
        return true;
    }
    return false;
}

bool hasWarningWhitespace(const std::vector<std::wstring> &parts) {
    for (const std::wstring &part : parts) {
        if (!part.empty() && (std::iswspace(part.front()) || std::iswspace(part.back()))) {
            return true;
        }
    }
    return false;
}

std::wstring normalizeForCompare(const std::wstring &path) {
    std::wstring text = path;
    for (wchar_t &c : text) {
        if (c == L'/') c = L'\\';
    }
    while (text.size() > 3 && text.back() == L'\\') text.pop_back();
    return lowerCase(text);
}

bool exists(const std::wstring &path) {
    std::error_code ec;
    return std::filesystem::exists(std::filesystem::path(path), ec);
}

}  // namespace

std::wstring explorerJoinPath(const std::wstring &parentDir, const std::wstring &name) {
    std::wstring cleaned = name;
    for (wchar_t &c : cleaned) {
        if (c == L'/') c = L'\\';
    }
    if (parentDir.empty()) return cleaned;
    if (parentDir.back() == L'\\' || parentDir.back() == L'/') return parentDir + cleaned;
    return parentDir + L"\\" + cleaned;
}

ExplorerNameStatus validateExplorerName(const std::wstring &name, const std::wstring &parentDir,
                                        const std::wstring &currentPath,
                                        std::wstring *normalized) {
    std::wstring wellFormed = normalizeName(name);
    if (normalized) *normalized = wellFormed;
    if (wellFormed.empty() || std::all_of(wellFormed.begin(), wellFormed.end(),
                                           [](wchar_t c) { return std::iswspace(c) != 0; })) {
        return ExplorerNameStatus::Empty;
    }
    if (wellFormed.front() == L'\\' || wellFormed.front() == L'/') {
        return ExplorerNameStatus::StartsWithSlash;
    }
    const std::vector<std::wstring> parts = splitName(wellFormed);
    if (parts.empty()) return ExplorerNameStatus::Invalid;
    for (const std::wstring &part : parts) {
        if (part == L"." || part == L"..") return ExplorerNameStatus::Invalid;
        for (wchar_t c : part) {
            if (invalidSegmentChar(c)) return ExplorerNameStatus::Invalid;
        }
        if (part.back() == L'.' || part.back() == L' ') return ExplorerNameStatus::Invalid;
        if (reservedDeviceName(part)) return ExplorerNameStatus::Invalid;
    }
    const std::wstring target = normalizeForCompare(explorerJoinPath(parentDir, wellFormed));
    if (!currentPath.empty() && target == normalizeForCompare(currentPath)) {
        return hasWarningWhitespace(parts) ? ExplorerNameStatus::WarningWhitespace
                                           : ExplorerNameStatus::Ok;
    }
    if (exists(explorerJoinPath(parentDir, wellFormed))) return ExplorerNameStatus::Exists;
    return hasWarningWhitespace(parts) ? ExplorerNameStatus::WarningWhitespace
                                       : ExplorerNameStatus::Ok;
}

bool createExplorerItem(const std::wstring &parentDir, const std::wstring &name, bool folder,
                        std::wstring &outPath, std::wstring &error) {
    std::wstring normalized;
    const ExplorerNameStatus status = validateExplorerName(name, parentDir, {}, &normalized);
    if (status != ExplorerNameStatus::Ok && status != ExplorerNameStatus::WarningWhitespace) {
        error = status == ExplorerNameStatus::Empty          ? L"The name must be provided."
                : status == ExplorerNameStatus::StartsWithSlash
                    ? L"The name cannot start with a slash."
                : status == ExplorerNameStatus::Exists ? L"The file or folder already exists."
                                                       : L"The name is not valid.";
        return false;
    }
    outPath = explorerJoinPath(parentDir, normalized);
    const std::filesystem::path target(outPath);
    std::error_code ec;
    if (target.has_parent_path()) std::filesystem::create_directories(target.parent_path(), ec);
    if (folder) {
        if (!CreateDirectoryW(outPath.c_str(), nullptr)) {
            error = L"Unable to create the folder (error " + std::to_wstring(GetLastError()) + L").";
            return false;
        }
    } else {
        HANDLE file = CreateFileW(outPath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                  FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) {
            error = L"Unable to create the file (error " + std::to_wstring(GetLastError()) + L").";
            return false;
        }
        CloseHandle(file);
    }
    return true;
}

bool renameExplorerItem(const std::wstring &oldPath, const std::wstring &name,
                        std::wstring &outPath, std::wstring &error) {
    const std::filesystem::path oldTarget(oldPath);
    const std::wstring parentDir = oldTarget.parent_path().wstring();
    std::wstring normalized;
    const ExplorerNameStatus status =
        validateExplorerName(name, parentDir, oldPath, &normalized);
    if (status != ExplorerNameStatus::Ok && status != ExplorerNameStatus::WarningWhitespace) {
        error = status == ExplorerNameStatus::Empty          ? L"The name must be provided."
                : status == ExplorerNameStatus::StartsWithSlash
                    ? L"The name cannot start with a slash."
                : status == ExplorerNameStatus::Exists ? L"The file or folder already exists."
                                                       : L"The name is not valid.";
        return false;
    }
    outPath = explorerJoinPath(parentDir, normalized);
    if (outPath == oldPath) return true;
    const std::filesystem::path target(outPath);
    if (target.has_parent_path()) {
        std::error_code ec;
        if (!std::filesystem::is_directory(target.parent_path(), ec)) {
            error = L"The destination folder does not exist.";
            return false;
        }
    }
    if (!MoveFileExW(oldPath.c_str(), outPath.c_str(), 0)) {
        error = L"Unable to rename (error " + std::to_wstring(GetLastError()) + L").";
        return false;
    }
    return true;
}

bool deleteExplorerItem(const std::wstring &path, std::wstring &error) {
    std::error_code ec;
    const std::filesystem::path target(path);
    const bool removed = std::filesystem::remove_all(target, ec);
    if (ec || !removed) {
        error = L"Unable to delete (error " + std::to_wstring(GetLastError()) + L").";
        return false;
    }
    return true;
}

}  // namespace nc
