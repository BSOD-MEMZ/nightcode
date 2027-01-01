#include "terminal.hpp"

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <string>

namespace nc {
namespace {

// ---- ConPTY, loaded dynamically -------------------------------------------
// MinGW's headers do not always declare these, and on Windows 10 < 1809 they do
// not exist at all, so the entry points are resolved at runtime.
using HPCON = void *;
using CreatePseudoConsoleFn = HRESULT(WINAPI *)(COORD, HANDLE, HANDLE, DWORD, HPCON *);
using ResizePseudoConsoleFn = HRESULT(WINAPI *)(HPCON, COORD);
using ClosePseudoConsoleFn = void(WINAPI *)(HPCON);

#ifndef PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE
#define PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE 0x00020016
#endif

struct ConPtyApi {
    CreatePseudoConsoleFn create = nullptr;
    ResizePseudoConsoleFn resize = nullptr;
    ClosePseudoConsoleFn close = nullptr;

    ConPtyApi() {
        HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
        if (!kernel) return;
        create = reinterpret_cast<CreatePseudoConsoleFn>(
            GetProcAddress(kernel, "CreatePseudoConsole"));
        resize = reinterpret_cast<ResizePseudoConsoleFn>(
            GetProcAddress(kernel, "ResizePseudoConsole"));
        close = reinterpret_cast<ClosePseudoConsoleFn>(
            GetProcAddress(kernel, "ClosePseudoConsole"));
    }

    bool ok() const { return create && resize && close; }
};

ConPtyApi &conpty() {
    static ConPtyApi api;
    return api;
}

// ---- WinPTY (Windows 7/8 fallback), loaded dynamically ---------------------
// Early VS Code used WinPTY on Windows before ConPTY existed. The DLL is never
// a static import: the exe must load on Windows 7, and on Windows 10+ this
// whole block stays untouched (ConPTY wins first).
using WinPtyConfigNewFn = void *(*)(unsigned long long, void **);
using WinPtyConfigSetInitialSizeFn = void (*)(void *, int, int);
using WinPtyConfigFreeFn = void (*)(void *);
using WinPtyOpenFn = void *(*)(const void *, void **);
using WinPtyConinNameFn = const wchar_t *(*)(void *);
using WinPtyConoutNameFn = const wchar_t *(*)(void *);
using WinPtySpawnConfigNewFn = void *(*)(unsigned long long, const wchar_t *,
                                         const wchar_t *, const wchar_t *,
                                         const wchar_t *, void **);
using WinPtySpawnConfigFreeFn = void (*)(void *);
using WinPtySpawnFn = BOOL (*)(void *, const void *, HANDLE *, HANDLE *, DWORD *, void **);
using WinPtySetSizeFn = BOOL (*)(void *, int, int, void **);
using WinPtyFreeFn = void (*)(void *);
using WinPtyErrorFreeFn = void (*)(void *);

constexpr unsigned long long kWinPtyFlagColorEscapes = 0x4ull;
constexpr unsigned long long kWinPtySpawnAutoShutdown = 1ull;

std::wstring executableDirectory() {
    wchar_t path[MAX_PATH]{};
    const DWORD length = GetModuleFileNameW(nullptr, path, MAX_PATH);
    if (length == 0 || length >= MAX_PATH) return {};
    std::wstring result(path, length);
    const size_t slash = result.find_last_of(L"\\/");
    if (slash != std::wstring::npos) result.resize(slash);
    return result;
}

struct WinPtyApi {
    HMODULE dll = nullptr;
    WinPtyConfigNewFn configNew = nullptr;
    WinPtyConfigSetInitialSizeFn configSetInitialSize = nullptr;
    WinPtyConfigFreeFn configFree = nullptr;
    WinPtyOpenFn open = nullptr;
    WinPtyConinNameFn coninName = nullptr;
    WinPtyConoutNameFn conoutName = nullptr;
    WinPtySpawnConfigNewFn spawnConfigNew = nullptr;
    WinPtySpawnConfigFreeFn spawnConfigFree = nullptr;
    WinPtySpawnFn spawn = nullptr;
    WinPtySetSizeFn setSize = nullptr;
    WinPtyFreeFn free = nullptr;
    WinPtyErrorFreeFn errorFree = nullptr;

    WinPtyApi() {
        const std::wstring dir = executableDirectory();
        if (dir.empty()) return;
        // winpty.dll launches winpty-agent.exe from the same directory.
        const std::wstring agent = dir + L"\\winpty-agent.exe";
        if (GetFileAttributesW(agent.c_str()) == INVALID_FILE_ATTRIBUTES) return;
        dll = LoadLibraryW((dir + L"\\winpty.dll").c_str());
        if (!dll) return;
        auto resolve = [this](const char *name) -> FARPROC {
            return GetProcAddress(dll, name);
        };
        configNew = reinterpret_cast<WinPtyConfigNewFn>(resolve("winpty_config_new"));
        configSetInitialSize = reinterpret_cast<WinPtyConfigSetInitialSizeFn>(
            resolve("winpty_config_set_initial_size"));
        configFree = reinterpret_cast<WinPtyConfigFreeFn>(resolve("winpty_config_free"));
        open = reinterpret_cast<WinPtyOpenFn>(resolve("winpty_open"));
        coninName = reinterpret_cast<WinPtyConinNameFn>(resolve("winpty_conin_name"));
        conoutName = reinterpret_cast<WinPtyConoutNameFn>(resolve("winpty_conout_name"));
        spawnConfigNew = reinterpret_cast<WinPtySpawnConfigNewFn>(
            resolve("winpty_spawn_config_new"));
        spawnConfigFree = reinterpret_cast<WinPtySpawnConfigFreeFn>(
            resolve("winpty_spawn_config_free"));
        spawn = reinterpret_cast<WinPtySpawnFn>(resolve("winpty_spawn"));
        setSize = reinterpret_cast<WinPtySetSizeFn>(resolve("winpty_set_size"));
        free = reinterpret_cast<WinPtyFreeFn>(resolve("winpty_free"));
        errorFree = reinterpret_cast<WinPtyErrorFreeFn>(resolve("winpty_error_free"));
    }

    bool available() const {
        return configNew && configSetInitialSize && configFree && open && coninName &&
               conoutName && spawnConfigNew && spawnConfigFree && spawn && setSize &&
               free && errorFree;
    }
};

WinPtyApi &winpty() {
    static WinPtyApi api;
    return api;
}

// ---- UTF-8 -----------------------------------------------------------------

// Decodes one code point from `data`. Returns 0 when the sequence is incomplete
// (caller keeps the bytes), or 1 with `consumed` set to the sequence length.
uint32_t decodeUtf8(const std::string &data, size_t offset, size_t &consumed) {
    consumed = 0;
    if (offset >= data.size()) return 0;
    const unsigned char first = static_cast<unsigned char>(data[offset]);
    if (first < 0x80) {
        consumed = 1;
        return first;
    }
    int extra = 0;
    uint32_t value = 0;
    if ((first & 0xE0) == 0xC0) {
        extra = 1;
        value = first & 0x1F;
    } else if ((first & 0xF0) == 0xE0) {
        extra = 2;
        value = first & 0x0F;
    } else if ((first & 0xF8) == 0xF0) {
        extra = 3;
        value = first & 0x07;
    } else {
        consumed = 1;  // invalid lead byte: drop it
        return 0xFFFD;
    }
    if (offset + static_cast<size_t>(extra) >= data.size()) return 0;  // incomplete
    for (int i = 1; i <= extra; ++i) {
        const unsigned char continuation = static_cast<unsigned char>(data[offset + i]);
        if ((continuation & 0xC0) != 0x80) {
            consumed = 1;
            return 0xFFFD;
        }
        value = (value << 6) | (continuation & 0x3F);
    }
    consumed = static_cast<size_t>(extra) + 1;
    return value;
}

TermCell blankCell() {
    TermCell cell;
    cell.codepoint = L' ';
    cell.foreground = 16;
    cell.background = 16;
    return cell;
}

struct CodepointRange {
    uint32_t first;
    uint32_t last;
};

// East Asian Wide / Fullwidth and emoji code points. Combining marks are asked
// of Windows itself (CT_CTYPE3) below; this table covers the ranges whose
// display width is two columns. It follows Unicode's EastAsianWidth data for
// the blocks terminal tools actually emit (CJK, Hangul, fullwidth forms, emoji
// and the CJK extension planes).
constexpr CodepointRange kWideRanges[] = {
    {0x1100, 0x115F},   {0x231A, 0x231B},   {0x2329, 0x232A},   {0x23E9, 0x23EC},
    {0x23F0, 0x23F0},   {0x23F3, 0x23F3},   {0x25FD, 0x25FE},   {0x2614, 0x2615},
    {0x2648, 0x2653},   {0x267F, 0x267F},   {0x2693, 0x2693},   {0x26A1, 0x26A1},
    {0x26AA, 0x26AB},   {0x26BD, 0x26BE},   {0x26C4, 0x26C5},   {0x26CE, 0x26CE},
    {0x26D4, 0x26D4},   {0x26EA, 0x26EA},   {0x26F2, 0x26F3},   {0x26F5, 0x26F5},
    {0x26FA, 0x26FA},   {0x26FD, 0x26FD},   {0x2705, 0x2705},   {0x270A, 0x270B},
    {0x2728, 0x2728},   {0x274C, 0x274C},   {0x274E, 0x274E},   {0x2753, 0x2755},
    {0x2757, 0x2757},   {0x2795, 0x2797},   {0x27B0, 0x27B0},   {0x27BF, 0x27BF},
    {0x2B1B, 0x2B1C},   {0x2B50, 0x2B50},   {0x2B55, 0x2B55},   {0x2E80, 0x2E99},
    {0x2E9B, 0x2EF3},   {0x2F00, 0x2FD5},   {0x2FF0, 0x2FFB},   {0x3000, 0x303E},
    {0x3041, 0x3096},   {0x3099, 0x30FF},   {0x3105, 0x312F},   {0x3131, 0x318E},
    {0x3190, 0x31E3},   {0x31F0, 0x321E},   {0x3220, 0x3247},   {0x3250, 0x4DBF},
    {0x4E00, 0xA48C},   {0xA490, 0xA4C6},   {0xA960, 0xA97C},   {0xAC00, 0xD7A3},
    {0xD7B0, 0xD7C6},   {0xF900, 0xFAFF},   {0xFE10, 0xFE19},   {0xFE30, 0xFE52},
    {0xFE54, 0xFE66},   {0xFE68, 0xFE6B},   {0xFF01, 0xFF60},   {0xFFE0, 0xFFE6},
    {0x16FE0, 0x16FE4}, {0x17000, 0x187F7}, {0x18800, 0x18CD5}, {0x1B000, 0x1B152},
    {0x1B164, 0x1B167}, {0x1B170, 0x1B2FB}, {0x1F000, 0x1FAFF}, {0x20000, 0x3FFFD},
};

bool isZeroWidth(uint32_t cp) {
    if (cp == 0x200B || cp == 0x200C || cp == 0x200D || cp == 0x2060 || cp == 0xFEFF) return true;
    if (cp >= 0xFE00 && cp <= 0xFE0F) return true;          // variation selectors
    if (cp >= 0xE0100 && cp <= 0xE01EF) return true;       // variation selectors supplement
    return false;
}

// Approximate wcwidth: returns 0 (combining/zero-width), 1 or 2 columns.
int codepointWidth(uint32_t cp) {
    if (cp == 0 || cp < 0x20 || (cp >= 0x7F && cp < 0xA0)) return 0;
    if (isZeroWidth(cp)) return 0;
    for (const CodepointRange &range : kWideRanges) {
        if (cp >= range.first && cp <= range.last) return 2;
    }
    if (cp <= 0xFFFF) {
        const wchar_t ch = static_cast<wchar_t>(cp);
        WORD type = 0;
        if (GetStringTypeW(CT_CTYPE3, &ch, 1, &type) &&
            (type & (C3_NONSPACING | C3_DIACRITIC | C3_VOWELMARK))) {
            return 0;
        }
    }
    return 1;
}

void appendUtf16(std::wstring &text, uint32_t cp) {
    if (cp <= 0xFFFF) {
        if (cp >= 0xD800 && cp <= 0xDFFF) cp = 0xFFFD;
        text.push_back(static_cast<wchar_t>(cp));
        return;
    }
    if (cp > 0x10FFFF) cp = 0xFFFD;
    cp -= 0x10000;
    text.push_back(static_cast<wchar_t>(0xD800 + (cp >> 10)));
    text.push_back(static_cast<wchar_t>(0xDC00 + (cp & 0x3FF)));
}

// After a row is cut, scrolled, or has cells moved inside it, a wide glyph can
// lose one half. Turn such orphans into blanks so the renderer never draws a
// trailing cell as text or a cursor over a missing half.
void sanitizeRow(TermCell *row, int columns) {
    for (int c = 0; c < columns; ++c) {
        if (row[c].width == 0) {
            if (c == 0 || row[c - 1].width != 2) row[c] = blankCell();
        } else if (row[c].width == 2) {
            if (c + 1 >= columns || row[c + 1].width != 0) row[c] = blankCell();
        }
    }
}

// OSC payloads are UTF-8; the window title is drawn as UTF-16.
std::wstring utf8ToWide(const std::string &text) {
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                           static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) return {};
    std::wstring out(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(),
                        length);
    return out;
}

int hexDigit(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return -1;
}

// OSC 633 values escape control characters, ';' and '\' as \xHH (or \\), while
// OSC 7 uses percent encoding. Decode both forms to one UTF-8 path.
std::wstring decodeOscValue(const std::string &value) {
    std::string bytes;
    bytes.reserve(value.size());
    for (size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '\\' && i + 1 < value.size()) {
            if (value[i + 1] == 'x' && i + 3 < value.size()) {
                const int hi = hexDigit(value[i + 2]);
                const int lo = hexDigit(value[i + 3]);
                if (hi >= 0 && lo >= 0) {
                    bytes.push_back(static_cast<char>(hi * 16 + lo));
                    i += 3;
                    continue;
                }
            } else if (value[i + 1] == '\\') {
                bytes.push_back('\\');
                ++i;
                continue;
            }
        }
        bytes.push_back(value[i]);
    }
    return utf8ToWide(bytes);
}

std::wstring percentDecode(const std::string &value) {
    std::string bytes;
    bytes.reserve(value.size());
    for (size_t i = 0; i < value.size(); ++i) {
        if (value[i] == '%' && i + 2 < value.size()) {
            const int hi = hexDigit(value[i + 1]);
            const int lo = hexDigit(value[i + 2]);
            if (hi >= 0 && lo >= 0) {
                bytes.push_back(static_cast<char>(hi * 16 + lo));
                i += 2;
                continue;
            }
        }
        bytes.push_back(value[i]);
    }
    return utf8ToWide(bytes);
}

std::wstring fileUrlToPath(const std::string &url) {
    if (url.rfind("file://", 0) != 0) return {};
    std::string rest = url.substr(7);
    const bool driveRelative =
        rest.size() > 1 && ((rest[0] >= 'a' && rest[0] <= 'z') ||
                            (rest[0] >= 'A' && rest[0] <= 'Z')) &&
        rest[1] == ':';
    if (!rest.empty() && rest[0] != '/' && !driveRelative) {
        // file://server/share -> \\server\share
        const size_t slash = rest.find('/');
        if (slash == std::string::npos) return {};
        rest = "//" + rest;
    } else {
        while (!rest.empty() && rest[0] == '/') rest.erase(0, 1);
    }
    for (char &ch : rest) {
        if (ch == '/') ch = '\\';
    }
    return percentDecode(rest);
}

}  // namespace

// ---- VtScreen --------------------------------------------------------------

VtScreen::VtScreen(int columns, int rows) : columns_(columns), rows_(rows) {
    cells_.resize(static_cast<size_t>(columns) * rows);
}

void VtScreen::resize(int columns, int rows) {
    if (columns == columns_ && rows == rows_) return;
    const int nextColumns = std::max(1, columns);
    const int nextRows = std::max(1, rows);

    // Scrollback lines keep their leftmost cells; the terminal does not reflow
    // history (xterm in VS Code does, but the extra bookkeeping buys little for
    // a panel at 100 columns and would risk reordering the user's output).
    for (auto &line : history_) {
        line.resize(static_cast<size_t>(nextColumns), blankCell());
        sanitizeRow(line.data(), nextColumns);
    }

    std::vector<TermCell> next(static_cast<size_t>(nextColumns) * nextRows, blankCell());
    const int copyRows = std::min(nextRows, rows_);
    const int copyColumns = std::min(nextColumns, columns_);
    for (int r = 0; r < copyRows; ++r) {
        for (int c = 0; c < copyColumns; ++c) {
            next[static_cast<size_t>(r) * nextColumns + c] =
                cells_[static_cast<size_t>(r) * columns_ + c];
        }
        sanitizeRow(next.data() + static_cast<size_t>(r) * nextColumns, nextColumns);
    }
    cells_.swap(next);
    columns_ = nextColumns;
    rows_ = nextRows;
    cursorRow_ = std::min(cursorRow_, rows_ - 1);
    cursorColumn_ = std::min(cursorColumn_, columns_ - 1);
    dirty_ = true;
}

const TermCell &VtScreen::cell(int row, int column) const {
    static const TermCell blank{};
    if (row < 0 || row >= rows_ || column < 0 || column >= columns_) return blank;
    return cells_[static_cast<size_t>(row) * columns_ + column];
}

const TermCell &VtScreen::lineCell(int line, int column) const {
    static const TermCell blank{};
    if (column < 0 || column >= columns_) return blank;
    const int history = scrollbackLines();
    if (line < 0) return blank;
    if (line < history) {
        return history_[static_cast<size_t>(line)][static_cast<size_t>(column)];
    }
    const int row = line - history;
    if (row >= rows_) return blank;
    return cells_[static_cast<size_t>(row) * columns_ + column];
}

std::wstring VtScreen::lineText(int line, std::vector<int> *columnStart,
                                std::vector<int> *columnEnd) const {
    std::wstring text;
    text.reserve(static_cast<size_t>(columns_));
    if (columnStart) columnStart->clear();
    if (columnEnd) columnEnd->clear();
    std::vector<int> starts, ends;
    for (int column = 0; column < columns_; ++column) {
        const TermCell &cell = lineCell(line, column);
        if (cell.width == 0) continue;  // right half of a wide glyph
        uint32_t codepoint = cell.codepoint;
        if (codepoint == 0) codepoint = L' ';
        const size_t before = text.size();
        appendUtf16(text, codepoint);
        if (cell.combining != 0) appendUtf16(text, cell.combining);
        for (size_t i = before; i < text.size(); ++i) {
            starts.push_back(column);
            ends.push_back(column + std::max<int>(1, cell.width));
        }
    }
    const size_t last = text.find_last_not_of(L' ');
    if (last == std::wstring::npos) {
        text.clear();
        starts.clear();
        ends.clear();
    } else if (last + 1 < text.size()) {
        text.resize(last + 1);
        starts.resize(last + 1);
        ends.resize(last + 1);
    }
    if (columnStart) *columnStart = std::move(starts);
    if (columnEnd) *columnEnd = std::move(ends);
    return text;
}

void VtScreen::setScrollbackLimit(int lines) {
    scrollbackLimit_ = std::max(0, lines);
    while (static_cast<int>(history_.size()) > scrollbackLimit_) history_.pop_front();
}

void VtScreen::clearCell(int row, int column) {
    if (row < 0 || row >= rows_ || column < 0 || column >= columns_) return;
    const size_t index = static_cast<size_t>(row) * columns_ + column;
    const uint8_t width = cells_[index].width;
    if (width == 0 && column > 0) {
        cells_[static_cast<size_t>(row) * columns_ + column - 1] = blankCell();
    } else if (width == 2 && column + 1 < columns_) {
        cells_[static_cast<size_t>(row) * columns_ + column + 1] = blankCell();
    }
    cells_[index] = blankCell();
}

void VtScreen::pushHistoryLine(const TermCell *line) {
    if (scrollbackLimit_ <= 0) return;
    history_.emplace_back(line, line + columns_);
    while (static_cast<int>(history_.size()) > scrollbackLimit_) history_.pop_front();
}

void VtScreen::resetAttributes() {
    current_ = TermCell{};
    current_.codepoint = L' ';
    current_.foreground = 16;
    current_.background = 16;
}

void VtScreen::putCodepoint(uint32_t cp) {
    if (cp == L'\r') {
        carriageReturn();
        return;
    }
    if (cp == L'\n') {
        newline();
        return;
    }
    if (cp == L'\b') {
        backspace();
        return;
    }
    if (cp == L'\t') {
        tab();
        return;
    }
    if (cp == 0x07) {  // BEL
        bell_ = true;
        return;
    }
    if (cp < 0x20) return;  // other control characters are ignored

    const int width = codepointWidth(cp);
    if (width == 0) {
        // Combining marks belong to the glyph just written; they do not take a
        // cell and must not advance the cursor.
        int base = cursorColumn_ - 1;
        if (base >= 0 && cells_[static_cast<size_t>(cursorRow_) * columns_ + base].width == 0) {
            --base;
        }
        if (base >= 0 && base < columns_) {
            TermCell &cell = cells_[static_cast<size_t>(cursorRow_) * columns_ + base];
            if (cell.width != 0 && cell.combining == 0) {
                cell.combining = cp;
                dirty_ = true;
            }
        }
        return;
    }

    // The conhost erase repaint paints a single space at the line origin.
    if (eraseArmed_ && erase_.active) {
        if (!erase_.wroteSpace && cp == L' ' && cursorRow_ == erase_.row &&
            cursorColumn_ == erase_.column) {
            erase_.wroteSpace = true;
        } else {
            cancelCookedErase();
        }
    }

    if (cursorColumn_ >= columns_ || cursorColumn_ + width > columns_) {
        cursorColumn_ = 0;
        newline();
    }
    // Replace whole glyphs: overwriting either half of a wide glyph clears both
    // cells first, and a new wide glyph also clears the cell it will land on.
    clearCell(cursorRow_, cursorColumn_);
    if (width == 2 && cursorColumn_ + 1 < columns_) clearCell(cursorRow_, cursorColumn_ + 1);
    dirty_ = true;
    TermCell cell = current_;
    cell.codepoint = cp;
    cell.combining = 0;
    cell.width = static_cast<uint8_t>(width);
    const size_t index = static_cast<size_t>(cursorRow_) * columns_ + cursorColumn_;
    cells_[index] = cell;
    if (width == 2) {
        TermCell tail = cell;
        tail.codepoint = 0;
        tail.combining = 0;
        tail.width = 0;
        cells_[index + 1] = tail;
    }
    cursorColumn_ += width;
}

void VtScreen::newline() {
    if (cursorRow_ + 1 >= rows_) {
        scrollUp();
    } else {
        ++cursorRow_;
    }
    dirty_ = true;
}

void VtScreen::carriageReturn() {
    if (eraseArmed_) {
        if (erase_.active && erase_.wroteSpace && erase_.row == cursorRow_ &&
            erase_.column == 0) {
            completeCookedErase();
            return;
        }
        if (!erase_.active) {
            beginCookedErase(cursorRow_, 0);
        } else {
            cancelCookedErase();
        }
    }
    cursorColumn_ = 0;
    dirty_ = true;
}

void VtScreen::backspace() {
    if (eraseArmed_ && erase_.active) cancelCookedErase();
    if (cursorColumn_ > 0) --cursorColumn_;
    dirty_ = true;
}

void VtScreen::tab() {
    if (eraseArmed_ && erase_.active) cancelCookedErase();
    const int next = ((cursorColumn_ / 8) + 1) * 8;
    cursorColumn_ = std::min(next, columns_ - 1);
    dirty_ = true;
}

void VtScreen::scrollUp() {
    if (rows_ <= 0) return;
    pushHistoryLine(cells_.data());
    std::memmove(cells_.data(), cells_.data() + columns_,
                 sizeof(TermCell) * static_cast<size_t>(columns_) * (rows_ - 1));
    for (int c = 0; c < columns_; ++c) {
        cells_[static_cast<size_t>(rows_ - 1) * columns_ + c] = blankCell();
    }
    scrolled_ = true;
    ++scrolledLines_;
}

void VtScreen::finishOsc() {
    // OSC 0 (icon + title) and OSC 2 (title) carry the window title. OSC 633
    // (VS Code shell integration), OSC 133 (FinalTerm), OSC 7 (cwd) and
    // OSC 1337;CurrentDir are parsed for the shell's current directory and
    // command state; everything else is dropped.
    const size_t separator = osc_.find(';');
    if (separator != std::string::npos) {
        const std::string code = osc_.substr(0, separator);
        const std::string payload = osc_.substr(separator + 1);
        if (code == "0" || code == "2") {
            const std::wstring title = utf8ToWide(payload);
            if (!title.empty() && title != title_) {
                title_ = title;
                titleChanged_ = true;
            }
        } else if (code == "7" || code == "633" || code == "133" || code == "1337") {
            handleShellSequence(code, payload);
        }
    }
    osc_.clear();
}

void VtScreen::handleShellSequence(const std::string &code, const std::string &payload) {
    if (code == "7") {
        const std::wstring path = fileUrlToPath(payload);
        if (!path.empty()) {
            currentDirectory_ = path;
            shellIntegration_ = true;
        }
        return;
    }
    if (code == "1337") {
        if (payload.rfind("CurrentDir=", 0) == 0) {
            const std::wstring path = decodeOscValue(payload.substr(11));
            if (!path.empty()) {
                currentDirectory_ = path;
                shellIntegration_ = true;
            }
        }
        return;
    }

    shellIntegration_ = true;
    // 633;P;<property>=<value>[;<nonce>] reports shell capabilities and cwd.
    if (code == "633" && payload.rfind("P;", 0) == 0) {
        const std::string property = payload.substr(2);
        const size_t equals = property.find('=');
        if (equals == std::string::npos) return;
        std::string name = property.substr(0, equals);
        std::string value = property.substr(equals + 1);
        // An unescaped ';' after the value is the optional nonce.
        const size_t semi = value.find(';');
        if (semi != std::string::npos) value.resize(semi);
        if (name == "Cwd") {
            currentDirectory_ = decodeOscValue(value);
        } else if (name == "HasRichCommandDetection") {
            richCommandDetection_ = value == "True";
        }
        return;
    }

    if (payload.rfind("E;", 0) == 0) {
        lastCommand_ = decodeOscValue(payload.substr(2));
        return;
    }
    if (payload.empty()) return;
    switch (payload[0]) {
        case 'C':
            commandRunning_ = true;
            break;
        case 'D':
            commandRunning_ = false;
            if (payload.size() > 2 && payload[1] == ';') {
                lastExitCode_ = std::atoi(payload.c_str() + 2);
                hasLastExitCode_ = true;
            } else {
                hasLastExitCode_ = false;
            }
            break;
        default:
            break;  // A (prompt start) and B (prompt end) need no extra state yet
    }
}

void VtScreen::eraseInDisplay(int mode) {
    dirty_ = true;
    if (mode == 0) {  // cursor to end
        for (int c = cursorColumn_; c < columns_; ++c) clearCell(cursorRow_, c);
        for (int r = cursorRow_ + 1; r < rows_; ++r)
            for (int c = 0; c < columns_; ++c) clearCell(r, c);
    } else if (mode == 1) {  // start to cursor
        for (int r = 0; r < cursorRow_; ++r)
            for (int c = 0; c < columns_; ++c) clearCell(r, c);
        for (int c = 0; c <= cursorColumn_ && c < columns_; ++c) clearCell(cursorRow_, c);
    } else {  // 2 or 3: everything
        for (int r = 0; r < rows_; ++r)
            for (int c = 0; c < columns_; ++c) clearCell(r, c);
    }
}

void VtScreen::eraseInLine(int mode) {
    dirty_ = true;
    if (mode == 0) {
        for (int c = cursorColumn_; c < columns_; ++c) clearCell(cursorRow_, c);
    } else if (mode == 1) {
        for (int c = 0; c <= cursorColumn_ && c < columns_; ++c) clearCell(cursorRow_, c);
    } else {
        for (int c = 0; c < columns_; ++c) clearCell(cursorRow_, c);
    }
}

// CSI X: blank `count` cells without moving the cursor. This is ECH, which
// conhost uses instead of painting spaces when it clears the rest of a prompt
// line (the echo of a cooked command), so ignoring it leaves stale text behind.
void VtScreen::eraseCharacters(int count) {
    dirty_ = true;
    for (int i = 0; i < count && cursorColumn_ + i < columns_; ++i) {
        clearCell(cursorRow_, cursorColumn_ + i);
    }
}

// CSI P: delete cells at the cursor and pull the rest of the row left.
void VtScreen::deleteCharacters(int count) {
    count = std::clamp(count, 0, columns_ - cursorColumn_);
    if (count <= 0) return;
    dirty_ = true;
    std::memmove(cells_.data() + static_cast<size_t>(cursorRow_) * columns_ + cursorColumn_,
                 cells_.data() + static_cast<size_t>(cursorRow_) * columns_ + cursorColumn_ + count,
                 sizeof(TermCell) * static_cast<size_t>(columns_ - cursorColumn_ - count));
    for (int c = columns_ - count; c < columns_; ++c) clearCell(cursorRow_, c);
    sanitizeRow(cells_.data() + static_cast<size_t>(cursorRow_) * columns_, columns_);
}

// CSI @: insert blank cells at the cursor and push the rest of the row right.
void VtScreen::insertCharacters(int count) {
    count = std::clamp(count, 0, columns_ - cursorColumn_);
    if (count <= 0) return;
    dirty_ = true;
    std::memmove(cells_.data() + static_cast<size_t>(cursorRow_) * columns_ + cursorColumn_ + count,
                 cells_.data() + static_cast<size_t>(cursorRow_) * columns_ + cursorColumn_,
                 sizeof(TermCell) * static_cast<size_t>(columns_ - cursorColumn_ - count));
    for (int c = cursorColumn_; c < cursorColumn_ + count; ++c) {
        cells_[static_cast<size_t>(cursorRow_) * columns_ + c] = blankCell();
    }
    sanitizeRow(cells_.data() + static_cast<size_t>(cursorRow_) * columns_, columns_);
}

void VtScreen::moveCursor(int row, int column) {
    row = std::max(0, std::min(row, rows_ - 1));
    column = std::max(0, std::min(column, columns_ - 1));
    // A cursor move alone still changes what the panel draws. Without this the
    // shell's Left/Right echo (which repaints only the caret on PSReadLine)
    // left the block cursor frozen until a mouse click invalidated the window.
    dirty_ = true;

    if (eraseArmed_) {
        if (erase_.active && erase_.wroteSpace && row == erase_.row && column == erase_.column) {
            completeCookedErase();
            return;
        }
        if (!erase_.active && column == 0) {
            beginCookedErase(row, column);
        } else if (erase_.active) {
            cancelCookedErase();
        } else {
            eraseArmed_ = false;
        }
    }

    cursorRow_ = row;
    cursorColumn_ = column;
}

// Called when an armed backspace repaint moves the caret to column 0. The
// cell at that origin is saved so the space conhost paints there can be
// undone when the pattern completes; the real caret position is kept so the
// deletion can be applied where the user typed.
void VtScreen::beginCookedErase(int row, int column) {
    erase_.active = true;
    erase_.wroteSpace = false;
    erase_.row = row;
    erase_.column = column;
    erase_.saved = cells_[static_cast<size_t>(row) * columns_ + column];
    erase_.saveRow = cursorRow_;
    erase_.saveColumn = cursorColumn_;
}

void VtScreen::completeCookedErase() {
    // Undo the space painted at the line origin (it overwrote the prompt or an
    // earlier screen line there).
    cells_[static_cast<size_t>(erase_.row) * columns_ + erase_.column] = erase_.saved;

    const int row = erase_.saveRow;
    int column = std::max(0, erase_.saveColumn - 1);
    if (column > 0 &&
        cells_[static_cast<size_t>(row) * columns_ + column].width == 0) {
        --column;  // backspace over a double-width glyph lands on its left half
    }
    if (erase_.saveColumn > 0) clearCell(row, column);
    cursorRow_ = row;
    cursorColumn_ = column;
    dirty_ = true;
    erase_ = CookedErase{};
    eraseArmed_ = false;
}

void VtScreen::cancelCookedErase() {
    erase_ = CookedErase{};
    eraseArmed_ = false;
}

void VtScreen::armCookedErase() {
    erase_ = CookedErase{};
    eraseArmed_ = true;
}

void VtScreen::disarmCookedErase() {
    erase_ = CookedErase{};
    eraseArmed_ = false;
}

void VtScreen::sgr(const std::vector<int> &params) {
    if (params.empty()) {
        resetAttributes();
        return;
    }
    for (size_t i = 0; i < params.size(); ++i) {
        const int p = params[i];
        if (p == 0) {
            resetAttributes();
        } else if (p == 1) {
            current_.bold = true;
        } else if (p == 4) {
            current_.underline = true;
        } else if (p == 22) {
            current_.bold = false;
        } else if (p == 24) {
            current_.underline = false;
        } else if (p >= 30 && p <= 37) {
            current_.foreground = static_cast<uint8_t>(p - 30);
            current_.fgTrue = false;
        } else if (p == 39) {
            current_.foreground = 16;
            current_.fgTrue = false;
        } else if (p >= 40 && p <= 47) {
            current_.background = static_cast<uint8_t>(p - 40);
            current_.bgTrue = false;
        } else if (p == 49) {
            current_.background = 16;
            current_.bgTrue = false;
        } else if (p >= 90 && p <= 97) {
            current_.foreground = static_cast<uint8_t>(p - 90 + 8);
            current_.fgTrue = false;
        } else if (p >= 100 && p <= 107) {
            current_.background = static_cast<uint8_t>(p - 100 + 8);
            current_.bgTrue = false;
        } else if (p == 38 || p == 48) {
            const bool foreground = (p == 38);
            if (i + 1 < params.size() && params[i + 1] == 5 && i + 2 < params.size()) {
                const int index = params[i + 2];
                if (foreground) {
                    current_.foreground = static_cast<uint8_t>(std::min(index, 255));
                    current_.fgTrue = false;
                } else {
                    current_.background = static_cast<uint8_t>(std::min(index, 255));
                    current_.bgTrue = false;
                }
                i += 2;
            } else if (i + 1 < params.size() && params[i + 1] == 2 && i + 4 < params.size()) {
                const uint32_t rgb = (static_cast<uint32_t>(params[i + 2] & 0xFF) << 16) |
                                     (static_cast<uint32_t>(params[i + 3] & 0xFF) << 8) |
                                     static_cast<uint32_t>(params[i + 4] & 0xFF);
                if (foreground) {
                    current_.trueFg = rgb;
                    current_.fgTrue = true;
                } else {
                    current_.trueBg = rgb;
                    current_.bgTrue = true;
                }
                i += 4;
            }
        }
    }
}

void VtScreen::handleCsi(char final) {
    const int first = params_.empty() ? 0 : params_[0];

    switch (final) {
        case 'A': moveCursor(cursorRow_ - std::max(1, first), cursorColumn_); break;
        case 'B': moveCursor(cursorRow_ + std::max(1, first), cursorColumn_); break;
        case 'C': moveCursor(cursorRow_, cursorColumn_ + std::max(1, first)); break;
        case 'D': moveCursor(cursorRow_, cursorColumn_ - std::max(1, first)); break;
        case 'E': moveCursor(cursorRow_ + std::max(1, first), 0); break;
        case 'F': moveCursor(cursorRow_ - std::max(1, first), 0); break;
        case 'G': moveCursor(cursorRow_, std::max(1, first) - 1); break;
        case 'H':
        case 'f': {
            const int row = (params_.size() > 0 && params_[0] > 0) ? params_[0] - 1 : 0;
            const int column = (params_.size() > 1 && params_[1] > 0) ? params_[1] - 1 : 0;
            moveCursor(row, column);
            break;
        }
        case 'J': eraseInDisplay(first); break;
        case 'K': eraseInLine(first); break;
        case 'X': eraseCharacters(std::max(1, first)); break;
        case 'P': deleteCharacters(std::max(1, first)); break;
        case '@': insertCharacters(std::max(1, first)); break;
        case 'm': sgr(params_); break;
        case 'h':
        case 'l':
            // Only the cursor visibility flag is honoured for now.
            if (params_.size() > 0 && params_[0] == 25) {
                cursorVisible_ = (final == 'h');
                dirty_ = true;
            }
            break;
        default:
            break;  // swallow unimplemented sequences rather than print them
    }
}

void VtScreen::feed(const char *data, size_t length) {
    pending_.append(data, length);

    size_t i = 0;
    while (i < pending_.size()) {
        const unsigned char byte = static_cast<unsigned char>(pending_[i]);

        if (state_ == State::Ground) {
            if (byte == 0x1B) {
                state_ = State::Escape;
                ++i;
                continue;
            }
            size_t consumed = 0;
            const uint32_t cp = decodeUtf8(pending_, i, consumed);
            if (consumed == 0) break;  // incomplete sequence, wait for more
            putCodepoint(cp);
            i += consumed;
        } else if (state_ == State::Escape) {
            if (byte == '[') {
                state_ = State::Csi;
                params_.clear();
                ++i;
            } else if (byte == ']') {
                state_ = State::Osc;
                osc_.clear();
                ++i;
            } else if (byte == '7') {
                savedRow_ = cursorRow_;
                savedColumn_ = cursorColumn_;
                state_ = State::Ground;
                ++i;
            } else if (byte == '8') {
                moveCursor(savedRow_, savedColumn_);
                state_ = State::Ground;
                ++i;
            } else {
                state_ = State::Ground;  // two-byte escape, ignore
                ++i;
            }
        } else if (state_ == State::Csi) {
            if ((byte >= '0' && byte <= '9') || byte == ';' || byte == '?') {
                if (byte == '?') {
                    // private mode marker: treat as parameter 0 and remember nothing
                } else if (byte == ';') {
                    if (params_.empty()) params_.push_back(0);
                    params_.push_back(0);
                    // The last pushed value collects the next digits.
                } else {
                    if (params_.empty()) params_.push_back(0);
                    params_.back() = params_.back() * 10 + (byte - '0');
                }
                ++i;
            } else if (byte >= 0x40 && byte <= 0x7E) {
                handleCsi(static_cast<char>(byte));
                params_.clear();
                state_ = State::Ground;
                ++i;
            } else {
                ++i;  // intermediate byte, skip
            }
        } else {  // Osc: collect the payload until BEL or ST
            if (byte == 0x07) {
                finishOsc();
                state_ = State::Ground;
                ++i;
            } else if (byte == 0x1B) {
                if (i + 1 < pending_.size() && pending_[i + 1] == '\\') {
                    finishOsc();
                    state_ = State::Ground;
                    i += 2;
                } else {
                    // ESC that starts something else: abandon the OSC instead of
                    // swallowing the rest of the stream. ConPTY sends titles this
                    // way, and being stuck here made the whole terminal blank.
                    osc_.clear();
                    state_ = State::Escape;
                    ++i;
                }
            } else {
                if (osc_.size() < 2048) osc_.push_back(static_cast<char>(byte));
                ++i;
            }
        }
    }

    pending_.erase(0, i);
    // Never let a runaway escape sequence grow without bound.
    if (pending_.size() > 4096) {
        pending_.clear();
        state_ = State::Ground;
    }
}

// ---- Terminal --------------------------------------------------------------

// The shell command line shared by both backends. ConPTY needs the chcp in the
// start-up line (see the comment at its old location below); WinPTY gives the
// child a real console, where the same line also keeps its output in UTF-8.
std::wstring terminalCommandLine(const std::wstring &command) {
    if (!command.empty()) return command;
    wchar_t comspec[MAX_PATH]{};
    const DWORD length = GetEnvironmentVariableW(L"COMSPEC", comspec, MAX_PATH);
    const std::wstring shell = (length > 0) ? std::wstring(comspec) : std::wstring(L"cmd.exe");
    return shell + L" /k \"chcp 65001>nul & " + shell + L"\"";
}

const wchar_t *terminalStartDirectory(const std::wstring &workingDirectory) {
    if (workingDirectory.empty()) return nullptr;
    const DWORD attributes = GetFileAttributesW(workingDirectory.c_str());
    if (attributes != INVALID_FILE_ATTRIBUTES && (attributes & FILE_ATTRIBUTE_DIRECTORY)) {
        return workingDirectory.c_str();
    }
    return nullptr;
}

bool Terminal::conPtyAvailable() { return conpty().ok(); }

bool Terminal::available() {
    if (conpty().ok()) return true;
    return winpty().available();
}

const char *Terminal::backendName() {
    if (conpty().ok()) return "conpty";
    if (winpty().available()) return "winpty";
    return "none";
}

Terminal::~Terminal() { stop(); }

bool Terminal::start(int columns, int rows, const std::wstring &command,
                     const std::wstring &workingDirectory) {
    if (!available() || running_.load()) return false;
    if (!conpty().ok()) return startWinPty(columns, rows, command, workingDirectory);

    SECURITY_ATTRIBUTES attributes{};
    attributes.nLength = sizeof(attributes);
    attributes.bInheritHandle = TRUE;

    HANDLE inputRead = nullptr, inputWrite = nullptr;
    HANDLE outputRead = nullptr, outputWrite = nullptr;
    if (!CreatePipe(&inputRead, &inputWrite, &attributes, 0)) return false;
    if (!CreatePipe(&outputRead, &outputWrite, &attributes, 0)) {
        CloseHandle(inputRead);
        CloseHandle(inputWrite);
        return false;
    }

    // The child inherits only the ends it needs.
    SetHandleInformation(inputWrite, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(outputRead, HANDLE_FLAG_INHERIT, 0);

    COORD size{static_cast<SHORT>(std::max(1, columns)),
               static_cast<SHORT>(std::max(1, rows))};
    HPCON pseudo = nullptr;
    if (FAILED(conpty().create(size, inputRead, outputWrite, 0, &pseudo))) {
        CloseHandle(inputRead);
        CloseHandle(inputWrite);
        CloseHandle(outputRead);
        CloseHandle(outputWrite);
        return false;
    }

    STARTUPINFOEXW startup{};
    startup.StartupInfo.cb = sizeof(startup);
    // The pseudo console owns the child's standard handles. Explicitly mark
    // all three as invalid so CreateProcess does not inherit NightCode's own
    // handles (a GUI process launched from a shell still has them): otherwise
    // stdout bypasses ConPTY entirely, which strips SGR colour and makes
    // PowerShell's host treat its output as redirected, disabling PSReadLine
    // prediction. INVALID_HANDLE_VALUE means "no standard handle"; the console
    // handles ConPTY opens replace them.
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = INVALID_HANDLE_VALUE;
    startup.StartupInfo.hStdOutput = INVALID_HANDLE_VALUE;
    startup.StartupInfo.hStdError = INVALID_HANDLE_VALUE;

    SIZE_T attributeSize = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attributeSize);
    std::vector<char> attributeStorage(attributeSize);
    startup.lpAttributeList =
        reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributeStorage.data());
    if (!InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &attributeSize)) {
        conpty().close(pseudo);
        if (job_) {
            CloseHandle(job_);
            job_ = nullptr;
        }
        CloseHandle(inputRead);
        CloseHandle(inputWrite);
        CloseHandle(outputRead);
        CloseHandle(outputWrite);
        return false;
    }
    UpdateProcThreadAttribute(startup.lpAttributeList, 0,
                              PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, pseudo,
                              sizeof(pseudo), nullptr, nullptr);

    // The Windows default shell, like VS Code's "Command Prompt" profile.
    // chcp runs as part of the start-up command line: sending it as input
    // *after* the banner made ConPTY re-render (and wipe) the buffer on the
    // code page change, which left brand-new terminals blank.
    std::wstring commandLine = terminalCommandLine(command);
    std::vector<wchar_t> writable(commandLine.begin(), commandLine.end());
    writable.push_back(L'\0');

    // The nested shell means the process that matters is a grandchild. A job
    // with kill-on-close takes the whole tree down when the session is killed,
    // instead of leaking an interactive cmd under a dead ConPTY.
    job_ = CreateJobObjectW(nullptr, nullptr);
    if (job_) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limits,
                                sizeof(limits));
    }

    // Pass the workspace folder as the shell's starting directory. A folder that
    // disappeared between the workspace open and the session start would fail
    // CreateProcess, so fall back to inheritance when it is no longer a
    // directory.
    const wchar_t *startDirectory = terminalStartDirectory(workingDirectory);
    PROCESS_INFORMATION process{};
    const BOOL created = CreateProcessW(nullptr, writable.data(), nullptr, nullptr, FALSE,
                                        EXTENDED_STARTUPINFO_PRESENT, nullptr, startDirectory,
                                        &startup.StartupInfo, &process);
    DeleteProcThreadAttributeList(startup.lpAttributeList);
    CloseHandle(inputRead);
    CloseHandle(outputWrite);

    if (created && job_) {
        AssignProcessToJobObject(job_, process.hProcess);
    }

    if (!created) {
        if (job_) {
            CloseHandle(job_);
            job_ = nullptr;
        }
        conpty().close(pseudo);
        CloseHandle(inputWrite);
        CloseHandle(outputRead);
        return false;
    }

    process_ = process;
    pseudoConsole_ = pseudo;
    conpty_ = true;
    inputWrite_ = inputWrite;
    outputRead_ = outputRead;
    screen_.resize(columns, rows);
    startColumns_ = columns;
    startRows_ = rows;
    workingDirectory_ = startDirectory ? workingDirectory : std::wstring();
    running_.store(true);
    reader_ = std::thread([this] { readerLoop(); });
    return true;
}

// Windows 7/8 fallback: WinPTY gives the child a hidden console and exposes its
// screen/input as a byte stream. The reader loop and VtScreen are the same as
// the ConPTY path; only the handles and the process creation differ.
bool Terminal::startWinPty(int columns, int rows, const std::wstring &command,
                           const std::wstring &workingDirectory) {
    WinPtyApi &api = winpty();
    if (!api.available()) return false;

    void *config = api.configNew(kWinPtyFlagColorEscapes, nullptr);
    if (!config) return false;
    api.configSetInitialSize(config, columns, rows);
    void *wp = api.open(config, nullptr);
    api.configFree(config);
    if (!wp) return false;

    const std::wstring commandLine = terminalCommandLine(command);
    const wchar_t *startDirectory = terminalStartDirectory(workingDirectory);
    void *spawnConfig =
        api.spawnConfigNew(kWinPtySpawnAutoShutdown, nullptr, commandLine.c_str(),
                           startDirectory, nullptr, nullptr);
    if (!spawnConfig) {
        api.free(wp);
        return false;
    }

    HANDLE processHandle = nullptr;
    HANDLE threadHandle = nullptr;
    DWORD createError = 0;
    const BOOL spawned =
        api.spawn(wp, spawnConfig, &processHandle, &threadHandle, &createError, nullptr);
    api.spawnConfigFree(spawnConfig);
    if (!spawned) {
        api.free(wp);
        return false;
    }

    // The agent creates the I/O pipes when the session opens. Spawning before
    // connecting is supported (the agent buffers output); connect as soon as
    // the child exists so the reader thread sees the first repaint.
    const wchar_t *outName = api.conoutName(wp);
    const wchar_t *inName = api.coninName(wp);
    HANDLE outputRead = INVALID_HANDLE_VALUE;
    HANDLE inputWrite = INVALID_HANDLE_VALUE;
    if (outName) {
        outputRead = CreateFileW(outName, GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    }
    if (inName) {
        inputWrite = CreateFileW(inName, GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    }
    if (outputRead == INVALID_HANDLE_VALUE || inputWrite == INVALID_HANDLE_VALUE) {
        if (outputRead != INVALID_HANDLE_VALUE) CloseHandle(outputRead);
        if (inputWrite != INVALID_HANDLE_VALUE) CloseHandle(inputWrite);
        if (processHandle) {
            TerminateProcess(processHandle, 0);
            CloseHandle(processHandle);
        }
        if (threadHandle) CloseHandle(threadHandle);
        api.free(wp);
        return false;
    }
    SetHandleInformation(inputWrite, HANDLE_FLAG_INHERIT, 0);
    SetHandleInformation(outputRead, HANDLE_FLAG_INHERIT, 0);

    job_ = CreateJobObjectW(nullptr, nullptr);
    if (job_) {
        JOBOBJECT_EXTENDED_LIMIT_INFORMATION limits{};
        limits.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(job_, JobObjectExtendedLimitInformation, &limits,
                                sizeof(limits));
        if (processHandle) AssignProcessToJobObject(job_, processHandle);
    }

    process_.hProcess = processHandle;
    process_.hThread = threadHandle;
    winpty_ = wp;
    conpty_ = false;
    inputWrite_ = inputWrite;
    outputRead_ = outputRead;
    screen_.resize(columns, rows);
    startColumns_ = columns;
    startRows_ = rows;
    workingDirectory_ = startDirectory ? workingDirectory : std::wstring();
    running_.store(true);
    reader_ = std::thread([this] { readerLoop(); });
    return true;
}

void Terminal::stop() {
    running_.store(false);
    if (winpty_) {
        // Break the agent connection first: the agent closes the output pipe and
        // the reader thread's ReadFile returns instead of waiting on a dead pipe.
        winpty().free(winpty_);
        winpty_ = nullptr;
    }
    if (job_) {
        TerminateJobObject(job_, 0);
        CloseHandle(job_);
        job_ = nullptr;
    }
    if (process_.hProcess) {
        TerminateProcess(process_.hProcess, 0);
        WaitForSingleObject(process_.hProcess, 500);
        CloseHandle(process_.hProcess);
        process_.hProcess = nullptr;
    }
    if (process_.hThread) {
        CloseHandle(process_.hThread);
        process_.hThread = nullptr;
    }
    if (outputRead_) {
        // Close the read end so the reader thread's ReadFile returns.
        CancelIoEx(outputRead_, nullptr);
    }
    if (reader_.joinable()) reader_.join();
    if (outputRead_) {
        CloseHandle(outputRead_);
        outputRead_ = nullptr;
    }
    if (inputWrite_) {
        CloseHandle(inputWrite_);
        inputWrite_ = nullptr;
    }
    if (pseudoConsole_) {
        conpty().close(static_cast<HPCON>(pseudoConsole_));
        pseudoConsole_ = nullptr;
    }
    conpty_ = false;
}

void Terminal::resize(int columns, int rows) {
    columns = std::max(1, columns);
    rows = std::max(1, rows);
    if (columns == screen_.columns() && rows == screen_.rows()) return;
    screen_.resize(columns, rows);
    ++resizeCount_;
    if (pseudoConsole_ && running_.load()) {
        suppressUntil_ = GetTickCount64() + 400;
        const COORD size{static_cast<SHORT>(columns), static_cast<SHORT>(rows)};
        conpty().resize(pseudoConsole_, size);
    } else if (winpty_ && running_.load()) {
        winpty().setSize(winpty_, columns, rows, nullptr);
    }
}

void Terminal::write(const std::string &text) {
    if (!inputWrite_ || text.empty()) return;
    // A cooked-read Backspace on Windows 10 is the only thing that can trigger
    // the origin-erase repaint this interpreter rewrites, so only arm the
    // workaround for an actual backspace byte. The window is short: the echo
    // comes back on the next 30 ms pump.
    if (conpty_ && text.size() == 1 && (text[0] == '\x7f' || text[0] == '\x08')) {
        screen_.armCookedErase();
        cookedEraseDeadline_ = GetTickCount64() + 1000;
    }
    DWORD written = 0;
    if (WriteFile(inputWrite_, text.data(), static_cast<DWORD>(text.size()), &written, nullptr)) {
        written_.fetch_add(written);
    }
}

void Terminal::readerLoop() {
    // The panel only pumps while it is visible (main.cpp arms its pump timer in
    // toggleTerminal and kills it on hide). A shell that keeps writing while the
    // panel is hidden - a dev server, a long build - would otherwise grow this
    // queue without bound. Once the cap is hit, keep the newest half: on reopen
    // the screen continues from the freshest output, and the VT interpreter
    // resyncs on the next complete escape sequence after any cut mid-sequence.
    constexpr size_t kMaxPendingBytes = 4 * 1024 * 1024;
    char buffer[4096];
    while (running_.load()) {
        DWORD read = 0;
        if (!ReadFile(outputRead_, buffer, sizeof(buffer), &read, nullptr) || read == 0) {
            lastReadError_.store(GetLastError());
            break;
        }
        {
            std::lock_guard<std::mutex> lock(queueMutex_);
            if (queue_.size() >= kMaxPendingBytes) {
                const size_t drop = queue_.size() - kMaxPendingBytes / 2;
                queue_.erase(0, drop);
                dropped_.fetch_add(drop, std::memory_order_relaxed);
            }
            queue_.append(buffer, read);
            received_.fetch_add(read);
            if (sample_.size() < 2048)
                sample_.append(buffer, std::min<size_t>(read, 2048 - sample_.size()));
        }
    }
    running_.store(false);
}

void Terminal::pump() {
    if (cookedEraseDeadline_ != 0) {
        if (GetTickCount64() > cookedEraseDeadline_) {
            screen_.disarmCookedErase();
            cookedEraseDeadline_ = 0;
        } else if (!screen_.cookedEraseArmed()) {
            cookedEraseDeadline_ = 0;  // the rewrite completed (or was cancelled)
        }
    }
    std::string chunk;
    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        chunk.swap(queue_);
    }
    if (suppressUntil_ != 0) {
        const ULONGLONG now = GetTickCount64();
        if (now < suppressUntil_) {
            // Extend while the re-render is still streaming; it ends with a
            // quiet period rather than a single marker.
            if (!chunk.empty()) suppressUntil_ = now + 150;
            return;
        }
        suppressUntil_ = 0;
    }
    if (!chunk.empty()) screen_.feed(chunk.data(), chunk.size());
}

}  // namespace nc
