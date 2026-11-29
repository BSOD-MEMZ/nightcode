#include "terminal.hpp"

#include <algorithm>
#include <cstdio>
#include <cstring>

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

}  // namespace

// ---- VtScreen --------------------------------------------------------------

VtScreen::VtScreen(int columns, int rows) : columns_(columns), rows_(rows) {
    cells_.resize(static_cast<size_t>(columns) * rows);
}

void VtScreen::resize(int columns, int rows) {
    if (columns == columns_ && rows == rows_) return;
    std::vector<TermCell> next(static_cast<size_t>(std::max(1, columns)) *
                               std::max(1, rows));
    const int copyRows = std::min(rows, rows_);
    const int copyColumns = std::min(columns, columns_);
    for (int r = 0; r < copyRows; ++r) {
        for (int c = 0; c < copyColumns; ++c) {
            next[static_cast<size_t>(r) * columns + c] =
                cells_[static_cast<size_t>(r) * columns_ + c];
        }
    }
    cells_.swap(next);
    columns_ = std::max(1, columns);
    rows_ = std::max(1, rows);
    cursorRow_ = std::min(cursorRow_, rows_ - 1);
    cursorColumn_ = std::min(cursorColumn_, columns_ - 1);
}

const TermCell &VtScreen::cell(int row, int column) const {
    static const TermCell blank{};
    if (row < 0 || row >= rows_ || column < 0 || column >= columns_) return blank;
    return cells_[static_cast<size_t>(row) * columns_ + column];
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
    if (cp < 0x20) return;  // other control characters are ignored

    if (cursorColumn_ >= columns_) {
        cursorColumn_ = 0;
        newline();
    }
    dirty_ = true;
    TermCell cell = current_;
    cell.codepoint = cp;
    cells_[static_cast<size_t>(cursorRow_) * columns_ + cursorColumn_] = cell;
    ++cursorColumn_;
}

void VtScreen::newline() {
    if (cursorRow_ + 1 >= rows_) {
        scrollUp();
    } else {
        ++cursorRow_;
    }
}

void VtScreen::carriageReturn() { cursorColumn_ = 0; }

void VtScreen::backspace() {
    if (cursorColumn_ > 0) --cursorColumn_;
}

void VtScreen::tab() {
    const int next = ((cursorColumn_ / 8) + 1) * 8;
    cursorColumn_ = std::min(next, columns_ - 1);
}

void VtScreen::scrollUp() {
    if (rows_ <= 0) return;
    std::memmove(cells_.data(), cells_.data() + columns_,
                 sizeof(TermCell) * static_cast<size_t>(columns_) * (rows_ - 1));
    for (int c = 0; c < columns_; ++c) {
        TermCell blank;
        blank.foreground = 16;
        blank.background = 16;
        cells_[static_cast<size_t>(rows_ - 1) * columns_ + c] = blank;
    }
    scrolled_ = true;
}

void VtScreen::eraseInDisplay(int mode) {
    dirty_ = true;
    auto blankAt = [this](int r, int c) {
        TermCell blank;
        blank.foreground = 16;
        blank.background = 16;
        cells_[static_cast<size_t>(r) * columns_ + c] = blank;
    };
    if (mode == 0) {  // cursor to end
        for (int c = cursorColumn_; c < columns_; ++c) blankAt(cursorRow_, c);
        for (int r = cursorRow_ + 1; r < rows_; ++r)
            for (int c = 0; c < columns_; ++c) blankAt(r, c);
    } else if (mode == 1) {  // start to cursor
        for (int r = 0; r < cursorRow_; ++r)
            for (int c = 0; c < columns_; ++c) blankAt(r, c);
        for (int c = 0; c <= cursorColumn_ && c < columns_; ++c) blankAt(cursorRow_, c);
    } else {  // 2 or 3: everything
        for (int r = 0; r < rows_; ++r)
            for (int c = 0; c < columns_; ++c) blankAt(r, c);
    }
}

void VtScreen::eraseInLine(int mode) {
    dirty_ = true;
    auto blankAt = [this](int c) {
        TermCell blank;
        blank.foreground = 16;
        blank.background = 16;
        cells_[static_cast<size_t>(cursorRow_) * columns_ + c] = blank;
    };
    if (mode == 0) {
        for (int c = cursorColumn_; c < columns_; ++c) blankAt(c);
    } else if (mode == 1) {
        for (int c = 0; c <= cursorColumn_ && c < columns_; ++c) blankAt(c);
    } else {
        for (int c = 0; c < columns_; ++c) blankAt(c);
    }
}

void VtScreen::moveCursor(int row, int column) {
    cursorRow_ = std::max(0, std::min(row, rows_ - 1));
    cursorColumn_ = std::max(0, std::min(column, columns_ - 1));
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
        } else {  // Osc: swallow until BEL or ST
            if (byte == 0x07) {
                state_ = State::Ground;
                ++i;
            } else if (byte == 0x1B) {
                if (i + 1 < pending_.size() && pending_[i + 1] == '\\') {
                    state_ = State::Ground;
                    i += 2;
                } else {
                    // ESC that starts something else: abandon the OSC instead of
                    // swallowing the rest of the stream. ConPTY sends titles this
                    // way, and being stuck here made the whole terminal blank.
                    state_ = State::Escape;
                    ++i;
                }
            } else {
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

bool Terminal::available() { return conpty().ok(); }

Terminal::~Terminal() { stop(); }

bool Terminal::start(int columns, int rows) {
    if (!available() || running_.load()) return false;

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
    // The child must inherit our pipe ends as its standard handles *and* receive
    // the pseudo console attribute; dropping these makes it write straight to the
    // parent console instead of through ConPTY (measured: 0 bytes received).
    startup.StartupInfo.dwFlags = STARTF_USESTDHANDLES;
    startup.StartupInfo.hStdInput = inputRead;
    startup.StartupInfo.hStdOutput = outputWrite;
    startup.StartupInfo.hStdError = outputWrite;

    SIZE_T attributeSize = 0;
    InitializeProcThreadAttributeList(nullptr, 1, 0, &attributeSize);
    std::vector<char> attributeStorage(attributeSize);
    startup.lpAttributeList =
        reinterpret_cast<LPPROC_THREAD_ATTRIBUTE_LIST>(attributeStorage.data());
    if (!InitializeProcThreadAttributeList(startup.lpAttributeList, 1, 0, &attributeSize)) {
        conpty().close(pseudo);
        CloseHandle(inputRead);
        CloseHandle(inputWrite);
        CloseHandle(outputRead);
        CloseHandle(outputWrite);
        return false;
    }
    UpdateProcThreadAttribute(startup.lpAttributeList, 0,
                              PROC_THREAD_ATTRIBUTE_PSEUDOCONSOLE, pseudo,
                              sizeof(pseudo), nullptr, nullptr);

    std::wstring commandLine = L"cmd.exe";
    std::vector<wchar_t> writable(commandLine.begin(), commandLine.end());
    writable.push_back(L'\0');

    PROCESS_INFORMATION process{};
    const BOOL created = CreateProcessW(nullptr, writable.data(), nullptr, nullptr, TRUE,
                                        EXTENDED_STARTUPINFO_PRESENT, nullptr, nullptr,
                                        &startup.StartupInfo, &process);
    DeleteProcThreadAttributeList(startup.lpAttributeList);
    CloseHandle(inputRead);
    CloseHandle(outputWrite);

    if (!created) {
        conpty().close(pseudo);
        CloseHandle(inputWrite);
        CloseHandle(outputRead);
        return false;
    }

    process_ = process;
    pseudoConsole_ = pseudo;
    inputWrite_ = inputWrite;
    outputRead_ = outputRead;
    screen_.resize(columns, rows);
    running_.store(true);
    reader_ = std::thread([this] { readerLoop(); });
    // Ask the shell to speak UTF-8 (the VtScreen decoder does too). Sent as input
    // rather than via /k so the banner still appears and the prompt is not delayed.
    write("chcp 65001\r");
    return true;
}

void Terminal::stop() {
    if (!running_.exchange(false)) return;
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
}

void Terminal::write(const std::string &text) {
    if (!inputWrite_ || text.empty()) return;
    DWORD written = 0;
    WriteFile(inputWrite_, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
}

void Terminal::readerLoop() {
    char buffer[4096];
    while (running_.load()) {
        DWORD read = 0;
        if (!ReadFile(outputRead_, buffer, sizeof(buffer), &read, nullptr) || read == 0) {
            break;
        }
        {
            std::lock_guard<std::mutex> lock(queueMutex_);
            queue_.append(buffer, read);
            received_.fetch_add(read);
            if (sample_.size() < 256) sample_.append(buffer, std::min<size_t>(read, 256 - sample_.size()));
        }
    }
    running_.store(false);
}

void Terminal::pump() {
    std::string chunk;
    {
        std::lock_guard<std::mutex> lock(queueMutex_);
        chunk.swap(queue_);
    }
    if (!chunk.empty()) screen_.feed(chunk.data(), chunk.size());
}

}  // namespace nc
