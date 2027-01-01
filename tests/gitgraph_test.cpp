// Tests for the git graph lane assignment (src/gitgraph.cpp assignLanes()).
//
// No repository is spawned: assignLanes() is a pure function over the parsed log,
// so the tests describe histories directly.
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>

#include <windows.h>

#include "gitgraph.hpp"

namespace {

int failures = 0;

void check(bool condition, const char *what) {
    if (!condition) {
        std::printf("FAIL %s\n", what);
        ++failures;
    } else {
        std::printf("ok   %s\n", what);
    }
}

nc::GitCommit make(const std::string &hash, const std::vector<std::string> &parents,
                   const std::vector<std::string> &refs = {}) {
    nc::GitCommit commit;
    commit.hash = hash;
    commit.shortHash = hash;
    commit.parents = parents;
    commit.refs = refs;
    return commit;
}

int laneOf(const std::vector<nc::GitCommit> &commits, const std::string &hash) {
    for (const nc::GitCommit &commit : commits) {
        if (commit.hash == hash) return commit.lane;
    }
    return -1;
}

}  // namespace

int main() {
    // Linear history: every commit sits in lane 0.
    std::vector<nc::GitCommit> linear;
    linear.push_back(make("c3", {"c2"}));  // newest first (topo order)
    linear.push_back(make("c2", {"c1"}));
    linear.push_back(make("c1", {}));
    nc::assignLanes(linear);
    check(laneOf(linear, "c3") == 0, "linear: newest commit is lane 0");
    check(laneOf(linear, "c2") == 0, "linear: middle commit is lane 0");
    check(laneOf(linear, "c1") == 0, "linear: root commit is lane 0");

    // A branch off main: the branch keeps lane 0 while it runs, main hands off to 1.
    // topo order: b2 (branch tip), m2 (main tip), b1, m1, root.
    std::vector<nc::GitCommit> branched;
    branched.push_back(make("b2", {"b1"}));
    branched.push_back(make("m2", {"m1"}));
    branched.push_back(make("b1", {"root"}));
    branched.push_back(make("m1", {"root"}));
    branched.push_back(make("root", {}));
    nc::assignLanes(branched);
    check(laneOf(branched, "b2") == laneOf(branched, "b1"),
          "branch: the branch line keeps one lane");
    check(laneOf(branched, "m2") == laneOf(branched, "m1"),
          "branch: main keeps one lane");
    check(laneOf(branched, "b2") != laneOf(branched, "m2"),
          "branch: branch and main are in different lanes");
    check(laneOf(branched, "root") == laneOf(branched, "b1") ||
              laneOf(branched, "root") == laneOf(branched, "m1"),
          "branch: the root reuses an existing lane");

    // A merge commit has two parents; both lanes continue through it.
    std::vector<nc::GitCommit> merged;
    merged.push_back(make("merge", {"main", "feature"}));
    merged.push_back(make("main", {"root"}));
    merged.push_back(make("feature", {"root"}));
    merged.push_back(make("root", {}));
    nc::assignLanes(merged);
    check(laneOf(merged, "main") != laneOf(merged, "feature"),
          "merge: the two parents sit in different lanes");
    check(laneOf(merged, "merge") == laneOf(merged, "main"),
          "merge: the merge commit takes its first parent's lane");

    // Every commit has a lane within the colour cycle.
    for (const nc::GitCommit &commit : merged) {
        check(commit.lane >= 0 && commit.lane < nc::kGitLaneCount,
              "lanes: within the colour cycle");
    }

    // Swimlanes: a linear history keeps one lane from the first row to the root.
    std::vector<nc::GitCommit> linearRows;
    linearRows.push_back(make("c3", {"c2"}, {"HEAD -> main"}));
    linearRows.push_back(make("c2", {"c1"}));
    linearRows.push_back(make("c1", {}));
    const std::vector<nc::GitGraphRow> linearLanes = nc::buildGraphRows(linearRows);
    check(linearLanes.size() == 3, "swimlanes: one row per commit");
    check(linearLanes[0].input.empty(), "swimlanes: the first row has no input lanes");
    check(linearLanes[0].output.size() == 1 && linearLanes[0].output[0].id == "c2",
          "swimlanes: HEAD hands its lane to the first parent");
    check(linearLanes[0].output[0].color == nc::kLaneColorCurrent,
          "swimlanes: HEAD's lane gets the current-ref colour");
    check(linearLanes[0].circle == 0, "swimlanes: HEAD's dot is lane 0");
    check(linearLanes[1].input.size() == 1 && linearLanes[1].input[0].id == "c2",
          "swimlanes: the next row's input is the previous output");
    check(linearLanes[1].color == nc::kLaneColorCurrent,
          "swimlanes: the lane keeps the current-ref colour down the history");
    check(linearLanes[2].output.empty(), "swimlanes: a root commit ends its lane");
    check(linearLanes[2].circle == 0 && linearLanes[2].color == nc::kLaneColorCurrent,
          "swimlanes: the root keeps the dot colour from its input lane");

    // A merge: the first parent stays in the merge's lane, the second is appended
    // in the next free colour (cycle slot 0, because HEAD already used the ref colour).
    std::vector<nc::GitCommit> mergeRows;
    mergeRows.push_back(make("merge", {"main", "feature"}, {"HEAD -> main"}));
    mergeRows.push_back(make("main", {"root"}));
    mergeRows.push_back(make("feature", {"root"}));
    mergeRows.push_back(make("root", {}));
    const std::vector<nc::GitGraphRow> mergeLanes = nc::buildGraphRows(mergeRows);
    check(mergeLanes[0].output.size() == 2, "swimlanes: a merge creates two output lanes");
    check(mergeLanes[0].output[0].id == "main" && mergeLanes[0].output[1].id == "feature",
          "swimlanes: parents are ordered first parent, then merge parent");
    check(mergeLanes[0].output[0].color == nc::kLaneColorCurrent,
          "swimlanes: the first parent inherits the current-ref colour");
    check(mergeLanes[0].output[1].color == 0,
          "swimlanes: the second parent gets the next cycle colour");
    check(mergeLanes[1].input.size() == 2 && mergeLanes[1].input[1].id == "feature",
          "swimlanes: the merge lane survives into the first parent's row");
    check(mergeLanes[2].input.size() == 2 && mergeLanes[2].input[1].id == "feature",
          "swimlanes: the feature lane survives into the feature commit's row");
    check(mergeLanes[3].output.empty(), "swimlanes: the shared root closes every lane");

    // A remote ref takes the remote-ref colour, and is not the current commit.
    std::vector<nc::GitCommit> remoteRows;
    remoteRows.push_back(make("r2", {"r1"}, {"origin/main"}));
    remoteRows.push_back(make("r1", {}));
    const std::vector<nc::GitGraphRow> remoteLanes = nc::buildGraphRows(remoteRows);
    check(!remoteLanes[0].current, "swimlanes: a remote tip is not HEAD");
    check(remoteLanes[0].output[0].color == nc::kLaneColorRemote,
          "swimlanes: a remote ref colours its lane purple");

    // Repository scan (model.ts traverseWorkspaceFolder): folders with `.git`
    // become repositories, ignored folder names are not visited.
    {
        wchar_t tempPath[MAX_PATH]{};
        GetTempPathW(MAX_PATH, tempPath);
        const std::wstring root = std::wstring(tempPath) + L"nightcode-scan-test";
        RemoveDirectoryW(root.c_str());
        const auto makeDir = [](const std::wstring &path) {
            CreateDirectoryW(path.c_str(), nullptr);
        };
        const auto makeGitDir = [&](const std::wstring &path) {
            makeDir(path);
            makeDir(path + L"\\.git");
        };
        makeDir(root);
        makeGitDir(root + L"\\repo-a");
        makeDir(root + L"\\plain");
        makeGitDir(root + L"\\node_modules");
        makeDir(root + L"\\node_modules\\nested");
        makeDir(root + L"\\node_modules\\nested\\.git");

        std::vector<std::wstring> repos = nc::gitScanRepositories(root, 1, {L"node_modules"});
        check(repos.size() == 1 &&
                  repos[0].find(L"repo-a") != std::wstring::npos,
              "scan: a direct child with .git is a repository");
        check(std::find(repos.begin(), repos.end(),
                        root + L"\\node_modules\\nested") == repos.end(),
              "scan: ignored folders are not descended into");

        makeDir(root + L"\\.git");
        repos = nc::gitScanRepositories(root, 1, {L"node_modules"});
        check(repos.size() == 2 && repos[0] == root,
              "scan: the workspace folder itself is listed first");

        RemoveDirectoryW((root + L"\\.git").c_str());
        RemoveDirectoryW((root + L"\\node_modules\\nested\\.git").c_str());
        RemoveDirectoryW((root + L"\\node_modules\\nested").c_str());
        RemoveDirectoryW((root + L"\\node_modules\\.git").c_str());
        RemoveDirectoryW((root + L"\\node_modules").c_str());
        RemoveDirectoryW((root + L"\\plain").c_str());
        RemoveDirectoryW((root + L"\\repo-a\\.git").c_str());
        RemoveDirectoryW((root + L"\\repo-a").c_str());
        RemoveDirectoryW(root.c_str());
    }

    // Pagination via skip parameter against the current repository (if it has >= 4 commits).
    {
        std::wstring err;
        const auto allFour = nc::gitLog(L".", 4, &err);
        if (err.empty() && allFour.size() == 4) {
            const auto page1 = nc::gitLog(L".", 2, &err, 0);
            const auto page2 = nc::gitLog(L".", 2, &err, 2);
            check(page1.size() == 2 && page2.size() == 2,
                  "pagination: two pages of size 2 returned");
            check(page1[0].hash == allFour[0].hash && page1[1].hash == allFour[1].hash &&
                      page2[0].hash == allFour[2].hash && page2[1].hash == allFour[3].hash,
                  "pagination: skip returns disjoint commits in order");
        }
    }

    if (failures == 0) {
        std::printf("all git graph tests passed\n");
        return 0;
    }
    std::printf("%d git graph check(s) failed\n", failures);
    return 1;
}
