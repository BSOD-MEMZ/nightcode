// NightCode - Source Control operations.
//
// `src/gitgraph.*` reads the repository (log, status, diff). This module changes it:
// staging, committing, discarding, pushing, pulling and branch switching. All of it
// shells out to `git.exe`, like the read side, so the binary stays ~2 MB lighter
// than bundling libgit2 and the user's own git config (credential helpers, hooks,
// autocrlf, .gitignore) applies unchanged.
//
// Credentials are deliberately **not** handled here. `git push`/`git pull` run with
// the user's configured credential helper, which on Windows is Git Credential
// Manager: it opens the browser for a GitHub sign-in and stores the token in
// Windows Credential Manager. NightCode never sees, stores or forwards a token.
#pragma once

#include <string>
#include <vector>

#include "gitgraph.hpp"

namespace nc {

// Result of one git invocation. Git writes failures to stderr, so both streams are
// captured into `output` and the caller shows it verbatim ("nothing to commit",
// "Author identity unknown", "Authentication failed", ...).
struct GitResult {
    bool ok = false;
    int exitCode = 0;
    std::string output;   // stdout followed by stderr
    std::wstring error;   // short message when git could not run at all
    bool timedOut = false;

    // True when git ran and returned success.
    bool ran() const { return error.empty() && !timedOut; }
};

// Absolute path to git.exe, resolved once from PATH. Empty when git is missing.
std::wstring gitExecutable();

// Runs git with `args` in `repo`. Arguments are already split words; each one is
// quoted by this function when it contains a space or quote. `timeoutMs` caps the
// wait (push over a slow link needs more than a status call).
GitResult gitRun(const std::wstring &repo, const std::vector<std::wstring> &args,
                 unsigned long timeoutMs = 20000);

// ---- staging --------------------------------------------------------------

// `git add -- <paths>`; an empty list stages everything (`git add -A`).
GitResult gitStage(const std::wstring &repo, const std::vector<std::wstring> &paths);
// `git restore --staged -- <paths>` (falls back to `reset` on old git).
GitResult gitUnstage(const std::wstring &repo, const std::vector<std::wstring> &paths);
// Throws the working-tree changes away: `git restore --worktree --` for tracked
// files, `git clean -f --` for untracked ones.
GitResult gitDiscard(const std::wstring &repo, const std::vector<std::wstring> &paths);

// ---- committing -----------------------------------------------------------

struct GitCommitOptions {
    bool amend = false;
    bool signOff = false;
};
// `git commit -m <message>`; the message is passed as a single argument, so no
// quoting of its newlines is needed.
GitResult gitCommit(const std::wstring &repo, const std::wstring &message,
                    const GitCommitOptions &options = {});

// ---- remote ---------------------------------------------------------------

// VS Code's Clone chooses a new child of the selected parent, never an existing
// directory. Returns its absolute path on success. Git handles authentication.
GitResult gitClone(const std::wstring &url, const std::wstring &parentFolder,
                   std::wstring *clonedPath, bool recursive = false, const std::wstring &ref = {});
// Only names cross the UI boundary: never expose remote URLs from user config.
std::vector<std::wstring> gitRemotes(const std::wstring &repo, std::wstring *error = nullptr);
GitResult gitAddRemote(const std::wstring &repo, const std::wstring &name, const std::wstring &url);
GitResult gitSetRemoteUrl(const std::wstring &repo, const std::wstring &name, const std::wstring &url);
GitResult gitRenameRemote(const std::wstring &repo, const std::wstring &name, const std::wstring &newName);
GitResult gitRemoveRemote(const std::wstring &repo, const std::wstring &name);

// `git push`; `setUpstream` adds `--set-upstream <remote> <branch>` for a branch
// that has no upstream yet (VS Code's "Publish Branch", commands.ts publish).
GitResult gitPush(const std::wstring &repo, bool setUpstream);
// `git push [--set-upstream] <remote> <branch>` (commands.ts pushTo; the graph's
// publish with the picked remote and the `origin` shortcut use this form).
GitResult gitPushTo(const std::wstring &repo, const std::wstring &remote,
                    const std::wstring &branch, bool setUpstream);
GitResult gitPull(const std::wstring &repo);
// `git pull <remote> <branch>` (commands.ts git.pullRef -> repository.pullFrom).
GitResult gitPullFrom(const std::wstring &repo, const std::wstring &remote,
                      const std::wstring &branch);
// `git fetch --all --prune`
GitResult gitFetch(const std::wstring &repo);

// ---- stash ---------------------------------------------------------------

struct GitStash {
    int index = -1;
    std::string hash;
    std::vector<std::string> parents; // base, index, optional untracked snapshot
    std::wstring branchName;
    std::wstring description;
};
// Keep the complete entry in the picker, not just the index. A concurrent push
// can renumber every stash between listing them and accepting the selection.
std::vector<GitStash> gitStashes(const std::wstring &repo, std::wstring *error = nullptr);
GitResult gitStashPush(const std::wstring &repo, const std::wstring &message = {},
                       bool includeUntracked = false, bool staged = false);
GitResult gitStashApply(const std::wstring &repo, const GitStash &stash);
GitResult gitStashPop(const std::wstring &repo, const GitStash &stash);
GitResult gitStashDrop(const std::wstring &repo, const GitStash &stash);

// ---- branches -------------------------------------------------------------

struct GitBranch {
    std::wstring name;
    bool current = false;
    bool remote = false;
};

// `git branch --format=...` for local branches plus `git branch -r` for remotes.
std::vector<GitBranch> gitBranches(const std::wstring &repo, std::wstring *error = nullptr);
std::wstring gitCurrentBranch(const std::wstring &repo);
// `git switch <name>` (falls back to `git checkout <name>`).
GitResult gitCheckout(const std::wstring &repo, const std::wstring &branch);

// ---- blame ---------------------------------------------------------------

struct GitBlameRange {
    int startLine = 0, endLine = 0; // 1-based inclusive final worktree lines
};
struct GitBlame {
    std::string hash;
    std::wstring authorName, authorEmail, subject;
    long long timestamp = 0; // author time, Unix seconds as in GitCommit
    std::vector<GitBlameRange> ranges;
    bool uncommitted() const { return !hash.empty() && hash.find_first_not_of('0') == std::string::npos; }
};
// Like Repository.blame2: one record per commit, including noncontiguous
// ranges. Empty ref uses the working tree on disk (not an unsaved editor).
std::vector<GitBlame> gitBlame(const std::wstring &repo, const std::wstring &relativePath,
                               std::wstring *error = nullptr, const std::wstring &ref = {});
const GitBlame *gitBlameAt(const std::vector<GitBlame> &blames, int line);

// ---- diff contents --------------------------------------------------------

// `git show <rev>:<path>` — the committed side of a diff. Returns false when the
// file is not in that revision (a newly staged file, for instance).
bool gitShowFile(const std::wstring &repo, const std::wstring &rev, const std::wstring &path,
                 std::string *out);

// One path in a commit's diff, from `git diff --name-status`. `oldPath` is set
// for renames and copies; `path` is the new/current name (`path` for a deletion
// is the deleted file).
struct GitCommitFileChange {
    std::wstring path;
    std::wstring oldPath;
    wchar_t status = L'M';
};

// The first parent and the changed files of one commit. `parent` is empty for
// a root commit. Mirrors the git extension's diffBetweenWithStats(parent, commit)
// used by the Source Control Graph and Timeline.
struct GitCommitChanges {
    std::string parent;
    std::vector<GitCommitFileChange> files;
};
GitCommitChanges gitCommitChanges(const std::wstring &repo, const std::string &commit);

// One commit in a single file's history, with the path the file had at that
// commit (following renames) so a diff against the older entry can open the
// right blobs. Newest first.
struct GitFileHistoryEntry {
    GitCommit commit;
    std::wstring path;
};
std::vector<GitFileHistoryEntry> gitFileHistory(const std::wstring &repo,
                                                const std::wstring &path, int count,
                                                std::wstring *error = nullptr);

// One changed file, as the Source Control view groups it.
struct ScmChange {
    std::wstring path;      // relative to the repository root
    wchar_t index = ' ';    // staged column of `git status --porcelain`
    wchar_t worktree = ' '; // unstaged column
    int added = 0;          // from --numstat, 0 when binary or unknown
    int removed = 0;
    bool binary = false;

    bool staged() const { return index != ' ' && index != '?'; }
    bool unstaged() const { return worktree != ' '; }
    bool untracked() const { return index == '?' && worktree == '?'; }
    bool conflict() const {
        // Unmerged combinations from git-status(1): DD AU UD UA DU AA UU.
        const std::wstring pair = {index, worktree};
        return pair == L"DD" || pair == L"AU" || pair == L"UD" || pair == L"UA" ||
               pair == L"DU" || pair == L"AA" || pair == L"UU";
    }
};

// Reads status plus numstat and returns every change, in git's order.
std::vector<ScmChange> scmChanges(const std::wstring &repo, std::wstring *error = nullptr);

// The single-character status letter VS Code shows in the file row ("M", "A", "D",
// "R", "U"?), preferring the staged column when both are set.
wchar_t scmDecoration(const ScmChange &change);

}  // namespace nc
