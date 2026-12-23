// Source Control operations against a real temporary repository.
//
// deps: gitgraph.cpp
//
// Git is a build/test-time dependency of NightCode anyway (the Source Control view
// is a git front end), so this exercises the real thing: init, status, stage,
// unstage, commit, discard, branch. When git is missing the test reports that and
// passes, because the missing binary is not a code defect.
#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

#include <windows.h>
#include <shlwapi.h>

#include "gitgraph.hpp"
#include "scm.hpp"

namespace {

int failures = 0;

void check(bool condition, const char *what) {
    if (!condition) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

std::wstring widen(const std::string &text) {
    if (text.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, text.c_str(),
                                           static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(),
                        needed);
    return out;
}

std::string narrow(const std::wstring &text) {
    if (text.empty()) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, text.c_str(),
                                           static_cast<int>(text.size()), nullptr, 0, nullptr,
                                           nullptr);
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(),
                        needed, nullptr, nullptr);
    return out;
}

bool writeFile(const std::wstring &path, const std::string &text) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const BOOL ok = text.empty() || WriteFile(file, text.data(),
                                             static_cast<DWORD>(text.size()), &written, nullptr);
    CloseHandle(file);
    return ok == TRUE;
}

std::string readFile(const std::wstring &path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    LARGE_INTEGER size{};
    GetFileSizeEx(file, &size);
    std::string text(static_cast<size_t>(size.QuadPart), '\0');
    DWORD read = 0;
    ReadFile(file, text.data(), static_cast<DWORD>(text.size()), &read, nullptr);
    CloseHandle(file);
    text.resize(read);
    return text;
}

const nc::ScmChange *findChange(const std::vector<nc::ScmChange> &changes, const std::wstring &name) {
    for (const nc::ScmChange &change : changes) {
        if (change.path == name) return &change;
    }
    return nullptr;
}

}  // namespace

int main() {
    if (nc::gitExecutable().empty()) {
        std::printf("git.exe not found; skipping the source control test\n");
        return 0;
    }

    wchar_t tempRoot[MAX_PATH]{};
    GetTempPathW(MAX_PATH, tempRoot);
    wchar_t repoPath[MAX_PATH]{};
    swprintf_s(repoPath, L"%snc-scm-test-%lu", tempRoot, GetCurrentProcessId());
    // Never reuse or remove a pre-existing folder left by another process.
    if (!CreateDirectoryW(repoPath, nullptr)) return 1;
    const std::wstring root = repoPath;
    const std::wstring repo = root + L"\\sample & 100%.git";
    if (!CreateDirectoryW(repo.c_str(), nullptr)) return 1;

    auto git = [&repo](std::vector<std::wstring> args, unsigned long timeout = 30000) {
        return nc::gitRun(repo, std::move(args), timeout);
    };

    check(git({L"init", L"--initial-branch=main"}).ok, "git init");
    // A throwaway identity, so the commit does not depend on the machine's config.
    git({L"config", L"user.email", L"nightcode@example.invalid"});
    git({L"config", L"user.name", L"NightCode Test"});
    git({L"config", L"commit.gpgsign", L"false"});

    // A path with a space exercises the argument quoting.
    const std::wstring tracked = repo + L"\\a file.txt";
    check(writeFile(tracked, "one\n"), "write tracked file");
    check(writeFile(repo + L"\\fresh.txt", "new\n"), "write untracked file");

    std::vector<nc::ScmChange> changes = nc::scmChanges(repo);
    check(changes.size() == 2, "two changes after creating two files");
    const nc::ScmChange *untracked = findChange(changes, L"fresh.txt");
    check(untracked != nullptr && untracked->untracked(), "the new file is untracked");
    check(untracked != nullptr && nc::scmDecoration(*untracked) == L'U',
          "untracked decoration is U");

    // Stage just the spaced path.
    check(nc::gitStage(repo, {L"a file.txt"}).ok, "stage one path with a space");
    changes = nc::scmChanges(repo);
    const nc::ScmChange *staged = findChange(changes, L"a file.txt");
    check(staged != nullptr && staged->staged() && staged->index == L'A',
          "the staged file reports index A");
    check(findChange(changes, L"fresh.txt")->untracked(), "the other file stays untracked");

    check(nc::gitCommit(repo, L"first commit\n\nwith a body").ok, "commit the staged file");
    changes = nc::scmChanges(repo);
    check(findChange(changes, L"a file.txt") == nullptr, "committed file leaves the list");

    // The graph log and the history hover's data come from the same commit.
    {
        std::wstring logError;
        const std::vector<nc::GitCommit> log = nc::gitLog(repo, 10, &logError);
        check(log.size() == 1, "gitLog returns the new commit");
        if (!log.empty()) {
            check(log[0].subject == "first commit", "gitLog keeps the subject");
            check(log[0].body == "with a body", "gitLog keeps the message body");
            check(log[0].timestamp > 0, "gitLog carries the author timestamp");
            check(log[0].committedTimestamp > 0, "gitLog carries the commit timestamp");
            const nc::GitCommitStats stats = nc::gitCommitStats(repo, log[0].hash);
            check(stats.files == 1 && stats.insertions == 1 && stats.deletions == 0,
                  "gitCommitStats sums the numstat");
            const nc::GitCommitChanges rootChanges = nc::gitCommitChanges(repo, log[0].hash);
            check(rootChanges.parent.empty(), "the root commit has no parent");
            check(rootChanges.files.size() == 1 && rootChanges.files[0].status == L'A' &&
                      rootChanges.files[0].path == L"a file.txt",
                  "gitCommitChanges lists the root commit's added file");
            const std::vector<nc::GitFileHistoryEntry> history =
                nc::gitFileHistory(repo, L"a file.txt", 10);
            check(history.size() == 1 && history[0].path == L"a file.txt" &&
                      history[0].commit.hash == log[0].hash,
                  "gitFileHistory returns the file's commit and path");
        }
    }

    // Modify the tracked file: one staged-only and one worktree-only state.
    check(writeFile(tracked, "one\ntwo\n"), "modify tracked file");
    changes = nc::scmChanges(repo);
    const nc::ScmChange *modified = findChange(changes, L"a file.txt");
    check(modified != nullptr && !modified->staged() && modified->worktree == L'M',
          "the modified file is unstaged with worktree M");
    check(modified != nullptr && modified->added == 1, "numstat counts the added line");

    // Stage then unstage.
    check(nc::gitStage(repo, {L"a file.txt"}).ok, "stage the modification");
    changes = nc::scmChanges(repo);
    check(findChange(changes, L"a file.txt")->staged(), "the modification is staged");
    check(nc::gitUnstage(repo, {L"a file.txt"}).ok, "unstage the modification");
    changes = nc::scmChanges(repo);
    const nc::ScmChange *unstagedAgain = findChange(changes, L"a file.txt");
    check(unstagedAgain != nullptr && !unstagedAgain->staged(), "unstage moved it back");

    // Discard the worktree change: the file must return to the committed content.
    // The checkout may re-apply the user's `core.autocrlf`, so compare with CRLF
    // folded to LF rather than byte-for-byte.
    check(nc::gitDiscard(repo, {L"a file.txt"}).ok, "discard the worktree change");
    std::string restored = readFile(tracked);
    std::string folded;
    for (char c : restored) {
        if (c != '\r') folded.push_back(c);
    }
    check(folded == "one\n", "discard restored the committed content");

    // Commit everything (git add -A picks up the untracked file).
    check(nc::gitStage(repo, {}).ok, "stage everything");
    check(nc::gitCommit(repo, L"second commit").ok, "commit everything");
    check(nc::scmChanges(repo).empty(), "a clean tree reports no changes");

    {
        std::wstring logError;
        const std::vector<nc::GitCommit> log = nc::gitLog(repo, 10, &logError);
        check(log.size() == 2, "two commits in the graph log");
        if (log.size() == 2) {
            const nc::GitCommitChanges second = nc::gitCommitChanges(repo, log[0].hash);
            check(!second.parent.empty() && second.parent == log[1].hash,
                  "the second commit's parent is the first commit");
            check(second.files.size() == 1 && second.files[0].status == L'A' &&
                      second.files[0].path == L"fresh.txt",
                  "gitCommitChanges lists the second commit's added file");
        }
    }

    // Show a committed file at a revision (the diff editor's left side).
    std::string shown;
    check(nc::gitShowFile(repo, L"HEAD", L"a file.txt", &shown) && shown == "one\n",
          "git show HEAD:path returns the committed text");
    check(!nc::gitShowFile(repo, L"HEAD", L"missing.txt", &shown),
          "git show reports a missing path");

    // Branches.
    check(git({L"branch", L"feature/x"}).ok, "create a branch");
    const std::vector<nc::GitBranch> branches = nc::gitBranches(repo);
    check(branches.size() == 2, "two local branches");
    bool sawCurrent = false;
    bool sawFeature = false;
    for (const nc::GitBranch &branch : branches) {
        if (branch.name == L"main" && branch.current) sawCurrent = true;
        if (branch.name == L"feature/x") sawFeature = true;
    }
    check(sawCurrent, "the current branch is marked");
    check(sawFeature, "the new branch is listed");
    check(nc::gitCurrentBranch(repo) == L"main", "current branch name");
    check(nc::gitCheckout(repo, L"feature/x").ok, "switch branch");
    check(nc::gitCurrentBranch(repo) == L"feature/x", "the switch took effect");

    // Following a rename gives the path the file had at each commit, so the
    // Timeline can diff two different names across the rename.
    check(git({L"mv", L"a file.txt", L"renamed.txt"}).ok, "rename the tracked file");
    check(nc::gitCommit(repo, L"rename file").ok, "commit the rename");
    {
        const std::vector<nc::GitFileHistoryEntry> history =
            nc::gitFileHistory(repo, L"renamed.txt", 10);
        check(history.size() >= 2 && history[0].path == L"renamed.txt" &&
                  history[1].path == L"a file.txt",
              "gitFileHistory follows a rename and reports each path");
    }

    {
        std::wstring error;
        const std::wstring file = repo + L"\\renamed.txt";
        const std::wstring extra = repo + L"\\local.txt";
        check(nc::gitStashes(repo, &error).empty() && error.empty(), "new repository has no stashes");
        check(writeFile(file, "edit one\n") && writeFile(extra, "untracked\n"), "prepare stash");
        const std::wstring message = L"保留: a & b \"100%\"";
        check(nc::gitStashPush(repo, message, true).ok && !std::filesystem::exists(extra) &&
                  readFile(file).starts_with("one"), "stash tracked and untracked changes");
        const auto initial = nc::gitStashes(repo, &error);
        check(initial.size() == 1 && initial[0].index == 0 && initial[0].parents.size() == 3 &&
                  initial[0].branchName == L"feature/x" && initial[0].description == message,
              "parse branch, parents and literal UTF-8 stash message");
        check(writeFile(file, "edit two\n") && nc::gitStashPush(repo).ok, "stash without a message");
        const auto entries = nc::gitStashes(repo);
        check(entries.size() == 2 && entries[0].description.starts_with(L"WIP (") &&
                  entries[1].index == 1 && entries[1].description == message, "parse multiple NUL-separated stashes");
        if (!initial.empty() && entries.size() == 2) {
            check(!nc::gitStashDrop(repo, initial[0]).ok && nc::gitStashes(repo).size() == 2,
                  "stale selection never drops the new top stash");
            check(nc::gitStashApply(repo, entries[0]).ok && readFile(file).starts_with("edit two") &&
                      nc::gitStashes(repo).size() == 2, "apply retains the stash");
            check(!nc::gitStashPop(repo, entries[1]).ok && nc::gitStashes(repo).size() == 2 &&
                      readFile(file).starts_with("edit two"),
                  "pop refuses to overwrite a dirty file and keeps the stash");
            // Git can still restore untracked files on a failed pop. Remove only
            // the fixture we created before retrying the exact same selector.
            if (std::filesystem::exists(extra)) {
                check(readFile(extra).starts_with("untracked") && DeleteFileW(extra.c_str()),
                      "clear partially restored untracked fixture");
            }
            check(nc::gitDiscard(repo, {L"renamed.txt"}).ok, "discard applied changes");
            check(nc::gitStashPop(repo, entries[1]).ok && readFile(file).starts_with("edit one") &&
                      readFile(extra).starts_with("untracked"), "pop by index restores both files");
            check(nc::gitStashDrop(repo, entries[0]).ok && nc::gitStashes(repo).empty(),
                  "drop removes the selected stash");
            check(nc::gitStage(repo, {L"renamed.txt"}).ok && nc::gitStashPush(repo, L"staged", false, true).ok &&
                      readFile(file).starts_with("one") && std::filesystem::exists(extra),
                  "stash staged changes alone leaves the untracked file");
        }
        check(!nc::gitStashDrop(repo, {}).ok && !nc::gitStashPush(repo, {}, true, true).ok,
              "refuse empty selections and incompatible stash modes");
    }

    {
        std::wstring error;
        const auto rootBlame = nc::gitBlame(repo, L"a file.txt", &error, L"main");
        check(error.empty() && rootBlame.size() == 1 && rootBlame[0].subject == L"first commit" &&
                  rootBlame[0].authorName == L"NightCode Test" &&
                  rootBlame[0].authorEmail == L"nightcode@example.invalid" && rootBlame[0].timestamp > 0,
              "blame follows a root commit in a named revision");
        const std::wstring name = L"-line & attribution.txt";
        const std::wstring file = repo + L"\\" + name;
        check(writeFile(file, "a\nb\nc\nd\ne\n") && nc::gitStage(repo, {name}).ok &&
                  nc::gitCommit(repo, L"首个版本").ok, "commit baseline blame fixture");
        check(writeFile(file, "a\nb\nchanged\nd\ne\n") && nc::gitStage(repo, {name}).ok &&
                  nc::gitCommit(repo, L"修改中间行").ok, "commit one changed line");
        check(writeFile(file, "a\nb\nchanged\nd\ne\nunsaved on disk\n"), "prepare uncommitted line");
        const auto blame = nc::gitBlame(repo, name, &error);
        const auto *first = nc::gitBlameAt(blame, 1);
        const auto *middle = nc::gitBlameAt(blame, 3);
        const auto *last = nc::gitBlameAt(blame, 6);
        check(error.empty() && blame.size() == 3 && first && first->ranges.size() == 2 &&
                  first->subject == L"首个版本" && !first->uncommitted() &&
                  nc::gitBlameAt(blame, 2) == first && nc::gitBlameAt(blame, 4) == first &&
                  nc::gitBlameAt(blame, 5) == first, "disjoint inclusive ranges share metadata");
        check(middle && middle->subject == L"修改中间行" && last && last->uncommitted(),
              "attribute changed and not-yet-committed lines");
        check(!nc::gitBlameAt(blame, 0) && !nc::gitBlameAt(blame, 7), "out-of-bounds lines have no author");
        check(nc::gitBlame(repo, L"missing", &error).empty() && !error.empty(), "blame reports Git failure");
        check(nc::gitBlame(repo, name, &error, L"--help").empty() && !error.empty(),
              "refuse options as blame revisions");
    }

    // A failing command must report git's own words, not just an exit code.
    const nc::GitResult nothing = nc::gitCommit(repo, L"  ");
    check(!nothing.ok, "an empty message is refused before git runs");
    const nc::GitResult badRef = git({L"rev-parse", L"does-not-exist"});
    check(!badRef.ok, "a bad revision fails");
    check(badRef.output.find("does-not-exist") != std::string::npos ||
              !badRef.output.empty(),
          "git's stderr reaches the caller");

    {
        // Only local paths: no transport, signing or Git credential interaction.
        const std::wstring parent = root + L"\\clone target";
        const std::wstring first = parent + L"\\sample & 100%";
        std::wstring cloned;
        check(nc::gitClone(repo, parent, &cloned).ok && cloned == first,
              "clone derives an unquoted name without the .git suffix");
        check(readFile(first + L"\\renamed.txt").starts_with("one"), "clone checks out the worktree");
        check(nc::gitClone(repo + L"\\", parent, &cloned, false, L"main").ok &&
                  cloned == first + L"-1" && nc::gitCurrentBranch(cloned) == L"main",
              "clone skips an existing destination and honors the requested branch");
        check(!nc::gitClone(L"--bare", parent, &cloned).ok && cloned.empty(),
              "clone refuses an option instead of a repository");
        check(!nc::gitClone(root + L"\\missing", parent, &cloned).ok && cloned.empty() &&
                  !std::filesystem::exists(parent + L"\\missing"), "failed local clone has no result");
        std::wstring error = L"old";
        check(nc::gitRemotes(first, &error) == std::vector<std::wstring>{L"origin"} && error.empty(),
              "clone creates the origin remote");
        check(nc::gitAddRemote(repo, L"backup", first).ok, "add remote with spaces and metacharacters");
        check(nc::gitRemotes(repo) == std::vector<std::wstring>{L"backup"}, "list names, not URLs");
        check(!nc::gitAddRemote(repo, L"--mirror", first).ok &&
                  !nc::gitSetRemoteUrl(repo, L"backup", L"https://user:secret@example.invalid/repo").ok,
              "refuse options and embedded credentials before calling Git");
        check(nc::gitRenameRemote(repo, L"backup", L"mirror").ok &&
                  nc::gitRemotes(repo) == std::vector<std::wstring>{L"mirror"}, "rename remote");
        check(nc::gitSetRemoteUrl(repo, L"mirror", parent).ok &&
                  git({L"config", L"--get", L"remote.mirror.url"}).output.starts_with(narrow(parent)),
              "set remote URL without contacting it");
        check(nc::gitRemoveRemote(repo, L"mirror").ok && nc::gitRemotes(repo).empty(), "remove remote");
    }

    // All worktrees are children of the fresh, private test root.
    // Git stores read-only loose objects. MinGW's remove_all won't unlink them.
    std::error_code ec;
    for (const auto &entry : std::filesystem::recursive_directory_iterator(root)) {
        if (entry.is_regular_file() && (GetFileAttributesW(entry.path().c_str()) & FILE_ATTRIBUTE_READONLY))
            SetFileAttributesW(entry.path().c_str(), FILE_ATTRIBUTE_NORMAL);
    }
    std::filesystem::remove_all(root, ec);
    check(!ec, "clean up temporary repositories");

    if (failures == 0) {
        std::printf("all scm tests passed\n");
        return 0;
    }
    std::printf("%d scm test(s) failed\n", failures);
    return 1;
}
