#pragma once

#include <cstddef>
#include <string>
#include <string_view>

namespace nc {

// Persisted in workspace sessions. Never reorder the original 0..10 entries.
inline constexpr int kTextEncodingCount = 17;
const wchar_t *encodingName(int index);
unsigned encodingCodePage(int index);
int encodingForCodePage(unsigned page);
const char *encodingSetting(int index);
int encodingFromSetting(std::string_view setting);

bool isValidUtf8(const char *data, size_t length);
size_t bomLength(int encoding, const char *data, size_t length);
bool looksLikeBinaryFile(const char *data, size_t length);
// Pass the whole file, not just a prefix. Returns -1 for binary or malformed
// Unicode. Strip *header bytes before decoding. No-BOM variants retain their
// original byte order and lack of signature when saved.
int detectEncoding(const char *data, size_t length, size_t *header,
                   int preferred = 0, bool autoGuess = false);

// Always check ok before replacing an editor buffer or opening a file for
// writing: empty text and a conversion failure both return an empty string.
std::string decodeToUtf8(const char *data, size_t length, int encoding, bool *ok = nullptr);
// If lossy is supplied the caller can preview (and MUST confirm) substitutions.
// Otherwise refuse lossy results. Malformed input always fails, even with lossy.
std::string encodeFromUtf8(std::string_view utf8, int encoding, bool *lossy = nullptr,
                           bool *ok = nullptr);
bool encodingWouldLoseData(std::string_view utf8, int encoding);

}  // namespace nc
