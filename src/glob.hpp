// NightCode - the glob tool's pattern matcher.
//
// DSH's glob is ripgrep's `--glob` (dsh-tool-fs-search): a pattern with no "/"
// matches the basename at any depth, a pattern with one anchors the depth, `**`
// spans directories, and `?`/`[]`/`{}` follow the usual rules. NightCode has no
// ripgrep binary to call, so the matcher is stated here instead.
//
// Kept free of Win32 (std::filesystem only) so tests/glob_test.cpp can drive the
// matcher directly.
#pragma once

#include <filesystem>
#include <string>
#include <vector>

namespace nc {

// One compiled glob pattern. `{}` alternatives are expanded at compile time, so a
// single object is "any of these".
class GlobPattern {
public:
    // Returns false and fills `error` for a malformed character class.
    bool compile(const std::string &pattern, std::string &error);
    bool valid() const { return valid_; }

    // True when this pattern selects `path`. `path` is relative to the search
    // root and uses '/' separators.
    bool matches(const std::string &path) const;

    // True when the pattern is anchored to a directory depth (contains a '/'),
    // false when it matches a basename at any depth.
    bool anchored() const { return anchored_; }
    // The directory prefix the walk can start from, derived from the leading
    // literal segments ("src/**/*.cpp" -> "src"). Empty means the root.
    const std::string &prefix() const { return prefix_; }

private:
    enum class TokenKind { Literal, AnyChar, AnyString, AnyPath, Class };
    struct Token {
        TokenKind kind = TokenKind::Literal;
        char literal = 0;
        std::string ranges;  // Class only: "a-z0-9" style body
        bool negated = false;
    };

    bool compileAlternative(const std::string &pattern, std::string &error);
    bool matchAt(const std::vector<Token> &tokens, size_t tokenIndex, const std::string &path,
                 size_t pathIndex) const;

    std::vector<std::vector<Token>> alternatives_;
    std::string prefix_;
    bool anchored_ = false;
    bool valid_ = false;
};

struct GlobHit {
    std::string path;        // workspace-relative, '/' separators
    long long modified = 0;  // file write stamp, for modification-time ordering
};

// Collects regular files under `base` whose workspace-relative path (taken
// relative to `root`) matches `pattern`. `base` must already be fenced by the
// caller: it is `root` joined with the pattern's literal prefix, and a prefix
// that escapes the workspace has to be rejected before this runs. The walk is
// newest-first and stops at `limit`, setting `truncated` when it did.
std::vector<GlobHit> globCollect(const std::filesystem::path &root,
                                 const std::filesystem::path &base, const GlobPattern &pattern,
                                 size_t limit, bool &truncated);

}  // namespace nc
