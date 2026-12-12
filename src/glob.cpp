#include "glob.hpp"

#include <algorithm>
#include <system_error>

namespace nc {
namespace {

// Expands "{a,b}" into the separate patterns it stands for. A group without a
// comma is a literal, and nesting is treated as literal braces, which is what
// ripgrep's glob does too.
std::vector<std::string> expandBraces(const std::string &pattern) {
    const size_t open = pattern.find('{');
    if (open == std::string::npos) return {pattern};

    int depth = 0;
    size_t close = std::string::npos;
    std::vector<size_t> commas;
    for (size_t i = open; i < pattern.size(); ++i) {
        const char c = pattern[i];
        if (c == '\\') {
            ++i;
            continue;
        }
        if (c == '{') {
            ++depth;
        } else if (c == '}') {
            --depth;
            if (depth == 0) {
                close = i;
                break;
            }
        } else if (c == ',' && depth == 1) {
            commas.push_back(i);
        }
    }
    if (close == std::string::npos || commas.empty()) return {pattern};

    const std::string prefix = pattern.substr(0, open);
    const std::string suffix = pattern.substr(close + 1);
    std::vector<std::string> pieces;
    size_t start = open + 1;
    for (size_t comma : commas) {
        pieces.push_back(prefix + pattern.substr(start, comma - start) + suffix);
        start = comma + 1;
    }
    pieces.push_back(prefix + pattern.substr(start, close - start) + suffix);

    std::vector<std::string> out;
    for (const std::string &piece : pieces) {
        for (std::string &expanded : expandBraces(piece)) out.push_back(std::move(expanded));
    }
    return out;
}

// The directory the walk may start from: the leading run of literal segments.
std::string leadingLiteralPrefix(const std::string &pattern) {
    std::string prefix;
    size_t cursor = 0;
    while (cursor < pattern.size()) {
        const size_t slash = pattern.find('/', cursor);
        if (slash == std::string::npos) break;  // the last segment is the file part
        const std::string segment = pattern.substr(cursor, slash - cursor);
        if (segment.find_first_of("*?[\\") != std::string::npos) break;
        if (!prefix.empty()) prefix += '/';
        prefix += segment;
        cursor = slash + 1;
    }
    return prefix;
}

// C++20 spells the UTF-8 path accessors in char8_t, so the cast is the whole
// conversion: no Win32 code page is involved, and the result is the same bytes on
// every host.
std::string narrow(const std::filesystem::path &path) {
    const std::u8string utf8 = path.generic_u8string();
    return std::string(reinterpret_cast<const char *>(utf8.data()), utf8.size());
}

bool skipDirectory(const std::string &name) {
    static const char *const kSkip[] = {".git",  "node_modules", "build", "out",
                                        ".vs",   ".idea",        "dist",  "__pycache__",
                                        "third_party"};
    for (const char *candidate : kSkip) {
        if (name == candidate) return true;
    }
    return false;
}

}  // namespace

bool GlobPattern::compileAlternative(const std::string &pattern, std::string &error) {
    std::vector<Token> tokens;
    for (size_t i = 0; i < pattern.size(); ++i) {
        const char c = pattern[i];
        if (c == '*') {
            if (i + 1 < pattern.size() && pattern[i + 1] == '*') {
                ++i;
                if (i + 1 < pattern.size() && pattern[i + 1] == '/') {
                    // "**/" spans zero or more directories, so "a/**/b" matches
                    // "a/b" as well as "a/x/b".
                    ++i;
                    Token token;
                    token.kind = TokenKind::AnyPath;
                    tokens.push_back(token);
                    continue;
                }
                Token token;
                token.kind = TokenKind::AnyString;  // "**" not followed by a slash
                tokens.push_back(token);
                continue;
            }
            Token token;
            token.kind = TokenKind::AnyString;
            tokens.push_back(token);
            continue;
        }
        if (c == '?') {
            Token token;
            token.kind = TokenKind::AnyChar;
            tokens.push_back(token);
            continue;
        }
        if (c == '[') {
            const size_t close = pattern.find(']', i + 1);
            if (close == std::string::npos) {
                error = "unterminated character class in the glob pattern";
                return false;
            }
            Token token;
            token.kind = TokenKind::Class;
            size_t start = i + 1;
            if (start < close && (pattern[start] == '!' || pattern[start] == '^')) {
                token.negated = true;
                ++start;
            }
            token.ranges = pattern.substr(start, close - start);
            if (token.ranges.empty()) {
                error = "empty character class in the glob pattern";
                return false;
            }
            tokens.push_back(std::move(token));
            i = close;
            continue;
        }
        if (c == '\\' && i + 1 < pattern.size()) {
            Token token;
            token.kind = TokenKind::Literal;
            token.literal = pattern[++i];
            tokens.push_back(token);
            continue;
        }
        Token token;
        token.kind = TokenKind::Literal;
        token.literal = c;
        tokens.push_back(token);
    }
    alternatives_.push_back(std::move(tokens));
    return true;
}

bool GlobPattern::compile(const std::string &pattern, std::string &error) {
    alternatives_.clear();
    prefix_.clear();
    anchored_ = pattern.find('/') != std::string::npos;
    valid_ = false;
    error.clear();

    if (pattern.empty()) {
        error = "the glob pattern is empty";
        return false;
    }
    for (const std::string &piece : expandBraces(pattern)) {
        if (!compileAlternative(piece, error)) return false;
    }
    prefix_ = anchored_ ? leadingLiteralPrefix(pattern) : std::string();
    valid_ = true;
    return true;
}

bool GlobPattern::matchAt(const std::vector<Token> &tokens, size_t tokenIndex,
                          const std::string &path, size_t pathIndex) const {
    // Iterative over "anything" tokens via recursion on the remaining digits of
    // the path; every other token consumes exactly one character, so the
    // recursion depth is the length of the path at worst.
    while (true) {
        if (tokenIndex == tokens.size()) return pathIndex == path.size();
        const Token &token = tokens[tokenIndex];
        switch (token.kind) {
            case TokenKind::Literal:
                if (pathIndex >= path.size() || path[pathIndex] != token.literal) return false;
                ++tokenIndex;
                ++pathIndex;
                break;
            case TokenKind::AnyChar:
                if (pathIndex >= path.size() || path[pathIndex] == '/') return false;
                ++tokenIndex;
                ++pathIndex;
                break;
            case TokenKind::Class: {
                if (pathIndex >= path.size()) return false;
                const char c = path[pathIndex];
                bool accepted = false;
                for (size_t i = 0; i < token.ranges.size(); ++i) {
                    if (i + 2 < token.ranges.size() + 1 && token.ranges[i + 1] == '-' &&
                        i + 2 < token.ranges.size()) {
                        if (c >= token.ranges[i] && c <= token.ranges[i + 2]) accepted = true;
                        i += 2;
                    } else if (token.ranges[i] == c) {
                        accepted = true;
                    }
                }
                if (accepted == token.negated) return false;
                ++tokenIndex;
                ++pathIndex;
                break;
            }
            case TokenKind::AnyString: {
                // Zero or more characters, never crossing a separator.
                size_t end = pathIndex;
                while (end < path.size() && path[end] != '/') ++end;
                for (size_t cut = end + 1; cut-- > pathIndex;) {
                    if (matchAt(tokens, tokenIndex + 1, path, cut)) return true;
                    if (cut == pathIndex) break;
                }
                return false;
            }
            case TokenKind::AnyPath: {
                // Zero or more whole segments, each followed by its separator.
                for (size_t cut = pathIndex;; ++cut) {
                    if (matchAt(tokens, tokenIndex + 1, path, cut)) return true;
                    if (cut >= path.size()) return false;
                    const size_t slash = path.find('/', cut);
                    if (slash == std::string::npos) {
                        // Only a cut at the very end can still succeed.
                        return matchAt(tokens, tokenIndex + 1, path, path.size());
                    }
                    cut = slash;
                }
            }
        }
    }
}

bool GlobPattern::matches(const std::string &path) const {
    if (!valid_) return false;
    for (const std::vector<Token> &tokens : alternatives_) {
        if (!anchored_) {
            // No separator in the pattern: match the basename at any depth.
            const size_t slash = path.rfind('/');
            const std::string base = slash == std::string::npos ? path : path.substr(slash + 1);
            if (matchAt(tokens, 0, base, 0)) return true;
            continue;
        }
        if (matchAt(tokens, 0, path, 0)) return true;
    }
    return false;
}

std::vector<GlobHit> globCollect(const std::filesystem::path &root,
                                 const std::filesystem::path &base, const GlobPattern &pattern,
                                 size_t limit, bool &truncated) {
    truncated = false;
    std::vector<GlobHit> hits;
    std::error_code ec;
    if (!std::filesystem::is_directory(base, ec)) return hits;

    for (std::filesystem::recursive_directory_iterator
             it(base, std::filesystem::directory_options::skip_permission_denied, ec),
         end;
         it != end && !ec; it.increment(ec)) {
        std::error_code entryError;
        if (it->is_directory(entryError)) {
            if (skipDirectory(narrow(it->path().filename()))) it.disable_recursion_pending();
            continue;
        }
        if (!it->is_regular_file(entryError)) continue;
        std::error_code relativeError;
        const std::filesystem::path relative =
            std::filesystem::relative(it->path(), root, relativeError);
        if (relativeError) continue;
        std::string label = narrow(relative);
        for (char &c : label) {
            if (c == '\\') c = '/';
        }
        if (!pattern.matches(label)) continue;
        if (hits.size() >= limit) {
            truncated = true;
            break;
        }
        GlobHit hit;
        hit.path = std::move(label);
        const auto stamp = it->last_write_time(entryError);
        if (!entryError) hit.modified = static_cast<long long>(stamp.time_since_epoch().count());
        hits.push_back(std::move(hit));
    }
    std::sort(hits.begin(), hits.end(), [](const GlobHit &a, const GlobHit &b) {
        if (a.modified != b.modified) return a.modified > b.modified;
        return a.path < b.path;
    });
    return hits;
}

}  // namespace nc
