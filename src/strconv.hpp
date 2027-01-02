// NightCode - UTF-8 <-> UTF-16 conversion, one implementation.
//
// Fifteen modules carried private copies of this pair (four slightly
// different bodies, all semantically identical: CP_UTF8, no error flags —
// invalid bytes become U+FFFD inside MultiByteToWideChar and never fail the
// call). They now delegate here. Header-only on purpose: tests/run.ps1 links
// src/i18n.cpp as a single translation unit, so i18n.cpp keeps working with
// no extra .cpp dependency.
#pragma once

#include <windows.h>

#include <cstdint>
#include <cwctype>
#include <string>

namespace nc {

inline std::wstring widenUtf8(const std::string &text) {
    if (text.empty()) return {};
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(),
                                           static_cast<int>(text.size()), nullptr, 0);
    if (length <= 0) return {};
    std::wstring wide(static_cast<size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), wide.data(),
                        length);
    return wide;
}

inline std::string narrowUtf8(const std::wstring &text) {
    if (text.empty()) return {};
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                           nullptr, 0, nullptr, nullptr);
    if (length <= 0) return {};
    std::string out(static_cast<size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(),
                        length, nullptr, nullptr);
    return out;
}

// The API-boundary names from AGENTS.md ("convert at API boundaries with
// widen/narrow (UTF-8)"), previously defined out-of-line in shellutil.cpp.
inline std::wstring widen(const std::string &text) { return widenUtf8(text); }
inline std::string narrow(const std::wstring &text) { return narrowUtf8(text); }

// Whitespace-trim and case helpers the chat composers shared (chatpanel.cpp
// and inlinechat.cpp carried byte-identical copies).
inline std::wstring trimCopy(const std::wstring &text) {
    size_t first = 0;
    while (first < text.size() && iswspace(text[first])) ++first;
    size_t last = text.size();
    while (last > first && iswspace(text[last - 1])) --last;
    return text.substr(first, last - first);
}

inline std::wstring upperCase(std::wstring text) {
    if (!text.empty()) CharUpperBuffW(text.data(), static_cast<DWORD>(text.size()));
    return text;
}

// Encodes one scalar value as UTF-16, mapping surrogates and out-of-range
// values to U+FFFD like the decoders do. terminal.cpp called this appendUtf16,
// terminalpanel.cpp appendCodepoint.
inline void appendUtf16(std::wstring &text, uint32_t cp) {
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

}  // namespace nc
