#include "workspacewatch.hpp"

#include <windows.h>

#include <atomic>
#include <cstddef>
#include <filesystem>
#include <mutex>
#include <set>
#include <thread>
#include <utility>

namespace nc {
namespace {
using Kind = WorkspaceChangeKind;
struct PathLess {
    bool operator()(const std::wstring &a, const std::wstring &b) const {
        return CompareStringOrdinal(a.c_str(), -1, b.c_str(), -1, TRUE) == CSTR_LESS_THAN;
    }
};
using Index = std::set<std::wstring, PathLess>;

bool skipped(const std::wstring &name) {
    static constexpr const wchar_t *names[] = {
        L".git", L".svn", L".hg", L".vs", L".vscode", L"node_modules", L"bower_components",
        L"third_party", L"refs", L"build", L"out", L"dist", L"obj", L"__pycache__",
    };
    for (auto *s : names) if (!_wcsicmp(name.c_str(), s)) return true;
    return false;
}

// A rename can report just the directory. Remove its entire range, not
// similarly named siblings (foo.txt, foo2), then enumerate only the new subtree.
bool erasePath(Index &index, const std::wstring &path) {
    bool changed = index.erase(path) != 0;
    const auto prefix = path + L'\\';
    const int n = static_cast<int>(prefix.size());
    auto it = index.lower_bound(prefix);
    while (it != index.end() && it->size() >= prefix.size() &&
           CompareStringOrdinal(it->data(), n, prefix.data(), n, TRUE) == CSTR_EQUAL) {
        it = index.erase(it);
        changed = true;
    }
    return changed;
}
}  // namespace

struct WorkspaceWatch::State {
    std::wstring root;  // absolute, trailing backslash
    bool recursive;
    HANDLE directory = INVALID_HANDLE_VALUE;
    HANDLE quit = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    HANDLE completed = CreateEventW(nullptr, TRUE, FALSE, nullptr);
    OVERLAPPED operation{};
    alignas(DWORD) unsigned char buffer[64 * 1024];  // also within SMB's limit
    std::atomic<bool> stopping{false};
    std::thread worker;
    std::mutex mutex;
    WorkspaceBatch pending;
    Index index;

    ~State() {
        stopping = true;
        if (worker.joinable()) {
            SetEvent(quit);
            worker.join();
        }
        if (directory != INVALID_HANDLE_VALUE) {
            // Cancellation is asynchronous: keep OVERLAPPED, event and buffer alive
            // until completion, including if thread creation failed after arming.
            CancelIoEx(directory, &operation);
            DWORD ignored;
            GetOverlappedResult(directory, &operation, &ignored, TRUE);
            CloseHandle(directory);
        }
        if (completed) CloseHandle(completed);
        if (quit) CloseHandle(quit);
    }

    bool arm() {
        operation = {};
        operation.hEvent = completed;
        ResetEvent(completed);
        constexpr DWORD filter = FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME |
                                 FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE;
        return ReadDirectoryChangesW(directory, buffer, sizeof(buffer), recursive, filter,
                                     nullptr, &operation, nullptr) != FALSE;
    }

    bool connect() {
        directory = CreateFileW(root.c_str(), FILE_LIST_DIRECTORY,
                                FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                OPEN_EXISTING, FILE_FLAG_OVERLAPPED | FILE_FLAG_BACKUP_SEMANTICS, nullptr);
        if (directory == INVALID_HANDLE_VALUE) return false;
        if (arm()) return true;
        CloseHandle(directory);
        directory = INVALID_HANDLE_VALUE;
        return false;
    }

    Index scan(const std::wstring &base) const {
        Index result;
        std::vector<std::wstring> stack{base};
        while (!stack.empty() && !stopping) {
            auto dir = std::move(stack.back());
            stack.pop_back();
            WIN32_FIND_DATAW data{};
            HANDLE find = FindFirstFileW((dir + L"*").c_str(), &data);
            if (find == INVALID_HANDLE_VALUE) continue;
            do {
                if (stopping) break;
                if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                    if (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) continue;
                    if (!wcscmp(data.cFileName, L".") || !wcscmp(data.cFileName, L"..") ||
                        skipped(data.cFileName)) continue;
                    stack.push_back(dir + data.cFileName + L'\\');
                } else {
                    result.emplace(dir + data.cFileName);
                }
            } while (FindNextFileW(find, &data));
            FindClose(find);
        }
        return result;
    }

    void publish(bool resync) {
        Index next;
        if (recursive) next = scan(root);
        std::lock_guard lock(mutex);
        index.swap(next);
        pending.ready = true;
        pending.indexChanged = recursive;
        if (resync) {
            pending.changes.clear();
            pending.resync = true;
        }
    }

    // Check ancestors as well: events can arrive beneath excluded directories.
    Index added(const std::wstring &path) const {
        for (size_t pos = root.size(); pos < path.size();) {
            const size_t end = path.find(L'\\', pos);
            const DWORD attrs = GetFileAttributesW(path.substr(0, end).c_str());
            if (attrs == INVALID_FILE_ATTRIBUTES) return {};
            if (!(attrs & FILE_ATTRIBUTE_DIRECTORY)) {
                if (end == std::wstring::npos) return {path};
                return {};
            }
            if ((attrs & FILE_ATTRIBUTE_REPARSE_POINT) || skipped(path.substr(pos, end - pos))) return {};
            if (end == std::wstring::npos) return scan(path + L'\\');
            pos = end + 1;
        }
        return {};
    }

    void apply(WorkspaceChange change) {
        Index additions;
        if (recursive && change.kind == Kind::Added) additions = added(change.path);
        std::lock_guard lock(mutex);
        if (recursive && change.kind != Kind::Modified) {
            if (erasePath(index, change.path) || !additions.empty()) pending.indexChanged = true;
            index.merge(additions);
        }
        // VS Code 1.104 watcher.ts:401-419: preserve case-only rename pairs,
        // suppress updates immediately following a create or another update.
        auto &events = pending.changes;
        if (change.kind == Kind::Modified && !events.empty() && events.back().path == change.path &&
            events.back().kind != Kind::Removed) return;
        // A slow consumer needn't retain an unlimited history. The index has
        // already received every delta; only UI consumers need to catch up.
        if (events.size() == 4096) {
            events.clear();
            pending.resync = true;
        }
        events.push_back(std::move(change));
    }

    bool decode(DWORD bytes, std::vector<WorkspaceChange> &events) const {
        constexpr size_t header = offsetof(FILE_NOTIFY_INFORMATION, FileName);
        for (size_t offset = 0; offset + header <= bytes;) {
            const auto *item = reinterpret_cast<const FILE_NOTIFY_INFORMATION *>(buffer + offset);
            const size_t len = item->FileNameLength;
            if (!len || len % sizeof(wchar_t) || len > bytes - offset - header) return false;
            Kind kind;
            switch (item->Action) {
                case FILE_ACTION_ADDED: case FILE_ACTION_RENAMED_NEW_NAME: kind = Kind::Added; break;
                case FILE_ACTION_REMOVED: case FILE_ACTION_RENAMED_OLD_NAME: kind = Kind::Removed; break;
                case FILE_ACTION_MODIFIED: kind = Kind::Modified; break;
                default: return false;
            }
            events.push_back({root + std::wstring(item->FileName, len / sizeof(wchar_t)), kind});
            if (!item->NextEntryOffset) return true;
            if (item->NextEntryOffset < header + len || item->NextEntryOffset % alignof(DWORD)) return false;
            offset += item->NextEntryOffset;
        }
        return false;  // zero bytes: kernel notification buffer overflow
    }

    void run() {
        // Always arm BEFORE scanning, including on overflow. The next read
        // collects concurrent changes and reconciles the newly published tree.
        publish(false);
        HANDLE waits[] = {quit, completed};
        while (WaitForMultipleObjects(2, waits, FALSE, INFINITE) == WAIT_OBJECT_0 + 1) {
            DWORD bytes = 0;
            std::vector<WorkspaceChange> events;
            const bool ok = GetOverlappedResult(directory, &operation, &bytes, FALSE);
            const bool reconnect = !ok && GetLastError() != ERROR_NOTIFY_ENUM_DIR;
            const bool complete = ok && decode(bytes, events);
            if (reconnect || !arm()) {
                CloseHandle(directory);
                directory = INVALID_HANDLE_VALUE;
                {
                    std::lock_guard lock(mutex);
                    pending.ready = false;
                    pending.resync = true;
                }
                do {
                    if (WaitForSingleObject(quit, 1000) != WAIT_TIMEOUT) return;
                } while (!connect());
                publish(true);
            } else if (!complete) {
                publish(true);
            } else {
                for (auto &event : events) {
                    if (stopping) break;
                    apply(std::move(event));
                }
            }
        }
    }
};

WorkspaceWatch::WorkspaceWatch() = default;
WorkspaceWatch::~WorkspaceWatch() = default;

bool WorkspaceWatch::start(const std::wstring &root, bool recursive) {
    stop();
    if (root.empty()) return false;
    auto state = std::make_unique<State>();
    std::error_code ec;
    state->root = std::filesystem::absolute(root, ec).lexically_normal().wstring();
    if (ec || state->root.empty() || !state->quit || !state->completed) return false;
    if (state->root.back() != L'\\') state->root += L'\\';
    state->recursive = recursive;
    if (!state->connect()) return false;
    try {
        state->worker = std::thread(&State::run, state.get());
    } catch (const std::system_error &) {
        return false;
    }
    state_ = std::move(state);
    return true;
}

void WorkspaceWatch::stop() { state_.reset(); }

WorkspaceBatch WorkspaceWatch::poll() {
    if (!state_) return {};
    std::lock_guard lock(state_->mutex);
    WorkspaceBatch result;
    std::swap(result, state_->pending);
    state_->pending.ready = result.ready;
    return result;
}

std::vector<std::wstring> WorkspaceWatch::files() const {
    if (!state_) return {};
    std::lock_guard lock(state_->mutex);
    return {state_->index.begin(), state_->index.end()};
}
}  // namespace nc
