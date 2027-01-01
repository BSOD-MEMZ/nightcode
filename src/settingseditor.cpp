// NightCode - the Settings editor (see settingseditor.hpp).
//
// Every metric here comes from docs/ref-settings-ui.md, which cites the VS Code
// 1.104.0 file:line for each number. The comments name the CSS rule so a later
// change can be checked against the reference instead of guessed.
#include "settingseditor.hpp"

#include <windowsx.h>
#include <commctrl.h>
#include <shlwapi.h>

#include <algorithm>
#include <cstring>
#include <cwctype>
#include "gdih.hpp"
#include "widgets.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "menupopup.hpp"
#include "wincompat.hpp"

namespace nc {
namespace {

constexpr wchar_t kClassName[] = L"NC_SettingsEditor";

TouchConfig touchConfigFor(const Theme &theme, int dpi) {
    TouchConfig config;
    config.holdDelayMs = theme.touchHoldDelay;
    config.tapSlop = MulDiv(theme.touchTapSlop, dpi > 0 ? dpi : 96, 96);
    config.tapCountWindowMs = theme.touchTapCountWindow;
    config.pinchStepPercent = theme.touchPinchStepPercent;
    return config;
}

// ---------------------------------------------------------------- metrics
//
// settingsEditor2.css / settingsTree.ts / tocTree.ts, all from 1.104.0.

constexpr int kMaxWidth = 1200;            // settingsEditor2.css:13 max-width
constexpr int kHeaderMarginTop = 11;       // :26
constexpr int kHeaderPaddingTop = 3;       // :27
constexpr int kHeaderPaddingX = 24;        // :28-29
constexpr int kHeaderHeight = 72;          // settingsEditor2.ts:2040
constexpr int kBodyMarginTop = 14;         // :171-173
constexpr int kHeaderTabsGap = 10;         // :71-76 .settings-header-controls margin-top
constexpr int kTabPaddingX = 8;            // settings-tabs-widget .action-label padding: 7px 8px 6.5px
constexpr int kActionLabelSize = 22;       // actionbar.css:41-53 16 px glyph + 2 * 3 px padding
constexpr int kCountPaddingX = 3;          // countBadge.css .long padding: 2px 3px
constexpr int kNoResultsMarginTop = 20;    // settingsEditor2.css:205-207 no-results margin-top
constexpr int kTocWidth = 200;             // settingsEditor2.ts:116
constexpr int kTocMinWidth = 100;          // :115
constexpr int kEditorMinWidth = 500;       // :117
constexpr int kNarrowThreshold = 700;      // :118-119
constexpr int kTocRowHeight = 22;          // tocTree.ts:153-155
constexpr int kTocIndent = 8;              // abstractTree.ts:338
constexpr int kGroupRowHeight = 42;        // settingsTree.ts:2493-2500
constexpr int kGroupPadding = 10;          // settingsEditor2.css:716
constexpr int kGroupPaddingLeft = 15;      // :717
constexpr int kRowPaddingTop = 12;         // :389
constexpr int kRowPaddingX = 14;           // :389
constexpr int kRowPaddingBottom = 18;      // :389
constexpr int kRowBottomBool = 26;         // :617-620
constexpr int kValueMarginTop = 9;         // :646
constexpr int kModifiedBarWidth = 2;       // :405-420
constexpr int kModifiedBarBox = 6;         // :405-420
constexpr int kModifiedBarLeft = 5;        // :409
constexpr int kModifiedBarTop = 15;        // :410
constexpr int kModifiedBarBottom = 18;     // :411
constexpr int kCheckboxSize = 18;          // toggle.css:40-50
constexpr int kCheckboxRadius = 3;         // toggle.css:40-50
constexpr int kTextInputWidth = 420;       // :654-656
constexpr int kTextInputPaddingX = 6;      // inputBox.css:11-22
constexpr int kTextInputHeight = 28;       // 4+4 pad + 1+1 border + 18 line
constexpr int kNumberInputMinWidth = 200;  // :650-652
constexpr int kDropdownHeight = 26;        // :663-672
constexpr int kDropdownWidth = 320;        // :663-672
constexpr int kDropdownPaddingX = 6;       // :663-672
constexpr int kSearchHeight = 26;          // suggestEnabledInput.css:6-9
constexpr int kSearchPaddingX = 6;         // :6-9
constexpr int kTitleBottomPadding = 2;     // :397

// The curated "Commonly Used" list (settingsLayout.ts:19-31), filtered to the
// settings this build exposes. It is the one TOC entry VS Code synthesises.
const char *const kCommonlyUsedKeys[] = {
    "editor.fontSize", "editor.formatOnSave", "files.autoSave", "editor.tabSize",
    "workbench.colorTheme",
};

// settingsLayout.ts:41-303, in TOC order. The category/subcategory strings are
// stable logical ids; labels come from the string table (the exact VS Code
// labels from settingsLayout.ts).
struct TocGroupDef {
    const char *category;
    const char *subcategory;
    Str label;
    int level;
};
constexpr TocGroupDef kTocGroups[] = {
    {"Commonly Used", "", Str::TocCommonlyUsed, 1},
    {"Text Editor", "", Str::TocTextEditor, 1},
    {"Text Editor", "Font", Str::TocFont, 2},
    {"Text Editor", "Minimap", Str::TocMinimap, 2},
    {"Text Editor", "Formatting", Str::TocFormatting, 2},
    {"Text Editor", "Suggestions", Str::TocSuggestions, 2},
    {"Text Editor", "Files", Str::TocFiles, 2},
    {"Workbench", "", Str::TocWorkbench, 1},
    {"Workbench", "Appearance", Str::TocAppearance, 2},
    {"Features", "", Str::TocFeatures, 1},
    {"Features", "Chat", Str::TocChat, 2},
    {"Terminal", "", Str::Terminal, 1},
};

const TocGroupDef *tocGroupFor(const std::string &category, const std::string &subcategory) {
    for (const TocGroupDef &group : kTocGroups) {
        if (category == group.category && subcategory == group.subcategory) return &group;
    }
    return nullptr;
}

// The search box is a real EDIT so typing works without a custom key handler.

COLORREF toColor(const Rgba &colour) { return gdi::toColor(colour); }

// settings.* fallback accent: VS Code's Dark+ modified gutter indicator.
constexpr COLORREF kModifiedIndicator = RGB(0x0C, 0x7D, 0x9D);         // :14-19

std::wstring widenUtf8(const std::string &text) {
    if (text.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, text.c_str(),
                                           static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(),
                        needed);
    return out;
}

std::string narrowUtf8(const std::wstring &text) {
    if (text.empty()) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, text.c_str(),
                                           static_cast<int>(text.size()), nullptr, 0, nullptr,
                                           nullptr);
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(),
                        needed, nullptr, nullptr);
    return out;
}

std::wstring lowerCase(std::wstring text) {
    std::transform(text.begin(), text.end(), text.begin(), towlower);
    return text;
}

}  // namespace

// ---------------------------------------------------------------- creation

bool SettingsEditor::create(HWND owner, const std::wstring &assetDir) {
    if (window_) return true;
    owner_ = owner;
    assetDir_ = assetDir;
    dpi_ = owner ? static_cast<int>(wincompat::dpiForWindow(owner)) : 96;
    if (dpi_ <= 0) dpi_ = 96;

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_DBLCLKS;
        wc.lpfnWndProc = &SettingsEditor::wndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        registered = true;
    }

    window_ = CreateWindowExW(0, kClassName, L"", WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN,
                              0, 0, 0, 0, owner, nullptr, GetModuleHandleW(nullptr), this);
    if (!window_) return false;

    // The search box: suggestEnabledInput is a Monaco editor, but a single-line
    // EDIT with the same metrics behaves identically for one line of text and
    // keeps IME/composition support without a custom key handler.
    edit_ = CreateWindowExW(0, L"EDIT", L"",
                            WS_CHILD | WS_VISIBLE | ES_LEFT | ES_AUTOHSCROLL, 0, 0, 0, 0,
                            window_, reinterpret_cast<HMENU>(1), GetModuleHandleW(nullptr),
                            nullptr);
    if (edit_) {
        SendMessageW(edit_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELPARAM(S(kSearchPaddingX), S(kSearchPaddingX)));
        // SuggestEnabledInput's placeholder (suggestEnabledInput.css:17-25): the
        // EDIT's own cue banner keeps it crisp and IME-safe.
        SendMessageW(edit_, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(T(Str::SettingsSearchPlaceholder)));
    }

    ensureFonts();
    TouchCallbacks touchCallbacks;
    touchCallbacks.pan = [this](int dx, int dy) { touchPan(dx, dy); };
    touchCallbacks.event = [this](const TouchEvent &event) { touchEvent(event); };
    touch_.attach(window_, std::move(touchCallbacks), touchConfigFor(theme_, dpi_));
    rebuildToc();
    rebuildRows();
    ShowWindow(window_, SW_HIDE);
    return true;
}

void SettingsEditor::destroyFonts() {
    for (HFONT *font : {&uiFont_, &boldFont_, &titleFont_, &groupFont1_, &groupFont2_, &smallFont_,
                        &monoFont_}) {
        if (*font) {
            DeleteObject(*font);
            *font = nullptr;
        }
    }
    if (backgroundBrush_) {
        DeleteObject(backgroundBrush_);
        backgroundBrush_ = nullptr;
    }
    if (inputBrush_) {
        DeleteObject(inputBrush_);
        inputBrush_ = nullptr;
    }
}

void SettingsEditor::ensureFonts() {
    destroyFonts();
    const wchar_t *family = uiFontFamily();
    auto make = [this, family](int sizePx, int weight, const wchar_t *face) {
        return CreateFontW(-MulDiv(sizePx, dpi_, 96), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, face ? face : family);
    };
    // style.css:48-50: the workbench base font is 13 px.
    uiFont_ = make(13, FW_NORMAL, nullptr);
    boldFont_ = make(13, FW_SEMIBOLD, nullptr);
    titleFont_ = make(13, FW_SEMIBOLD, nullptr);
    // settingsEditor2.css:723-731: group headers are 26 / 22 / 18 px at weight 600.
    groupFont1_ = make(26, FW_SEMIBOLD, nullptr);
    groupFont2_ = make(22, FW_SEMIBOLD, nullptr);
    smallFont_ = make(11, FW_NORMAL, nullptr);
    monoFont_ = make(12, FW_NORMAL, L"Consolas");
    backgroundBrush_ = CreateSolidBrush(toColor(theme_.editorBackground));
    if (edit_) {
        SendMessageW(edit_, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
        SendMessageW(edit_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELPARAM(S(kSearchPaddingX), S(kSearchPaddingX)));
        InvalidateRect(edit_, nullptr, TRUE);
    }
    if (valueEdit_) {
        SendMessageW(valueEdit_, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
        SendMessageW(valueEdit_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELPARAM(S(kTextInputPaddingX), S(kTextInputPaddingX)));
        InvalidateRect(valueEdit_, nullptr, TRUE);
    }
}

void SettingsEditor::setTheme(const Theme &theme) {
    theme_ = theme;
    touch_.setConfig(touchConfigFor(theme_, dpi_));
    ensureFonts();
    if (window_) {
        layout();
        InvalidateRect(window_, nullptr, TRUE);
    }
}

void SettingsEditor::setDpi(int dpi) {
    if (dpi <= 0 || dpi == dpi_) return;
    dpi_ = dpi;
    touch_.setConfig(touchConfigFor(theme_, dpi_));
    ensureFonts();
    if (window_) {
        layout();
        InvalidateRect(window_, nullptr, TRUE);
    }
}

void SettingsEditor::bind(Settings *settings, std::function<void()> apply) {
    settings_ = settings;
    apply_ = std::move(apply);
    reload();
}

void SettingsEditor::reload() {
    rebuildRows();
    if (window_) {
        layout();
        InvalidateRect(window_, nullptr, TRUE);
    }
}

void SettingsEditor::setThemeChoices(std::vector<std::wstring> labels) {
    themeLabels_ = std::move(labels);
    if (window_) reload();
}

void SettingsEditor::refreshLanguage() {
    rebuildToc();
    rebuildRows();
    ensureFonts();
    if (edit_) {
        SendMessageW(edit_, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
        SendMessageW(edit_, EM_SETCUEBANNER, TRUE,
                     reinterpret_cast<LPARAM>(T(Str::SettingsSearchPlaceholder)));
    }
    if (valueEdit_) {
        SendMessageW(valueEdit_, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
    }
    if (window_) {
        layout();
        InvalidateRect(window_, nullptr, TRUE);
    }
}

void SettingsEditor::show() {
    if (window_) ShowWindow(window_, SW_SHOW);
}

void SettingsEditor::hide() {
    if (window_) ShowWindow(window_, SW_HIDE);
}

bool SettingsEditor::visible() const { return window_ && IsWindowVisible(window_); }

void SettingsEditor::reposition(const RECT &rect) {
    if (!window_) return;
    SetWindowPos(window_, nullptr, rect.left, rect.top, rect.right - rect.left,
                 rect.bottom - rect.top, SWP_NOZORDER | SWP_NOACTIVATE);
    layout();
}

// ---------------------------------------------------------------- TOC

void SettingsEditor::rebuildToc() {
    toc_.clear();
    // settingsLayout.ts:41-303, filtered to the categories this build has rows in
    // (empty groups are pruned: settingsTree.ts:572-576).
    for (const TocGroupDef &entry : kTocGroups) {
        bool present = false;
        if (std::strcmp(entry.category, "Commonly Used") == 0) {
            for (const char *key : kCommonlyUsedKeys) {
                for (const SettingDescriptor &descriptor : settingDescriptors()) {
                    if (descriptor.key == key) {
                        present = true;
                        break;
                    }
                }
                if (present) break;
            }
        }
        if (!present) {
            for (const SettingDescriptor &descriptor : settingDescriptors()) {
                if (descriptor.category != entry.category) continue;
                // A top-level TOC entry must stay when only its children have
                // settings: Workbench has no direct rows but owns Appearance,
                // and Features owns Chat. Checking the subcategory here pruned
                // the parent and left its children looking orphaned.
                if (entry.subcategory[0] != '\0' && descriptor.subcategory != entry.subcategory) {
                    continue;
                }
                present = true;
                break;
            }
        }
        if (!present) continue;
        TocRow row;
        row.label = T(entry.label);
        row.depth = entry.subcategory[0] == '\0' ? 0 : 1;
        row.category = entry.category;
        row.subcategory = entry.subcategory;
        toc_.push_back(std::move(row));
    }
    if (selectedCategory_.empty() && !toc_.empty()) {
        selectedCategory_ = toc_.front().category;
        selectedSubcategory_ = toc_.front().subcategory;
    }
}

void SettingsEditor::selectCategory(const std::string &category,
                                    const std::string &subcategory) {
    endEdit(true);
    selectedCategory_ = category;
    selectedSubcategory_ = subcategory;
    scroll_ = 0;
    rebuildRows();
    layout();
    InvalidateRect(window_, nullptr, TRUE);
}

// ---------------------------------------------------------------- rows

bool SettingsEditor::matchesQuery(const SettingDescriptor &descriptor) const {
    if (query_.empty()) return true;
    // settingsEditor2's query language: a bare term matches the key, label or
    // description; `@modified` filters to changed settings and `@id:<text>`
    // filters by setting id. Multiple tokens are ANDed.
    const std::wstring query = lowerCase(query_);
    const std::wstring key = lowerCase(widenUtf8(descriptor.key));
    const std::wstring label = lowerCase(T(descriptor.label));
    const std::wstring description = lowerCase(T(descriptor.description));
    size_t start = 0;
    while (start < query.size()) {
        while (start < query.size() && iswspace(query[start])) ++start;
        if (start >= query.size()) break;
        size_t end = start;
        while (end < query.size() && !iswspace(query[end])) ++end;
        const std::wstring token = query.substr(start, end - start);
        if (token == L"@modified") {
            if (!settingModified(*settings_, descriptor.key)) return false;
        } else if (token.rfind(L"@id:", 0) == 0) {
            if (key.find(token.substr(4)) == std::wstring::npos) return false;
        } else if (!token.empty() && token[0] == L'@') {
            return false;
        } else {
            if (key.find(token) == std::wstring::npos && label.find(token) == std::wstring::npos &&
                description.find(token) == std::wstring::npos) {
                return false;
            }
        }
        start = end;
    }
    return true;
}

int SettingsEditor::rebuildRows() {
    rows_.clear();
    settingCount_ = 0;
    if (!settings_) return 0;

    // With a query, the TOC filter is ignored and every matching setting is
    // listed under its TOC group (settingsSearchTocBehavior 'filter'). The
    // synthesized "Commonly Used" entry is not repeated in search results.
    const bool searching = !query_.empty();

    auto pushSetting = [&](const SettingDescriptor &descriptor) {
        Row row;
        row.title = T(descriptor.label);
        row.description = T(descriptor.description);
        row.key = descriptor.key;
        row.type = descriptor.type;
        row.choices = descriptor.choices;
        row.values = descriptor.values;
        settingGet(*settings_, descriptor.key, &row.value);
        if (descriptor.key == "workbench.colorTheme") {
            if (!themeLabels_.empty()) {
                row.choices = themeLabels_;
                row.values.clear();
                for (const std::wstring &label : themeLabels_) row.values.push_back(narrowUtf8(label));
            }
            // A theme selected before its extension was installed, or a legacy
            // base name such as "dark_plus", still has to be representable.
            if (!row.value.empty() &&
                std::find(row.values.begin(), row.values.end(), row.value) == row.values.end()) {
                row.choices.push_back(widenUtf8(row.value));
                row.values.push_back(row.value);
            }
        }
        row.modified = settingModified(*settings_, descriptor.key);
        rows_.push_back(std::move(row));
        ++settingCount_;
    };

    for (const TocGroupDef &group : kTocGroups) {
        if (std::strcmp(group.category, "Commonly Used") == 0) {
            if (searching) continue;
            if (selectedCategory_ != "Commonly Used") continue;
        } else if (!searching) {
            // Selecting a category shows its direct settings and all of its TOC
            // children; selecting a child shows only that child.
            if (selectedCategory_ != group.category) continue;
            if (!selectedSubcategory_.empty() && selectedSubcategory_ != group.subcategory) {
                continue;
            }
        }

        std::vector<const SettingDescriptor *> matches;
        if (std::strcmp(group.category, "Commonly Used") == 0) {
            for (const char *key : kCommonlyUsedKeys) {
                for (const SettingDescriptor &descriptor : settingDescriptors()) {
                    if (descriptor.key == key) {
                        matches.push_back(&descriptor);
                        break;
                    }
                }
            }
        } else {
            for (const SettingDescriptor &descriptor : settingDescriptors()) {
                if (descriptor.category != group.category) continue;
                if (std::strcmp(descriptor.subcategory.c_str(), group.subcategory) != 0) continue;
                if (searching && !matchesQuery(descriptor)) continue;
                matches.push_back(&descriptor);
            }
        }
        if (matches.empty()) continue;

        Row header;
        header.header = true;
        header.headerLevel = group.level;
        header.title = T(group.label);
        rows_.push_back(std::move(header));
        for (const SettingDescriptor *descriptor : matches) pushSetting(*descriptor);
    }
    return settingCount_;
}

void SettingsEditor::setQuery(const std::wstring &query) {
    endEdit(true);
    query_ = query;
    scroll_ = 0;
    rebuildRows();
    layout();
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

void SettingsEditor::applyQueryFromEdit(const std::wstring &query) {
    if (edit_) {
        SetWindowTextW(edit_, query.c_str());
        SendMessageW(edit_, EM_SETSEL, static_cast<WPARAM>(query.size()),
                     static_cast<LPARAM>(query.size()));
    }
    setQuery(query);
}

void SettingsEditor::toggleQueryToken(const std::wstring &token) {
    std::vector<std::wstring> parts;
    size_t start = 0;
    while (start <= query_.size()) {
        while (start < query_.size() && iswspace(query_[start])) ++start;
        if (start >= query_.size()) break;
        size_t end = start;
        while (end < query_.size() && !iswspace(query_[end])) ++end;
        parts.push_back(query_.substr(start, end - start));
        start = end;
    }
    bool removed = false;
    for (auto it = parts.begin(); it != parts.end();) {
        if (*it == token) {
            it = parts.erase(it);
            removed = true;
        } else {
            ++it;
        }
    }
    if (!removed) parts.push_back(token);
    std::wstring joined;
    for (const std::wstring &part : parts) {
        if (!joined.empty()) joined += L' ';
        joined += part;
    }
    applyQueryFromEdit(joined);
}

void SettingsEditor::insertQueryText(const std::wstring &text) {
    std::wstring next = query_;
    if (!next.empty() && !iswspace(next.back())) next += L' ';
    next += text;
    applyQueryFromEdit(next);
    if (edit_) {
        SetFocus(edit_);
        const int length = GetWindowTextLengthW(edit_);
        SendMessageW(edit_, EM_SETSEL, static_cast<WPARAM>(length), static_cast<LPARAM>(length));
    }
}

void SettingsEditor::showFilterPopup() {
    std::vector<MenuItem> items{
        {1, T(Str::SettingsFilterModified), L""},
        {2, T(Str::SettingsFilterSettingId), L""},
    };
    POINT anchor{searchFilter_.left, searchFilter_.bottom + 2};
    ClientToScreen(window_, &anchor);
    const int chosen = showMenuPopup(window_, anchor.x, anchor.y, items.data(),
                                     static_cast<int>(items.size()), theme_);
    if (chosen == 1) {
        toggleQueryToken(L"@modified");
    } else if (chosen == 2) {
        insertQueryText(L"@id:");
    }
}

std::wstring SettingsEditor::resultCountText() const {
    if (query_.empty()) return {};
    if (settingCount_ <= 0) return T(Str::SettingsNoResults);
    if (settingCount_ == 1) return T(Str::SettingsFoundOne);
    wchar_t buffer[128];
    swprintf_s(buffer, T(Str::SettingsFoundMany), settingCount_);
    return buffer;
}

bool SettingsEditor::noResults() const { return !query_.empty() && settingCount_ == 0; }

void SettingsEditor::setQueryForTest(const std::wstring &query) {
    if (edit_) SetWindowTextW(edit_, query.c_str());
    setQuery(query);
}

// ---------------------------------------------------------------- layout

RECT SettingsEditor::searchRect() const { return searchBox_; }

RECT SettingsEditor::tocRect() const { return tocPanel_; }
RECT SettingsEditor::listRect() const { return listPanel_; }

int SettingsEditor::contentHeight() const {
    if (rows_.empty()) return 0;
    return rows_.back().top + rows_.back().height;
}

int SettingsEditor::maxScroll() const {
    const RECT list = listRect();
    return std::max<int>(0, contentHeight() - (list.bottom - list.top));
}

void SettingsEditor::clampScroll() { scroll_ = std::clamp(scroll_, 0, maxScroll()); }

void SettingsEditor::scrollBy(int delta) {
    scroll_ += delta;
    clampScroll();
    const RECT list = listRect();
    if (editingRow_ >= 0 && valueEdit_ && editingRow_ < static_cast<int>(rows_.size())) {
        const RECT target = gdi::offsetRect(rows_[editingRow_].control, 0, list.top - scroll_);
        if (target.bottom <= list.top || target.top >= list.bottom) {
            endEdit(true);
        } else {
            SetWindowPos(valueEdit_, HWND_TOP, target.left, target.top,
                         target.right - target.left, target.bottom - target.top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
        }
    }
    InvalidateRect(window_, &list, FALSE);
}

void SettingsEditor::touchPan(int, int dy) {
    if (dy == 0) return;
    if (touchInToc_) {
        const RECT toc = tocRect();
        const int totalToc = static_cast<int>(toc_.size()) * S(kTocRowHeight);
        const int maxToc = std::max(0, totalToc - static_cast<int>(toc.bottom - toc.top));
        tocScroll_ = std::clamp(tocScroll_ - dy, 0, maxToc);
        InvalidateRect(window_, &toc, FALSE);
        return;
    }
    scrollBy(-dy);
}

void SettingsEditor::touchEvent(const TouchEvent &event) {
    if (event.type == TouchEventType::Start) {
        touchInToc_ = gdi::contains(tocRect(), POINT{event.x, event.y});
    } else if (event.type == TouchEventType::Tap) {
        touchClickAt(event.x, event.y);
    }
}

void SettingsEditor::touchClickAt(int x, int y) {
    if (!window_) return;
    TouchReplayGuard replay;
    SendMessageW(window_, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
    SendMessageW(window_, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
}

void SettingsEditor::layout() {
    if (!window_) return;
    RECT client{};
    GetClientRect(window_, &client);
    const int width = client.right;
    const int height = client.bottom;
    if (width <= 0 || height <= 0) return;

    // settingsEditor2.css:13-14: max-width 1200, centred. The header carries its
    // own 24 px side padding (:28-29) and 11 px top margin (:26), and the split
    // view starts 14 px below the 72 px header (:171-173).
    const int paneWidth = std::min(width, S(kMaxWidth));
    const int paneLeft = (width - paneWidth) / 2;
    pane_ = {paneLeft, 0, paneLeft + paneWidth, height};
    header_ = {paneLeft + S(kHeaderPaddingX), S(kHeaderMarginTop),
               paneLeft + paneWidth - S(kHeaderPaddingX),
               S(kHeaderMarginTop) + S(kHeaderHeight)};
    const int bodyTop = header_.bottom + S(kBodyMarginTop);
    const int bodyBottom = height;

    const bool narrow = width < S(kNarrowThreshold);
    const int tocWidth = narrow ? 0 : std::clamp(S(kTocWidth), S(kTocMinWidth),
                                                 std::max<int>(S(kTocMinWidth),
                                                               paneWidth - S(kEditorMinWidth)));
    tocPanel_ = {paneLeft, bodyTop, paneLeft + tocWidth, bodyBottom};
    divider_ = {tocPanel_.right, bodyTop, tocPanel_.right + (narrow ? 0 : S(1)), bodyBottom};
    listPanel_ = {divider_.right, bodyTop, paneLeft + paneWidth, bodyBottom};

    // Row geometry: a group header is a fixed 42 px, a setting row is measured
    // from its text and control (settingsTree.ts:2493-2502). The search widgets
    // are measured in the same DC: the count badge's width changes the search
    // field's width (settingsEditor2.ts:562-565).
    const RECT list = listRect();
    const int contentWidth = list.right - list.left;
    const int textWidth = std::max<int>(S(80), contentWidth - 2 * S(kRowPaddingX) -
                                                     S(kModifiedBarBox) * 2);
    HDC dc = GetDC(window_);
    HGDIOBJ old = SelectObject(dc, uiFont_);

    const std::wstring countText = resultCountText();
    int badgeTextWidth = 0;
    if (!countText.empty()) {
        SelectObject(dc, smallFont_);
        RECT measure{0, 0, 0, 0};
        DrawTextW(dc, countText.c_str(), -1, &measure,
                  DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        badgeTextWidth = measure.right;
    }
    const int searchTop = header_.top + S(kHeaderPaddingTop);
    const int searchHeight = S(kSearchHeight);
    const int actionSize = S(kActionLabelSize);
    const int controlsWidth = actionSize * 2;
    const int buttonTop = searchTop + (searchHeight - actionSize) / 2;
    searchFilter_ = {header_.right - S(1) - actionSize, buttonTop, header_.right - S(1),
                     buttonTop + actionSize};
    searchClear_ = {searchFilter_.left - actionSize, buttonTop, searchFilter_.left,
                    buttonTop + actionSize};
    // "N Settings Found" is the .monaco-count-badge.long variant: radius 2,
    // 3 px horizontal padding, with min-width 18 px inherited from the base rule.
    const nc::widget::BadgeMetrics badge =
        countText.empty()
            ? nc::widget::BadgeMetrics{}
            : nc::widget::badgeMetrics(theme_, nc::widget::BadgeKind::Long, badgeTextWidth,
                                       dpi_);
    const int countWidth = countText.empty() ? 0 : badge.width + S(3);
    const int innerWidth = std::max<int>(0, header_.right - header_.left);
    int searchWidth = innerWidth - S(10) - countWidth - controlsWidth - S(12);
    searchWidth = std::max(1, searchWidth);
    searchBox_ = {header_.left, searchTop, header_.left + searchWidth, searchTop + searchHeight};
    countBadge_ = {};
    if (!countText.empty()) {
        countBadge_ = {searchClear_.left - S(3) - badge.width,
                       searchTop + (searchHeight - badge.height) / 2,
                       searchClear_.left - S(3),
                       searchTop + (searchHeight + badge.height) / 2};
    }

    // Settings header controls: one "User" scope tab, the same 32-ish pixel row
    // VS Code builds with padding 7px 8px 6.5px and a 13 px label.
    const int tabsTop = searchBox_.bottom + S(kHeaderTabsGap);
    headerTabs_ = {header_.left, tabsTop, header_.right, header_.bottom - 1};
    userTab_ = {};
    if (headerTabs_.bottom > headerTabs_.top) {
        SelectObject(dc, uiFont_);
        RECT tabMeasure{0, 0, 0, 0};
        const std::wstring tabLabel = T(Str::SettingsScopeUser);
        DrawTextW(dc, tabLabel.c_str(), -1, &tabMeasure,
                  DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        userTab_ = {header_.left, tabsTop, header_.left + tabMeasure.right + 2 * S(kTabPaddingX),
                    header_.bottom - 1};
    }

    SelectObject(dc, uiFont_);
    int y = 0;
    for (Row &row : rows_) {
        row.top = y;
        row.choiceBoxes.clear();
        if (row.header) {
            row.height = S(kGroupRowHeight);
            y += row.height;
            continue;
        }
        // Label: one line, then the description wrapped under it.
        SelectObject(dc, boldFont_);
        RECT measure{0, 0, textWidth, 0};
        DrawTextW(dc, row.title.c_str(), -1, &measure, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        const int labelHeight = measure.bottom;
        row.labelHeight = labelHeight;
        SelectObject(dc, uiFont_);
        RECT descMeasure{0, 0, textWidth, 0};
        DrawTextW(dc, row.description.c_str(), -1, &descMeasure,
                  DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        const int descHeight = row.description.empty() ? 0 : descMeasure.bottom;

        const int controlTop = y + S(kRowPaddingTop) + labelHeight + S(kTitleBottomPadding) +
                               descHeight + S(kValueMarginTop);
        const int controlLeft = list.left + S(kRowPaddingX) + S(kModifiedBarBox);
        const int maxControlW = std::max<int>(S(40), textWidth);
        int controlHeight = 0;
        if (row.type == SettingBoolean) {
            controlHeight = S(kCheckboxSize);
        } else if (row.type == SettingNumber) {
            controlHeight = S(kTextInputHeight);
            const int w = std::min(maxControlW, std::max<int>(S(kNumberInputMinWidth), S(120)));
            row.control = {controlLeft, controlTop, controlLeft + w,
                           controlTop + controlHeight};
        } else if (row.type == SettingEnum) {
            controlHeight = S(kDropdownHeight);
            const int w = std::min(maxControlW, S(kDropdownWidth));
            row.control = {controlLeft, controlTop, controlLeft + w,
                           controlTop + controlHeight};
        } else {
            controlHeight = S(kTextInputHeight);
            const int w = std::min(maxControlW, S(kTextInputWidth));
            row.control = {controlLeft, controlTop, controlLeft + w,
                           controlTop + controlHeight};
        }
        if (row.type == SettingBoolean) {
            row.control = {controlLeft, controlTop, controlLeft + S(kCheckboxSize),
                           controlTop + S(kCheckboxSize)};
        }
        const int bottomPad =
            (row.type == SettingBoolean || row.type == SettingEnum) ? S(kRowBottomBool)
                                                                    : S(kRowPaddingBottom);
        row.height = controlTop - y + controlHeight + bottomPad;
        y += row.height;
    }
    SelectObject(dc, old);
    ReleaseDC(window_, dc);

    clampScroll();
    if (edit_) {
        // The EDIT lives inside the 1 px border and is vertically centred so the
        // text/cue banner does not hug the top edge. Horizontal padding is set
        // with EM_SETMARGINS after WM_SETFONT.
        const RECT search = searchBox_;
        int lineH = S(18);
        HDC editDc = GetDC(edit_);
        if (editDc) {
            HGDIOBJ oldF = SelectObject(editDc, uiFont_);
            TEXTMETRICW tm{};
            if (GetTextMetricsW(editDc, &tm) && tm.tmHeight > 0) lineH = tm.tmHeight;
            SelectObject(editDc, oldF);
            ReleaseDC(edit_, editDc);
        }
        const int innerH = std::max<int>(1, (search.bottom - search.top) - 2 * S(1));
        const int editH = std::min(innerH, lineH);
        const int editTop = search.top + S(1) + (innerH - editH) / 2;
        SetWindowPos(edit_, HWND_TOP, search.left + S(1), editTop,
                     std::max<int>(1, (search.right - search.left) - 2 * S(1)), editH,
                     SWP_NOZORDER | SWP_NOACTIVATE);
        SendMessageW(edit_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELPARAM(S(kSearchPaddingX), S(kSearchPaddingX)));
    }
}

void SettingsEditor::ensureCaretVisible(int rowIndex) {
    if (rowIndex < 0 || rowIndex >= static_cast<int>(rows_.size())) return;
    const Row &row = rows_[rowIndex];
    const RECT list = listRect();
    const int view = list.bottom - list.top;
    if (row.top < scroll_) {
        scroll_ = row.top;
    } else if (row.top + row.height > scroll_ + view) {
        scroll_ = row.top + row.height - view;
    }
    clampScroll();
}

int SettingsEditor::rowAt(POINT point) const {
    const RECT list = listRect();
    if (!gdi::contains(list, point)) return -1;
    const int y = point.y - list.top + scroll_;
    for (size_t i = 0; i < rows_.size(); ++i) {
        if (y >= rows_[i].top && y < rows_[i].top + rows_[i].height) return static_cast<int>(i);
    }
    return -1;
}

int SettingsEditor::tocRowAt(POINT point) const {
    const RECT toc = tocRect();
    if (!gdi::contains(toc, point)) return -1;
    const int y = point.y - toc.top + tocScroll_;
    for (size_t i = 0; i < toc_.size(); ++i) {
        if (y >= toc_[i].top && y < toc_[i].top + toc_[i].height) return static_cast<int>(i);
    }
    return -1;
}

int SettingsEditor::tocHitTestRowForTest(int row) const {
    if (row < 0 || row >= static_cast<int>(toc_.size())) return -1;
    const RECT toc = tocRect();
    POINT point{toc.left + S(kTocIndent), toc.top + row * S(kTocRowHeight) + S(kTocRowHeight) / 2};
    return tocRowAt(point);
}

void SettingsEditor::clickTocRowForTest(int row) {
    if (row < 0 || row >= static_cast<int>(toc_.size())) return;
    const RECT toc = tocRect();
    const int x = toc.left + S(kTocIndent);
    const int y = toc.top + row * S(kTocRowHeight) + S(kTocRowHeight) / 2;
    SendMessageW(window_, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, y));
    SendMessageW(window_, WM_LBUTTONUP, 0, MAKELPARAM(x, y));
}

// ---------------------------------------------------------------- commit

void SettingsEditor::commit(int rowIndex, const std::string &value) {
    if (!settings_ || rowIndex < 0 || rowIndex >= static_cast<int>(rows_.size())) return;
    Row &row = rows_[rowIndex];
    if (row.header) return;
    if (!settingSet(settings_, row.key, value)) return;
    // Persist immediately: VS Code debounces by 200 ms for scalars, but a save on
    // each change is indistinguishable here and survives a crash.
    settings_->save();
    if (apply_) apply_();
    settingGet(*settings_, row.key, &row.value);
    row.modified = settingModified(*settings_, row.key);
    layout();
    InvalidateRect(window_, nullptr, FALSE);
}

void SettingsEditor::commitBool(int rowIndex) {
    if (rowIndex < 0 || rowIndex >= static_cast<int>(rows_.size())) return;
    const Row &row = rows_[rowIndex];
    commit(rowIndex, row.value == "true" ? "false" : "true");
}

void SettingsEditor::commitEnum(int rowIndex, int choiceIndex) {
    if (rowIndex < 0 || rowIndex >= static_cast<int>(rows_.size())) return;
    const Row &row = rows_[rowIndex];
    if (choiceIndex < 0 || choiceIndex >= static_cast<int>(row.values.size())) return;
    commit(rowIndex, row.values[static_cast<size_t>(choiceIndex)]);
}

void SettingsEditor::commitText(int rowIndex, const std::wstring &text) {
    commit(rowIndex, narrowUtf8(text));
}

void SettingsEditor::beginEdit(int rowIndex) {
    if (rowIndex < 0 || rowIndex >= static_cast<int>(rows_.size())) return;
    const Row &row = rows_[rowIndex];
    if (row.header || row.type == SettingBoolean || row.type == SettingEnum) return;
    editingRow_ = rowIndex;
    if (!valueEdit_) {
        valueEdit_ = CreateWindowExW(0, L"EDIT", L"", WS_CHILD | ES_LEFT | ES_AUTOHSCROLL, 0, 0,
                                     0, 0, window_, reinterpret_cast<HMENU>(2),
                                     GetModuleHandleW(nullptr), nullptr);
        SendMessageW(valueEdit_, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
        SendMessageW(valueEdit_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELPARAM(S(kTextInputPaddingX), S(kTextInputPaddingX)));
    }
    SetWindowTextW(valueEdit_, widenUtf8(row.value).c_str());
    const RECT list = listRect();
    const RECT target = gdi::offsetRect(row.control, 0, list.top - scroll_);
    SetWindowPos(valueEdit_, HWND_TOP, target.left, target.top, target.right - target.left,
                 target.bottom - target.top, SWP_SHOWWINDOW);
    SetFocus(valueEdit_);
    SendMessageW(valueEdit_, EM_SETSEL, 0, -1);
    InvalidateRect(window_, nullptr, FALSE);
}

void SettingsEditor::endEdit(bool commitValue) {
    if (editingRow_ < 0 || !valueEdit_) {
        editingRow_ = -1;
        return;
    }
    const int index = editingRow_;
    editingRow_ = -1;
    if (commitValue) {
        const int length = GetWindowTextLengthW(valueEdit_);
        std::wstring text(static_cast<size_t>(length) + 1, L'\0');
        GetWindowTextW(valueEdit_, text.data(), length + 1);
        text.resize(static_cast<size_t>(length));
        commitText(index, text);
    }
    ShowWindow(valueEdit_, SW_HIDE);
    InvalidateRect(window_, nullptr, FALSE);
}

// ---------------------------------------------------------------- paint

void SettingsEditor::paint(HDC dc, const RECT &invalid) {
    RECT client{};
    GetClientRect(window_, &client);
    const int width = client.right;
    const int height = client.bottom;
    if (width <= 0 || height <= 0) return;

    RECT dirty{};
    if (!IntersectRect(&dirty, &invalid, &client)) return;
    if (dirty.right <= dirty.left || dirty.bottom <= dirty.top) return;

    HDC target = dc;
    if (!memDC_ || memWidth_ != width || memHeight_ != height) {
        if (memDC_) {
            if (memOld_) SelectObject(memDC_, memOld_);
            DeleteDC(memDC_);
            memDC_ = nullptr;
        }
        if (memBitmap_) {
            DeleteObject(memBitmap_);
            memBitmap_ = nullptr;
        }
        memDC_ = CreateCompatibleDC(dc);
        if (memDC_) {
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = width;
            info.bmiHeader.biHeight = -height;
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            void *bits = nullptr;
            memBitmap_ = CreateDIBSection(dc, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (memBitmap_) {
                memOld_ = SelectObject(memDC_, memBitmap_);
                memWidth_ = width;
                memHeight_ = height;
                target = memDC_;
            }
        }
    } else {
        target = memDC_;
    }

    auto overlaps = [&dirty](const RECT &r) {
        return dirty.left < r.right && dirty.right > r.left && dirty.top < r.bottom &&
               dirty.bottom > r.top;
    };
    gdi::fillSolid(target, dirty, toColor(theme_.editorBackground));
    if (overlaps(header_)) paintHeader(target);
    if (noResults()) {
        if (overlaps(listPanel_)) paintNoResults(target);
    } else {
        if (overlaps(tocPanel_)) paintToc(target);
        if (overlaps(listPanel_)) paintRows(target, dirty);
    }

    if (target != dc) {
        const int dirtyW = dirty.right - dirty.left;
        const int dirtyH = dirty.bottom - dirty.top;
        BitBlt(dc, dirty.left, dirty.top, dirtyW, dirtyH, target, dirty.left, dirty.top, SRCCOPY);
    }
}

COLORREF SettingsEditor::settingsBorderColor() const {
    // settingsEditorColorRegistry.ts:20 registers settings.headerBorder as
    // PANEL_BORDER, which theme.ts:482-487 defines as #808080 at 35 %.
    return gdi::blend(Rgba{0x80, 0x80, 0x80, 89}, theme_.editorBackground);
}

void SettingsEditor::paintHeader(HDC dc) {
    SetBkMode(dc, TRANSPARENT);
    HGDIOBJ oldFont = SelectObject(dc, uiFont_);

    // Search box: 1 px border, 2 px radius (inputBox.css:11), input colours.
    const RECT search = searchBox_;
    gdi::fillSolid(dc, search, toColor(theme_.inputBackground));
    const Rgba searchBorder =
        theme_.inputBorder.a > 0 ? theme_.inputBorder : theme_.widgetBorder;
    gdi::frameRounded(dc, search, toColor(searchBorder), S(2));
    if (edit_ && GetFocus() == edit_) {
        gdi::frameRounded(dc, search, toColor(theme_.focusBorder), S(2));
    }

    // "N Settings Found" badge, present only while a search is active. Uses the
    // shared .monaco-count-badge.long painter (countBadge.css:19-24, widgets.hpp).
    if (countBadge_.right > countBadge_.left && countBadge_.bottom > countBadge_.top) {
        const std::wstring count = resultCountText();
        HGDIOBJ oldFont = SelectObject(dc, smallFont_);
        RECT measure{0, 0, 0, 0};
        DrawTextW(dc, count.c_str(), -1, &measure,
                  DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        SelectObject(dc, oldFont);
        nc::widget::paintBadge(dc, countBadge_, count.c_str(), measure.right, smallFont_,
                               nc::widget::BadgeKind::Long, theme_, dpi_);
    }

    // Action bar: clear search then filter dropdown (settingsEditor2.ts:763-777
    // pushes clearInputAction followed by filterAction, label:false icon:true).
    auto paintAction = [&](const RECT &button, bool hovered, bool enabled, unsigned codepoint) {
        if (hovered && enabled) {
            gdi::fillRounded(dc, button,
                             gdi::blend(theme_.toolbarHoverBackground, theme_.editorBackground),
                             S(5));
        }
        RECT glyph{button.left + (button.right - button.left - S(16)) / 2,
                   button.top + (button.bottom - button.top - S(16)) / 2,
                   button.left + (button.right - button.left + S(16)) / 2,
                   button.top + (button.bottom - button.top + S(16)) / 2};
        Rgba colour = theme_.iconForeground;
        if (!enabled) colour.a = 128;
        drawCodiconGlyph(dc, assetDir_, codepoint, 16, dpi_, colour, glyph);
    };
    paintAction(searchClear_, hoverSearchClear_, !query_.empty(), 0xEABFu /* clear-all */);
    paintAction(searchFilter_, hoverSearchFilter_, true, 0xEAF1u /* filter */);

    paintHeaderControls(dc);
    SelectObject(dc, oldFont);
}

void SettingsEditor::paintHeaderControls(HDC dc) {
    if (headerTabs_.bottom <= headerTabs_.top) return;
    const int borderY = header_.bottom - 1;
    // settingsEditor2.css:71-76: a 1 px rule under the User/Workspace switcher.
    gdi::fillSolid(dc, RECT{headerTabs_.left, borderY, headerTabs_.right, borderY + 1},
                   settingsBorderColor());
    if (userTab_.right <= userTab_.left) return;
    SelectObject(dc, uiFont_);
    SetBkMode(dc, TRANSPARENT);
    const COLORREF headerFg = toColor(theme_.panelTitleActiveForeground);
    SetTextColor(dc, headerFg);
    RECT label{userTab_.left + S(kTabPaddingX), userTab_.top, userTab_.right - S(kTabPaddingX),
               borderY};
    DrawTextW(dc, T(Str::SettingsScopeUser), -1, &label,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    // settings-tabs-widget .action-label.checked has a 1 px bottom border in
    // settings.headerForeground; it sits on top of the header rule.
    gdi::fillSolid(dc, RECT{userTab_.left, borderY, userTab_.right, borderY + 1}, headerFg);
}

void SettingsEditor::paintNoResults(HDC dc) {
    // settingsEditor2.css:200-207: hidden except under `.no-results`, then a
    // normal-weight message 20 px below the header, 24 px from the pane edge.
    RECT message{header_.left, listPanel_.top + S(kNoResultsMarginTop), header_.right,
                 listPanel_.top + S(kNoResultsMarginTop) + S(24)};
    SelectObject(dc, uiFont_);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, toColor(theme_.editorForeground));
    DrawTextW(dc, T(Str::SettingsNoResults), -1, &message,
              DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
}

void SettingsEditor::paintToc(HDC dc) {
    if (tocPanel_.right <= tocPanel_.left) return;
    const RECT toc = tocPanel_;
    gdi::fillSolid(dc, toc, toColor(theme_.editorBackground));
    // splitview.css:56-72: a 1 px separator between the two panes, coloured
    // settings.sashBorder (the same #808080 @ 35 % as the header rule).
    if (divider_.right > divider_.left) {
        gdi::fillSolid(dc, divider_, settingsBorderColor());
    }

    HGDIOBJ old = SelectObject(dc, uiFont_);
    SetBkMode(dc, TRANSPARENT);
    // TOC rows are stored content-relative. The old code stored toc.top + y here
    // while tocRowAt() compared against a toc.top-relative click, which made
    // clicks land tens of pixels below the visible row.
    int y = 0;
    for (size_t i = 0; i < toc_.size(); ++i) {
        TocRow &row = toc_[i];
        row.top = y;
        row.height = S(kTocRowHeight);
        y += row.height;
        const int screenTop = toc.top + row.top - tocScroll_;
        if (screenTop + row.height < toc.top || screenTop > toc.bottom) continue;
        const bool selected = row.category == selectedCategory_ &&
                              row.subcategory == selectedSubcategory_ && query_.empty();
        // tocTree.ts:251-260: the selection is bold text, not a filled bar, and
        // the background stays editor.background in every state. Non-selected
        // entries use foreground at 90 % (settingsEditor2.css:298-301).
        SelectObject(dc, selected ? boldFont_ : uiFont_);
        if (selected) {
            SetTextColor(dc, toColor(theme_.panelTitleActiveForeground));
        } else {
            Rgba textColour = theme_.foreground;
            textColour.a = 230;
            SetTextColor(dc, gdi::blend(textColour, theme_.editorBackground));
        }
        RECT text{toc.left + S(kTocIndent) + S(row.depth) * S(kTocIndent) + S(kTocIndent),
                  screenTop, toc.right - S(4), screenTop + row.height};
        DrawTextW(dc, row.label.c_str(), -1, &text,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
    SelectObject(dc, old);
}

void SettingsEditor::paintRows(HDC dc, const RECT &dirty) {
    const RECT list = listRect();
    SaveDC(dc);
    IntersectClipRect(dc, list.left, list.top, list.right, list.bottom);
    for (size_t i = 0; i < rows_.size(); ++i) {
        const Row &row = rows_[i];
        const int top = list.top + row.top - scroll_;
        if (top + row.height < list.top || top > list.bottom) continue;
        // Only the invalidated band is going to be blitted; skip the rest.
        if (top + row.height <= dirty.top || top >= dirty.bottom) continue;
        paintRow(dc, static_cast<int>(i));
    }
    RestoreDC(dc, -1);

    // The list scrollbar, drawn only when the content overflows.
    const int content = contentHeight();
    const int view = list.bottom - list.top;
    if (content > view && view > 0) {
        const int trackWidth = S(theme_.listScrollbarWidth);
        RECT track{list.right - trackWidth, list.top, list.right, list.bottom};
        int thumb = std::max<int>(S(theme_.scrollbarMinSliderSize),
                                  view * view / std::max(1, content));
        thumb = std::min(thumb, view);
        const int thumbTop = track.top + (view - thumb) * scroll_ / std::max(1, maxScroll());
        RECT slider{track.left + S(2), thumbTop, track.right - S(2), thumbTop + thumb};
        // Shared VS Code scrollbar thumb (square corners, scrollbarSlider.*).
        nc::widget::paintScrollbarThumb(dc, slider, nc::widget::ScrollbarState::Normal,
                                        theme_.editorBackground, theme_, dpi_);
    }
}

void SettingsEditor::paintRow(HDC dc, int index) {
    if (index < 0 || index >= static_cast<int>(rows_.size())) return;
    const Row &row = rows_[index];
    const RECT list = listRect();
    const int top = list.top + row.top - scroll_;
    const int left = list.left;
    const int right = list.right;

    if (row.header) {
        // settingsEditor2.css:713-731: 26 px at level 1, 22 px at level 2, weight
        // 600, padding 10 px with a 15 px left inset.
        SelectObject(dc, row.headerLevel >= 2 ? groupFont2_ : groupFont1_);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, toColor(theme_.panelTitleActiveForeground));
        RECT text{left + S(kGroupPaddingLeft), top + S(kGroupPadding),
                  right - S(kGroupPadding), top + row.height - S(kGroupPadding)};
        DrawTextW(dc, row.title.c_str(), -1, &text,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        return;
    }

    const bool hovered = hoverRow_ == index;
    if (hovered) {
        // settingsEditorColorRegistry.ts:51-56 / :44-49: rowHoverBackground blended
        // gently over the editor background so it works on both Dark+ and Light+.
        const Rgba over{theme_.listHoverBackground.r, theme_.listHoverBackground.g,
                        theme_.listHoverBackground.b, 128};
        gdi::fillSolid(dc, RECT{left, top, right, top + row.height},
                       gdi::blend(over, theme_.editorBackground));
    }

    // settingsEditor2.css:405-420: a 2 px rail inside a 6 px box, 15 px from the
    // top and 18 px from the bottom.
    if (row.modified) {
        RECT rail{left + S(kModifiedBarLeft), top + S(kModifiedBarTop),
                  left + S(kModifiedBarLeft) + std::max(1, S(kModifiedBarWidth)),
                  top + row.height - S(kModifiedBarBottom)};
        if (rail.bottom > rail.top) gdi::fillSolid(dc, rail, kModifiedIndicator);
    }

    SetBkMode(dc, TRANSPARENT);
    const int textLeft = left + S(kRowPaddingX) + S(kModifiedBarBox);
    const int textRight = right - S(kRowPaddingX);
    // Label height is measured once in layout(); recomputing it here meant a
    // DT_CALCRECT on every visible row of every scroll frame.
    const int labelHeight = row.labelHeight;
    // settingsEditor2.css:184-187 / settingsTree.ts:966: label text is
    // settings.headerForeground, not the general workbench foreground.
    SetTextColor(dc, toColor(theme_.panelTitleActiveForeground));
    RECT label{textLeft, top + S(kRowPaddingTop), textRight,
               top + S(kRowPaddingTop) + labelHeight};
    DrawTextW(dc, row.title.c_str(), -1, &label,
              DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    const int labelBottom = label.bottom + S(kTitleBottomPadding);

    if (!row.description.empty()) {
        SelectObject(dc, uiFont_);
        // settingsEditor2.css:497-503: the description is 90 % of the foreground.
        Rgba descColour = theme_.foreground;
        descColour.a = 230;
        SetTextColor(dc, gdi::blend(descColour, theme_.editorBackground));
        RECT desc{textLeft, labelBottom, textRight, top + row.height};
        DrawTextW(dc, row.description.c_str(), -1, &desc,
                  DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);
    }

    // The control, translated from content space to screen space.
    const RECT control = gdi::offsetRect(row.control, 0, list.top - scroll_);
    const Rgba controlBorder =
        theme_.inputBorder.a > 0 ? theme_.inputBorder : theme_.widgetBorder;
    if (row.type == SettingBoolean) {
        // Shared .monaco-checkbox geometry/colours: 18x18, radius 3, checkbox.*
        // (checkbox.css, inputColors.ts:83-91).
        const bool on = row.value == "true";
        const nc::widget::CheckboxPaint check = nc::widget::checkboxPaint(theme_, dpi_);
        gdi::fillRounded(dc, control, toColor(check.background), check.radius);
        if (check.border.a > 0) {
            gdi::frameRounded(dc, control, toColor(check.border), check.radius);
        }
        if (on) {
            // toggle.css:49: the check glyph is a 16 px codicon inside the 18 px
            // box, tinted with checkbox.foreground.
            RECT glyph{control.left + (control.right - control.left - S(16)) / 2,
                       control.top + (control.bottom - control.top - S(16)) / 2,
                       control.left + (control.right - control.left + S(16)) / 2,
                       control.top + (control.bottom - control.top + S(16)) / 2};
            drawCodiconGlyph(dc, assetDir_, 0xEAB2u /* check */, 16, dpi_, check.foreground,
                             glyph);
        }
    } else if (row.type == SettingEnum) {
        gdi::fillSolid(dc, control, toColor(theme_.inputBackground));
        gdi::frameRounded(dc, control, toColor(controlBorder), S(2));
        std::wstring shown = widenUtf8(row.value);
        for (size_t i = 0; i < row.values.size(); ++i) {
            if (row.values[i] == row.value && i < row.choices.size()) {
                shown = row.choices[i];
                break;
            }
        }
        SelectObject(dc, uiFont_);
        SetTextColor(dc, toColor(theme_.inputForeground));
        RECT text{control.left + S(kDropdownPaddingX), control.top, control.right - S(20),
                  control.bottom};
        DrawTextW(dc, shown.c_str(), -1, &text,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        RECT chevron{control.right - S(18), control.top + S(7), control.right - S(4),
                     control.bottom - S(7)};
        drawCodiconGlyph(dc, assetDir_, 0xEAB4u /* chevron-down */, 12, dpi_,
                         theme_.iconForeground, chevron);
    } else {
        if (editingRow_ == index) return;  // the real EDIT is on top
        gdi::fillSolid(dc, control, toColor(theme_.inputBackground));
        gdi::frameRounded(dc, control, toColor(controlBorder), S(2));
        SelectObject(dc, uiFont_);
        SetTextColor(dc, toColor(theme_.inputForeground));
        RECT text{control.left + S(kTextInputPaddingX), control.top,
                  control.right - S(kTextInputPaddingX), control.bottom};
        DrawTextW(dc, widenUtf8(row.value).c_str(), -1, &text,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
}

// ---------------------------------------------------------------- events

void SettingsEditor::handleEnumPopup(int rowIndex) {
    if (rowIndex < 0 || rowIndex >= static_cast<int>(rows_.size())) return;
    const Row &row = rows_[rowIndex];
    if (row.type != SettingEnum) return;
    // A dropdown is a popup menu of the enum labels, like VS Code's select box.
    std::vector<MenuItem> items;
    items.reserve(row.choices.size());
    for (size_t i = 0; i < row.choices.size(); ++i) {
        items.push_back({static_cast<int>(i) + 1, row.choices[i].c_str(), L""});
    }
    if (items.empty()) return;
    const RECT list = listRect();
    POINT anchor{row.control.left, row.control.bottom + list.top - scroll_};
    ClientToScreen(window_, &anchor);
    const int chosen = showMenuPopup(window_, anchor.x, anchor.y, items.data(),
                                     static_cast<int>(items.size()), theme_);
    if (chosen <= 0) return;
    commitEnum(rowIndex, chosen - 1);
}

LRESULT CALLBACK SettingsEditor::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == WM_NCCREATE) {
        auto *self = reinterpret_cast<SettingsEditor *>(
            reinterpret_cast<CREATESTRUCTW *>(lParam)->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        self->window_ = hwnd;
        return TRUE;
    }
    auto *self = reinterpret_cast<SettingsEditor *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    return self->handle(msg, wParam, lParam);
}

LRESULT SettingsEditor::handle(UINT msg, WPARAM wParam, LPARAM lParam) {
    if (isTouchMouseMessage(msg) && isTouchPromotedMouseInput()) return 0;
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(window_, &ps);
            paint(dc, ps.rcPaint);
            EndPaint(window_, &ps);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        case WM_CTLCOLOREDIT: {
            // A real EDIT paints with the system colours unless the parent answers
            // this; without it the search box is a white box on a dark theme.
            HDC dc = reinterpret_cast<HDC>(wParam);
            SetTextColor(dc, toColor(theme_.inputForeground));
            SetBkColor(dc, toColor(theme_.inputBackground));
            if (!backgroundBrush_) {
                backgroundBrush_ = CreateSolidBrush(toColor(theme_.editorBackground));
            }
            if (!inputBrush_) {
                inputBrush_ = CreateSolidBrush(toColor(theme_.inputBackground));
            }
            return reinterpret_cast<LRESULT>(inputBrush_);
        }
        case WM_SIZE:
            layout();
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        case WM_TOUCH:
            touch_.handleTouchMessage(wParam, lParam);
            return 0;
        case WM_POINTERDOWN:
        case WM_POINTERUPDATE:
        case WM_POINTERUP:
        case WM_POINTERCAPTURECHANGED:
            touch_.handlePointerMessage(msg, wParam, lParam);
            return 0;
        case WM_TIMER:
            if (wParam == kTouchInertiaTimerId) {
                touch_.tickInertia(static_cast<long long>(GetTickCount64()));
                return 0;
            }
            break;
        case WM_DESTROY:
            touch_.detach();
            return 0;
        case WM_SETFOCUS:
            if (edit_) SetFocus(edit_);
            return 0;
        case WM_COMMAND: {
            // The search box: LOWORD == 1 is the EDIT's id, HIWORD == EN_CHANGE.
            if (LOWORD(wParam) == 1 && HIWORD(wParam) == EN_CHANGE) {
                const int length = GetWindowTextLengthW(edit_);
                std::wstring text(static_cast<size_t>(length) + 1, L'\0');
                GetWindowTextW(edit_, text.data(), length + 1);
                text.resize(static_cast<size_t>(length));
                if (text != query_) setQuery(text);
                return 0;
            }
            if (LOWORD(wParam) == 2 && HIWORD(wParam) == EN_KILLFOCUS) {
                endEdit(true);
                return 0;
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(window_, &point);
            const int lines = delta / WHEEL_DELTA;
            if (gdi::contains(tocRect(), point)) {
                const RECT toc = tocRect();
                const int totalToc = static_cast<int>(toc_.size()) * S(kTocRowHeight);
                const int maxToc = std::max(0, totalToc - static_cast<int>(toc.bottom - toc.top));
                tocScroll_ = std::clamp(tocScroll_ - lines * S(kTocRowHeight * 3), 0, maxToc);
                InvalidateRect(window_, &toc, FALSE);
            } else {
                scrollBy(-lines * S(kTocRowHeight * 3));
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const int row = rowAt(point);
            const int toc = tocRowAt(point);
            const bool overClear =
                !query_.empty() && gdi::contains(searchClear_, point);
            const bool overFilter = gdi::contains(searchFilter_, point);
            if (row != hoverRow_ || toc != hoverToc_ || overClear != hoverSearchClear_ ||
                overFilter != hoverSearchFilter_) {
                hoverRow_ = row;
                hoverToc_ = toc;
                hoverSearchClear_ = overClear;
                hoverSearchFilter_ = overFilter;
                InvalidateRect(window_, nullptr, FALSE);
            }
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window_, 0};
            TrackMouseEvent(&track);
            return 0;
        }
        case WM_MOUSELEAVE:
            if (hoverRow_ != -1 || hoverToc_ != -1 || hoverSearchClear_ || hoverSearchFilter_) {
                hoverRow_ = -1;
                hoverToc_ = -1;
                hoverSearchClear_ = false;
                hoverSearchFilter_ = false;
                InvalidateRect(window_, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN: {
            SetFocus(window_);
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            if (gdi::contains(searchClear_, point)) {
                if (!query_.empty()) applyQueryFromEdit(L"");
                return 0;
            }
            if (gdi::contains(searchFilter_, point)) {
                showFilterPopup();
                return 0;
            }
            const int toc = tocRowAt(point);
            if (toc >= 0) {
                selectCategory(toc_[static_cast<size_t>(toc)].category,
                               toc_[static_cast<size_t>(toc)].subcategory);
                return 0;
            }
            const int row = rowAt(point);
            if (row < 0) {
                endEdit(true);
                return 0;
            }
            const Row &target = rows_[static_cast<size_t>(row)];
            if (target.header) {
                endEdit(true);
                return 0;
            }
            endEdit(true);
            if (target.type == SettingBoolean) {
                commitBool(row);
            } else if (target.type == SettingEnum) {
                handleEnumPopup(row);
            } else {
                beginEdit(row);
            }
            return 0;
        }
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE && edit_ && GetFocus() == edit_) {
                if (!query_.empty()) {
                    SetWindowTextW(edit_, L"");
                    setQuery(L"");
                }
                return 0;
            }
            break;
        default:
            break;
    }
    return DefWindowProcW(window_, msg, wParam, lParam);
}

// ---------------------------------------------------------------- diagnostics

std::wstring SettingsEditor::diagnostics() const {
    wchar_t buffer[512];
    const RECT list = listRect();
    const RECT toc = tocRect();
    const RECT search = searchRect();
    RECT client{};
    if (window_) GetClientRect(window_, &client);
    // swprintf_s on the MSVC runtime does not implement %zu, so every count is
    // cast to int here; a mismatched specifier printed garbage upper halves.
    swprintf_s(buffer,
               L"settings-ui client=%ldx%ld visible=%d query=[%ls] toc=%ldx%ld tocRows=%d "
               L"list=%ld,%ld settings=%d rows=%d scroll=%d header=%ld "
               L"search=%ld,%ld,%ld,%ld selected=[%hs/%hs] noResults=%d",
               client.right, client.bottom, visible() ? 1 : 0, query_.c_str(),
               toc.right - toc.left, toc.bottom - toc.top, static_cast<int>(toc_.size()),
               list.left, list.top, settingCount_, static_cast<int>(rows_.size()), scroll_,
               header_.bottom, search.left, search.top, search.right, search.bottom,
               selectedCategory_.c_str(), selectedSubcategory_.c_str(), noResults() ? 1 : 0);
    std::wstring out = buffer;
    for (size_t i = 0; i < rows_.size() && i < 6; ++i) {
        out += L" | ";
        out += rows_[i].header ? L"# " : L"* ";
        out += rows_[i].title;
        if (!rows_[i].header) {
            out += L"=";
            out += widenUtf8(rows_[i].value);
        }
    }
    return out;
}

}  // namespace nc
