#include "search.hpp"

#include <algorithm>
#include <chrono>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <regex>
#include <sstream>
#include <thread>

#include "textcase.hpp"

#ifdef __SSE2__
#include <emmintrin.h>
#endif

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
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

// Reads a file for scanning. Small files (the overwhelming majority in a source
// tree) go through one buffered ReadFile into a per-worker buffer; creating a
// file mapping and a view per 4 KB header costs more than the scan itself. Large
// files are still mapped so they are not copied.
class FileReader {
public:
    FileReader() = default;
    ~FileReader() { close(); }
    FileReader(const FileReader &) = delete;
    FileReader &operator=(const FileReader &) = delete;

    bool open(const std::wstring &path, size_t maxSize) {
        close();
        handle_ = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
                              nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
        if (handle_ == INVALID_HANDLE_VALUE) return false;

        LARGE_INTEGER size{};
        if (!GetFileSizeEx(handle_, &size) || size.QuadPart <= 0 ||
            static_cast<uintmax_t>(size.QuadPart) > maxSize) {
            close();
            return false;
        }
        size_ = static_cast<size_t>(size.QuadPart);

        if (size_ <= kSmallFileLimit) {
            buffer_.resize(size_);
            size_t done = 0;
            while (done < size_) {
                DWORD read = 0;
                const DWORD want = static_cast<DWORD>(std::min<size_t>(size_ - done, 1u << 30));
                if (!ReadFile(handle_, buffer_.data() + done, want, &read, nullptr) || read == 0) {
                    close();
                    return false;
                }
                done += read;
            }
            data_ = buffer_.data();
            return true;
        }

        mapping_ = CreateFileMappingW(handle_, nullptr, PAGE_READONLY, 0, 0, nullptr);
        if (!mapping_) {
            close();
            return false;
        }
        view_ = static_cast<const char *>(MapViewOfFile(mapping_, FILE_MAP_READ, 0, 0, 0));
        if (!view_) {
            close();
            return false;
        }
        data_ = view_;
        return true;
    }

    void close() {
        if (view_) {
            UnmapViewOfFile(view_);
            view_ = nullptr;
        }
        if (mapping_) {
            CloseHandle(mapping_);
            mapping_ = nullptr;
        }
        if (handle_ != INVALID_HANDLE_VALUE) {
            CloseHandle(handle_);
            handle_ = INVALID_HANDLE_VALUE;
        }
        data_ = nullptr;
        size_ = 0;
    }

    const char *data() const { return data_; }
    size_t size() const { return size_; }

private:
    static constexpr size_t kSmallFileLimit = 128u * 1024u;
    HANDLE handle_ = INVALID_HANDLE_VALUE;
    HANDLE mapping_ = nullptr;
    const char *view_ = nullptr;
    const char *data_ = nullptr;
    size_t size_ = 0;
    std::string buffer_;
};

// First byte matching either `a` or `b` in one pass. Scanning with two memchr
// calls looked vectorised but the rarer case scanned the whole remaining buffer
// on every hit of the common case (O(n^2) on "style" / "SetText"); SSE2 checks
// both bytes in the same 16-byte load, with a scalar tail for other targets.
const char *findFirstEither(const char *p, size_t len, unsigned char a, unsigned char b) {
    if (a == b) return static_cast<const char *>(memchr(p, a, len));
#ifdef __SSE2__
    const __m128i va = _mm_set1_epi8(static_cast<char>(a));
    const __m128i vb = _mm_set1_epi8(static_cast<char>(b));
    size_t i = 0;
    for (; i + 16 <= len; i += 16) {
        const __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i *>(p + i));
        const __m128i m = _mm_or_si128(_mm_cmpeq_epi8(v, va), _mm_cmpeq_epi8(v, vb));
        const int mask = _mm_movemask_epi8(m);
        if (mask) return p + i + __builtin_ctz(static_cast<unsigned>(mask));
    }
    for (; i < len; ++i) {
        const unsigned char c = static_cast<unsigned char>(p[i]);
        if (c == a || c == b) return p + i;
    }
    return nullptr;
#else
    for (size_t i = 0; i < len; ++i) {
        const unsigned char c = static_cast<unsigned char>(p[i]);
        if (c == a || c == b) return p + i;
    }
    return nullptr;
#endif
}

// Finds every occurrence of `needle` in `haystack`. Calls `onMatch(offset)` for each hit.
template <typename OnMatch>
void scanLiteral(const char *haystack, size_t size, const std::string &needle,
                 bool caseSensitive, bool wholeWord, OnMatch onMatch) {
    const size_t n = needle.size();
    if (n == 0 || size < n) return;

    const auto &foldTable = fold();
    const unsigned char first = static_cast<unsigned char>(needle[0]);
    const size_t last = size - n;

    if (caseSensitive) {
        size_t pos = 0;
        while (pos <= last) {
            const char *hit = static_cast<const char *>(
                memchr(haystack + pos, first, last - pos + 1));
            if (!hit) return;
            pos = static_cast<size_t>(hit - haystack);
            const bool equal = n == 1 || memcmp(haystack + pos, needle.data(), n) == 0;
            if (equal && wholeWord) {
                if (pos > 0 && isWordByte(static_cast<unsigned char>(haystack[pos - 1]))) {
                    pos += 1;
                    continue;
                }
                if (pos + n < size && isWordByte(static_cast<unsigned char>(haystack[pos + n]))) {
                    pos += 1;
                    continue;
                }
            }
            if (equal && !onMatch(pos)) return;
            pos += equal ? n : 1;
        }
        return;
    }

    // Case-insensitive: fold the needle once, then skip through the haystack
    // with a vectorised scan for both cases of the first byte.
    std::string foldedNeedle(n, '\0');
    for (size_t k = 0; k < n; ++k) {
        foldedNeedle[k] = static_cast<char>(foldTable.map[static_cast<unsigned char>(needle[k])]);
    }
    const unsigned char lowerFirst = foldTable.map[first];
    const unsigned char upperFirst = (lowerFirst >= 'a' && lowerFirst <= 'z')
                                         ? static_cast<unsigned char>(lowerFirst - 'a' + 'A')
                                         : lowerFirst;
    size_t pos = 0;
    while (pos <= last) {
        const char *hit = findFirstEither(haystack + pos, last - pos + 1, lowerFirst, upperFirst);
        if (!hit) return;
        pos = static_cast<size_t>(hit - haystack);

        bool equal = true;
        for (size_t k = 1; k < n; ++k) {
            if (foldTable.map[static_cast<unsigned char>(haystack[pos + k])] !=
                static_cast<unsigned char>(foldedNeedle[k])) {
                equal = false;
                break;
            }
        }
        if (equal && wholeWord) {
            if (pos > 0 && isWordByte(static_cast<unsigned char>(haystack[pos - 1]))) equal = false;
            if (equal && pos + n < size &&
                isWordByte(static_cast<unsigned char>(haystack[pos + n]))) {
                equal = false;
            }
        }
        if (equal && !onMatch(pos)) return;
        pos += equal ? n : 1; // a replacement cannot consume the same bytes twice
    }
}

}  // namespace

bool looksBinary(const char *data, size_t size) {
    const size_t limit = std::min<size_t>(size, 8192);
    return memchr(data, '\0', limit) != nullptr;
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

namespace {
std::vector<std::wstring> collectSearchFiles(const SearchRequest &request,
                                            std::atomic<bool> *cancel, bool *cancelled);
}
bool buildRegex(const SearchRequest &request, std::regex *re);
bool searchBufferCompiled(const SearchRequest &request, const std::wstring &path,
                          std::string_view text, std::vector<SearchMatch> *matches, size_t limit,
                          const std::regex *compiled);

SearchResult findInFiles(const SearchRequest &request, std::atomic<bool> *cancel) {
    using clock = std::chrono::steady_clock;
    const auto started = clock::now();

    SearchResult result;

    // 1. Collect candidate files.
    bool cancelledDuringWalk = false;
    std::vector<std::wstring> files = collectSearchFiles(request, cancel, &cancelledDuringWalk);
    if (cancelledDuringWalk) {
        result.cancelled = true;
        result.elapsedMs = std::chrono::duration<double, std::milli>(clock::now() - started).count();
        return result;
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
    std::atomic<bool> badPattern{false};
    constexpr size_t kBatch = 16;  // claim files in batches to cut atomic traffic

    auto worker = [&](unsigned workerId) {
        // Compile the regex once per worker instead of once per file. The old
        // path rebuilt std::regex inside searchBuffer() for every candidate,
        // which dominated regex searches over large trees.
        std::regex workerRegex;
        const bool regexRequested = request.useRegex && !request.query.empty();
        if (regexRequested && !buildRegex(request, &workerRegex)) {
            badPattern.store(true, std::memory_order_relaxed);
            return;
        }
        const std::regex *compiled = regexRequested ? &workerRegex : nullptr;

        FileReader reader;
        auto &out = perWorker[workerId];
        for (;;) {
            if (cancel && cancel->load(std::memory_order_relaxed)) return;
            if (truncated.load(std::memory_order_relaxed)) return;
            const size_t batchStart = nextIndex.fetch_add(kBatch, std::memory_order_relaxed);
            if (batchStart >= files.size()) return;
            const size_t batchEnd = std::min(batchStart + kBatch, files.size());
            for (size_t index = batchStart; index < batchEnd; ++index) {
                if (cancel && cancel->load(std::memory_order_relaxed)) return;
                if (truncated.load(std::memory_order_relaxed)) return;
                const std::wstring &path = files[index];
                if (!reader.open(path, request.maxFileSize)) continue;
                const char *data = reader.data();
                const size_t size = reader.size();
                scanned.fetch_add(1, std::memory_order_relaxed);

                if (looksBinary(data, size)) {
                    reader.close();
                    continue;
                }

                const size_t previous = out.size();
                if (!searchBufferCompiled(request, path, {data, size}, &out, request.maxResults,
                                          compiled)) {
                    return;
                }
                if (out.size() >= request.maxResults) truncated.store(true, std::memory_order_relaxed);
                if (out.size() != previous) matched.fetch_add(1, std::memory_order_relaxed);
                reader.close();
            }
        }
    };

    std::vector<std::thread> threads;
    threads.reserve(workers);
    for (unsigned i = 0; i < workers; ++i) threads.emplace_back(worker, i);
    for (auto &t : threads) t.join();

    if (badPattern.load()) {
        result.elapsedMs = std::chrono::duration<double, std::milli>(clock::now() - started).count();
        return result;
    }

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

namespace {
using RegexMatch = std::match_results<const char *>;
}  // namespace

bool buildRegex(const SearchRequest &request, std::regex *re) {
    if (!request.useRegex || request.query.empty()) return true;
    std::string pattern = request.query;
    if (request.wholeWord) pattern = "\\b(?:" + pattern + ")\\b";
    auto flags = std::regex::ECMAScript | std::regex::optimize;
    if (!request.caseSensitive) flags |= std::regex::icase;
    try {
        *re = std::regex(pattern, flags);
    } catch (const std::regex_error &) {
        return false;
    }
    return true;
}

namespace {

template<class Record>
bool scanMatches(const SearchRequest &request, const char *data, size_t size, Record record,
                 const std::regex *compiled) {
    if (request.query.empty()) return true;

    if (request.useRegex) {
        std::regex local;
        const std::regex *re = compiled;
        if (!re) {
            if (!buildRegex(request, &local)) return false;
            re = &local;
        }
        if (size == 0) return true;
        for (std::cregex_iterator it(data, data + size, *re), end; it != end; ++it) {
            if (!record(static_cast<size_t>(it->position()), static_cast<size_t>(it->length()),
                        &*it)) break;
        }
        return true;
    }
    scanLiteral(data, size, request.query, request.caseSensitive, request.wholeWord,
                [&](size_t offset) { return record(offset, request.query.size(), nullptr); });
    return true;
}
} // namespace

bool findMatchesInBuffer(const SearchRequest &request, const char *data, size_t size,
                         std::vector<std::pair<size_t, size_t>> *out, size_t maxMatches) {
    if (!out) return true;
    out->clear();
    return scanMatches(request, data, size, [&](size_t pos, size_t len, const RegexMatch *) {
        if (out->size() < maxMatches) out->emplace_back(pos, len);
        return out->size() < maxMatches;
    }, nullptr);
}

bool searchBuffer(const SearchRequest &request, const std::wstring &path, std::string_view text,
                  std::vector<SearchMatch> *matches, size_t limit) {
    return searchBufferCompiled(request, path, text, matches, limit, nullptr);
}

bool searchBufferCompiled(const SearchRequest &request, const std::wstring &path,
                          std::string_view text, std::vector<SearchMatch> *matches, size_t limit,
                          const std::regex *compiled) {
    size_t cursor = 0, lineStart = 0;
    int line = 1;
    const size_t first = matches->size();
    uint64_t revision = 0;
    return scanMatches(request, text.data(), text.size(), [&](size_t pos, size_t len, const RegexMatch *re) {
        if (matches->size() >= limit) return false;
        if (matches->size() == first) revision = std::hash<std::string_view>{}(text);
        while (cursor < pos) {
            if (text[cursor++] == '\n') { ++line; lineStart = cursor; }
        }
        SearchMatch m{path, line, static_cast<int>(pos - lineStart + 1)};
        m.offset = pos;
        m.length = len;
        m.revision = revision;
        size_t start = std::max(lineStart, pos > 100 ? pos - 100 : 0);
        while (start < pos && (text[start] == ' ' || text[start] == '\t' ||
                               (text[start] & 0xc0) == 0x80)) ++start;
        size_t end = pos;
        while (end < text.size() && end - start < 200 && text[end] != '\r' && text[end] != '\n') ++end;
        m.preview = text.substr(start, end - start);
        m.previewStart = pos - start;
        // Avoid multiplying a large lookahead capture by the result limit.
        if (re) {
            size_t bytes = 0;
            for (size_t i = 0; i < std::min<size_t>(10, re->size()); ++i) {
                bytes += (*re)[i].length();
                if (bytes > 4096) { m.captures.clear(); break; }
                m.captures.push_back((*re)[i].str());
            }
        } else m.captures.emplace_back(text.substr(pos, len));
        matches->push_back(std::move(m));
        return matches->size() < limit;
    }, compiled);
}

namespace {

// The candidate list findInFiles and replaceInFiles share: same skips, same
// filters, so "replace all" hits exactly the files the result tree showed.
std::vector<std::wstring> collectSearchFiles(const SearchRequest &request,
                                            std::atomic<bool> *cancel, bool *cancelled) {
    std::vector<std::wstring> files;
    std::error_code ec;
    fs::recursive_directory_iterator it(
        request.root, fs::directory_options::skip_permission_denied, ec);
    if (ec) return files;

    for (; it != fs::recursive_directory_iterator(); it.increment(ec)) {
        if (ec) break;
        if (cancel && cancel->load(std::memory_order_relaxed)) {
            if (cancelled) *cancelled = true;
            return files;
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
        if (!request.acceptPath || request.acceptPath(entry.path().native()))
            files.push_back(entry.path().wstring());
    }
    return files;
}

bool readWholeFileBytes(const std::wstring &path, std::string *out) {
    // std::ifstream has no portable wide-path constructor here; CreateFileW does,
    // and it also handles paths past MAX_PATH.
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart < 0 || size.QuadPart > (1LL << 31)) {
        CloseHandle(file);
        return false;
    }
    out->resize(static_cast<size_t>(size.QuadPart));
    DWORD read = 0;
    const BOOL ok = out->empty() ||
                    ReadFile(file, out->data(), static_cast<DWORD>(out->size()), &read, nullptr);
    CloseHandle(file);
    return ok && read == out->size();
}

// Writes through a sibling temp file and renames over the original, so an
// interrupted replace cannot leave a truncated source file behind.
bool writeFileAtomically(const std::wstring &path, const std::string &bytes) {
    const std::wstring temp = path + L".ncreplace." + std::to_wstring(GetCurrentProcessId());
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const BOOL ok =
        bytes.empty() || WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written,
                                   nullptr);
    CloseHandle(file);
    if (!ok || written != bytes.size()) {
        DeleteFileW(temp.c_str());
        return false;
    }
    if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(temp.c_str());
        return false;
    }
    return true;
}

// Expands `$1`..`$9`, `$0` and `$$` from one regex match. Anything else after `$`
// is copied verbatim, which is what JavaScript's String.replace does.
std::string expandRegexReplacement(const std::string &replacement,
                                   const std::vector<std::string> &match) {
    std::string out;
    out.reserve(replacement.size());
    for (size_t i = 0; i < replacement.size(); ++i) {
        const char c = replacement[i];
        if (c != '$' || i + 1 >= replacement.size()) {
            out.push_back(c);
            continue;
        }
        const char next = replacement[i + 1];
        if (next == '$') {
            out.push_back('$');
            ++i;
            continue;
        }
        if (next >= '0' && next <= '9') {
            const size_t group = static_cast<size_t>(next - '0');
            if (group < match.size()) out += match[group];
            else { out.push_back('$'); out.push_back(next); }
            ++i;
            continue;
        }
        out.push_back(c);
    }
    return out;
}

}  // namespace

std::string replacementFor(const SearchMatch &hit, const std::string &replacement,
                           bool regex, bool preserveCase) {
    std::string expanded = regex ? expandRegexReplacement(replacement, hit.captures) : replacement;
    if (preserveCase && !hit.captures.empty()) return applyPreserveCase(hit.captures[0], expanded);
    return expanded;
}

bool planSearchEdits(std::string_view text, const std::vector<SearchMatch> &rows,
                     const std::string &replacement, bool regex, bool preserveCase,
                     std::vector<SearchEdit> *edits) {
    edits->clear();
    std::vector<SearchEdit> plan;
    const auto revision = std::hash<std::string_view>{}(text);
    size_t end = 0;
    for (const auto &m : rows) {
        if (m.revision != revision || m.offset < end || m.offset > text.size() ||
            m.length > text.size() - m.offset || m.captures.empty() ||
            text.substr(m.offset, m.length) != m.captures.front()) return false;
        end = m.offset + m.length;
        auto expanded = replacementFor(m, replacement, regex, preserveCase);
        if (expanded == m.captures.front()) continue;
        // ECMAScript over bytes may match inside a UTF-8 character. Never write a split scalar.
        auto boundary = [&](size_t p) { return p == text.size() || (text[p] & 0xc0) != 0x80; };
        if (!boundary(m.offset) || !boundary(end) || (!expanded.empty() &&
            !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, expanded.data(),
                                 static_cast<int>(expanded.size()), nullptr, 0))) return false;
        plan.push_back({m.offset, m.length, std::move(expanded)});
    }
    *edits = std::move(plan);
    return true;
}

bool applySearchEditsToFile(const std::wstring &path, const std::vector<SearchMatch> &rows,
                            const std::string &replacement, bool regex, bool preserveCase,
                            int *count) {
    *count = 0;
    std::string text;
    if (!readWholeFileBytes(path, &text) || looksBinary(text.data(), text.size()) ||
        (!text.empty() && !MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(),
                                               static_cast<int>(text.size()), nullptr, 0))) return false;
    std::vector<SearchEdit> plan;
    if (!planSearchEdits(text, rows, replacement, regex, preserveCase, &plan)) return false;
    if (plan.empty()) return true;
    std::string output;
    size_t cursor = 0;
    for (const auto &edit : plan) {
        output.append(text, cursor, edit.offset - cursor);
        output += edit.text;
        cursor = edit.offset + edit.length;
    }
    output.append(text, cursor);
    if (!writeFileAtomically(path, output)) return false;
    *count = static_cast<int>(plan.size());
    return true;
}

ReplaceResult replaceInFiles(const SearchRequest &request, const std::string &replacement,
                             const ReplaceOptions &options) {
    ReplaceResult result;
    if (request.query.empty() || request.root.empty()) return result;

    bool cancelled = false;
    const std::vector<std::wstring> files = collectSearchFiles(request, nullptr, &cancelled);
    if (cancelled) return result;

    std::vector<SearchMatch> hits;
    std::regex replaceRegex;
    const bool regexRequested = request.useRegex && !request.query.empty();
    if (regexRequested && !buildRegex(request, &replaceRegex)) {
        result.patternInvalid = true;
        return result;
    }
    const std::regex *compiled = regexRequested ? &replaceRegex : nullptr;
    if (!searchBufferCompiled(request, {}, {}, &hits, 0, compiled)) {
        result.patternInvalid = true;
        return result;
    }
    for (const auto &path : files) {
        std::string text;
        if (!readWholeFileBytes(path, &text) || looksBinary(text.data(), text.size())) continue;
        hits.clear();
        const size_t limit = request.maxResults == kUnlimitedSearchResults
                                 ? kUnlimitedSearchResults
                                 : request.maxResults + 1;
        if (!searchBufferCompiled(request, path, text, &hits, limit, compiled) ||
            (limit != kUnlimitedSearchResults && hits.size() > request.maxResults)) {
            result.failed.push_back(path);
            continue;
        }
        if (hits.empty()) continue;
        int count = 0;
        if (!applySearchEditsToFile(path, hits, replacement, request.useRegex && options.regexCaptureGroups,
                                    options.preserveCase, &count)) result.failed.push_back(path);
        else if (count) { result.replaced += count; ++result.filesChanged; }
    }
    return result;
}

}  // namespace nc
