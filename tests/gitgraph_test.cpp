// Tests for the git graph lane assignment (src/gitgraph.cpp assignLanes()).
//
// No repository is spawned: assignLanes() is a pure function over the parsed log,
// so the tests describe histories directly.
#include <cstdio>
#include <string>
#include <vector>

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

nc::GitCommit make(const std::string &hash, const std::vector<std::string> &parents) {
    nc::GitCommit commit;
    commit.hash = hash;
    commit.parents = parents;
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

    if (failures == 0) {
        std::printf("all git graph tests passed\n");
        return 0;
    }
    std::printf("%d git graph check(s) failed\n", failures);
    return 1;
}
