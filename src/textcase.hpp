// NightCode - VS Code's preserveCase rule, shared by the find widget and
// replace-in-files.
//
// Both places need the same answer to "the user typed FOO and the replacement is
// 'bar'; what should FOO become?", so the rule lives here instead of being
// duplicated. It is VS Code's findController rule: an all-caps match gets an
// all-caps replacement, a Capitalised match a capitalised one, anything else lower
// case. Only ASCII letters are folded, which is what a byte-level replacement can
// do without a locale-sensitive case table.
#pragma once

#include <string>

namespace nc {

inline std::string applyPreserveCase(const std::string &matched,
                                     const std::string &replacement) {
    if (matched.empty() || replacement.empty()) return replacement;
    auto isUpper = [](unsigned char c) { return c >= 'A' && c <= 'Z'; };
    auto isLower = [](unsigned char c) { return c >= 'a' && c <= 'z'; };
    bool hasLower = false;
    bool hasUpper = false;
    for (unsigned char c : matched) {
        if (isLower(c)) hasLower = true;
        if (isUpper(c)) hasUpper = true;
    }
    std::string out = replacement;
    if (hasUpper && !hasLower) {
        for (char &c : out) {
            const unsigned char u = static_cast<unsigned char>(c);
            if (isLower(u)) c = static_cast<char>(u - 'a' + 'A');
        }
        return out;
    }
    const bool capitalised =
        hasUpper && hasLower && isUpper(static_cast<unsigned char>(matched[0]));
    if (capitalised) {
        bool first = true;
        for (char &c : out) {
            const unsigned char u = static_cast<unsigned char>(c);
            if (!isUpper(u) && !isLower(u)) continue;
            if (first && isLower(u)) {
                c = static_cast<char>(u - 'a' + 'A');
            } else if (!first && isUpper(u)) {
                c = static_cast<char>(u - 'A' + 'a');
            }
            first = false;
        }
        return out;
    }
    for (char &c : out) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (isUpper(u)) c = static_cast<char>(u - 'A' + 'a');
    }
    return out;
}

}  // namespace nc
