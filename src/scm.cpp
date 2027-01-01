// NightCode - Source Control operations (see scm.hpp).
#include "scm.hpp"

#include <windows.h>

#include <algorithm>
#include <charconv>
#include <cstdlib>
#include <filesystem>
#include <limits>
#include <sstream>
#include <thread>
#include <unordered_map>

#include "gitgraph.hpp"
#include "i18n.hpp"

namespace nc {
namespace {

std::wstring toUtf8Narrow(const std::string &text) {
    const int needed = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                                           nullptr, 0);
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(),
                        needed);
    return out;
}

// Quotes one argument the way CommandLineToArgvW splits them, which is what git's
// own main() does: wrap in double quotes when the argument is empty or contains
// white space/a quote, and backslash-escape the run of backslashes before a quote.
std::wstring quoteArgument(const std::wstring &argument) {
    const bool needsQuotes =
        argument.empty() ||
        argument.find_first_of(L" \t\n\v\"") != std::wstring::npos;
    if (!needsQuotes) return argument;
    std::wstring out;
    out.push_back(L'"');
    for (size_t i = 0; i < argument.size(); ++i) {
        size_t backslashes = 0;
        while (i < argument.size() && argument[i] == L'\\') {
            ++backslashes;
            ++i;
        }
        if (i == argument.size()) {
            out.append(backslashes * 2, L'\\');
            break;
        }
        if (argument[i] == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out.push_back(L'"');
        } else {
            out.append(backslashes, L'\\');
            out.push_back(argument[i]);
        }
    }
    out.push_back(L'"');
    return out;
}

std::wstring buildCommandLine(const std::wstring &gitExe,
                              const std::vector<std::wstring> &args) {
    std::wstring line = quoteArgument(gitExe);
    for (const std::wstring &argument : args) {
        line.push_back(L' ');
        line += quoteArgument(argument);
    }
    return line;
}

}  // namespace

std::wstring gitExecutable() {
    static std::wstring resolved;
    static bool searched = false;
    if (searched) return resolved;
    searched = true;
    wchar_t buffer[MAX_PATH * 2]{};
    const DWORD length = SearchPathW(nullptr, L"git.exe", nullptr,
                                     static_cast<DWORD>(std::size(buffer)), buffer, nullptr);
    if (length > 0 && length < std::size(buffer)) {
        resolved = buffer;
    } else {
        // Git for Windows' default install locations, used when PATH is minimal
        // (Explorer-launched processes inherit the machine PATH, but a stripped
        // environment in a test harness may not have git at all).
        const wchar_t *candidates[] = {
            L"%ProgramFiles%\\Git\\cmd\\git.exe",
            L"%ProgramFiles%\\Git\\bin\\git.exe",
            L"%ProgramFiles(x86)%\\Git\\cmd\\git.exe",
            L"%LOCALAPPDATA%\\Programs\\Git\\cmd\\git.exe",
        };
        for (const wchar_t *candidate : candidates) {
            wchar_t expanded[MAX_PATH * 2]{};
            if (ExpandEnvironmentStringsW(candidate, expanded,
                                          static_cast<DWORD>(std::size(expanded))) == 0) {
                continue;
            }
            if (GetFileAttributesW(expanded) != INVALID_FILE_ATTRIBUTES) {
                resolved = expanded;
                break;
            }
        }
    }
    return resolved;
}

GitResult gitRun(const std::wstring &repo, const std::vector<std::wstring> &args,
                 unsigned long timeoutMs) {
    GitResult result;
    const std::wstring gitExe = gitExecutable();
    if (gitExe.empty()) {
        result.error = T(Str::GitExeNotFound);
        return result;
    }

    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    SECURITY_ATTRIBUTES security{sizeof(security), nullptr, TRUE};
    if (!CreatePipe(&readPipe, &writePipe, &security, 256 * 1024)) {
        result.error = T(Str::GitCreatePipeFailed);
        return result;
    }
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    startup.hStdInput = nullptr;
    // stdout and stderr share one pipe so the output reads in the order git wrote
    // it ("Everything up-to-date" and "fatal: ..." both come out coherently).
    startup.hStdOutput = writePipe;
    startup.hStdError = writePipe;

    std::wstring commandLine = buildCommandLine(gitExe, args);
    std::vector<wchar_t> writable(commandLine.begin(), commandLine.end());
    writable.push_back(L'\0');

    PROCESS_INFORMATION process{};
    const BOOL created = CreateProcessW(nullptr, writable.data(), nullptr, nullptr, TRUE,
                                        CREATE_NO_WINDOW, nullptr,
                                        repo.empty() ? nullptr : repo.c_str(), &startup, &process);
    CloseHandle(writePipe);
    if (!created) {
        CloseHandle(readPipe);
        wchar_t message[256]{};
        swprintf_s(message, T(Str::GitStartFailed),
                   std::to_wstring(static_cast<unsigned long>(GetLastError())).c_str());
        result.error = message;
        return result;
    }

    // A reader thread keeps git from blocking on a full pipe while this thread
    // enforces the timeout (push can wait for a credential helper for minutes).
    std::string text;
    std::thread reader([&text, readPipe] {
        char buffer[16384];
        DWORD read = 0;
        for (;;) {
            if (!ReadFile(readPipe, buffer, sizeof(buffer), &read, nullptr) || read == 0) break;
            text.append(buffer, read);
            if (text.size() > 8 * 1024 * 1024) break;
        }
    });

    const DWORD wait = WaitForSingleObject(process.hProcess, timeoutMs);
    if (wait == WAIT_TIMEOUT) {
        TerminateProcess(process.hProcess, 1);
        result.timedOut = true;
    }
    WaitForSingleObject(process.hProcess, 5000);
    DWORD exitCode = 0;
    GetExitCodeProcess(process.hProcess, &exitCode);
    CloseHandle(process.hProcess);
    CloseHandle(process.hThread);
    reader.join();
    CloseHandle(readPipe);

    result.exitCode = static_cast<int>(exitCode);
    result.output = std::move(text);
    result.ok = !result.timedOut && exitCode == 0;
    if (result.timedOut) result.error = T(Str::GitTimedOut);
    return result;
}

namespace {

// Passes paths as a pathspec after `--`, so a file named "-x" cannot be read as an
// option and a directory name does not expand into its children by accident.
std::vector<std::wstring> gitPathArgs(const std::vector<std::wstring> &paths) {
    std::vector<std::wstring> args;
    args.push_back(L"--");
    for (const std::wstring &path : paths) {
        std::wstring normalized = path;
        // git accepts both separators on Windows, but forward slashes keep a path
        // from being read as a revspec escape in `git show REV:path`.
        std::replace(normalized.begin(), normalized.end(), L'\\', L'/');
        args.push_back(std::move(normalized));
    }
    return args;
}

GitResult runWithPaths(const std::wstring &repo, std::vector<std::wstring> prefix,
                       const std::vector<std::wstring> &paths,
                       unsigned long timeoutMs = 20000) {
    for (std::wstring &argument : gitPathArgs(paths)) {
        prefix.push_back(std::move(argument));
    }
    return gitRun(repo, prefix, timeoutMs);
}

}  // namespace

GitResult gitStage(const std::wstring &repo, const std::vector<std::wstring> &paths) {
    if (paths.empty()) return gitRun(repo, {L"add", L"-A"});
    return runWithPaths(repo, {L"add"}, paths);
}

GitResult gitUnstage(const std::wstring &repo, const std::vector<std::wstring> &paths) {
    // `git restore --staged` needs git 2.23; the fallback keeps older installs
    // working (and is what VS Code's git extension also does).
    GitResult result = paths.empty() ? gitRun(repo, {L"restore", L"--staged", L"."  /* all */}, 20000)
                                     : runWithPaths(repo, {L"restore", L"--staged"}, paths);
    if (result.ok) return result;
    if (paths.empty()) return gitRun(repo, {L"reset", L"HEAD"});
    return runWithPaths(repo, {L"reset", L"HEAD"}, paths);
}

GitResult gitDiscard(const std::wstring &repo, const std::vector<std::wstring> &paths) {
    if (paths.empty()) return gitRun(repo, {L"checkout", L"--", L"."});
    // Tracked files are restored; untracked ones are removed by `clean`. A path can
    // be either, and running both is harmless (each ignores what the other handles).
    GitResult restore = runWithPaths(repo, {L"restore", L"--worktree"}, paths);
    if (!restore.ok) restore = runWithPaths(repo, {L"checkout", L"--"}, paths);
    GitResult clean = runWithPaths(repo, {L"clean", L"-f"}, paths);
    return restore.ok ? clean : restore;
}

GitResult gitCommit(const std::wstring &repo, const std::wstring &message,
                    const GitCommitOptions &options) {
    if (message.empty()) {
        GitResult result;
        result.error = T(Str::GitEmptyCommitMessage);
        return result;
    }
    std::vector<std::wstring> args{L"commit", L"-m", message};
    if (options.amend) args.push_back(L"--amend");
    if (options.signOff) args.push_back(L"--signoff");
    // Committing runs hooks, which can be slow but should never hang forever.
    return gitRun(repo, args, 120000);
}

namespace {

// Local validation failures don't have Git stderr. Use the OS's localized reason.
GitResult localFailure(DWORD code = ERROR_INVALID_PARAMETER) {
    GitResult result;
    wchar_t message[512]{};
    FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr,
                   code, 0, message, static_cast<DWORD>(std::size(message)), nullptr);
    result.error = message;
    while (!result.error.empty() && (result.error.back() == L'\r' || result.error.back() == L'\n'))
        result.error.pop_back();
    if (result.error.empty()) result.error = std::to_wstring(code);
    return result;
}

bool validGitOperand(const std::wstring &value) {
    return !value.empty() && value.front() != L'-' && value.find_first_of(L"\r\n") == std::wstring::npos &&
           value.find(L'\0') == std::wstring::npos;
}

// Do not pass credential-bearing URLs on the command line or persist them in
// .git/config. SSH usernames (git@host:path and ssh://git@host/path) are fine.
bool validRemoteSource(const std::wstring &url) {
    if (!validGitOperand(url) || iswspace(url.front()) || iswspace(url.back())) return false;
    const size_t scheme = url.find(L"://");
    if (scheme == std::wstring::npos) return url.find(L"::") == std::wstring::npos;
    const std::wstring protocol = url.substr(0, scheme);
    const bool ssh = _wcsicmp(protocol.c_str(), L"ssh") == 0;
    if (!ssh && _wcsicmp(protocol.c_str(), L"http") && _wcsicmp(protocol.c_str(), L"https") &&
        _wcsicmp(protocol.c_str(), L"git") && _wcsicmp(protocol.c_str(), L"file")) return false;
    if (url.find_first_of(L"?#\\") != std::wstring::npos) return false;
    const size_t host = scheme + 3;
    const std::wstring authority = url.substr(host, url.find(L'/', host) - host);
    const size_t at = authority.rfind(L'@');
    return at == std::wstring::npos || (ssh && authority.substr(0, at).find_first_of(L":@%") == std::wstring::npos);
}

// git.ts:431-442. A remote-derived name must always remain a single safe
// component, even for malformed names, UNC paths and encoded separators.
std::wstring cloneFolderName(std::wstring url) {
    while (!url.empty() && (url.back() == L'/' || url.back() == L'\\')) url.pop_back();
    std::wstring name = url.substr(url.find_last_of(L"/\\:") + 1);
    if (name.ends_with(L".git")) name.resize(name.size() - 4);
    if (url.find(L"://") != std::wstring::npos) {
        for (size_t i = 0; (i = name.find(L"%20", i)) != std::wstring::npos; ++i)
            name.replace(i, 3, L" ");
    }
    if (name.empty() || name.back() == L'.' || name.back() == L' ' ||
        name.find_first_of(L"<>\"|?*") != std::wstring::npos) return L"repository";
    return name;
}

} // namespace

GitResult gitClone(const std::wstring &url, const std::wstring &parentFolder,
                   std::wstring *clonedPath, bool recursive, const std::wstring &ref) {
    if (clonedPath) clonedPath->clear();
    if (!validRemoteSource(url) || parentFolder.empty() || (!ref.empty() && !validGitOperand(ref)))
        return localFailure();
    std::error_code ec;
    const auto parent = std::filesystem::absolute(parentFolder, ec);
    if (ec) return localFailure(ec.value());
    std::filesystem::create_directories(parent, ec);
    if (ec) return localFailure(ec.value());
    const std::wstring name = cloneFolderName(url);
    for (int i = 0; i < 20; ++i) {
        const auto path = parent / (i == 0 ? name : name + L"-" + std::to_wstring(i));
        // Reserve a new directory atomically, so a pre-existing empty folder is
        // never taken over. Git may leave partial files on failure; don't delete them.
        if (!CreateDirectoryW(path.c_str(), nullptr)) {
            const DWORD code = GetLastError();
            if (code == ERROR_ALREADY_EXISTS || code == ERROR_FILE_EXISTS) continue;
            return localFailure(code);
        }
        std::vector<std::wstring> args{L"clone", L"--progress"};
        if (recursive) args.push_back(L"--recursive");
        if (!ref.empty()) args.insert(args.end(), {L"--branch", ref});
        args.insert(args.end(), {L"--", url, path.wstring()});
        GitResult result = gitRun(parent.wstring(), args, 300000);
        if (result.ok && clonedPath) *clonedPath = path.wstring();
        if (!result.ok) RemoveDirectoryW(path.c_str()); // empty reservation only
        return result;
    }
    return localFailure(ERROR_ALREADY_EXISTS);
}

std::vector<std::wstring> gitRemotes(const std::wstring &repo, std::wstring *error) {
    if (error) error->clear();
    const GitResult result = gitRun(repo, {L"remote"});
    if (!result.ok) {
        if (error) *error = result.error.empty() ? toUtf8Narrow(result.output) : result.error;
        return {};
    }
    std::vector<std::wstring> names;
    std::istringstream lines(result.output);
    for (std::string name; std::getline(lines, name);) {
        if (!name.empty() && name.back() == '\r') name.pop_back();
        if (!name.empty() && name.find_first_of(" \t") == std::string::npos)
            names.push_back(toUtf8Narrow(name));
    }
    return names;
}

GitResult gitAddRemote(const std::wstring &repo, const std::wstring &name, const std::wstring &url) {
    if (!validGitOperand(name) || !validRemoteSource(url)) return localFailure();
    return gitRun(repo, {L"remote", L"add", L"--", name, url});
}

GitResult gitSetRemoteUrl(const std::wstring &repo, const std::wstring &name, const std::wstring &url) {
    if (!validGitOperand(name) || !validRemoteSource(url)) return localFailure();
    return gitRun(repo, {L"remote", L"set-url", L"--", name, url});
}

GitResult gitRenameRemote(const std::wstring &repo, const std::wstring &name, const std::wstring &newName) {
    if (!validGitOperand(name) || !validGitOperand(newName)) return localFailure();
    return gitRun(repo, {L"remote", L"rename", L"--", name, newName});
}

GitResult gitRemoveRemote(const std::wstring &repo, const std::wstring &name) {
    if (!validGitOperand(name)) return localFailure();
    return gitRun(repo, {L"remote", L"remove", L"--", name});
}

GitResult gitPush(const std::wstring &repo, bool setUpstream) {
    std::vector<std::wstring> args{L"push"};
    if (setUpstream) {
        // commands.ts publish -> pushTo(remotes[0].name, branchName, true):
        // `git push --set-upstream <remote> <branch>`.
        const std::wstring branch = gitCurrentBranch(repo);
        const std::vector<std::wstring> remotes = gitRemotes(repo);
        if (!branch.empty() && !remotes.empty()) {
            std::wstring remote = remotes.front();
            for (const auto &name : remotes) {
                if (name == L"origin") {
                    remote = name;
                    break;
                }
            }
            args.push_back(L"--set-upstream");
            args.push_back(remote);
            args.push_back(branch);
        } else {
            args.push_back(L"--set-upstream");
        }
    }
    // A push may wait for Git Credential Manager's browser sign-in, so this uses
    // the longest timeout of the module.
    return gitRun(repo, args, 300000);
}

GitResult gitPushTo(const std::wstring &repo, const std::wstring &remote,
                    const std::wstring &branch, bool setUpstream) {
    if (!validGitOperand(remote) || !validGitOperand(branch)) return localFailure();
    std::vector<std::wstring> args{L"push"};
    if (setUpstream) args.push_back(L"--set-upstream");
    args.push_back(remote);
    args.push_back(branch);
    return gitRun(repo, args, 300000);
}

GitResult gitPull(const std::wstring &repo) { return gitRun(repo, {L"pull"}, 300000); }

GitResult gitPullFrom(const std::wstring &repo, const std::wstring &remote,
                      const std::wstring &branch) {
    if (!validGitOperand(remote) || !validGitOperand(branch)) return localFailure();
    return gitRun(repo, {L"pull", remote, branch}, 300000);
}

GitResult gitFetch(const std::wstring &repo) {
    return gitRun(repo, {L"fetch", L"--all", L"--prune"}, 300000);
}

namespace {

bool isObjectId(const std::string &text) {
    return (text.size() == 40 || text.size() == 64) &&
           text.find_first_not_of("0123456789abcdef") == std::string::npos;
}

GitResult runStashAction(const std::wstring &repo, const std::wstring &action, const GitStash &stash) {
    if (stash.index < 0 || !isObjectId(stash.hash)) return localFailure();
    const std::wstring selector = L"stash@{" + std::to_wstring(stash.index) + L"}";
    const GitResult current = gitRun(repo, {L"rev-parse", L"--verify", selector});
    if (!current.ok) return current;
    if (current.output != stash.hash + "\n" && current.output != stash.hash + "\r\n")
        return localFailure(ERROR_REVISION_MISMATCH);
    // Let Git perform pop, so a conflicted apply retains the original stash.
    return gitRun(repo, {L"stash", action, selector}, 120000);
}

} // namespace

std::vector<GitStash> gitStashes(const std::wstring &repo, std::wstring *error) {
    // git.ts:373,1002-1026,2772-2774. NUL terminates each reflog entry; the
    // selector itself (not its ordinal in the filtered result) is authoritative.
    if (error) error->clear();
    const GitResult result = gitRun(repo, {L"stash", L"list", L"--format=%H%n%P%n%gd%n%gs", L"-z"});
    if (!result.ok) {
        if (error) *error = result.error.empty() ? toUtf8Narrow(result.output) : result.error;
        return {};
    }
    std::vector<GitStash> stashes;
    std::istringstream records(result.output);
    for (std::string record; std::getline(records, record, '\0');) {
        std::istringstream fields(record);
        std::string parents, selector, subject;
        GitStash stash;
        if (!std::getline(fields, stash.hash) || !isObjectId(stash.hash) ||
            !std::getline(fields, parents) || !std::getline(fields, selector) ||
            !selector.starts_with("stash@{") || !selector.ends_with('}')) continue;
        const char *end = selector.data() + selector.size() - 1;
        auto parsed = std::from_chars(selector.data() + 7, end, stash.index);
        if (parsed.ec != std::errc{} || parsed.ptr != end || stash.index < 0) continue;
        std::istringstream parentList(parents);
        for (std::string hash; parentList >> hash;) stash.parents.push_back(hash);
        std::getline(fields, subject);
        const bool wip = subject.starts_with("WIP on ");
        const size_t colon = subject.find(':');
        // Preserve custom reflog messages verbatim when there is no branch prefix.
        if ((wip || subject.starts_with("On ")) && colon != std::string::npos) {
            const size_t start = wip ? 7 : 3;
            stash.branchName = toUtf8Narrow(subject.substr(start, colon - start));
            subject.erase(0, colon + 1);
            subject.erase(0, subject.find_first_not_of(" \t"));
            if (wip) subject = "WIP (" + subject + ")";
        }
        stash.description = toUtf8Narrow(subject);
        stashes.push_back(std::move(stash));
    }
    return stashes;
}

GitResult gitStashPush(const std::wstring &repo, const std::wstring &message,
                       bool includeUntracked, bool staged) {
    if ((includeUntracked && staged) || message.find(L'\0') != std::wstring::npos) return localFailure();
    std::vector<std::wstring> args{L"stash", L"push"};
    if (includeUntracked) args.push_back(L"-u");
    if (staged) args.push_back(L"-S");
    if (!message.empty()) args.insert(args.end(), {L"-m", message});
    return gitRun(repo, args, 120000);
}

GitResult gitStashApply(const std::wstring &repo, const GitStash &stash) {
    return runStashAction(repo, L"apply", stash);
}

GitResult gitStashPop(const std::wstring &repo, const GitStash &stash) {
    return runStashAction(repo, L"pop", stash);
}

GitResult gitStashDrop(const std::wstring &repo, const GitStash &stash) {
    return runStashAction(repo, L"drop", stash);
}

std::vector<GitBranch> gitBranches(const std::wstring &repo, std::wstring *error) {
    std::vector<GitBranch> branches;
    // %(refname:short), %(HEAD) prints "*" for the checked-out branch.
    const GitResult local =
        gitRun(repo, {L"branch", L"--format=%(refname:short)\t%(HEAD)"}, 20000);
    if (!local.ok) {
        if (error) *error = local.error.empty() ? toUtf8Narrow(local.output) : local.error;
        return branches;
    }
    size_t start = 0;
    while (start < local.output.size()) {
        size_t end = local.output.find('\n', start);
        if (end == std::string::npos) end = local.output.size();
        std::string line = local.output.substr(start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.empty()) continue;
        GitBranch branch;
        const size_t tab = line.find('\t');
        const std::string name = tab == std::string::npos ? line : line.substr(0, tab);
        branch.name = toUtf8Narrow(name);
        branch.current = tab != std::string::npos && tab + 1 < line.size() && line[tab + 1] == '*';
        branches.push_back(std::move(branch));
    }
    return branches;
}

std::wstring gitCurrentBranch(const std::wstring &repo) {
    const GitResult result = gitRun(repo, {L"rev-parse", L"--abbrev-ref", L"HEAD"}, 10000);
    if (!result.ok) return {};
    std::string name = result.output;
    while (!name.empty() && (name.back() == '\n' || name.back() == '\r')) name.pop_back();
    if (name == "HEAD") return {};  // detached
    return toUtf8Narrow(name);
}

GitResult gitCheckout(const std::wstring &repo, const std::wstring &branch) {
    GitResult result = gitRun(repo, {L"switch", branch}, 60000);
    if (result.ok) return result;
    // `git switch` is 2.23+; fall back to checkout.
    return gitRun(repo, {L"checkout", branch}, 60000);
}

std::vector<GitBlame> gitBlame(const std::wstring &repo, const std::wstring &relativePath,
                               std::wstring *error, const std::wstring &ref) {
    if (error) error->clear();
    if (relativePath.empty() || relativePath.find(L'\0') != std::wstring::npos ||
        (!ref.empty() && !validGitOperand(ref))) {
        if (error) *error = localFailure().error;
        return {};
    }
    std::vector<std::wstring> args{L"blame", L"--root", L"--incremental"};
    if (!ref.empty()) args.push_back(ref);
    const GitResult result = runWithPaths(repo, std::move(args), {relativePath}, 60000);
    if (!result.ok) {
        if (error) *error = result.error.empty() ? toUtf8Narrow(result.output) : result.error;
        return {};
    }
    // git.ts:1101-1157. Incremental blame sends no source text. Each hunk
    // ends with `filename`; a repeated commit usually omits all metadata.
    std::vector<GitBlame> commits;
    std::unordered_map<std::string, size_t> byHash;
    GitBlame block;
    GitBlameRange range;
    std::istringstream input(result.output);
    for (std::string line; std::getline(input, line);) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (block.hash.empty()) {
            std::istringstream header(line);
            std::string hash;
            int original = 0, start = 0, count = 0;
            if (!(header >> hash >> original >> start >> count) || !isObjectId(hash) ||
                start < 1 || count < 1 || count - 1 > std::numeric_limits<int>::max() - start)
                continue;
            block.hash = std::move(hash);
            range = {start, start + (count - 1)};
        } else if (line.starts_with("author ")) {
            block.authorName = toUtf8Narrow(line.substr(7));
        } else if (line.starts_with("author-mail <") && line.ends_with('>')) {
            block.authorEmail = toUtf8Narrow(line.substr(13, line.size() - 14));
        } else if (line.starts_with("author-time ")) {
            std::from_chars(line.data() + 12, line.data() + line.size(), block.timestamp);
        } else if (line.starts_with("summary ")) {
            block.subject = toUtf8Narrow(line.substr(8));
        } else if (line.starts_with("filename ")) {
            const auto [it, added] = byHash.emplace(block.hash, commits.size());
            if (added) commits.push_back(std::move(block));
            commits[it->second].ranges.push_back(range);
            block = {};
        }
    }
    return commits;
}

const GitBlame *gitBlameAt(const std::vector<GitBlame> &blames, int line) {
    for (const auto &commit : blames) {
        for (const auto &range : commit.ranges) {
            if (line >= range.startLine && line <= range.endLine) return &commit;
        }
    }
    return nullptr;
}

bool gitShowFile(const std::wstring &repo, const std::wstring &rev, const std::wstring &path,
                 std::string *out) {
    if (out) out->clear();
    std::wstring spec = rev + L":";
    std::wstring normalized = path;
    std::replace(normalized.begin(), normalized.end(), L'\\', L'/');
    spec += normalized;
    const GitResult result = gitRun(repo, {L"show", spec}, 20000);
    if (!result.ok) return false;
    if (out) *out = result.output;
    return true;
}

wchar_t scmDecoration(const ScmChange &change) {
    if (change.conflict()) return L'!';  // VS Code marks unmerged files separately
    if (change.staged()) return change.index;
    if (change.untracked()) return L'U';
    return change.worktree;
}

namespace {

std::wstring gitPathField(const std::string &utf8) {
    std::wstring path = toUtf8Narrow(utf8);
    std::replace(path.begin(), path.end(), L'/', L'\\');
    return path;
}

std::vector<std::string> splitFields(const std::string &record) {
    std::vector<std::string> fields;
    size_t start = 0;
    for (;;) {
        const size_t end = record.find('\x1f', start);
        if (end == std::string::npos) {
            fields.push_back(record.substr(start));
            break;
        }
        fields.push_back(record.substr(start, end - start));
        start = end + 1;
    }
    return fields;
}

GitCommit commitFromFields(const std::vector<std::string> &fields) {
    GitCommit commit;
    if (fields.size() < 9) return commit;
    commit.hash = fields[0];
    commit.shortHash = fields[1];
    std::stringstream parents(fields[2]);
    std::string parent;
    while (parents >> parent) commit.parents.push_back(parent);
    commit.author = fields[3];
    commit.date = fields[4];
    commit.timestamp = std::atoll(fields[5].c_str());
    commit.committedTimestamp = std::atoll(fields[6].c_str());
    commit.subject = fields[7];
    commit.body = fields[8];
    while (!commit.body.empty() &&
           (commit.body.back() == '\n' || commit.body.back() == '\r')) {
        commit.body.pop_back();
    }
    return commit;
}

std::string trimLineEnds(std::string text) {
    while (!text.empty() && (text.front() == '\n' || text.front() == '\r')) {
        text.erase(text.begin());
    }
    while (!text.empty() && (text.back() == '\n' || text.back() == '\r')) text.pop_back();
    return text;
}

// Parses the NUL-separated `git diff --name-status -z` stream.
std::vector<GitCommitFileChange> parseNameStatusZ(const std::string &text) {
    std::vector<GitCommitFileChange> files;
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\0', start);
        if (end == std::string::npos) end = text.size();
        const std::string status = text.substr(start, end - start);
        start = end + 1;
        if (status.empty()) continue;
        const char code = status[0];
        auto next = [&]() -> std::string {
            size_t itemEnd = text.find('\0', start);
            if (itemEnd == std::string::npos) itemEnd = text.size();
            std::string item = text.substr(start, itemEnd - start);
            start = itemEnd + 1;
            return item;
        };
        GitCommitFileChange change;
        change.status = static_cast<wchar_t>(code);
        if (code == 'R' || code == 'C') {
            change.oldPath = gitPathField(next());
            change.path = gitPathField(next());
        } else {
            change.path = gitPathField(next());
        }
        if (!change.path.empty()) files.push_back(std::move(change));
    }
    return files;
}

}  // namespace

GitCommitChanges gitCommitChanges(const std::wstring &repo, const std::string &commit) {
    GitCommitChanges changes;
    if (commit.empty()) return changes;
    const std::wstring commitWide(commit.begin(), commit.end());
    // The first parent is what VS Code's history provider compares against
    // (`historyItem.parentIds[0] ?? emptyTree`).
    const GitResult parents = gitRun(repo, {L"rev-list", L"--parents", L"-n", L"1", commitWide},
                                     20000);
    if (!parents.ok) return changes;
    std::string line = trimLineEnds(parents.output);
    std::vector<std::string> hashes;
    {
        std::stringstream stream(line);
        std::string hash;
        while (stream >> hash) hashes.push_back(hash);
    }
    if (hashes.empty()) return changes;
    if (hashes.size() > 1) changes.parent = hashes[1];
    const std::wstring parentWide(changes.parent.begin(), changes.parent.end());

    GitResult diff;
    if (changes.parent.empty()) {
        // Root commit: every file is added.
        diff = gitRun(repo, {L"diff-tree", L"-r", L"--no-commit-id", L"--root",
                             L"--name-status", L"-M", L"-z", commitWide},
                      30000);
    } else {
        diff = gitRun(repo, {L"diff", L"--name-status", L"-M", L"-z", parentWide, commitWide},
                      30000);
    }
    if (!diff.ok) {
        changes.files.clear();
        return changes;
    }
    changes.files = parseNameStatusZ(diff.output);
    return changes;
}

std::vector<GitFileHistoryEntry> gitFileHistory(const std::wstring &repo,
                                                const std::wstring &path, int count,
                                                std::wstring *error) {
    std::vector<GitFileHistoryEntry> entries;
    std::wstring normalized = path;
    std::replace(normalized.begin(), normalized.end(), L'\\', L'/');
    std::vector<std::wstring> args{L"log", L"--follow", L"-n", std::to_wstring(count),
                                   L"--name-status",
                                   L"--pretty=format:" + std::wstring(nc::kGitLogPrettyFormat),
                                   L"--", normalized};
    const GitResult result = gitRun(repo, args, 30000);
    if (!result.ok) {
        if (error) *error = result.error.empty() ? toUtf8Narrow(result.output) : result.error;
        return entries;
    }
    // Each record is the pretty fields followed by the name-status lines of that
    // commit (the path filter leaves at most one file entry per commit).
    std::stringstream stream(result.output);
    std::string record;
    while (std::getline(stream, record, '\x1e')) {
        record = trimLineEnds(record);
        if (record.empty()) continue;
        std::vector<std::string> fields = splitFields(record);
        if (fields.size() < 9) continue;
        GitCommit commit = commitFromFields(fields);
        // `--name-status` appends lines after the format; the last pretty field
        // carries its own line plus those lines.
        std::string tail = fields.size() > 9 ? fields[9] : std::string();
        std::wstring filePath;
        size_t lineStart = 0;
        bool firstLine = true;
        while (lineStart <= tail.size()) {
            size_t lineEnd = tail.find('\n', lineStart);
            if (lineEnd == std::string::npos) lineEnd = tail.size();
            std::string statusLine = tail.substr(lineStart, lineEnd - lineStart);
            while (!statusLine.empty() && statusLine.back() == '\r') statusLine.pop_back();
            lineStart = lineEnd + 1;
            if (firstLine) {
                firstLine = false;
                // The first line is the %D refs field; name-status follows.
                if (statusLine.find('\t') == std::string::npos) continue;
            }
            if (statusLine.empty() || statusLine.find('\t') == std::string::npos) continue;
            const size_t firstTab = statusLine.find('\t');
            const std::string status = statusLine.substr(0, firstTab);
            const size_t secondTab = statusLine.find('\t', firstTab + 1);
            std::string pathField;
            if (!status.empty() && (status[0] == 'R' || status[0] == 'C') &&
                secondTab != std::string::npos) {
                pathField = statusLine.substr(secondTab + 1);
            } else {
                pathField = statusLine.substr(firstTab + 1);
            }
            filePath = gitPathField(pathField);
            break;
        }
        if (filePath.empty()) filePath = normalized;
        entries.push_back(GitFileHistoryEntry{std::move(commit), std::move(filePath)});
    }
    return entries;
}

std::vector<ScmChange> scmChanges(const std::wstring &repo, std::wstring *error) {
    std::vector<ScmChange> changes;
    std::wstring statusError;
    const std::vector<GitStatus> status = gitStatus(repo, &statusError);
    if (status.empty()) {
        if (error) *error = statusError;
        return changes;
    }
    // Line counts per side, keyed by the same repo-relative path git status prints.
    auto key = [](const std::wstring &path) {
        std::wstring out = path;
        std::replace(out.begin(), out.end(), L'/', L'\\');
        return out;
    };
    std::vector<GitDiffStat> stagedDiffs = gitDiffStat(repo, true, nullptr);
    std::vector<GitDiffStat> worktreeDiffs = gitDiffStat(repo, false, nullptr);

    for (const GitStatus &entry : status) {
        ScmChange change;
        change.path = entry.path;
        change.index = entry.index;
        change.worktree = entry.worktree;
        const std::wstring wanted = key(entry.path);
        auto accumulate = [&](const std::vector<GitDiffStat> &stats) {
            for (const GitDiffStat &stat : stats) {
                if (key(stat.path) != wanted) continue;
                change.added += stat.added;
                change.removed += stat.removed;
                if (stat.added == 0 && stat.removed == 0) change.binary = true;
            }
        };
        if (change.staged()) accumulate(stagedDiffs);
        if (change.unstaged() && !change.untracked()) accumulate(worktreeDiffs);
        changes.push_back(std::move(change));
    }
    return changes;
}

}  // namespace nc
