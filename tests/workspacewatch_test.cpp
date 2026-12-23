#include "workspacewatch.hpp"

#include <windows.h>
#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <fstream>

namespace fs = std::filesystem;
using Kind = nc::WorkspaceChangeKind;

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); return 1; } } while (0)

struct TempTree {
    fs::path dir;
    ~TempTree() { std::error_code ec; fs::remove_all(dir, ec); }
};

template<class Predicate>
bool until(Predicate condition) {
    auto deadline = GetTickCount64() + 10000;
    do {
        if (condition()) return true;
        Sleep(10);
    } while (GetTickCount64() < deadline);
    return false;
}

bool has(const nc::WorkspaceBatch &batch, const fs::path &path, Kind kind) {
    return std::any_of(batch.changes.begin(), batch.changes.end(), [&](const auto &event) {
        return event.path == path.native() && event.kind == kind;
    });
}

int main() {
    const auto temp = fs::temp_directory_path() / (L"nc-watch-" + std::to_wstring(GetCurrentProcessId()));
    CHECK(fs::create_directory(temp));
    TempTree cleanup{temp};
    const auto root = temp / L"workspace";
    const auto child = root / L"src";
    fs::create_directories(child / L"BuILD");
    fs::create_directories(root / L"node_modules");
    std::ofstream(child / L"BuILD/hidden");
    std::ofstream(root / L"node_modules/hidden");
    std::ofstream(root / L"src.txt");
    std::error_code ec;
    fs::create_directory_symlink(root, child / L"loop", ec);  // requires developer mode or privilege
    const auto original = child / L"测试.cpp";
    std::ofstream(original) << "before";
    nc::WorkspaceWatch watch, settings;
    CHECK(!watch.start((temp / L"missing").wstring()));
    CHECK(watch.start(root.wstring()));
    CHECK(settings.start(root.wstring(), false));
    CHECK(until([&] { auto b = watch.poll(); return b.ready && b.indexChanged; }));
    CHECK(watch.files().size() == 2);
    CHECK(watch.poll().ready && !watch.poll().indexChanged);
    std::ofstream(original) << "after edit";
    CHECK(until([&] { auto b = watch.poll(); return !b.indexChanged && has(b, original, Kind::Modified); }));
    const auto added = child / L"new.cpp";
    std::ofstream(added) << "contents";
    CHECK(until([&] { return has(watch.poll(), added, Kind::Added); }));
    CHECK(watch.files().size() == 3);
    // A child's own directory timestamp may change, but never report its contents.
    for (const auto &event : settings.poll().changes) CHECK(fs::path(event.path).parent_path() == root);
    const auto cfg = root / L"settings.json";
    std::ofstream(cfg) << "{}";
    CHECK(until([&] { return has(settings.poll(), cfg, Kind::Added); }));
    CHECK(settings.files().empty());
    settings.stop();
    const auto moved = root / L"Src";
    fs::rename(child, moved);
    bool oldName = false, newName = false;
    CHECK(until([&] {
        auto b = watch.poll();
        oldName |= has(b, child, Kind::Removed);
        newName |= has(b, moved, Kind::Added);
        return oldName && newName;
    }));
    auto paths = watch.files();
    CHECK(paths.size() == 4 && std::count(paths.begin(), paths.end(), (moved / L"new.cpp").native()) == 1);
    fs::rename(moved, temp / L"outside");
    CHECK(until([&] { return watch.files().size() == 2; }));
    CHECK(watch.files().back() == (root / L"src.txt").native());
    fs::create_directory(root / L"dist");
    std::ofstream(root / L"dist" / L"file") << "excluded";
    CHECK(until([&] { return has(watch.poll(), root / L"dist" / L"file", Kind::Added); }));
    CHECK(watch.files().size() == 2);
    // Don't drain notifications: exercise bounded UI queue overflow or kernel
    // overflow, and verify both paths converge to the same uncapped index.
    for (int i = 0; i < 5010; ++i) {
        std::ofstream file(root / std::to_wstring(i));
        CHECK(file.good());
    }
    CHECK(until([&] { return watch.files().size() == 5012; }));
    CHECK(watch.poll().resync);
    CHECK(watch.start(root.wstring()));
    CHECK(until([&] { return watch.poll().ready; }));
    CHECK(watch.files().size() == 5012);
    CHECK(watch.start(root.wstring()));
    watch.stop();  // cancel during initial scan
    watch.stop();
    CHECK(!watch.poll().ready && watch.files().empty());
    std::puts("workspacewatch: passed (5012 files, incremental updates, rename, overflow, settings, stop)");
}
