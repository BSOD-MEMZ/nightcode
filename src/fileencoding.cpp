#include "fileencoding.hpp"

#include <windows.h>

#include <algorithm>
#include <climits>
#include <cstdint>

namespace nc {
namespace {
using namespace std::string_view_literals;
struct Encoding {
    const wchar_t *label;
    const char *setting;
    unsigned page;
    std::string_view bom;
};

// VS Code 1.104 encoding.ts:512-544,701-739. System ANSI, UTF-32 and
// explicit signature-free wide encodings are NightCode extensions.
constexpr Encoding encodings[] = {
    {L"UTF-8", "utf8", CP_UTF8, {}},
    {L"UTF-8 with BOM", "utf8bom", CP_UTF8, "\xef\xbb\xbf"sv},
    {L"UTF-16 LE", "utf16le", 1200, "\xff\xfe"sv},
    {L"UTF-16 BE", "utf16be", 1201, "\xfe\xff"sv},
    {L"GBK", "gbk", 936, {}},
    {L"GB18030", "gb18030", 54936, {}},
    {L"Big5", "cp950", 950, {}},
    {L"Shift-JIS", "shiftjis", 932, {}},
    {L"EUC-KR", "euckr", 949, {}},
    {L"Windows-1252", "windows1252", 1252, {}},
    {L"System (ANSI)", "ansi", 0, {}},
    {L"UTF-32 LE", "utf32le", 12000, "\xff\xfe\0\0"sv},
    {L"UTF-32 BE", "utf32be", 12001, "\0\0\xfe\xff"sv},
    {L"UTF-16 LE without BOM", "utf16lenobom", 1200, {}},
    {L"UTF-16 BE without BOM", "utf16benobom", 1201, {}},
    {L"UTF-32 LE without BOM", "utf32lenobom", 12000, {}},
    {L"UTF-32 BE without BOM", "utf32benobom", 12001, {}},
};
static_assert(std::size(encodings) == kTextEncodingCount);

bool valid(int i) { return i >= 0 && i < kTextEncodingCount; }
int width(unsigned page) {
    if (page == 1200 || page == 1201) return 2;
    if (page == 12000 || page == 12001) return 4;
    return 1;
}

// Longest first: FF FE is also the prefix of UTF-32LE.
int signature(std::string_view bytes) {
    for (int i : {11, 12, 1, 2, 3}) {
        if (bytes.starts_with(encodings[i].bom)) return i;
    }
    return -1;
}

bool toWide(std::string_view bytes, unsigned page, std::wstring &wide) {
    if (bytes.empty()) return true;
    if (bytes.size() > INT_MAX) return false;
    const int size = static_cast<int>(bytes.size());
    const int n = MultiByteToWideChar(page, MB_ERR_INVALID_CHARS, bytes.data(), size, nullptr, 0);
    if (n <= 0) return false;
    wide.resize(n);
    return MultiByteToWideChar(page, MB_ERR_INVALID_CHARS, bytes.data(), size, wide.data(), n) == n;
}

bool fromWide(std::wstring_view wide, unsigned page, std::string &bytes) {
    if (wide.empty()) return true;
    if (wide.size() > INT_MAX) return false;
    // GB18030, like UTF-8, rejects WC_NO_BEST_FIT_CHARS and lpUsedDefaultChar.
    const DWORD flags = page == CP_UTF8 || page == 54936 ? WC_ERR_INVALID_CHARS : WC_NO_BEST_FIT_CHARS;
    const int size = static_cast<int>(wide.size());
    const int n = WideCharToMultiByte(page, flags, wide.data(), size, nullptr, 0, nullptr, nullptr);
    if (n <= 0) return false;
    bytes.resize(n);
    return WideCharToMultiByte(page, flags, wide.data(), size, bytes.data(), n, nullptr, nullptr) == n;
}

bool high(uint32_t c) { return c >= 0xd800 && c <= 0xdbff; }
bool low(uint32_t c) { return c >= 0xdc00 && c <= 0xdfff; }
uint32_t pairValue(uint32_t a, uint32_t b) { return 0x10000 + ((a - 0xd800) << 10) + b - 0xdc00; }

// One parser for probing and decoding; never read unaligned wchar_t from a map.
// A null destination validates without allocating an extra file-sized buffer.
bool parseUnicode(std::string_view bytes, unsigned page, std::wstring *wide, bool probe) {
    const size_t step = width(page);
    if (bytes.size() % step) return false;
    const auto unit = [&](size_t i) {
        uint32_t u = 0;
        for (size_t j = 0; j < step; ++j) {
            const size_t p = (page & 1) ? j : step - 1 - j;
            u = (u << 8) | static_cast<unsigned char>(bytes[i + p]);
        }
        return u;
    };
    size_t ascii = 0;
    bool bmp = false;
    for (size_t i = 0; i < bytes.size(); i += step) {
        uint32_t c = unit(i);
        if (step == 2 && high(c)) {
            i += 2;
            if (i == bytes.size() || !low(unit(i))) return false;
            c = pairValue(c, unit(i));
        }
        if (c > 0x10ffff || high(c) || low(c)) return false;
        if (probe) {
            if ((c < 32 && c != '\t' && c != '\n' && c != '\r' && c != '\f') ||
                (c >= 127 && c <= 159) || c == 0xffff || c == 0xfffe) return false;
            if (c < 128) ++ascii;
            if (c < 0x10000) bmp = true;
        }
        if (wide) {
            if (c >= 0x10000) {
                c -= 0x10000;
                wide->push_back(static_cast<wchar_t>(0xd800 + (c >> 10)));
                c = 0xdc00 + (c & 1023);
            }
            wide->push_back(static_cast<wchar_t>(c));
        }
    }
    // Unlike a single stray NUL in a binary header, repeated ASCII code units
    // establish byte order even when interrupted by CJK or surrogate pairs.
    if (!probe) return true;
    // One arbitrary pair of 16-bit integers can also be a supplementary
    // scalar. Require a zero half-word or more than one UTF-32 scalar.
    if (step == 4) return bmp || bytes.size() > 4;
    return (ascii >= 2 && ascii * 4 >= bytes.size() / step) || (bytes.size() == 2 && ascii == 1);
}

// VS Code encoding.ts:442-495 checks BOM before zero lanes. Validate the full
// file, not just a sample: never discard a trailing byte or isolated surrogate.
int classify(std::string_view bytes, int preferred) {
    const int marked = signature(bytes);
    if (marked >= 0) {
        bytes.remove_prefix(encodings[marked].bom.size());
        if (marked == 1) return bytes.find('\0') == bytes.npos && isValidUtf8(bytes.data(), bytes.size()) ? 1 : -1;
        return parseUnicode(bytes, encodings[marked].page, nullptr, false) ? marked : -1;
    }
    if (bytes.empty()) return preferred;
    const bool zeros = bytes.find('\0') != bytes.npos;
    if (zeros) {
        for (int i : {15, 16, 13, 14}) {
            if (parseUnicode(bytes, encodings[i].page, nullptr, true)) return i;
        }
    }
    const unsigned page = encodings[preferred].page;
    if (width(page) > 1) {
        // Explicit files.encoding also enables all-CJK UTF-16 without NUL lanes.
        if (!zeros && width(page) == 2 && parseUnicode(bytes, page, nullptr, false))
            return page == 1200 ? 13 : 14;
        if (zeros && width(page) == 4 && bytes.size() == 4 &&
            parseUnicode(bytes, page, nullptr, false) && bytes != "\0\0\0\0"sv)
            return page == 12000 ? 15 : 16;
    }
    return zeros ? -1 : 0;
}
}  // namespace

const wchar_t *encodingName(int i) { return encodings[valid(i) ? i : 0].label; }
const char *encodingSetting(int i) { return encodings[valid(i) ? i : 0].setting; }
unsigned encodingCodePage(int i) {
    const unsigned page = encodings[valid(i) ? i : 0].page;
    return page ? page : GetACP();
}
int encodingForCodePage(unsigned page) {
    for (int i = 0; i < kTextEncodingCount; ++i) if (encodings[i].page == page) return i;
    return 10;
}
int encodingFromSetting(std::string_view setting) {
    std::string key;
    for (char c : setting) {
        if (c == '-' || c == '_' || c == ' ') continue;
        key += c >= 'A' && c <= 'Z' ? static_cast<char>(c + 'a' - 'A') : c;
    }
    for (int i = 0; i < kTextEncodingCount; ++i) if (key == encodings[i].setting) return i;
    if (key == "big5") return 6;
    if (key == "sjis") return 7;
    if (key == "system") return 10;
    if (key == "utf16") return 2;
    if (key == "utf32") return 11;
    for (int i : {4, 5, 7, 8, 9}) if (key == "cp" + std::to_string(encodings[i].page)) return i;
    return 0;
}

bool isValidUtf8(const char *data, size_t length) {
    return !length || (data && length <= INT_MAX &&
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data, static_cast<int>(length), nullptr, 0) > 0);
}
size_t bomLength(int i, const char *data, size_t length) {
    if (!data || !valid(i)) return 0;
    const int marked = signature({data, length});
    return marked >= 0 && encodings[i].page == encodings[marked].page ? encodings[marked].bom.size() : 0;
}
bool looksLikeBinaryFile(const char *data, size_t length) {
    return length && (!data || classify({data, length}, 0) < 0);
}

int detectEncoding(const char *data, size_t length, size_t *header, int preferred, bool autoGuess) {
    if (header) *header = 0;
    if (!valid(preferred)) preferred = 0;
    if (!length) return preferred;
    if (!data || length > INT_MAX) return -1;
    const std::string_view bytes(data, length);
    const int classified = classify(bytes, preferred);
    if (classified != 0) {
        if (header && classified > 0) *header = encodings[classified].bom.size();
        return classified;
    }
    // A configured legacy encoding wins unless guessing sees positive UTF-8
    // evidence. ASCII alone cannot distinguish UTF-8 from any legacy encoding.
    const bool utf8 = isValidUtf8(data, length);
    if (autoGuess && utf8 && std::any_of(bytes.begin(), bytes.end(),
                                        [](unsigned char c) { return c >= 128; })) return 0;
    const auto decodable = [&](unsigned page) {
        return MultiByteToWideChar(page, MB_ERR_INVALID_CHARS, data,
                                   static_cast<int>(length), nullptr, 0) > 0;
    };
    if (autoGuess && !utf8) {
        // GB18030's lead-digit-lead-digit sequence is a stronger signal than
        // single-byte ANSI, which can accept almost any bytes as Western text.
        const auto lead = [](unsigned char c) { return c >= 0x81 && c <= 0xfe; };
        const auto digit = [](char c) { return c >= '0' && c <= '9'; };
        for (size_t j = 0; j + 3 < length && j < 65536; ++j) {
            if (lead(data[j]) && digit(data[j + 1]) && lead(data[j + 2]) && digit(data[j + 3])) {
                if (decodable(54936)) return 5;
                break;
            }
        }
    }
    if (preferred >= 4 && preferred <= 10 && (!autoGuess || decodable(encodingCodePage(preferred))))
        return preferred;
    if (utf8) return 0;  // utf8bom is encode-only, not a reason to insert a BOM
    const unsigned acp = GetACP();
    if (autoGuess) {
        // Native candidates, not a statistical detector. Prefer the system
        // locale for ambiguous bytes, then try GB18030 and Western text.
        for (int i : {encodingForCodePage(acp), 5, 9}) {
            if (decodable(encodingCodePage(i))) return i;
        }
    }
    return acp == CP_UTF8 ? -1 : encodingForCodePage(acp);
}

std::string decodeToUtf8(const char *data, size_t length, int i, bool *ok) {
    if (ok) *ok = false;
    if (!valid(i) || (!data && length) || length > INT_MAX) return {};
    const std::string_view bytes(data ? data : "", length);
    const unsigned page = encodingCodePage(i);
    std::string result;
    if (page == CP_UTF8) {
        if (!isValidUtf8(data, length)) return {};
        result = bytes;
    } else {
        std::wstring wide;
        if (width(page) > 1) {
            if (!parseUnicode(bytes, page, &wide, false)) return {};
        } else {
            // Some DBCS sequences are valid aliases but re-encode differently.
            std::string check;
            if (!toWide(bytes, page, wide) || !fromWide(wide, page, check) || check != bytes) return {};
        }
        if (!fromWide(wide, CP_UTF8, result)) return {};
    }
    if (ok) *ok = true;
    return result;
}

std::string encodeFromUtf8(std::string_view utf8, int i, bool *lossy, bool *ok) {
    if (ok) *ok = false;
    if (lossy) *lossy = false;
    if (!valid(i)) return {};
    const unsigned page = encodingCodePage(i);
    std::string result(encodings[i].bom);
    if (page == CP_UTF8) {
        if (!isValidUtf8(utf8.data(), utf8.size())) return {};
        result += utf8;
    } else {
        std::wstring wide;
        if (!toWide(utf8, CP_UTF8, wide)) return {};
        const int step = width(page);
        if (step > 1) {
            result.reserve(result.size() + wide.size() * step);
            for (size_t j = 0; j < wide.size(); ++j) {
                uint32_t c = wide[j];
                if (step == 4 && high(c)) c = pairValue(c, wide[++j]);
                for (int k = 0; k < step; ++k) {
                    const int shift = 8 * ((page & 1) ? step - 1 - k : k);
                    result.push_back(static_cast<char>(c >> shift));
                }
            }
        } else {
            std::wstring check;
            if (!fromWide(wide, page, result) || !toWide(result, page, check)) return {};
            if (check != wide) {
                if (!lossy) return {};
                *lossy = true;
            }
        }
    }
    if (ok) *ok = true;
    return result;
}

bool encodingWouldLoseData(std::string_view utf8, int i) {
    if (!valid(i)) return true;
    if (width(encodingCodePage(i)) > 1 || encodingCodePage(i) == CP_UTF8)
        return !isValidUtf8(utf8.data(), utf8.size());
    bool ok = false;
    encodeFromUtf8(utf8, i, nullptr, &ok);
    return !ok;
}
}  // namespace nc
