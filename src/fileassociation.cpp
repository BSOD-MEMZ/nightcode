#include "fileassociation.hpp"

#include <shlobj.h>

#include <algorithm>
#include <cwctype>
#include <map>

namespace nc {
namespace {

struct IconCache {
    std::map<std::wstring, HICON> icons;
};

IconCache &iconCache() {
    static IconCache cache;
    return cache;
}

bool writeValue(HKEY root, const std::wstring &subkey, const wchar_t *name,
                const std::wstring &value) {
    HKEY key = nullptr;
    const LSTATUS created = RegCreateKeyExW(root, subkey.c_str(), 0, nullptr, 0, KEY_WRITE,
                                            nullptr, &key, nullptr);
    if (created != ERROR_SUCCESS) {
        return false;
    }
    const DWORD bytes = static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t));
    const LSTATUS status =
        RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE *>(value.c_str()),
                       bytes);
    RegCloseKey(key);
    return status == ERROR_SUCCESS;
}

bool writeNone(HKEY root, const std::wstring &subkey, const wchar_t *name) {
    HKEY key = nullptr;
    if (RegCreateKeyExW(root, subkey.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr, &key,
                        nullptr) != ERROR_SUCCESS) {
        return false;
    }
    const BYTE empty = 0;
    const LSTATUS status = RegSetValueExW(key, name, 0, REG_NONE, &empty, 0);
    RegCloseKey(key);
    return status == ERROR_SUCCESS;
}

std::wstring quote(const std::wstring &path) { return L"\"" + path + L"\""; }

std::wstring lower(std::wstring text) {
    std::transform(text.begin(), text.end(), text.begin(), towlower);
    return text;
}

const wchar_t *const kExtensions[] = {
    L"md",   L"markdown", L"txt",  L"c",    L"h",    L"cpp",  L"cc",   L"cxx",
    L"hpp",  L"hxx",      L"hh",   L"py",   L"js",   L"mjs",  L"cjs",  L"jsx",
    L"ts",   L"tsx",      L"json", L"html", L"htm",  L"css",  L"scss", L"sass",
    L"less", L"xml",      L"yml",  L"yaml", L"sh",   L"bash", L"zsh",  L"ps1",
    L"bat",  L"cmd",      L"rs",   L"go",   L"java", L"cs",   L"php",  L"rb",
    L"lua",  L"sql",      L"toml", L"ini",  L"log",  L"svg",  L"vue",
};

const wchar_t *vscodeIconFor(const std::wstring &extension) {
    if (extension == L"c") return L"c";
    if (extension == L"h" || extension == L"cpp" || extension == L"cc" ||
        extension == L"cxx" || extension == L"hpp" || extension == L"hxx" ||
        extension == L"hh") {
        return L"cpp";
    }
    if (extension == L"cs") return L"csharp";
    if (extension == L"css") return L"css";
    if (extension == L"html" || extension == L"htm") return L"html";
    if (extension == L"java") return L"java";
    if (extension == L"js" || extension == L"mjs" || extension == L"cjs") return L"javascript";
    if (extension == L"jsx" || extension == L"tsx") return L"react";
    if (extension == L"json") return L"json";
    if (extension == L"md" || extension == L"markdown") return L"markdown";
    if (extension == L"php") return L"php";
    if (extension == L"ps1") return L"powershell";
    if (extension == L"py") return L"python";
    if (extension == L"rb") return L"ruby";
    if (extension == L"scss" || extension == L"sass") return L"sass";
    if (extension == L"less") return L"less";
    if (extension == L"sql") return L"sql";
    if (extension == L"ts") return L"typescript";
    if (extension == L"vue") return L"vue";
    if (extension == L"xml" || extension == L"svg") return L"xml";
    if (extension == L"yml" || extension == L"yaml") return L"yaml";
    if (extension == L"sh" || extension == L"bash" || extension == L"zsh" ||
        extension == L"bat" || extension == L"cmd") {
        return L"shell";
    }
    if (extension == L"go") return L"go";
    if (extension == L"toml" || extension == L"ini") return L"config";
    return L"default";
}

const wchar_t *descriptionFor(const std::wstring &extension) {
    if (extension == L"md" || extension == L"markdown") return L"Markdown Document";
    if (extension == L"txt") return L"Text Document";
    if (extension == L"c" || extension == L"h" || extension == L"cpp" ||
        extension == L"cc" || extension == L"cxx" || extension == L"hpp" ||
        extension == L"hxx") {
        return L"C/C++ Source File";
    }
    if (extension == L"json") return L"JSON File";
    if (extension == L"html" || extension == L"htm") return L"HTML Document";
    if (extension == L"css" || extension == L"scss" || extension == L"less") {
        return L"Stylesheet";
    }
    return L"Document";
}

}  // namespace

const std::vector<FileAssociation> &fileAssociations() {
    static const std::vector<FileAssociation> list = [] {
        std::vector<FileAssociation> out;
        out.reserve(std::size(kExtensions));
        for (const wchar_t *extension : kExtensions) {
            out.push_back(FileAssociation{extension, descriptionFor(extension)});
        }
        return out;
    }();
    return list;
}

std::wstring fileExtension(const std::wstring &path) {
    const size_t slash = path.find_last_of(L"\\/");
    std::wstring name = slash == std::wstring::npos ? path : path.substr(slash + 1);
    if (name.empty()) return L"";
    const size_t dot = name.find_last_of(L'.');
    if (dot == std::wstring::npos) return L"";
    if (dot == 0 && name.size() == 1) return L"";
    return lower(name.substr(dot + 1));
}

std::wstring fileIconPath(const std::wstring &assetDir, const std::wstring &extension) {
    if (extension.empty()) return L"";
    const std::wstring name = lower(extension);
    const std::wstring icon = vscodeIconFor(name);
    const std::wstring branded =
        assetDir + L"\\fileicons\\nightcode\\" + icon + L".ico";
    if (GetFileAttributesW(branded.c_str()) != INVALID_FILE_ATTRIBUTES) return branded;
    const std::wstring path = assetDir + L"\\fileicons\\vscode\\" + icon + L".ico";
    if (GetFileAttributesW(path.c_str()) != INVALID_FILE_ATTRIBUTES) return path;
    const std::wstring fallback = assetDir + L"\\fileicons\\nightcode\\default.ico";
    return GetFileAttributesW(fallback.c_str()) == INVALID_FILE_ATTRIBUTES ? L"" : fallback;
}

HICON fileTypeIcon(const std::wstring &assetDir, const std::wstring &extension, int sizePx) {
    const std::wstring path = fileIconPath(assetDir, extension);
    if (path.empty()) return nullptr;
    if (sizePx <= 0) sizePx = 32;
    const std::wstring key = path + L"@" + std::to_wstring(sizePx);
    auto &cache = iconCache().icons;
    if (const auto found = cache.find(key); found != cache.end()) return found->second;
    HICON icon = static_cast<HICON>(
        LoadImageW(nullptr, path.c_str(), IMAGE_ICON, sizePx, sizePx, LR_LOADFROMFILE));
    if (!icon) {
        icon = static_cast<HICON>(LoadImageW(nullptr, path.c_str(), IMAGE_ICON, 0, 0,
                                             LR_LOADFROMFILE | LR_DEFAULTSIZE));
    }
    cache[key] = icon;
    return icon;
}

bool registerFileAssociations(const std::wstring &exePath, const std::wstring &assetDir,
                              std::wstring *error) {
    const std::wstring command = quote(exePath) + L" \"%1\"";
    const std::wstring application = L"NightCode.exe";
    const std::wstring appKey = L"Software\\Classes\\Applications\\" + application;

    auto fail = [&](const std::wstring &where) {
        if (error) *error = L"could not write " + where;
        return false;
    };

    if (!writeValue(HKEY_CURRENT_USER, appKey, L"FriendlyAppName", L"NightCode")) {
        return fail(appKey);
    }
    if (!writeValue(HKEY_CURRENT_USER, appKey + L"\\shell\\open\\command", nullptr, command)) {
        return fail(appKey + L"\\shell\\open\\command");
    }
    if (!writeValue(HKEY_CURRENT_USER, appKey + L"\\DefaultIcon", nullptr,
                    quote(exePath) + L",0")) {
        return fail(appKey + L"\\DefaultIcon");
    }

    for (const FileAssociation &association : fileAssociations()) {
        const std::wstring extension = association.extension;
        const std::wstring extKey = L"Software\\Classes\\." + extension;
        const std::wstring progId = L"NightCode." + extension;
        const std::wstring progKey = L"Software\\Classes\\" + progId;

        // Advertise the ProgID without taking over an existing default handler.
        if (!writeNone(HKEY_CURRENT_USER, extKey + L"\\OpenWithProgids", progId.c_str())) {
            return fail(extKey + L"\\OpenWithProgids");
        }
        if (!writeNone(HKEY_CURRENT_USER, appKey + L"\\SupportedTypes", (L"." + extension).c_str())) {
            return fail(appKey + L"\\SupportedTypes");
        }

        if (!writeValue(HKEY_CURRENT_USER, progKey, nullptr, association.description)) {
            return fail(progKey);
        }
        const std::wstring icon = fileIconPath(assetDir, extension);
        if (!writeValue(HKEY_CURRENT_USER, progKey + L"\\DefaultIcon", nullptr,
                        icon.empty() ? quote(exePath) + L",0" : quote(icon) + L",0")) {
            return fail(progKey + L"\\DefaultIcon");
        }
        if (!writeValue(HKEY_CURRENT_USER, progKey + L"\\shell\\open\\command", nullptr,
                        command)) {
            return fail(progKey + L"\\shell\\open\\command");
        }
    }

    SHChangeNotify(SHCNE_ASSOCCHANGED, SHCNF_IDLIST, nullptr, nullptr);
    return true;
}

}  // namespace nc
