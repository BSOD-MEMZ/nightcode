// Source Control view model: grouping, rows, commit-message state.
//
// deps: scm.cpp, gitgraph.cpp
#include <cstdio>
#include <string>
#include <vector>

#include "scmview.hpp"

namespace {

int failures = 0;

void check(bool condition, const char *what) {
    if (!condition) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

nc::ScmChange makeChange(const std::wstring &path, wchar_t index, wchar_t worktree,
                         int added = 0, int removed = 0) {
    nc::ScmChange change;
    change.path = path;
    change.index = index;
    change.worktree = worktree;
    change.added = added;
    change.removed = removed;
    return change;
}

}  // namespace

int main() {
    {
        nc::ScmView view;
        check(!view.hasRepository(), "an empty view has no repository");
        check(view.rows().size() == 1, "an empty view shows one welcome row");
        check(view.rows()[0].kind == nc::ScmRow::Kind::Welcome, "the welcome row is a Welcome");
        check(!view.canCommit(), "cannot commit without a repository");
    }

    nc::ScmView view;
    view.setRepository(L"D:\\repo");
    check(view.hasRepository(), "the repository is remembered");
    // Both group headers are always present.
    check(view.rows().size() == 2, "an empty repository still shows both group headers");
    check(view.rows()[0].kind == nc::ScmRow::Kind::GroupHeader && view.rows()[0].stagedGroup,
          "the first header is Staged Changes");
    check(view.rows()[0].label == L"Staged Changes (0)", "the staged header carries its count");
    check(view.rows()[1].label == L"Changes (0)", "the changes header carries its count");

    std::vector<nc::ScmChange> changes;
    changes.push_back(makeChange(L"src\\main.cpp", L' ', L'M', 3, 1));   // unstaged
    changes.push_back(makeChange(L"src\\new.cpp", L'A', L' ', 10, 0));   // staged
    changes.push_back(makeChange(L"notes.txt", L'?', L'?', 0, 0));       // untracked
    changes.push_back(makeChange(L"docs\\readme.md", L'M', L'M', 2, 2)); // both
    view.setChanges(changes);

    check(view.changes().size() == 4, "every change is kept");
    check(view.stagedCount() == 2, "two files are staged (A and M/M)");
    check(view.unstagedCount() == 2, "the untracked file is in the unstaged group");
    const std::vector<int> unstaged = view.unstagedIndices();
    check(unstaged.size() == 2 && unstaged[0] == 0 && unstaged[1] == 2,
          "an untracked file joins Changes");

    // Row order: staged header, staged files, changes header, unstaged files.
    const std::vector<nc::ScmRow> &rows = view.rows();
    check(rows.size() == 6, "two headers plus four files");
    check(rows[0].kind == nc::ScmRow::Kind::GroupHeader, "row 0 is the staged header");
    check(rows[1].kind == nc::ScmRow::Kind::File && rows[1].change == 1,
          "the first staged file follows its header");
    check(rows[1].label == L"new.cpp", "a file row shows the bare file name");
    check(rows[1].description == L"src\\", "a file row keeps the directory separately");
    check(rows[3].kind == nc::ScmRow::Kind::GroupHeader && !rows[3].stagedGroup,
          "the changes header follows the staged files");
    check(rows[4].change == 0 && rows[5].change == 2, "the unstaged files keep list order");

    // Collapsing a group removes only its file rows.
    view.setStagedCollapsed(true);
    check(view.rows().size() == 4, "collapsing removes the staged files");
    check(view.rows()[1].kind == nc::ScmRow::Kind::GroupHeader, "the changes header moves up");
    view.setStagedCollapsed(false);
    check(view.rows().size() == 6, "expanding restores them");

    // Commit message state.
    check(!view.canCommit(), "an empty message cannot commit");
    view.setMessage(L"   \r\n\t ");
    check(!view.canCommit(), "whitespace-only message cannot commit");
    view.setMessage(L"  fix the build  \n");
    check(view.canCommit(), "a staged change plus a message can commit");
    check(view.trimmedMessage() == L"fix the build", "the message is trimmed");

    view.setMessage(L"message");
    view.setChanges({});
    check(!view.canCommit(), "no staged change means no commit even with a message");

    // Status letters and path splitting.
    check(std::wstring(nc::scmStatusLabel(L'M')) == L"Modified", "M is Modified");
    check(std::wstring(nc::scmStatusLabel(L'U')) == L"Untracked", "U is Untracked");
    check(std::wstring(nc::scmStatusLabel(L'!')) == L"Conflict", "! is Conflict");
    check(std::wstring(nc::scmStatusLabel(L'Z')) == L"Changed", "an unknown letter falls back");
    {
        std::wstring name;
        std::wstring directory;
        nc::splitScmPath(L"a\\b\\c.txt", &name, &directory);
        check(name == L"c.txt" && directory == L"a\\b\\", "a nested path splits at the last slash");
        nc::splitScmPath(L"top.txt", &name, &directory);
        check(name == L"top.txt" && directory.empty(), "a root file has no directory part");
    }

    // A different repository resets the message (VS Code keeps one input per repo).
    view.setMessage(L"pending");
    view.setRepository(L"D:\\other");
    check(view.message().empty(), "switching repository clears the message");
    check(view.rows().size() == 2, "the new repository starts with the two headers");

    if (failures == 0) {
        std::printf("all scmview tests passed\n");
        return 0;
    }
    std::printf("%d scmview test(s) failed\n", failures);
    return 1;
}
