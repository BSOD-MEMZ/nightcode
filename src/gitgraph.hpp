// NightCode - git repository model.
//
// The Source Control view needs three things: the list of changed files, the
// commit graph (parents, lanes, heads), and the diff of one file. All of them come
// from shelling out to `git`, because a bundling libgit2 would add ~2 MB to the
// binary for what is a handful of porcelain commands. This module has no Win32
// dependency beyond reading a process's output, so the graph model is unit tested
// (tests/gitgraph_test.cpp) without a repository.
//
// The lane assignment is VS Code's GitLens/SCM graph rule: each commit takes the
// first free lane, and a commit whose lane is reused by a child hands its colour
// down so a branch line keeps one colour for its whole run.
#pragma once

#include <string>
#include <vector>

namespace nc {

// One row of `git log --topo-order`. Parents are full hashes, so lane following
// never confuses two commits that share a short-hash prefix.
struct GitCommit {
    std::string hash;
    std::string shortHash;
    std::vector<std::string> parents;
    std::string author;
    std::string date;      // ISO 8601, as git prints with %aI
    std::string subject;
    std::vector<std::string> refs;  // branch/tag names pointing at this commit
    int lane = 0;                    // assigned by assignLanes()
};

// One changed file from `git status --porcelain`. `staged` mirrors VS Code's
// split index view: a file can be staged, unstaged or both.
struct GitStatus {
    std::wstring path;
    wchar_t index = ' ';     // staged column: M/A/D/R/U/...
    wchar_t worktree = ' ';  // unstaged column
    bool staged() const { return index != ' ' && index != '?'; }
    bool unstaged() const { return worktree != ' '; }
    bool untracked() const { return index == '?' && worktree == '?'; }
};

// Lane colours are assigned in order; VS Code's graph cycles five colours.
constexpr int kGitLaneCount = 5;

// Reads `git log --topo-order -n count --pretty=...` in `repo`. Returns an empty
// vector when git is missing or the directory is not a repository; `error` then
// carries the reason, which the view shows instead of an empty graph.
std::vector<GitCommit> gitLog(const std::wstring &repo, int count, std::wstring *error);

// Reads `git status --porcelain -b` in `repo`.
std::vector<GitStatus> gitStatus(const std::wstring &repo, std::wstring *error);

// Reads `git diff --numstat` (unstaged) plus `--cached` (staged) in `repo`.
struct GitDiffStat {
    std::wstring path;
    int added = 0;
    int removed = 0;
};
std::vector<GitDiffStat> gitDiffStat(const std::wstring &repo, bool staged, std::wstring *error);

// Unified diff of one file, for the diff editor.
std::string gitDiffFile(const std::wstring &repo, const std::wstring &path, bool staged);

// Assigns graph lanes. Commits must be in topo order (children before parents, as
// `git log --topo-order` prints them). Each commit gets the lowest lane that none
// of its already-placed descendants reserved; free lanes are handed down from a
// parent to its first child so a branch keeps one colour.
void assignLanes(std::vector<GitCommit> &commits);

// True when `dir` (or any ancestor) is inside a git work tree.
bool isGitRepository(const std::wstring &dir);

// The repository root for `dir`, or empty when there is none.
std::wstring gitRepositoryRoot(const std::wstring &dir);

}  // namespace nc
