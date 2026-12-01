// NightCode - Source Control view state (see scmview.hpp).
#include "scmview.hpp"

#include <algorithm>
#include <cwchar>

namespace nc {

void ScmView::setRepository(const std::wstring &repo) {
    if (repo_ == repo) return;
    repo_ = repo;
    // A different repository means a different message, like VS Code's per-repo
    // input box.
    message_.clear();
    error_.clear();
    changes_.clear();
    rebuildRows();
}

bool ScmView::refresh() {
    error_.clear();
    if (repo_.empty()) {
        changes_.clear();
        rebuildRows();
        return false;
    }
    std::wstring statusError;
    changes_ = scmChanges(repo_, &statusError);
    if (!statusError.empty()) error_ = statusError;
    rebuildRows();
    return statusError.empty();
}

void ScmView::setChanges(std::vector<ScmChange> changes) {
    changes_ = std::move(changes);
    rebuildRows();
}

std::vector<int> ScmView::stagedIndices() const {
    std::vector<int> indices;
    for (size_t i = 0; i < changes_.size(); ++i) {
        if (changes_[i].staged()) indices.push_back(static_cast<int>(i));
    }
    return indices;
}

std::vector<int> ScmView::unstagedIndices() const {
    std::vector<int> indices;
    for (size_t i = 0; i < changes_.size(); ++i) {
        // An untracked file has no index entry, so it belongs to the unstaged group
        // even though its index column is not blank.
        if (changes_[i].staged()) continue;
        if (changes_[i].unstaged() || changes_[i].untracked()) {
            indices.push_back(static_cast<int>(i));
        }
    }
    return indices;
}

int ScmView::stagedCount() const { return static_cast<int>(stagedIndices().size()); }
int ScmView::unstagedCount() const { return static_cast<int>(unstagedIndices().size()); }

std::wstring ScmView::trimmedMessage() const {
    size_t start = 0;
    size_t end = message_.size();
    auto isSpace = [](wchar_t c) {
        return c == L' ' || c == L'\t' || c == L'\r' || c == L'\n';
    };
    while (start < end && isSpace(message_[start])) ++start;
    while (end > start && isSpace(message_[end - 1])) --end;
    return message_.substr(start, end - start);
}

void ScmView::rebuildRows() {
    rows_.clear();
    if (repo_.empty()) {
        ScmRow welcome;
        welcome.kind = ScmRow::Kind::Welcome;
        welcome.label = L"No repository";
        rows_.push_back(std::move(welcome));
        return;
    }

    // Group headers are always present, like VS Code's views (an empty group still
    // shows its title with a 0).
    const std::vector<int> staged = stagedIndices();
    {
        ScmRow header;
        header.kind = ScmRow::Kind::GroupHeader;
        header.stagedGroup = true;
        header.label = L"Staged Changes (" + std::to_wstring(staged.size()) + L")";
        rows_.push_back(std::move(header));
        if (!stagedCollapsed_) {
            for (int index : staged) {
                ScmRow row;
                row.kind = ScmRow::Kind::File;
                row.change = index;
                row.stagedGroup = true;
                std::wstring name;
                std::wstring directory;
                splitScmPath(changes_[static_cast<size_t>(index)].path, &name, &directory);
                row.label = std::move(name);
                row.description = std::move(directory);
                rows_.push_back(std::move(row));
            }
        }
    }
    const std::vector<int> unstaged = unstagedIndices();
    {
        ScmRow header;
        header.kind = ScmRow::Kind::GroupHeader;
        header.stagedGroup = false;
        header.label = L"Changes (" + std::to_wstring(unstaged.size()) + L")";
        rows_.push_back(std::move(header));
        if (!changesCollapsed_) {
            for (int index : unstaged) {
                ScmRow row;
                row.kind = ScmRow::Kind::File;
                row.change = index;
                row.stagedGroup = false;
                std::wstring name;
                std::wstring directory;
                splitScmPath(changes_[static_cast<size_t>(index)].path, &name, &directory);
                row.label = std::move(name);
                row.description = std::move(directory);
                rows_.push_back(std::move(row));
            }
        }
    }
}

void ScmView::setStagedCollapsed(bool collapsed) {
    if (stagedCollapsed_ == collapsed) return;
    stagedCollapsed_ = collapsed;
    rebuildRows();
}

void ScmView::setChangesCollapsed(bool collapsed) {
    if (changesCollapsed_ == collapsed) return;
    changesCollapsed_ = collapsed;
    rebuildRows();
}

const wchar_t *scmStatusLabel(wchar_t decoration) {
    switch (decoration) {
        case L'M': return L"Modified";
        case L'A': return L"Added";
        case L'D': return L"Deleted";
        case L'R': return L"Renamed";
        case L'C': return L"Copied";
        case L'U': return L"Untracked";
        case L'!': return L"Conflict";
        case L'?': return L"Untracked";
        default: return L"Changed";
    }
}

void splitScmPath(const std::wstring &path, std::wstring *name, std::wstring *directory) {
    const size_t slash = path.find_last_of(L"\\/");
    if (slash == std::wstring::npos) {
        if (name) *name = path;
        if (directory) directory->clear();
        return;
    }
    if (name) *name = path.substr(slash + 1);
    if (directory) *directory = path.substr(0, slash + 1);
}

}  // namespace nc
