#include "fileencoding.hpp"

#include <cassert>
#include <cstdio>
#include <string_view>

using namespace std::string_view_literals;
using namespace nc;

static int detect(std::string_view bytes, int preferred = 0, bool guess = false) {
    size_t skip = 99;
    int i = detectEncoding(bytes.data(), bytes.size(), &skip, preferred, guess);
    assert(skip == bomLength(i, bytes.data(), bytes.size()));
    return i;
}

static std::string roundTrip(std::string_view text, int i) {
    bool ok = false, loss = true;
    const auto bytes = encodeFromUtf8(text, i, &loss, &ok);
    assert(ok && !loss && !encodingWouldLoseData(text, i));
    const auto skip = bomLength(i, bytes.data(), bytes.size());
    ok = false;
    const auto decoded = decodeToUtf8(bytes.data() + skip, bytes.size() - skip, i, &ok);
    assert(ok && decoded == text);
    return bytes;
}

int main() {
    for (int i = 0; i < kTextEncodingCount; ++i) {
        assert(encodingFromSetting(encodingSetting(i)) == i);
        assert(*encodingName(i));
        roundTrip("", i);
        roundTrip("a?\rb\n", i);
    }
    assert(encodingFromSetting("big5") == 6 && encodingFromSetting("Shift_JIS") == 7);
    assert(encodingFromSetting("UTF-32BE") == 12 && encodingFromSetting("nonsense") == 0);
    assert(encodingForCodePage(0) == 10 && encodingForCodePage(123456) == 10);
    assert(encodingForCodePage(65001) == 0 && encodingForCodePage(12000) == 11);
    for (int i : {0, 1, 2, 3, 11, 12, 13, 14, 15, 16}) {
        const auto bytes = roundTrip("ASCII 中文 😀\r\n", i);
        assert(detect(bytes) == i);
        assert(!looksLikeBinaryFile(bytes.data(), bytes.size()));
        roundTrip("a\0b"sv, i);
    }
    assert(roundTrip("😀", 11) == "\xff\xfe\0\0\0\xf6\x01\0"sv);
    assert(roundTrip("😀", 12) == "\0\0\xfe\xff\0\x01\xf6\0"sv);
    assert(roundTrip("A", 13) == "A\0"sv && roundTrip("A", 14) == "\0A"sv);
    assert(detect("\xff\xfe\0\0"sv) == 11 && detect("\0\0\xfe\xff"sv) == 12);
    assert(detect("\0A\0B"sv) == 14 && detect("A\0B\0"sv) == 13);
    assert(detect(roundTrip("中文", 13), 2) == 13);
    assert(detect("abc", 4, true) == 4 && detect("你好", 4, true) == 0);
    assert(detect("你好", 4, false) == 4 && detect("", 1) == 1);
    assert(detect(roundTrip("text", 1), 9) == 1 && detect("text", 1) == 0);
    assert(roundTrip("中文", 4) == "\xd6\xd0\xce\xc4"sv);
    assert(detect(roundTrip("中文😀", 5), 9, true) == 5);
    assert(detect(roundTrip("😀", 15), 11) == 15);
    roundTrip("中文", 6);
    roundTrip("日本語", 7);
    roundTrip("한글", 8);
    assert(roundTrip("€", 9) == "\x80"sv);
    for (auto bytes : {"\0"sv, "\0\0\0\0"sv, "A\0B"sv, "\x01\0\x02\0"sv,
                       "abc\0defg"sv, "\xff\xfe\x20"sv, "\xfe\xff\xd8\0"sv,
                       "\xff\xfe\0\0\0\0\x11\0"sv, "\xef\xbb\xbf\x80"sv}) {
        assert(detect(bytes) == -1 && looksLikeBinaryFile(bytes.data(), bytes.size()));
    }
    bool ok = true, loss = false;
    assert(encodeFromUtf8("中文😀", 9, &loss, &ok).find('?') != std::string::npos && ok && loss);
    assert(encodeFromUtf8("中", 9, nullptr, &ok).empty() && !ok);
    assert(encodingWouldLoseData("😀", 4) && encodingWouldLoseData("\xc0\x80", 1));
    assert(encodeFromUtf8("\xed\xa0\x80", 11, &loss, &ok).empty() && !ok);
    assert(decodeToUtf8("\x81", 1, 4, &ok).empty() && !ok);
    assert(decodeToUtf8("\0\xd8", 2, 2, &ok).empty() && !ok);
    assert(decodeToUtf8("\0\0\xdc\0", 4, 12, &ok).empty() && !ok);
    assert(decodeToUtf8("\0\0\0", 3, 11, &ok).empty() && !ok);
    assert(decodeToUtf8(nullptr, 0, 0, &ok).empty() && ok);
    assert(encodeFromUtf8("", -1, &loss, &ok).empty() && !ok);
    std::puts("fileencoding: all checks passed");
}
