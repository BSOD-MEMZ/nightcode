#include "search.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <mutex>
#include <regex>
#include <thread>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

namespace fs = std::filesystem;

namespace nc {
namespace {

// ASCII case folding table, built once.
struct FoldTable {
    unsigned char map[256];
    FoldTable() {
        for (int i = 0; i < 256; ++i) {
            map[i] = static_cast<unsigned char>(
                (i >= 'A' && i <= 'Z') ? (i - 'A' + 'a') : i);
        }
    }
};
const FoldTable &fold() {
    static const FoldTable table;
    return table;
}

bool isWordByte(unsigned char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
           c == '_';
}

bool extensionAllowed(const fs::path &path, const std::vector<std::string> &allowed) {
    if (allowed.empty()) return true;
    std::string ext = path.extension().string();
    std::transform(ext.begin(), ext.end(), ext.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    for (const auto &a : allowed) {
        if (ext == a) return true;
    }
    return false;
}

std::string toUtf8(const std::wstring &w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0,
                                nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), n, nullptr,
                        nullptr);
    return out;
}

// Maps a file into memory; the view is released by MappedFile's destructor.
class MappedFile {
public:
    MappedFile() = default;
    ~MappedFile() { close(); }
    MappedFile(const MappedFile &) = delete;
    MappedFile &operator=(const MappedFile &) = delete;

    bool open(const std::wstring &path) {
        file_ = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                            nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file_ == INVALID_HANDLE_VALUE) return false;

        LARGE_INTEGER size{};
        if (!GetFileSizeEx(file_, &size) || size.QuadPart <= 0) {
            close();
            return false;
        }
        size_ = static_cast<size_t>(size.QuadPart);

        mapping_ = CreateFileMappingW(file_, nullptr, PAGE_READONLY, 0, 0, nullptr);
        if (!mapping_) {
            close();
            return false;
        }
        data_ = static_cast<const char *>(MapViewOfFile(mapping_, FILE_MAP_READ, 0, 0, 0));
        if (!data_) {
            close();
            return false;
        }
        return true;
    }

    void close() {
        if (data_) {
            UnmapViewOfFile(data_);
            data_ = nullptr;
        }
        if (mapping_) {
            CloseHandle(mapping_);
            mapping_ = nullptr;
        }
        if (file_ != INVALID_HANDLE_VALUE) {
            CloseHandle(file_);
            file_ = INVALID_HANDLE_VALUE;
        }
        size_ = 0;
    }

    const char *data() const { return data_; }
    size_t size() const { return size_; }

private:
    HANDLE file_ = INVALID_HANDLE_VALUE;
    HANDLE mapping_ = nullptr;
    const char *data_ = nullptr;
    size_t size_ = 0;
};

// Finds every occurrence of `needle` in `haystack`. Calls `onMatch(offset)` for each hit.
template <typename OnMatch>
void scanLiteral(const char *haystack, size_t size, const std::string &needle,
                 bool caseSensitive, bool wholeWord, OnMatch onMatch) {
    const size_t n = needle.size();
    if (n == 0 || size < n) return;

    const auto &foldTable = fold();
    const unsigned char first = static_cast<unsigned char>(needle[0]);

    size_t pos = 0;
    while (pos + n <= size) {
        // Fast skip: find the first byte, case-folded when needed.
        if (caseSensitive) {
            const char *hit = static_cast<const char *>(memchr(haystack + pos, first, size - pos - n + 1));
            if (!hit) return;
            pos = static_cast<size_t>(hit - haystack);
        } else {
            size_t k = pos;
            while (k + n <= size && foldTable.map[static_cast<unsigned char>(haystack[k])] !=
                                       foldTable.map[first]) {
                ++k;
            }
            if (k + n > size) return;
            pos = k;
        }

        bool equal = true;
        if (caseSensitive) {
            equal = memcmp(haystack + pos, needle.data(), n) == 0;
        } else {
            for (size_t k = 0; k < n; ++k) {
                if (foldTable.map[static_cast<unsigned char>(haystack[pos + k])] !=
                    foldTable.map[static_cast<unsigned char>(needle[k])]) {
                    equal = false;
                    break;
                }
            }
        }

        if (equal && wholeWord) {
            if (pos > 0 && isWordByte(static_cast<unsigned char>(haystack[pos - 1]))) equal = false;
            if (pos + n < size && isWordByte(static_cast<unsigned char>(haystack[pos + n])))
                equal = false;
        }

        if (equal) onMatch(pos);
        pos += 1;  // allow overlapping matches
    }
}

}  // namespace

bool looksBinary(const char *data, size_t size) {
    size_t limit = std::min<size_t>(size, 8192);
    for (size_t i = 0; i < limit; ++i) {
        if (data[i] == '\0') return true;
    }
    return false;
}

void lineAndColumn(const char *data, size_t size, size_t offset, int *line, int *column) {
    offset = std::min(offset, size);
    int ln = 1;
    size_t lineStart = 0;
    for (size_t i = 0; i < offset; ++i) {
        if (data[i] == '\n') {
            ++ln;
            lineStart = i + 1;
        }
    }
    if (line) *line = ln;
    if (column) *column = static_cast<int>(offset - lineStart) + 1;
}

std::string linePreview(const char *data, size_t size, size_t offset, size_t cap) {
    if (offset > size) return {};
    size_t start = offset;
    while (start > 0 && data[start - 1] != '\n') --start;
    size_t end = offset;
    while (end < size && data[end] != '\n' && data[end] != '\r') ++end;

    // Trim leading whitespace so the preview shows content, not indentation.
    while (start < end && (data[start] == ' ' || data[start] == '\t')) ++start;

    size_t length = end - start;
    if (length > cap) length = cap;
    return std::string(data + start, length);
}

SearchResult findInFiles(const SearchRequest &request, std::atomic<bool> *cancel) {
    using clock = std::chrono::steady_clock;
    const auto started = clock::now();

    SearchResult result;

    // 1. Collect candidate files.
    std::vector<std::wstring> files;
    std::error_code ec;
    fs::recursive_directory_iterator it(
        request.root, fs::directory_options::skip_permission_denied, ec);
    if (ec) return result;

    for (; it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        if (cancel && cancel->load(std::memory_order_relaxed)) {
            result.cancelled = true;
            return result;
        }
        const auto &entry = *it;
        std::error_code entryEc;
        if (entry.is_directory(entryEc)) {
            const std::wstring name = entry.path().filename().wstring();
            if (!request.includeHidden && (name == L".git" || name == L"node_modules" ||
                                           name == L".vs" || name == L"build")) {
                it.disable_recursion_pending();
            }
            continue;
        }
        if (!entry.is_regular_file(entryEc)) continue;

        if (!extensionAllowed(entry.path(), request.includeExtensions)) continue;

        uintmax_t size = entry.file_size(entryEc);
        if (entryEc || size == 0 || size > request.maxFileSize) continue;

        files.push_back(entry.path().wstring());
    }

    if (files.empty()) {
        result.elapsedMs = std::chrono::duration<double, std::milli>(clock::now() - started).count();
        return result;
    }

    // 2. Scan in parallel; each worker owns its own match vector, merged at the end.
    const unsigned hardware = std::max(1u, std::thread::hardware_concurrency());
    const unsigned workers = std::min<unsigned>(8u, std::max(1u, hardware));

    std::vector<std::vector<SearchMatch>> perWorker(workers);
    std::atomic<size_t> nextIndex{0};
    std::atomic<int> scanned{0};
    std::atomic<int> matched{0};
    std::atomic<bool> truncated{false};

    const bool regexMode = request.useRegex;
    std::string regexPattern = request.query;
    if (regexMode && request.wholeWord) regexPattern = "\\b(?:" + regexPattern + ")\\b";

    auto worker = [&](unsigned workerId) {
        std::regex re;
        if (regexMode) {
            auto flags = std::regex::ECMAScript;
            if (!request.caseSensitive) flags |= std::regex::icase;
            try {
                re = std::regex(regexPattern, flags);
            } catch (const std::regex_error &) {
                return;  // invalid pattern: caller sees an empty result
            }
        }

        MappedFile mapped;
        for (;;) {
            if (cancel && cancel->load(std::memory_order_relaxed)) return;
            const size_t index = nextIndex.fetch_add(1, std::memory_order_relaxed);
            if (index >= files.size()) return;
            if (truncated.load(std::memory_order_relaxed)) return;

            const std::wstring &path = files[index];
            if (!mapped.open(path)) continue;
            const char *data = mapped.data();
            const size_t size = mapped.size();
            scanned.fetch_add(1, std::memory_order_relaxed);

            if (looksBinary(data, size)) {
                mapped.close();
                continue;
            }

            // Each worker owns one result vector; only this thread touches it.
            std::vector<SearchMatch> &out = perWorker[workerId];
            bool fileMatched = false;

            auto record = [&](size_t offset) {
                SearchMatch m;
                m.path = path;
                lineAndColumn(data, size, offset, &m.line, &m.column);
                m.preview = linePreview(data, size, offset);
                out.push_back(std::move(m));
                fileMatched = true;
                if (out.size() >= request.maxResults) truncated.store(true, std::memory_order_relaxed);
            };

            if (regexMode) {
                const char *begin = data;
                const char *end = data + size;
                std::match_results<const char *> match;
                const char *search = begin;
                while (search < end && !(cancel && cancel->load(std::memory_order_relaxed)) &&
                       !truncated.load(std::memory_order_relaxed)) {
                    if (!std::regex_search(search, end, match, re)) break;
                    record(static_cast<size_t>(search - begin) + static_cast<size_t>(match.position()));
                    const auto advance = static_cast<size_t>(match.position() + match.length());
                    search += (advance > 0 ? advance : 1);
                }
            } else {
                scanLiteral(data, size, request.query, request.caseSensitive, request.wholeWord,
                            [&](size_t offset) {
                                if (out.size() < request.maxResults) record(offset);
                            });
            }

            if (fileMatched) matched.fetch_add(1, std::memory_order_relaxed);
            mapped.close();
        }
    };

    std::vector<std::thread> threads;
    threads.reserve(workers);
    for (unsigned i = 0; i < workers; ++i) threads.emplace_back(worker, i);
    for (auto &t : threads) t.join();

    size_t total = 0;
    for (auto &v : perWorker) total += v.size();

    result.matches.reserve(total);
    for (auto &v : perWorker) {
        std::sort(v.begin(), v.end(), [](const SearchMatch &a, const SearchMatch &b) {
            return a.path == b.path ? a.line < b.line : a.path < b.path;
        });
        for (auto &m : v) result.matches.push_back(std::move(m));
    }

    result.filesScanned = scanned.load();
    result.filesMatched = matched.load();
    result.truncated = truncated.load();
    if (cancel && cancel->load()) result.cancelled = true;
    result.elapsedMs = std::chrono::duration<double, std::milli>(clock::now() - started).count();
    return result;
}

}  // namespace nc
