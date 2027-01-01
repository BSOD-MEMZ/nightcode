// NightCode - Source Control Graph view state.
//
// VS Code renders the graph inside the Source Control view container in the
// sidebar (`scmHistoryViewPane.ts`), not over the editor area. NightCode paints
// the same rows into its own sidebar with the shell's Direct2D surface, so this
// class owns only what is not painting: the `git log` result, the swimlane rows
// built by src/gitgraph.*, the selected commit and the current commit.
//
// The history itself comes from `git log`, like the rest of src/gitgraph.*.
#pragma once

#include <string>
#include <vector>

#include "gitgraph.hpp"

namespace nc {

class GitGraphView {
public:
    // Loads `git log` for `repo`. Returns false when git failed, with `message`
    // holding the reason the sidebar then displays.
    bool load(const std::wstring &repo, std::wstring *message);
    // Loads `git log` starting at `revs` (the history item reference filter's
    // revisions; empty means HEAD). The revisions are kept for refresh/loadMore.
    bool load(const std::wstring &repo, const std::vector<std::wstring> &revs,
              std::wstring *message);
    // Re-reads the same repository, keeping the selected commit when it still exists.
    bool refresh();
    // Fetches the next page of commits and appends them to the graph.
    bool loadMore();
    // Merges a background-fetched page into the current graph on the UI thread.
    bool appendPage(std::vector<GitCommit> page);
    bool hasMore() const { return hasMore_; }

    const std::wstring &repo() const { return repo_; }
    const std::vector<std::wstring> &revs() const { return revs_; }
    const std::wstring &error() const { return error_; }
    const std::vector<GitCommit> &commits() const { return commits_; }
    const std::vector<GitGraphRow> &rows() const { return rows_; }

    // The commit the user last clicked, or -1.
    int selected() const { return selected_; }
    void select(int row);
    // Hash of the selected commit, empty when none.
    std::wstring selectedHash() const;

    // Row of the checked-out commit, or -1 when it is not in the loaded history.
    int currentRow() const { return currentRow_; }

private:
    std::wstring repo_;
    std::vector<std::wstring> revs_;
    std::wstring error_;
    std::vector<GitCommit> commits_;
    std::vector<GitGraphRow> rows_;
    int selected_ = -1;
    int currentRow_ = -1;
    bool hasMore_ = false;
    static constexpr int kPageSize = 300;
};

}  // namespace nc
