#include "gitgraph.hpp"

#include <windows.h>
#include <shlwapi.h>

#include <algorithm>
#include <cstdlib>
#include <map>
#include <set>
#include <sstream>

#include "i18n.hpp"

namespace nc {
namespace {

// Runs `git` with `args` in `repo` and captures stdout. Uses cmd.exe because git is
// usually on PATH rather than an absolute exe path, matching how LspClient resolves
// its servers.
bool runGit(const std::wstring &repo, const std::wstring &args, std::string *out,
            std::wstring *error) {
    if (out) out->clear();
    HANDLE readPipe = nullptr;
    HANDLE writePipe = nullptr;
    SECURITY_ATTRIBUTES security{sizeof(security), nullptr, TRUE};
    if (!CreatePipe(&readPipe, &writePipe, &security, 256 * 1024)) {
        if (error) *error = T(Str::GitCreatePipeFailed);
        return false;
    }
    SetHandleInformation(readPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    startup.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    startup.wShowWindow = SW_HIDE;
    startup.hStdInput = nullptr;
    startup.hStdOutput = writePipe;
    startup.hStdError = nullptr;

    std::wstring commandLine = L"cmd.exe /c git " + args;
    std::vector<wchar_t> writable(commandLine.begin(), commandLine.end());
    writable.push_back(L'\0');

    PROCESS_INFORMATION process{};
    const BOOL created =
        CreateProcessW(nullptr, writable.data(), nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                       nullptr, repo.empty() ? nullptr : repo.c_str(), &startup, &process);
    CloseHandle(writePipe);
    if (!created) {
        CloseHandle(readPipe);
        if (error) *error = T(Str::GitNotAvailableOnPath);
        return false;
    }

    std::string text;
    char buffer[16384];
    DWORD read = 0;
    for (;;) {
        if (!ReadFile(readPipe, buffer, sizeof(buffer), &read, nullptr) || read == 0) break;
        text.append(buffer, read);
        if (text.size() > 16 * 1024 * 1024) break;  // a graph is never this big
    }
    CloseHandle(readPipe);
    WaitForSingleObject(process.hProcess, 15000);
    DWORD exitCode = 0;
    GetExitCodeProcess(process.hProcess, &exitCode);
    CloseHandle(process.hProcess);
    CloseHandle(process.hThread);

    if (exitCode != 0) {
        if (error) {
            wchar_t exitMessage[256]{};
            swprintf_s(exitMessage, T(Str::GitExitedWithCode),
                       std::to_wstring(exitCode).c_str());
            *error = exitMessage;
            if (!text.empty()) {
                // Git writes its own errors to stderr, which this pipe does not
                // carry; the exit code plus the (empty) stdout is enough to say
                // "not a repository" versus a real failure.
                *error += T(Str::GitNotARepository);
            }
        }
        return false;
    }
    if (out) *out = std::move(text);
    return true;
}

std::string narrowPath(const std::wstring &w) {
    if (w.empty()) return {};
    const int needed =
        WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0,
                            nullptr, nullptr);
    std::string out(static_cast<size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), needed,
                        nullptr, nullptr);
    return out;
}

// True for the commit the checked-out ref points at. `%D` prints it as
// "HEAD -> master" (or bare "HEAD" when detached).
bool isCurrentCommit(const GitCommit &commit) {
    for (const std::string &ref : commit.refs) {
        if (ref == "HEAD" || ref.rfind("HEAD -> ", 0) == 0) return true;
    }
    return false;
}

// The colour VS Code's Git extension gives the refs that live in its colour map:
// the checked-out branch (charts.blue), its upstream (charts.purple) and the
// branch base. Everything else keeps the lane colour it already had.
int referenceColor(const GitCommit &commit) {
    if (isCurrentCommit(commit)) return kLaneColorCurrent;
    for (const std::string &ref : commit.refs) {
        if (ref.rfind("origin/", 0) == 0 || ref.rfind("upstream/", 0) == 0) {
            return kLaneColorRemote;
        }
    }
    return kLaneColorNone;
}

}  // namespace

bool isGitRepository(const std::wstring &dir) { return !gitRepositoryRoot(dir).empty(); }

std::wstring gitRepositoryRoot(const std::wstring &dir) {
    std::string out;
    std::wstring error;
    if (!runGit(dir, L"rev-parse --show-toplevel", &out, &error)) return {};
    while (!out.empty() && (out.back() == '\n' || out.back() == '\r')) out.pop_back();
    if (out.empty()) return {};
    // git prints forward slashes; the rest of the app uses backslashes.
    const int needed =
        MultiByteToWideChar(CP_UTF8, 0, out.c_str(), static_cast<int>(out.size()), nullptr, 0);
    std::wstring wide(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, out.c_str(), static_cast<int>(out.size()), wide.data(),
                        needed);
    std::replace(wide.begin(), wide.end(), L'/', L'\\');
    return wide;
}

std::vector<GitCommit> parseGitLog(const std::string &text) {
    std::vector<GitCommit> commits;
    // Field separator \x1f and record separator \x1e: neither can appear in a
    // commit message, so the split is unambiguous.
    std::stringstream stream(text);
    std::string record;
    while (std::getline(stream, record, '\x1e')) {
        if (record.empty()) continue;
        // git separates records with a newline after the \x1e, so each record starts
        // with one; the last field would otherwise carry it into the ref name.
        while (!record.empty() && (record.front() == '\n' || record.front() == '\r')) {
            record.erase(record.begin());
        }
        while (!record.empty() && (record.back() == '\n' || record.back() == '\r')) {
            record.pop_back();
        }
        if (record.empty()) continue;
        std::vector<std::string> fields;
        size_t start = 0;
        for (;;) {
            size_t end = record.find('\x1f', start);
            if (end == std::string::npos) {
                fields.push_back(record.substr(start));
                break;
            }
            fields.push_back(record.substr(start, end - start));
            start = end + 1;
        }
        if (fields.size() < 9) continue;

        GitCommit commit;
        commit.hash = fields[0];
        commit.shortHash = fields[1];
        // Parents are space separated; an initial commit has none.
        {
            std::stringstream parents(fields[2]);
            std::string parent;
            while (parents >> parent) commit.parents.push_back(parent);
        }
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
        if (fields.size() > 9 && !fields[9].empty()) {
            // refs look like "HEAD -> master, origin/master, tag: v1"
            std::stringstream refs(fields[9]);
            std::string ref;
            while (std::getline(refs, ref, ',')) {
                while (!ref.empty() && ref.front() == ' ') ref.erase(ref.begin());
                while (!ref.empty() && ref.back() == ' ') ref.pop_back();
                if (ref.empty()) continue;
                const std::string tagPrefix = "tag: ";
                if (ref.rfind(tagPrefix, 0) == 0) ref = ref.substr(tagPrefix.size());
                commit.refs.push_back(ref);
            }
        }
        commits.push_back(std::move(commit));
    }
    return commits;
}

std::vector<GitCommit> gitLog(const std::wstring &repo, int count, std::wstring *error,
                              int skip) {
    std::vector<GitCommit> commits;
    std::wstring args = L"log --topo-order -n " + std::to_wstring(count);
    if (skip > 0) args += L" --skip=" + std::to_wstring(skip);
    args += L" --pretty=format:";
    args += kGitLogPrettyFormat;
    std::string text;
    if (!runGit(repo, args, &text, error)) return commits;
    commits = parseGitLog(text);
    assignLanes(commits);
    return commits;
}

GitCommitStats gitCommitStats(const std::wstring &repo, const std::string &hash) {
    GitCommitStats stats;
    if (hash.empty()) return stats;
    const std::wstring hashWide(hash.begin(), hash.end());
    std::string text;
    std::wstring error;
    if (!runGit(repo, L"show --numstat --format= --no-color " + hashWide, &text, &error)) {
        return stats;
    }
    // Numstat lines are "added<TAB>deleted<TAB>path"; binary files use "-".
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(start, end - start);
        start = end + 1;
        if (line.empty()) continue;
        const size_t firstTab = line.find('\t');
        const size_t secondTab = firstTab == std::string::npos ? std::string::npos
                                                               : line.find('\t', firstTab + 1);
        if (firstTab == std::string::npos || secondTab == std::string::npos) continue;
        const std::string added = line.substr(0, firstTab);
        const std::string removed = line.substr(firstTab + 1, secondTab - firstTab - 1);
        ++stats.files;
        if (added != "-") stats.insertions += std::atoi(added.c_str());
        if (removed != "-") stats.deletions += std::atoi(removed.c_str());
    }
    return stats;
}

void assignLanes(std::vector<GitCommit> &commits) {
    // laneOf[hash] = the lane the commit occupies once placed.
    std::map<std::string, int> laneOf;
    // Reserved lanes per hash: children pre-book the lane their parent will render in.
    std::map<std::string, std::set<int>> reserved;

    for (size_t i = 0; i < commits.size(); ++i) {
        GitCommit &commit = commits[i];
        int lane = -1;
        // A lane a child reserved for this commit wins, lowest first.
        auto book = reserved.find(commit.hash);
        if (book != reserved.end() && !book->second.empty()) {
            lane = *book->second.begin();
        }
        if (lane < 0) {
            // Otherwise the lowest lane no placed commit below still holds.
            std::set<int> busy;
            for (const auto &entry : laneOf) busy.insert(entry.second);
            for (int candidate = 0;; ++candidate) {
                if (busy.count(candidate) == 0) {
                    lane = candidate;
                    break;
                }
            }
        }
        commit.lane = lane;
        laneOf[commit.hash] = lane;

        // Reserve the parent's lane: the first parent inherits this lane (so the
        // branch line continues straight), later parents take the next lane over.
        for (size_t p = 0; p < commit.parents.size(); ++p) {
            const std::string &parent = commit.parents[p];
            const int handedDown =
                (p == 0) ? lane : lane + static_cast<int>(p);
            reserved[parent].insert(handedDown);
        }
    }
}

std::vector<GitGraphRow> buildGraphRows(const std::vector<GitCommit> &commits) {
    std::vector<GitGraphRow> rows(commits.size());
    std::vector<GitGraphLane> lanes;  // output of the row above, empty for the first
    int nextColor = 0;

    for (size_t index = 0; index < commits.size(); ++index) {
        const GitCommit &commit = commits[index];
        GitGraphRow &row = rows[index];
        row.input = lanes;
        row.output.clear();
        row.current = isCurrentCommit(commit);
        const int reference = referenceColor(commit);

        int inputIndex = -1;
        for (size_t i = 0; i < row.input.size(); ++i) {
            if (row.input[i].id == commit.hash) {
                inputIndex = static_cast<int>(i);
                break;
            }
        }

        // The commit's own lane is handed to its first parent (so the line stays
        // continuous and keeps one colour); a root commit ends its lane.
        bool firstParentAdded = false;
        if (!commit.parents.empty()) {
            for (const GitGraphLane &lane : row.input) {
                if (lane.id == commit.hash) {
                    if (!firstParentAdded) {
                        row.output.push_back(GitGraphLane{
                            commit.parents[0],
                            reference != kLaneColorNone ? reference : lane.color});
                        firstParentAdded = true;
                    }
                    continue;
                }
                row.output.push_back(lane);
            }
        }

        // Extra parents (merges), and the first parent of a commit that was not
        // present in the input lanes (a filtered or shallow history).
        const size_t first = firstParentAdded ? 1u : 0u;
        for (size_t p = first; p < commit.parents.size(); ++p) {
            int color = kLaneColorNone;
            if (p == 0) {
                color = reference;
            } else {
                for (const GitCommit &candidate : commits) {
                    if (candidate.hash == commit.parents[p]) {
                        color = referenceColor(candidate);
                        break;
                    }
                }
            }
            if (color == kLaneColorNone) {
                color = nextColor;
                nextColor = (nextColor + 1) % kGitLaneCount;
            }
            row.output.push_back(GitGraphLane{commit.parents[p], color});
        }

        row.circle = inputIndex >= 0 ? inputIndex : static_cast<int>(row.input.size());
        if (row.circle < static_cast<int>(row.output.size())) {
            row.color = row.output[static_cast<size_t>(row.circle)].color;
        } else if (row.circle < static_cast<int>(row.input.size())) {
            row.color = row.input[static_cast<size_t>(row.circle)].color;
        } else {
            // VS Code falls back to historyItemRefColor when neither lane exists.
            row.color = kLaneColorCurrent;
        }

        lanes = row.output;
    }
    return rows;
}

std::vector<GitStatus> gitStatus(const std::wstring &repo, std::wstring *error) {
    std::vector<GitStatus> status;
    std::string text;
    if (!runGit(repo, L"status --porcelain -b --untracked-files=all", &text, error)) {
        return status;
    }
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        std::string line = text.substr(start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == '\r') line.pop_back();
        if (line.size() < 3) continue;
        if (line.rfind("## ", 0) == 0) continue;  // branch header

        GitStatus entry;
        entry.index = static_cast<wchar_t>(line[0]);
        entry.worktree = static_cast<wchar_t>(line[1]);
        std::string path = line.substr(3);
        // A rename is "old -> new"; VS Code's list shows the new name.
        const size_t arrow = path.find(" -> ");
        if (arrow != std::string::npos) path = path.substr(arrow + 4);
        if (!path.empty() && path.front() == '"') {
            path = path.substr(1, path.size() - 2);
        }
        const int needed =
            MultiByteToWideChar(CP_UTF8, 0, path.c_str(), static_cast<int>(path.size()), nullptr,
                                0);
        entry.path = std::wstring(static_cast<size_t>(needed), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, path.c_str(), static_cast<int>(path.size()),
                            entry.path.data(), needed);
        std::replace(entry.path.begin(), entry.path.end(), L'/', L'\\');
        status.push_back(std::move(entry));
    }
    return status;
}

std::vector<GitDiffStat> gitDiffStat(const std::wstring &repo, bool staged, std::wstring *error) {
    std::vector<GitDiffStat> stats;
    std::string text;
    if (!runGit(repo, staged ? L"diff --numstat --cached" : L"diff --numstat", &text, error)) {
        return stats;
    }
    size_t start = 0;
    while (start < text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) end = text.size();
        const std::string line = text.substr(start, end - start);
        start = end + 1;
        if (line.empty()) continue;
        // "added<TAB>removed<TAB>path"; a binary file shows "-" for both counts.
        const size_t firstTab = line.find('\t');
        const size_t secondTab = line.find('\t', firstTab + 1);
        if (firstTab == std::string::npos || secondTab == std::string::npos) continue;
        GitDiffStat entry;
        const std::string added = line.substr(0, firstTab);
        const std::string removed = line.substr(firstTab + 1, secondTab - firstTab - 1);
        entry.added = added == "-" ? 0 : std::atoi(added.c_str());
        entry.removed = removed == "-" ? 0 : std::atoi(removed.c_str());
        const std::string path = line.substr(secondTab + 1);
        const int needed =
            MultiByteToWideChar(CP_UTF8, 0, path.c_str(), static_cast<int>(path.size()), nullptr,
                                0);
        entry.path = std::wstring(static_cast<size_t>(needed), L'\0');
        MultiByteToWideChar(CP_UTF8, 0, path.c_str(), static_cast<int>(path.size()),
                            entry.path.data(), needed);
        std::replace(entry.path.begin(), entry.path.end(), L'/', L'\\');
        stats.push_back(std::move(entry));
    }
    return stats;
}

std::string gitDiffFile(const std::wstring &repo, const std::wstring &path, bool staged) {
    std::string out;
    const std::string utf8 = narrowPath(path);
    std::wstring error;
    runGit(repo,
           staged ? (L"diff --cached -- " + std::wstring(utf8.begin(), utf8.end()))
                  : (L"diff -- " + std::wstring(utf8.begin(), utf8.end())),
           &out, &error);
    return out;
}

}  // namespace nc
