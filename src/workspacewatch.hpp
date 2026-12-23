#pragma once

#include <memory>
#include <string>
#include <vector>

namespace nc {

enum class WorkspaceChangeKind { Added, Removed, Modified };

struct WorkspaceChange {
    std::wstring path;  // absolute; a rename emits Removed then Added
    WorkspaceChangeKind kind;
};

struct WorkspaceBatch {
    std::vector<WorkspaceChange> changes;
    bool resync = false;  // incomplete event history: refresh consumers from disk
    bool indexChanged = false;  // includes initial publication, even for an empty tree
    bool ready = false;  // current state, not an edge
};

// Single UI-thread owner. The worker never calls into the UI. A non-recursive
// watch (e.g. the settings directory) delivers changes without building an index.
class WorkspaceWatch {
public:
    WorkspaceWatch();
    ~WorkspaceWatch();
    bool start(const std::wstring &root, bool recursive = true);
    void stop();
    WorkspaceBatch poll();
    std::vector<std::wstring> files() const;  // sorted absolute paths; no disk I/O

private:
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace nc
