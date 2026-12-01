// NightCode - Source Control view state.
//
// VS Code's SCM view (scmViewPane.ts) shows one repository with a commit message
// input, a Commit action, then two collapsible groups: "Staged Changes" and
// "Changes". This class owns the model behind that: the repository, the change
// list from `git status`, the staged/unstaged split, the message, and the
// flattened row list the shell paints (a group header followed by its files, in
// the order VS Code draws them).
//
// It has no Win32 dependency, so the grouping and row building are unit tested
// (tests/scmview_test.cpp) against hand-built change lists.
#pragma once

#include <string>
#include <vector>

#include "scm.hpp"

namespace nc {

struct ScmRow {
    enum class Kind {
        GroupHeader,  // "Staged Changes (2)" / "Changes (5)"
        File,         // one changed file
        Welcome       // "No source control providers" style message
    };
    Kind kind = Kind::File;
    int change = -1;        // index into ScmView::changes()
    bool stagedGroup = false;
    std::wstring label;     // group title, or the file name for a file row
    std::wstring description;  // the directory part, shown dimmed after the name
};

class ScmView {
public:
    // Starts with the welcome row: a view with no repository shows a message, not
    // an empty group list.
    ScmView() { rebuildRows(); }

    // Repository root. An empty root shows the welcome row.
    void setRepository(const std::wstring &repo);
    const std::wstring &repository() const { return repo_; }

    // Re-reads `git status`. Returns false when git failed, with `error()` set.
    bool refresh();
    bool hasRepository() const { return !repo_.empty(); }
    const std::wstring &error() const { return error_; }

    // Replaces the change list (tests, and the shell after its own mutations).
    void setChanges(std::vector<ScmChange> changes);

    const std::vector<ScmChange> &changes() const { return changes_; }
    // Indices into changes() for the two groups, in list order.
    std::vector<int> stagedIndices() const;
    std::vector<int> unstagedIndices() const;
    int stagedCount() const;
    int unstagedCount() const;

    // The flattened paint order: Staged group, Changes group, welcome row.
    const std::vector<ScmRow> &rows() const { return rows_; }
    void rebuildRows();

    // Collapsed groups are remembered per group, like VS Code.
    void setStagedCollapsed(bool collapsed);
    void setChangesCollapsed(bool collapsed);
    bool stagedCollapsed() const { return stagedCollapsed_; }
    bool changesCollapsed() const { return changesCollapsed_; }

    // Commit message. VS Code keeps it per repository and clears it after a commit.
    const std::wstring &message() const { return message_; }
    void setMessage(const std::wstring &message) { message_ = message; }
    bool canCommit() const { return !trimmedMessage().empty() && stagedCount() > 0; }
    std::wstring trimmedMessage() const;

private:
    std::wstring repo_;
    std::wstring error_;
    std::vector<ScmChange> changes_;
    std::vector<ScmRow> rows_;
    std::wstring message_;
    bool stagedCollapsed_ = false;
    bool changesCollapsed_ = false;
};

// The row title VS Code shows for a status letter, so the shell can draw the same
// tooltip/aria label without a second switch: "Modified", "Added", "Deleted",
// "Renamed", "Untracked", "Conflict".
const wchar_t *scmStatusLabel(wchar_t decoration);

// Splits a repository-relative path into its file name and its directory part
// (both with backslashes), for the two-tone file row.
void splitScmPath(const std::wstring &path, std::wstring *name, std::wstring *directory);

}  // namespace nc
