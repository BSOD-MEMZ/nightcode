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
    long long timestamp = 0;          // author date in Unix seconds (%at)
    long long committedTimestamp = 0; // commit date in Unix seconds (%ct)
    std::string subject;
    std::string body;      // the message after the subject (%b), may be empty
    std::vector<std::string> refs;  // branch/tag names pointing at this commit
    int lane = 0;                    // assigned by assignLanes()
};

// The counts git's `--shortstat` reports, used by the Source Control Graph's
// history-item hover (the git extension's shortStats).
struct GitCommitStats {
    int files = 0;
    int insertions = 0;
    int deletions = 0;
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

// Colour slot of a swimlane node. 0..4 are VS Code's scmGraph.foreground1..5,
// cycling in that order; the negative values are the reference colours the Git
// extension hands to the history provider for HEAD, its upstream and its base.
enum GitLaneColor {
    kLaneColorCurrent = -1,  // scmGraph.historyItemRefColor (charts.blue)
    kLaneColorRemote = -2,   // scmGraph.historyItemRemoteRefColor (charts.purple)
    kLaneColorBase = -3,     // scmGraph.historyItemBaseRefColor (#EA5C00)
};
constexpr int kLaneColorNone = -100;

// One lane of a history row. `id` is the commit hash the lane currently points
// at (the child that owns the line), exactly like VS Code's
// ISCMHistoryItemGraphNode.
struct GitGraphLane {
    std::string id;
    int color = 0;
};

// The swimlanes `scmHistory.ts` computes for one history item: the lanes above
// the row (from the previous output), the lanes below it, and where the commit
// dot sits. `input`/`output` sizes drive the SVG width, which is why the label
// starts at a different x on a merge row.
struct GitGraphRow {
    std::vector<GitGraphLane> input;
    std::vector<GitGraphLane> output;
    int circle = 0;        // lane index of the commit dot
    int color = 0;         // colour slot of the dot
    bool current = false;  // HEAD: bold subject and the ringed dot
};

// Reads `git log --topo-order -n count --pretty=...` in `repo`. Returns an empty
// vector when git is missing or the directory is not a repository; `error` then
// carries the reason, which the view shows instead of an empty graph.
// The pretty format shared by gitLog() and the file-history log: record
// separator, then hash, short hash, parents, author, author ISO date, author
// Unix time, commit Unix time, subject, body, refs. Neither the separators nor
// the field order may change without updating parseGitLog().
inline constexpr wchar_t kGitLogPrettyFormat[] =
    L"%x1e%H%x1f%h%x1f%P%x1f%an%x1f%aI%x1f%at%x1f%ct%x1f%s%x1f%b%x1f%D";

// Decodes the output of `git log --pretty=format:<kGitLogPrettyFormat>`.
std::vector<GitCommit> parseGitLog(const std::string &text);

std::vector<GitCommit> gitLog(const std::wstring &repo, int count, std::wstring *error,
                              int skip = 0, const std::vector<std::wstring> &revs = {});

// `git show --numstat` for one commit, summed into the file/insertion/deletion
// counts the history-item hover shows. Reads only numbers, so it is independent
// of git's translated output; a merge commit or a missing object yields zeros.
GitCommitStats gitCommitStats(const std::wstring &repo, const std::string &hash);

// Reads `git status --porcelain -b` in `repo`.
std::vector<GitStatus> gitStatus(const std::wstring &repo, std::wstring *error);

// Files and directories matched by `.gitignore` (and the exclude settings), from
// `git ls-files --others --ignored --exclude-standard -z --directory`. Paths are
// relative to `repo` with backslashes; ignored directories carry a trailing
// backslash. Untracked files that are not ignored are not included.
std::vector<std::wstring> gitIgnoredPaths(const std::wstring &repo);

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

// Builds VS Code's Source Control Graph swimlanes for `commits` (topo order,
// newest first). This is a port of toISCMHistoryItemViewModelArray() from
// src/vs/workbench/contrib/scm/browser/scmHistory.ts: each row's output lanes
// become the next row's input lanes, the commit's own lane is replaced by its
// first parent, and extra parents append new lanes with the next colour.
std::vector<GitGraphRow> buildGraphRows(const std::vector<GitCommit> &commits);

// True when `dir` (or any ancestor) is inside a git work tree.
bool isGitRepository(const std::wstring &dir);

// The repository root for `dir`, or empty when there is none.
std::wstring gitRepositoryRoot(const std::wstring &dir);

// One entry of the Source Control Graph's history item reference picker
// (historyProvider.ts provideHistoryItemRefs / toSourceControlHistoryItemRef).
struct GitRef {
    std::wstring id;        // refs/heads/main, refs/remotes/origin/main, refs/tags/v1
    std::wstring name;      // main, origin/main, v1
    std::wstring revision;  // object hash the ref points at
    int kind = 0;           // 0 local branch, 1 remote branch, 2 tag
    bool current = false;   // HEAD points at this branch
};

// Lists local branches, remote branches and tags in that order (the grouping
// provideHistoryItemRefs returns), alphabetical within each group.
std::vector<GitRef> gitListRefs(const std::wstring &repo, std::wstring *error = nullptr);

// model.ts scanWorkspaceFolders / traverseWorkspaceFolder: breadth-first walk of
// `root` down to `maxDepth` (default 1, -1 unlimited), skipping `.git` and the
// ignored folder names (git.repositoryScanIgnoredFolders defaults to
// ["node_modules"]). Every folder that is a repository root (has a `.git`
// directory or file) is returned, the workspace folder itself first.
std::vector<std::wstring> gitScanRepositories(
    const std::wstring &root, int maxDepth = 1,
    const std::vector<std::wstring> &ignoredFolders = std::vector<std::wstring>{L"node_modules"});

}  // namespace nc
