#include "modeldialog.hpp"

#include <windowsx.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <iterator>

#include "i18n.hpp"
#include "menupopup.hpp"
#include "wincompat.hpp"

namespace nc {
namespace {

constexpr wchar_t kClassName[] = L"NC_ModelDialog";
constexpr int kIdBase = 3101;
constexpr int kIdKey = 3102;
constexpr int kIdModel = 3103;
constexpr int kIdTokens = 3104;
constexpr int kMenuEffortBase = 700;

constexpr int kHoverPresetBase = 20;
constexpr int kHoverEffort = 40;
constexpr int kHoverSave = 41;
constexpr int kHoverCancel = 42;
constexpr int kHoverDelete = 43;
constexpr int kHoverClose = 44;

COLORREF toColor(const Rgba &c) { return RGB(c.r, c.g, c.b); }

COLORREF blend(const Rgba &foreground, const Rgba &background) {
    if (foreground.a >= 255) return toColor(foreground);
    if (foreground.a <= 0) return toColor(background);
    const int a = foreground.a;
    auto mix = [a](uint8_t f, uint8_t b) {
        return static_cast<uint8_t>((f * a + b * (255 - a) + 127) / 255);
    };
    Rgba out{mix(foreground.r, background.r), mix(foreground.g, background.g),
             mix(foreground.b, background.b), 255};
    return toColor(out);
}

void fillRounded(HDC dc, const RECT &rect, COLORREF colour, int radius) {
    if (rect.right <= rect.left || rect.bottom <= rect.top) return;
    HBRUSH brush = CreateSolidBrush(colour);
    HGDIOBJ oldBrush = SelectObject(dc, brush);
    HGDIOBJ oldPen = SelectObject(dc, GetStockObject(NULL_PEN));
    if (radius <= 0) {
        Rectangle(dc, rect.left, rect.top, rect.right, rect.bottom);
    } else {
        RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius * 2, radius * 2);
    }
    SelectObject(dc, oldPen);
    SelectObject(dc, oldBrush);
    DeleteObject(brush);
}

void frameRounded(HDC dc, const RECT &rect, COLORREF colour, int radius) {
    if (rect.right <= rect.left || rect.bottom <= rect.top) return;
    HPEN pen = CreatePen(PS_SOLID, 1, colour);
    HGDIOBJ oldPen = SelectObject(dc, pen);
    HGDIOBJ oldBrush = SelectObject(dc, GetStockObject(NULL_BRUSH));
    if (radius <= 0) {
        Rectangle(dc, rect.left, rect.top, rect.right, rect.bottom);
    } else {
        RoundRect(dc, rect.left, rect.top, rect.right, rect.bottom, radius * 2, radius * 2);
    }
    SelectObject(dc, oldBrush);
    SelectObject(dc, oldPen);
    DeleteObject(pen);
}

std::string trimAscii(const std::string &text) {
    size_t begin = 0;
    size_t end = text.size();
    while (begin < end && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return text.substr(begin, end - begin);
}

}  // namespace

bool ModelDialog::create(HWND owner, const Theme &theme, const std::wstring &assetDir) {
    if (window_) return true;
    owner_ = owner;
    assetDir_ = assetDir;
    theme_ = theme;
    dpi_ = owner ? static_cast<int>(wincompat::dpiForWindow(owner)) : 96;
    if (dpi_ <= 0) dpi_ = 96;

    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_DBLCLKS | CS_DROPSHADOW;
        wc.lpfnWndProc = &ModelDialog::wndProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.lpszClassName = kClassName;
        RegisterClassExW(&wc);
        registered = true;
    }

    window_ = CreateWindowExW(WS_EX_TOOLWINDOW, kClassName, T(Str::ModelDialogTitle), WS_POPUP,
                              0, 0, S(640), S(540), owner, nullptr, GetModuleHandleW(nullptr),
                              this);
    if (!window_) return false;
    ensureFonts();

    auto makeEdit = [&](int id, DWORD extra) {
        HWND edit = CreateWindowExW(0, L"EDIT", L"",
                                    WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | extra, 0, 0, 10, 10,
                                    window_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)),
                                    GetModuleHandleW(nullptr), nullptr);
        if (edit) SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
        return edit;
    };
    baseEdit_ = makeEdit(kIdBase, 0);
    keyEdit_ = makeEdit(kIdKey, ES_PASSWORD);
    modelEdit_ = makeEdit(kIdModel, 0);
    tokensEdit_ = makeEdit(kIdTokens, ES_NUMBER);

    ShowWindow(window_, SW_HIDE);
    return true;
}

void ModelDialog::destroyFonts() {
    for (HFONT *font : {&uiFont_, &titleFont_, &smallFont_, &boldFont_}) {
        if (*font) {
            DeleteObject(*font);
            *font = nullptr;
        }
    }
    if (editBrush_) {
        DeleteObject(editBrush_);
        editBrush_ = nullptr;
    }
}

void ModelDialog::ensureFonts() {
    destroyFonts();
    const wchar_t *family = uiFontFamily();
    auto make = [this, family](int sizePx, int weight) {
        return CreateFontW(-MulDiv(sizePx, dpi_, 96), 0, 0, 0, weight, FALSE, FALSE, FALSE,
                           DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
                           CLEARTYPE_QUALITY, DEFAULT_PITCH | FF_DONTCARE, family);
    };
    uiFont_ = make(theme_.chatBodyFontSize, FW_NORMAL);
    boldFont_ = make(theme_.chatBodyFontSize, FW_SEMIBOLD);
    smallFont_ = make(theme_.chatSmallFontSize, FW_NORMAL);
    titleFont_ = make(theme_.chatHeading3Size, FW_SEMIBOLD);
    editBrush_ = CreateSolidBrush(toColor(theme_.inputBackground));
    for (HWND edit : {baseEdit_, keyEdit_, modelEdit_, tokensEdit_}) {
        if (edit) SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont_), TRUE);
    }
}

void ModelDialog::setTheme(const Theme &theme) {
    theme_ = theme;
    ensureFonts();
    if (window_) InvalidateRect(window_, nullptr, TRUE);
}

void ModelDialog::setDpi(int dpi) {
    if (dpi <= 0 || dpi == dpi_) return;
    dpi_ = dpi;
    ensureFonts();
    layout();
    InvalidateRect(window_, nullptr, TRUE);
}

bool ModelDialog::visible() const { return window_ && IsWindowVisible(window_); }

void ModelDialog::show() {
    if (!window_) return;
    store_ = loadAiProviderStore();
    AiConfig active;
    for (const AiConfig &provider : store_.providers) {
        if (provider.providerId == store_.active) {
            active = provider;
            break;
        }
    }
    if (active.providerId.empty() && !store_.providers.empty()) active = store_.providers.front();
    providerId_ = active.providerId;
    providerLabel_ = active.providerLabel;
    kind_ = active.kind;
    wire_ = active.wire;
    baseUrl_ = active.baseUrl;
    apiKey_ = active.apiKey;
    model_ = active.model;
    effort_ = active.effort;
    maxTokens_ = active.maxTokens;
    presetIndex_ = -1;
    for (int i = 0; i < static_cast<int>(aiProviderPresets().size()); ++i) {
        if (aiProviderPresets()[i].id == providerId_) {
            presetIndex_ = i;
            break;
        }
    }
    if (presetIndex_ < 0) {
        for (int i = 0; i < static_cast<int>(aiProviderPresets().size()); ++i) {
            if (aiProviderPresets()[i].kind == kind_) {
                presetIndex_ = i;
                break;
            }
        }
    }
    if (presetIndex_ < 0) presetIndex_ = static_cast<int>(aiProviderPresets().size()) - 1;
    error_.clear();
    syncFields();
    layout();

    RECT owner{};
    GetWindowRect(owner_, &owner);
    RECT window{};
    GetWindowRect(window_, &window);
    const int width = window.right - window.left;
    const int height = window.bottom - window.top;
    int x = owner.left + ((owner.right - owner.left) - width) / 2;
    int y = owner.top + ((owner.bottom - owner.top) - height) / 2;
    RECT work{};
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
    x = std::max<int>(work.left + S(8), std::min<int>(x, work.right - width - S(8)));
    y = std::max<int>(work.top + S(8), std::min<int>(y, work.bottom - height - S(8)));
    SetWindowPos(window_, HWND_TOP, x, y, width, height, SWP_SHOWWINDOW);
    SetForegroundWindow(window_);
    if (keyEdit_ && fieldText(keyEdit_).empty()) {
        SetFocus(keyEdit_);
    } else if (modelEdit_) {
        SetFocus(modelEdit_);
    }
    InvalidateRect(window_, nullptr, TRUE);
}

void ModelDialog::hide() {
    if (!window_) return;
    ShowWindow(window_, SW_HIDE);
    if (owner_) SetForegroundWindow(owner_);
}

std::wstring ModelDialog::fieldText(HWND edit) const {
    if (!edit) return {};
    const int length = GetWindowTextLengthW(edit);
    if (length <= 0) return {};
    std::wstring text(static_cast<size_t>(length) + 1, L'\0');
    GetWindowTextW(edit, text.data(), length + 1);
    text.resize(static_cast<size_t>(length));
    return text;
}

void ModelDialog::setFieldText(HWND edit, const std::wstring &text) {
    if (edit) SetWindowTextW(edit, text.c_str());
}

void ModelDialog::syncFields() {
    setFieldText(baseEdit_, widenUtf8(baseUrl_));
    setFieldText(keyEdit_, widenUtf8(apiKey_));
    setFieldText(modelEdit_, widenUtf8(model_));
    setFieldText(tokensEdit_, std::to_wstring(maxTokens_));
}

void ModelDialog::fillFromPreset(int index) {
    if (index < 0 || index >= static_cast<int>(aiProviderPresets().size())) return;
    const AiProviderPreset &preset = aiProviderPresets()[index];
    const bool sameProvider = preset.id == providerId_;
    if (!sameProvider) apiKey_.clear();
    for (const AiConfig &provider : store_.providers) {
        if (provider.providerId == preset.id && apiKey_.empty()) apiKey_ = provider.apiKey;
    }
    providerId_ = preset.id;
    providerLabel_ = preset.label;
    kind_ = preset.kind;
    wire_ = preset.wire;
    baseUrl_ = preset.baseUrl;
    if (!preset.models.empty()) {
        model_ = preset.models.front().id;
        effort_ = preset.models.front().defaultEffort.empty() ? "high"
                                                              : preset.models.front().defaultEffort;
    }
    presetIndex_ = index;
    error_.clear();
    syncFields();
    InvalidateRect(window_, nullptr, TRUE);
}

std::vector<std::string> ModelDialog::effortOptions() const {
    if (kind_ == "openai" || kind_ == "custom") {
        return {"none", "low", "medium", "high", "xhigh", "max"};
    }
    if (kind_ == "anthropic") return {"low", "medium", "high", "xhigh", "max"};
    return {"low", "high", "max"};
}

void ModelDialog::showEffortMenu() {
    std::vector<std::string> options = effortOptions();
    std::vector<std::wstring> labels;
    labels.reserve(options.size());
    std::vector<MenuItem> items;
    for (size_t i = 0; i < options.size(); ++i) {
        labels.push_back(widenUtf8(options[i]));
        items.push_back(MenuItem{kMenuEffortBase + static_cast<int>(i), labels[i].c_str(),
                                 nullptr});
    }
    POINT point{effortRect_.left, effortRect_.bottom};
    ClientToScreen(window_, &point);
    const int command = showMenuPopup(window_, point.x, point.y, items.data(),
                                      static_cast<int>(items.size()), theme_);
    if (command >= kMenuEffortBase &&
        command < kMenuEffortBase + static_cast<int>(options.size())) {
        effort_ = options[static_cast<size_t>(command - kMenuEffortBase)];
        InvalidateRect(window_, nullptr, FALSE);
    }
}

void ModelDialog::save() {
    baseUrl_ = trimAscii(narrowUtf8(fieldText(baseEdit_)));
    apiKey_ = trimAscii(narrowUtf8(fieldText(keyEdit_)));
    model_ = trimAscii(narrowUtf8(fieldText(modelEdit_)));
    maxTokens_ = std::clamp(_wtoi(fieldText(tokensEdit_).c_str()), 256, 32768);
    while (!baseUrl_.empty() && baseUrl_.back() == '/') baseUrl_.pop_back();
    if (baseUrl_.empty() || model_.empty()) {
        error_ = T(Str::ModelErrorBaseUrlModel);
        InvalidateRect(window_, nullptr, FALSE);
        return;
    }
    AiConfig config;
    config.providerId = providerId_;
    config.providerLabel = providerLabel_;
    config.kind = kind_;
    config.wire = wire_;
    config.baseUrl = baseUrl_;
    config.apiKey = apiKey_;
    config.model = model_;
    config.effort = effort_;
    config.maxTokens = maxTokens_;
    if (config.providerId.empty()) {
        config.providerId = "custom-" + std::to_string(GetTickCount64());
        config.providerLabel = "Custom";
    }
    bool replaced = false;
    for (AiConfig &provider : store_.providers) {
        if (provider.providerId == config.providerId) {
            config.maxSteps = provider.maxSteps;
            provider = config;
            replaced = true;
            break;
        }
    }
    if (!replaced) {
        store_.providers.push_back(std::move(config));
        store_.active = store_.providers.back().providerId;
    } else {
        store_.active = providerId_;
    }
    if (!saveAiProviderStore(store_)) {
        error_ = T(Str::ModelErrorWrite);
        InvalidateRect(window_, nullptr, FALSE);
        return;
    }
    if (savedHandler_) {
        auto handler = savedHandler_;
        handler();
    }
    hide();
}

void ModelDialog::removeProvider() {
    if (store_.providers.size() <= 1) {
        error_ = T(Str::ModelErrorProvider);
        InvalidateRect(window_, nullptr, FALSE);
        return;
    }
    for (auto it = store_.providers.begin(); it != store_.providers.end(); ++it) {
        if (it->providerId == providerId_) {
            store_.providers.erase(it);
            break;
        }
    }
    store_.active = store_.providers.front().providerId;
    saveAiProviderStore(store_);
    if (savedHandler_) {
        auto handler = savedHandler_;
        handler();
    }
    hide();
}

void ModelDialog::layout() {
    if (!window_) return;
    RECT client{};
    GetClientRect(window_, &client);
    const int left = S(20);
    const int right = client.right - S(20);
    const int listWidth = S(200);
    const int fieldLeft = left + listWidth + S(24);
    const int fieldRight = right;
    const int rowHeight = S(38);
    const int rowGap = S(4);

    for (int i = 0; i < static_cast<int>(aiProviderPresets().size()) && i < 8; ++i) {
        const int top = S(78) + i * (rowHeight + rowGap);
        presetRects_[i] = {left, top, left + listWidth, top + rowHeight};
    }
    closeRect_ = {right - S(22), S(16), right, S(38)};

    auto field = [&](int y, int height) {
        RECT r{fieldLeft, y, fieldRight, y + height};
        return r;
    };
    const int editHeight = S(28);
    const int labelGap = S(24);
    const int first = S(78);
    const RECT base = field(first + labelGap, editHeight);
    const RECT key = field(base.bottom + S(28) + labelGap, editHeight);
    const RECT model = field(key.bottom + S(28) + labelGap, editHeight);
    effortRect_ = {fieldLeft, model.bottom + S(28) + labelGap, fieldLeft + S(150),
                   model.bottom + S(28) + labelGap + editHeight};

    auto move = [&](HWND edit, const RECT &rect) {
        if (edit) {
            SetWindowPos(edit, nullptr, rect.left, rect.top, rect.right - rect.left,
                         rect.bottom - rect.top, SWP_NOZORDER | SWP_NOACTIVATE);
        }
    };
    move(baseEdit_, base);
    move(keyEdit_, key);
    move(modelEdit_, model);
    RECT tokens{effortRect_.right + S(30), effortRect_.top, effortRect_.right + S(150),
                effortRect_.bottom};
    move(tokensEdit_, tokens);

    const int buttonTop = client.bottom - S(52);
    saveRect_ = {fieldLeft, buttonTop, fieldLeft + S(110), buttonTop + S(30)};
    cancelRect_ = {saveRect_.right + S(10), buttonTop, saveRect_.right + S(100),
                   buttonTop + S(30)};
    deleteRect_ = {cancelRect_.right + S(10), buttonTop, cancelRect_.right + S(90),
                   buttonTop + S(30)};
}

void ModelDialog::paint(HDC dc) {
    RECT client{};
    GetClientRect(window_, &client);
    HBRUSH background = CreateSolidBrush(toColor(theme_.editorBackground));
    FillRect(dc, &client, background);
    DeleteObject(background);
    frameRounded(dc, client, toColor(theme_.widgetBorder), S(8));

    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, toColor(theme_.foreground));
    HGDIOBJ old = SelectObject(dc, titleFont_);
    RECT title{S(20), S(14), client.right - S(60), S(42)};
    DrawTextW(dc, T(Str::ModelDialogTitle), -1, &title,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    SelectObject(dc, smallFont_);
    SetTextColor(dc, toColor(theme_.descriptionForeground));
    RECT subtitle{S(20), S(42), client.right - S(60), S(64)};
    DrawTextW(dc, T(Str::ModelDialogSubtitle), -1, &subtitle,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    SetTextColor(dc, toColor(theme_.descriptionForeground));
    RECT close{closeRect_};
    DrawTextW(dc, L"\u00D7", -1, &close, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    const auto &presets = aiProviderPresets();
    for (int i = 0; i < static_cast<int>(presets.size()) && i < 8; ++i) {
        const RECT &rect = presetRects_[i];
        const bool selected = i == presetIndex_;
        const bool hover = hover_ == kHoverPresetBase + i;
        if (selected || hover) {
            fillRounded(dc, rect,
                        selected ? toColor(theme_.inputBackground)
                                 : blend(theme_.toolbarHoverBackground, theme_.editorBackground),
                        S(4));
        }
        RECT label{rect.left + S(10), rect.top + S(3), rect.right - S(8), rect.top + S(20)};
        SelectObject(dc, boldFont_);
        SetTextColor(dc, toColor(selected ? theme_.foreground : theme_.editorForeground));
        DrawTextW(dc, widenUtf8(presets[i].label).c_str(), -1, &label,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
        RECT detail{rect.left + S(10), rect.top + S(19), rect.right - S(8), rect.bottom - S(2)};
        SelectObject(dc, smallFont_);
        SetTextColor(dc, toColor(theme_.descriptionForeground));
        std::wstring line = presets[i].models.empty()
                                ? widenUtf8(presets[i].baseUrl)
                                : widenUtf8(presets[i].models.front().label);
        DrawTextW(dc, line.c_str(), -1, &detail,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }

    auto label = [&](int y, const wchar_t *text) {
        RECT r{S(244), y, client.right - S(20), y + S(20)};
        SetTextColor(dc, toColor(theme_.descriptionForeground));
        DrawTextW(dc, text, -1, &r, DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    };
    const int first = S(78);
    label(first, T(Str::ModelBaseUrl));
    label(S(78) + S(28) + S(24) + S(24), T(Str::ModelApiKey));
    label(S(78) + 2 * (S(28) + S(24) + S(24)), T(Str::ModelName));
    label(S(78) + 3 * (S(28) + S(24) + S(24)), T(Str::ModelReasoning));
    RECT tokensLabel{effortRect_.right + S(30), effortRect_.top - S(22),
                     client.right - S(20), effortRect_.top};
    SetTextColor(dc, toColor(theme_.descriptionForeground));
    DrawTextW(dc, T(Str::ModelMaxTokens), -1, &tokensLabel,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    if (hover_ == kHoverEffort) {
        fillRounded(dc, effortRect_, toColor(theme_.inputBackground), S(4));
    }
    frameRounded(dc, effortRect_, toColor(theme_.widgetBorder), S(4));
    SetTextColor(dc, toColor(theme_.inputForeground));
    RECT effortText{effortRect_.left + S(10), effortRect_.top, effortRect_.right - S(20),
                    effortRect_.bottom};
    const std::string effortLabel = effort_.empty() ? "default" : effort_;
    DrawTextW(dc, widenUtf8(effortLabel).c_str(), -1, &effortText,
              DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    RECT chevron{effortRect_.right - S(18), effortRect_.top, effortRect_.right - S(4),
                 effortRect_.bottom};
    DrawTextW(dc, L"\u25BE", -1, &chevron,
              DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

    if (!error_.empty()) {
        RECT error{S(244), saveRect_.top - S(28), client.right - S(20), saveRect_.top};
        SetTextColor(dc, toColor(theme_.editorErrorForeground));
        DrawTextW(dc, error_.c_str(), -1, &error,
                  DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
    }

    auto button = [&](const RECT &rect, const wchar_t *text, bool primary, int hoverId) {
        const bool hover = hover_ == hoverId;
        COLORREF fill = primary ? toColor(theme_.focusBorder)
                                : toColor(theme_.inputBackground);
        if (!primary && hover) fill = blend(theme_.toolbarHoverBackground, theme_.editorBackground);
        fillRounded(dc, rect, fill, S(4));
        if (!primary) frameRounded(dc, rect, toColor(theme_.widgetBorder), S(4));
        SetTextColor(dc, primary ? RGB(255, 255, 255) : toColor(theme_.inputForeground));
        RECT textRect = rect;
        DrawTextW(dc, text, -1, &textRect,
                  DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    };
    button(saveRect_, T(Str::Save), true, kHoverSave);
    button(cancelRect_, T(Str::Cancel), false, kHoverCancel);
    button(deleteRect_, T(Str::ModelDeleteButton), false, kHoverDelete);

    SelectObject(dc, old);
}

LRESULT CALLBACK ModelDialog::wndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    ModelDialog *self = reinterpret_cast<ModelDialog *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (msg == WM_NCCREATE) {
        auto *create = reinterpret_cast<CREATESTRUCTW *>(lParam);
        self = static_cast<ModelDialog *>(create->lpCreateParams);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        // DefWindowProc must receive a real HWND even before CreateWindowExW
        // returns; otherwise WM_NCCREATE fails with ERROR_INVALID_WINDOW_HANDLE.
        self->window_ = hwnd;
    }
    if (!self) return DefWindowProcW(hwnd, msg, wParam, lParam);
    return self->handle(msg, wParam, lParam);
}

LRESULT ModelDialog::handle(UINT msg, WPARAM wParam, LPARAM lParam) {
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
            HDC dc = reinterpret_cast<HDC>(wParam);
            SetTextColor(dc, toColor(theme_.inputForeground));
            SetBkColor(dc, toColor(theme_.inputBackground));
            if (!editBrush_) editBrush_ = CreateSolidBrush(toColor(theme_.inputBackground));
            return reinterpret_cast<LRESULT>(editBrush_);
        }
        case WM_MOUSEMOVE: {
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            int hover = 0;
            for (int i = 0; i < static_cast<int>(aiProviderPresets().size()) && i < 8; ++i) {
                if (PtInRect(&presetRects_[i], point)) hover = kHoverPresetBase + i;
            }
            if (PtInRect(&effortRect_, point)) hover = kHoverEffort;
            if (PtInRect(&saveRect_, point)) hover = kHoverSave;
            if (PtInRect(&cancelRect_, point)) hover = kHoverCancel;
            if (PtInRect(&deleteRect_, point)) hover = kHoverDelete;
            if (PtInRect(&closeRect_, point)) hover = kHoverClose;
            if (hover != hover_) {
                hover_ = hover;
                InvalidateRect(window_, nullptr, FALSE);
            }
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, window_, 0};
            TrackMouseEvent(&track);
            return 0;
        }
        case WM_MOUSELEAVE:
            hover_ = 0;
            InvalidateRect(window_, nullptr, FALSE);
            return 0;
        case WM_LBUTTONDOWN: {
            POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            for (int i = 0; i < static_cast<int>(aiProviderPresets().size()) && i < 8; ++i) {
                if (PtInRect(&presetRects_[i], point)) {
                    fillFromPreset(i);
                    return 0;
                }
            }
            if (PtInRect(&effortRect_, point)) {
                showEffortMenu();
                return 0;
            }
            if (PtInRect(&saveRect_, point)) {
                save();
                return 0;
            }
            if (PtInRect(&cancelRect_, point) || PtInRect(&closeRect_, point)) {
                hide();
                return 0;
            }
            if (PtInRect(&deleteRect_, point)) {
                removeProvider();
                return 0;
            }
            return 0;
        }
        case WM_KEYDOWN:
            if (wParam == VK_ESCAPE) {
                hide();
                return 0;
            }
            break;
        case WM_CLOSE:
            hide();
            return 0;
        case WM_DESTROY:
            window_ = nullptr;
            return 0;
        default:
            break;
    }
    return DefWindowProcW(window_, msg, wParam, lParam);
}

}  // namespace nc
