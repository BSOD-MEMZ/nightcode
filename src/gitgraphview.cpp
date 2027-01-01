#include "gitgraphview.hpp"

#include <windows.h>

#include <algorithm>

#include "i18n.hpp"

namespace nc {
namespace {

std::wstring widenUtf8(const std::string &text) {
    if (text.empty()) return {};
    const int needed =
        MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()), out.data(),
                        needed);
    return out;
}

}  // namespace

bool GitGraphView::load(const std::wstring &repo, std::wstring *message) {
    return load(repo, {}, message);
}

bool GitGraphView::load(const std::wstring &repo, const std::vector<std::wstring> &revs,
                        std::wstring *message) {
    const std::wstring previousSelection = selectedHash();
    repo_ = repo;
    revs_ = revs;
    error_.clear();
    commits_.clear();
    rows_.clear();
    selected_ = -1;
    currentRow_ = -1;
    hasMore_ = false;

    if (repo.empty()) {
        error_ = T(Str::NoRepository);
        if (message) *message = error_;
        return false;
    }

    std::wstring error;
    commits_ = gitLog(repo, kPageSize, &error, 0, revs_);
    if (!error.empty()) {
        error_ = error;
        if (message) *message = error_;
        return false;
    }
    if (commits_.empty()) {
        error_ = T(Str::NoRepository);
        if (message) *message = error_;
        return false;
    }
    hasMore_ = static_cast<int>(commits_.size()) >= kPageSize;

    rows_ = buildGraphRows(commits_);
    for (size_t row = 0; row < rows_.size(); ++row) {
        if (rows_[row].current) {
            currentRow_ = static_cast<int>(row);
            break;
        }
    }

    // Keep the selected commit across F5 when it is still in the log.
    if (!previousSelection.empty()) {
        for (size_t row = 0; row < commits_.size(); ++row) {
            if (widenUtf8(commits_[row].hash) == previousSelection) {
                selected_ = static_cast<int>(row);
                break;
            }
        }
    }

    if (message) message->clear();
    return true;
}

bool GitGraphView::refresh() {
    return load(repo_, revs_, nullptr);
}

bool GitGraphView::appendPage(std::vector<GitCommit> page) {
    hasMore_ = static_cast<int>(page.size()) >= kPageSize;
    if (page.empty()) return false;

    size_t appended = 0;
    for (auto &commit : page) {
        const bool dup = std::any_of(commits_.begin(), commits_.end(),
                                     [&commit](const GitCommit &existing) {
                                         return existing.hash == commit.hash;
                                     });
        if (!dup) {
            commits_.push_back(std::move(commit));
            ++appended;
        }
    }
    if (appended == 0) return false;
    assignLanes(commits_);
    rows_ = buildGraphRows(commits_);
    currentRow_ = -1;
    for (size_t row = 0; row < rows_.size(); ++row) {
        if (rows_[row].current) {
            currentRow_ = static_cast<int>(row);
            break;
        }
    }
    return true;
}

bool GitGraphView::loadMore() {
    if (repo_.empty() || !hasMore_) return false;
    std::wstring error;
    auto page = gitLog(repo_, kPageSize, &error, static_cast<int>(commits_.size()), revs_);
    if (!error.empty()) {
        error_ = error;
        return false;
    }
    return appendPage(std::move(page));
}

void GitGraphView::select(int row) {
    if (rows_.empty()) {
        selected_ = -1;
        return;
    }
    selected_ = std::clamp(row, 0, static_cast<int>(rows_.size()) - 1);
}

std::wstring GitGraphView::selectedHash() const {
    if (selected_ < 0 || static_cast<size_t>(selected_) >= commits_.size()) return {};
    return widenUtf8(commits_[static_cast<size_t>(selected_)].hash);
}

}  // namespace nc
