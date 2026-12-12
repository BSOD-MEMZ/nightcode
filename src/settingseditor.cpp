// NightCode - the Settings editor (see settingseditor.hpp).
//
// Every metric here comes from docs/ref-settings-ui.md, which cites the VS Code
// 1.104.0 file:line for each number. The comments name the CSS rule so a later
// change can be checked against the reference instead of guessed.
#include "settingseditor.hpp"

#include <windowsx.h>
#include <shlwapi.h>

#include <algorithm>
#include <cstring>
#include "gdih.hpp"
#include "i18n.hpp"
#include "icons.hpp"
#include "menupopup.hpp"

namespace nc {
namespace {

constexpr wchar_t kClassName[] = L"NC_SettingsEditor";

// ---------------------------------------------------------------- metrics
//
// settingsEditor2.css / settingsTree.ts / tocTree.ts, all from 1.104.0.

constexpr int kMaxWidth = 1200;            // settingsEditor2.css:13 max-width
constexpr int kHeaderMarginTop = 11;       // :26
constexpr int kHeaderPaddingTop = 3;       // :27
constexpr int kHeaderPaddingX = 24;        // :28-29
constexpr int kHeaderHeight = 72;          // settingsEditor2.ts:2040
constexpr int kBodyMarginTop = 14;         // :171-173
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
constexpr int kCheckboxMarginRight = 9;    // settingsEditor2.css:631-639
constexpr int kTextInputWidth = 420;       // :654-656
constexpr int kTextInputPaddingX = 6;      // inputBox.css:11-22
constexpr int kTextInputHeight = 28;       // 4+4 pad + 1+1 border + 18 line
constexpr int kNumberInputMinWidth = 200;  // :650-652
constexpr int kDropdownHeight = 26;        // :663-672
constexpr int kDropdownWidth = 320;        // :663-672
constexpr int kDropdownPaddingX = 6;       // :663-672
constexpr int kSearchHeight = 26;          // suggestEnabledInput.css:6-9
constexpr int kSearchPaddingX = 6;         // :6-9
constexpr int kLabelGap = 7;               // :462
constexpr int kTitleBottomPadding = 2;     // :397

// The search box is a real EDIT so typing works without a custom key handler;
// its font matches suggestEnabledInput.ts:468-469 (13 px / 20 px).
constexpr int kSearchFontSize = 13;

COLORREF toColor(const Rgba &colour) { return gdi::toColor(colour); }

// The theme carries no settings.* colours (1.104.0 registers them in
// settingsEditorColorRegistry.ts, not in the workbench theme); the Dark+
// defaults from that file are used directly, with the modified rail and the
// focused/hover row blends.
constexpr COLORREF kSettingsHeaderForeground = RGB(0xE7, 0xE7, 0xE7);  // :14
constexpr COLORREF kModifiedIndicator = RGB(0x0C, 0x7D, 0x9D);         // :14-19
constexpr COLORREF kFocusedRowBackground = RGB(0x2A, 0x2D, 0x2E);      // #2A2D2E @60 %
constexpr COLORREF kHoverRowBackground = RGB(0x2A, 0x2D, 0x2E);        // #2A2D2E @30 %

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
    dpi_ = owner ? static_cast<int>(GetDpiForWindow(owner)) : 96;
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
                            WS_CHILD | WS_VISIBLE | ES_LEFT | ES_AUTOHSCROLL | ES_MULTILINE,
                            0, 0, 0, 0, window_, reinterpret_cast<HMENU>(1),
                            GetModuleHandleW(nullptr), nullptr);
    if (edit_) {
        SendMessageW(edit_, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                     MAKELPARAM(S(kSearchPaddingX), S(kSearchPaddingX)));
    }

    ensureFonts();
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
    const wchar_t *family = isChinese() ? L"Microsoft YaHei UI" : L"Segoe UI";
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
    }
}

void SettingsEditor::setTheme(const Theme &theme) {
    theme_ = theme;
    ensureFonts();
    if (window_) {
        layout();
        InvalidateRect(window_, nullptr, TRUE);
    }
}

void SettingsEditor::setDpi(int dpi) {
    if (dpi <= 0 || dpi == dpi_) return;
    dpi_ = dpi;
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
    static const struct {
        const char *category;
        const char *subcategory;
    } kOrder[] = {
        {"Commonly Used", ""},
        {"Text Editor", ""},
        {"Text Editor", "Font"},
        {"Text Editor", "Formatting"},
        {"Text Editor", "Suggestions"},
        {"Text Editor", "Folding"},
        {"Workbench", ""},
        {"Workbench", "Appearance"},
        {"Workbench", "Editor Management"},
        {"Features", ""},
        {"Features", "Files"},
        {"Features", "Chat"},
    };
    for (const auto &entry : kOrder) {
        bool present = false;
        if (std::strcmp(entry.category, "Commonly Used") == 0) {
            // "Commonly Used" is synthesized, not a category any descriptor
            // declares (settingsLayout.ts:19-39), so it is present whenever the
            // curated keys exist at all.
            present = true;
        }
        for (const SettingDescriptor &descriptor : settingDescriptors()) {
            if (present) break;
            if (descriptor.category != entry.category) continue;
            if (entry.subcategory[0] != '\0' && descriptor.subcategory != entry.subcategory) {
                continue;
            }
            present = true;
            break;
        }
        if (!present) continue;
        TocRow row;
        row.label = widenUtf8(entry.subcategory[0] == '\0' ? entry.category : entry.subcategory);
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
    // description; `@modified` filters to changed settings.
    const std::wstring needle = lowerCase(query_);
    if (needle == L"@modified") return settingModified(*settings_, descriptor.key);
    const std::wstring key = lowerCase(widenUtf8(descriptor.key));
    const std::wstring label = lowerCase(descriptor.label);
    const std::wstring description = lowerCase(descriptor.description);
    if (key.find(needle) != std::wstring::npos) return true;
    if (label.find(needle) != std::wstring::npos) return true;
    if (description.find(needle) != std::wstring::npos) return true;
    return false;
}

int SettingsEditor::rebuildRows() {
    rows_.clear();
    settingCount_ = 0;
    if (!settings_) return 0;

    // "Commonly Used" is the curated list VS Code unshifts to the front
    // (settingsLayout.ts:19-39).
    static const char *const kCommonlyUsed[] = {
        "editor.fontSize", "editor.formatOnSave", "files.autoSave", "editor.tabSize",
        "workbench.colorTheme"};

    // With a query, the TOC filter is ignored and every matching setting is
    // listed under its own category header (settingsSearchTocBehavior 'filter').
    const bool searching = !query_.empty();

    std::vector<std::string> groups;
    auto addGroup = [&groups](const std::string &name) {
        if (std::find(groups.begin(), groups.end(), name) == groups.end()) groups.push_back(name);
    };
    if (searching) {
        for (const SettingDescriptor &descriptor : settingDescriptors()) {
            if (!matchesQuery(descriptor)) continue;
            addGroup(descriptor.subcategory.empty()
                         ? descriptor.category
                         : descriptor.category + " / " + descriptor.subcategory);
        }
    } else if (selectedCategory_ == "Commonly Used") {
        groups.push_back("Commonly Used");
    } else {
        groups.push_back(selectedSubcategory_.empty()
                             ? selectedCategory_
                             : selectedCategory_ + " / " + selectedSubcategory_);
    }

    auto pushSetting = [&](const SettingDescriptor &descriptor) {
        Row row;
        row.title = descriptor.label;
        row.description = descriptor.description;
        row.key = descriptor.key;
        row.type = descriptor.type;
        row.choices = descriptor.choices;
        row.values = descriptor.values;
        settingGet(*settings_, descriptor.key, &row.value);
        row.modified = settingModified(*settings_, descriptor.key);
        rows_.push_back(std::move(row));
        ++settingCount_;
    };

    for (const std::string &group : groups) {
        Row header;
        header.header = true;
        header.title = widenUtf8(group);
        rows_.push_back(std::move(header));

        if (searching) {
            for (const SettingDescriptor &descriptor : settingDescriptors()) {
                if (!matchesQuery(descriptor)) continue;
                const std::string name =
                    descriptor.subcategory.empty()
                        ? descriptor.category
                        : descriptor.category + " / " + descriptor.subcategory;
                if (name != group) continue;
                pushSetting(descriptor);
            }
            continue;
        }
        if (selectedCategory_ == "Commonly Used") {
            for (const char *key : kCommonlyUsed) {
                for (const SettingDescriptor &descriptor : settingDescriptors()) {
                    if (descriptor.key == key) {
                        pushSetting(descriptor);
                        break;
                    }
                }
            }
            continue;
        }
        for (const SettingDescriptor &descriptor : settingDescriptors()) {
            if (descriptor.category != selectedCategory_) continue;
            if (!selectedSubcategory_.empty() && descriptor.subcategory != selectedSubcategory_) {
                continue;
            }
            pushSetting(descriptor);
        }
    }
    return settingCount_;
}

void SettingsEditor::setQuery(const std::wstring &query) {
    query_ = query;
    scroll_ = 0;
    rebuildRows();
    layout();
    InvalidateRect(window_, nullptr, TRUE);
}

void SettingsEditor::setQueryForTest(const std::wstring &query) {
    if (edit_) SetWindowTextW(edit_, query.c_str());
    setQuery(query);
}

// ---------------------------------------------------------------- layout

RECT SettingsEditor::searchRect() const {
    return RECT{header_.left, header_.top + S(kHeaderMarginTop) + S(kHeaderPaddingTop),
                header_.right, header_.top + S(kHeaderMarginTop) + S(kHeaderPaddingTop) +
                                   S(kSearchHeight)};
}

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
    InvalidateRect(window_, nullptr, FALSE);
}

void SettingsEditor::layout() {
    if (!window_) return;
    RECT client{};
    GetClientRect(window_, &client);
    const int width = client.right;
    const int height = client.bottom;
    if (width <= 0 || height <= 0) return;

    // settingsEditor2.css:13-14: max-width 1200, centred.
    const int paneWidth = std::min(width, S(kMaxWidth));
    const int paneLeft = (width - paneWidth) / 2;

    header_ = {paneLeft, 0, paneLeft + paneWidth, S(kHeaderHeight)};

    // settingsEditor2.css:171-173: the split view starts 14 px below the header.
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
    // from its text and control (settingsTree.ts:2493-2502).
    const RECT list = listRect();
    const int contentWidth = list.right - list.left;
    const int textWidth = std::max<int>(S(80), contentWidth - 2 * S(kRowPaddingX) -
                                                     S(kModifiedBarBox) * 2);
    HDC dc = GetDC(window_);
    HGDIOBJ old = SelectObject(dc, uiFont_);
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
        RECT measure{0, 0, textWidth, 0};
        DrawTextW(dc, row.title.c_str(), -1, &measure, DT_CALCRECT | DT_SINGLELINE | DT_NOPREFIX);
        const int labelHeight = measure.bottom;
        RECT descMeasure{0, 0, textWidth, 0};
        DrawTextW(dc, row.description.c_str(), -1, &descMeasure,
                  DT_CALCRECT | DT_WORDBREAK | DT_NOPREFIX);
        const int descHeight = row.description.empty() ? 0 : descMeasure.bottom;

        const int controlTop = y + S(kRowPaddingTop) + labelHeight + S(kTitleBottomPadding) +
                               descHeight + S(kValueMarginTop);
        int controlHeight = 0;
        if (row.type == SettingBoolean) {
            controlHeight = S(kCheckboxSize);
        } else if (row.type == SettingNumber) {
            controlHeight = S(kTextInputHeight);
            const int w = std::max<int>(S(kNumberInputMinWidth), S(120));
            row.control = {list.left + S(kRowPaddingX), controlTop,
                           list.left + S(kRowPaddingX) + w, controlTop + controlHeight};
        } else if (row.type == SettingEnum) {
            controlHeight = S(kDropdownHeight);
            row.control = {list.left + S(kRowPaddingX), controlTop,
                           list.left + S(kRowPaddingX) + S(kDropdownWidth),
                           controlTop + controlHeight};
        } else {
            controlHeight = S(kTextInputHeight);
            row.control = {list.left + S(kRowPaddingX), controlTop,
                           list.left + S(kRowPaddingX) + S(kTextInputWidth),
                           controlTop + controlHeight};
        }
        if (row.type == SettingBoolean) {
            row.control = {list.left + S(kRowPaddingX), controlTop,
                           list.left + S(kRowPaddingX) + S(kCheckboxSize),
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
        const RECT search = searchRect();
        SetWindowPos(edit_, HWND_TOP, search.left + S(kSearchPaddingX), search.top + S(2),
                     std::max<int>(1, (search.right - search.left) - 2 * S(kSearchPaddingX)),
                     std::max<int>(1, S(kSearchHeight) - S(4)), SWP_NOACTIVATE);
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

void SettingsEditor::paint(HDC dc) {
    RECT client{};
    GetClientRect(window_, &client);
    const int width = client.right;
    const int height = client.bottom;
    if (width <= 0 || height <= 0) return;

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

    gdi::fillSolid(target, client, toColor(theme_.editorBackground));
    paintHeader(target);
    paintToc(target);
    paintRows(target);

    if (target != dc) BitBlt(dc, 0, 0, width, height, target, 0, 0, SRCCOPY);
}

void SettingsEditor::paintHeader(HDC dc) {
    SetBkMode(dc, TRANSPARENT);
    // The search box is the only header control this build renders; VS Code also
    // shows the clear/filter/sort action bar and the "N Settings Found" badge,
    // drawn here as a plain count so the row reads the same.
    const RECT search = searchRect();
    gdi::fillSolid(dc, search, toColor(theme_.inputBackground));
    gdi::frameRounded(dc, search, toColor(theme_.inputBorder), S(2));

    if (edit_ && GetFocus() == edit_) {
        gdi::frameRounded(dc, search, toColor(theme_.focusBorder), S(2));
    }

    HGDIOBJ old = SelectObject(dc, smallFont_);
    SetTextColor(dc, toColor(theme_.descriptionForeground));
    wchar_t count[64];
    swprintf_s(count, L"%d", settingCount_);
    RECT badge{search.right - S(40), search.top, search.right - S(4), search.bottom};
    DrawTextW(dc, count, -1, &badge,
              DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, old);
}

void SettingsEditor::paintToc(HDC dc) {
    if (tocPanel_.right <= tocPanel_.left) return;
    const RECT toc = tocPanel_;
    gdi::fillSolid(dc, toc, toColor(theme_.editorBackground));
    // splitview.css:56-72: a 1 px separator between the two panes.
    if (divider_.right > divider_.left) {
        gdi::fillSolid(dc, divider_, toColor(theme_.editorBackground));
    }

    HGDIOBJ old = SelectObject(dc, uiFont_);
    SetBkMode(dc, TRANSPARENT);
    int y = toc.top - tocScroll_;
    for (size_t i = 0; i < toc_.size(); ++i) {
        TocRow &row = toc_[i];
        row.top = y;
        row.height = S(kTocRowHeight);
        y += row.height;
        if (row.top + row.height < toc.top || row.top > toc.bottom) continue;
        const bool selected = row.category == selectedCategory_ &&
                              row.subcategory == selectedSubcategory_ && query_.empty();
        // tocTree.ts:251-260: the selection is bold text, not a filled bar, and
        // the background stays editor.background in every state.
        SelectObject(dc, selected ? boldFont_ : uiFont_);
        SetTextColor(dc, selected ? kSettingsHeaderForeground : toColor(theme_.foreground));
        RECT text{toc.left + S(kTocIndent) + S(row.depth) * S(kTocIndent) + S(kTocIndent),
                  row.top, toc.right - S(4), row.top + row.height};
        DrawTextW(dc, row.label.c_str(), -1, &text,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }
    SelectObject(dc, old);
}

void SettingsEditor::paintRows(HDC dc) {
    const RECT list = listRect();
    SaveDC(dc);
    IntersectClipRect(dc, list.left, list.top, list.right, list.bottom);
    for (size_t i = 0; i < rows_.size(); ++i) {
        const Row &row = rows_[i];
        const int top = list.top + row.top - scroll_;
        if (top + row.height < list.top || top > list.bottom) continue;
        paintRow(dc, static_cast<int>(i));
    }
    RestoreDC(dc, -1);

    // The list scrollbar, drawn only when the content overflows.
    const int content = contentHeight();
    const int view = list.bottom - list.top;
    if (content > view && view > 0) {
        const int trackWidth = S(10);
        RECT track{list.right - trackWidth, list.top, list.right, list.bottom};
        int thumb = std::max<int>(S(20), trackWidth * view / std::max(1, content));
        thumb = std::min(thumb, view);
        const int thumbTop = track.top + (view - thumb) * scroll_ / std::max(1, maxScroll());
        RECT slider{track.left + S(2), thumbTop, track.right - S(2), thumbTop + thumb};
        gdi::fillRounded(dc, slider, toColor(theme_.scrollbarSlider), S(2));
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
        SelectObject(dc, groupFont1_);
        SetBkMode(dc, TRANSPARENT);
        SetTextColor(dc, kSettingsHeaderForeground);
        RECT text{left + S(kGroupPaddingLeft), top + S(kGroupPadding),
                  right - S(kGroupPadding), top + row.height - S(kGroupPadding)};
        DrawTextW(dc, row.title.c_str(), -1, &text,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        return;
    }

    const bool hovered = hoverRow_ == index;
    const bool focused = edit_ && GetFocus() == edit_ && hovered;
    if (hovered) {
        // settingsEditorColorRegistry.ts:51-56 / :44-49: 30 % / 60 % of #2A2D2E.
        const Rgba over = hovered && !focused ? Rgba{0x2A, 0x2D, 0x2E, 77}
                                              : Rgba{0x2A, 0x2D, 0x2E, 153};
        gdi::fillSolid(dc, RECT{left, top, right, top + row.height},
                       gdi::blend(over, theme_.editorBackground));
    }

    // settingsEditor2.css:405-420: a 2 px rail inside a 6 px box, 15 px from the
    // top and 18 px from the bottom.
    if (row.modified) {
        RECT rail{left + S(kModifiedBarLeft), top + S(kModifiedBarTop),
                  left + S(kModifiedBarLeft) + S(kModifiedBarWidth),
                  top + row.height - S(kModifiedBarBottom)};
        if (rail.bottom > rail.top) gdi::fillSolid(dc, rail, kModifiedIndicator);
    }

    SetBkMode(dc, TRANSPARENT);
    const int textLeft = left + S(kRowPaddingX) + S(kModifiedBarBox);
    const int textRight = right - S(kRowPaddingX);
    SelectObject(dc, boldFont_);
    SetTextColor(dc, toColor(theme_.foreground));
    RECT label{textLeft, top + S(kRowPaddingTop), textRight, top + S(kRowPaddingTop) + S(18)};
    DrawTextW(dc, row.title.c_str(), -1, &label,
              DT_LEFT | DT_TOP | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    const int labelBottom = label.bottom;

    if (!row.description.empty()) {
        SelectObject(dc, uiFont_);
        // settingsEditor2.css:497-503: the description is 90 % of the foreground.
        SetTextColor(dc, gdi::blend(Rgba{0xCC, 0xCC, 0xCC, 230}, theme_.editorBackground));
        RECT desc{textLeft, labelBottom, textRight, labelBottom + S(200)};
        DrawTextW(dc, row.description.c_str(), -1, &desc,
                  DT_LEFT | DT_TOP | DT_WORDBREAK | DT_NOPREFIX);
    }

    // The control, translated from content space to screen space.
    const RECT control = gdi::offsetRect(row.control, 0, list.top - scroll_);
    if (row.type == SettingBoolean) {
        // toggle.css:40-50: 18x18, radius 3, 1 px border; settingsWidgets.css:26-30
        // gives Dark+ #3C3C3C / #F0F0F0 / #6B6B6B.
        const bool on = row.value == "true";
        gdi::fillRounded(dc, control, toColor(theme_.inputBackground), S(kCheckboxRadius));
        gdi::frameRounded(dc, control, RGB(0x6B, 0x6B, 0x6B), S(kCheckboxRadius));
        if (on) {
            SelectObject(dc, uiFont_);
            SetTextColor(dc, RGB(0xF0, 0xF0, 0xF0));
            RECT glyph = control;
            DrawTextW(dc, L"\u2713", -1, &glyph,
                      DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
        }
    } else if (row.type == SettingEnum) {
        gdi::fillSolid(dc, control, toColor(theme_.inputBackground));
        gdi::frameRounded(dc, control, toColor(theme_.inputBorder), S(2));
        std::wstring shown = widenUtf8(row.value);
        for (size_t i = 0; i < row.values.size(); ++i) {
            if (row.values[i] == row.value && i < row.choices.size()) {
                shown = row.choices[i];
                break;
            }
        }
        SelectObject(dc, uiFont_);
        SetTextColor(dc, RGB(0xF0, 0xF0, 0xF0));
        RECT text{control.left + S(kDropdownPaddingX), control.top, control.right - S(20),
                  control.bottom};
        DrawTextW(dc, shown.c_str(), -1, &text,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        RECT chevron{control.right - S(18), control.top + S(7), control.right - S(4),
                     control.bottom - S(7)};
        drawAssetIcon(dc, assetDir_, "chevron-down", "muted", chevron, 12, dpi_);
    } else {
        if (editingRow_ == index) return;  // the real EDIT is on top
        gdi::fillSolid(dc, control, toColor(theme_.inputBackground));
        gdi::frameRounded(dc, control, toColor(theme_.inputBorder), S(2));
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
    switch (msg) {
        case WM_PAINT: {
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(window_, &ps);
            paint(dc);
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
                tocScroll_ = std::max(0, tocScroll_ - lines * S(kTocRowHeight * 3));
                InvalidateRect(window_, nullptr, FALSE);
            } else {
                scrollBy(-lines * S(kTocRowHeight * 3));
            }
            return 0;
        }
        case WM_MOUSEMOVE: {
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const int row = rowAt(point);
            const int toc = tocRowAt(point);
            if (row != hoverRow_ || toc != hoverToc_) {
                hoverRow_ = row;
                hoverToc_ = toc;
                InvalidateRect(window_, nullptr, FALSE);
            }
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window_, 0};
            TrackMouseEvent(&track);
            return 0;
        }
        case WM_MOUSELEAVE:
            if (hoverRow_ != -1 || hoverToc_ != -1) {
                hoverRow_ = -1;
                hoverToc_ = -1;
                InvalidateRect(window_, nullptr, FALSE);
            }
            return 0;
        case WM_LBUTTONDOWN: {
            SetFocus(window_);
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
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
               L"search=%ld,%ld,%ld,%ld",
               client.right, client.bottom, visible() ? 1 : 0, query_.c_str(),
               toc.right - toc.left, toc.bottom - toc.top, static_cast<int>(toc_.size()),
               list.left, list.top, settingCount_, static_cast<int>(rows_.size()), scroll_,
               header_.bottom, search.left, search.top, search.right, search.bottom);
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
