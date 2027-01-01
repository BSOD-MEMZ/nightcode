// A/B benchmark for the AI background-job resource fix.
//
// Measures (never drains via job_output, so `pending` keeps whatever the
// reader thread produced):
//   1. Process private bytes before/after one flood job that writes ~18 MB
//      and is never read. Old code: pending grows to the full output.
//      New code: capped at kMaxPendingOutput (256 KB).
//   2. The finished-job sweep: 20 quick jobs are started back to back; each
//      start runs pruneJobsLocked, which evicts finished jobs beyond the
//      count cap. Old code: job_list reports all of them forever.
//
// Runs against both the old and the new implementation; interpretation of
// the printed numbers belongs to the caller.
// deps: context.cpp applypatch.cpp glob.cpp todolist.cpp terminal.cpp extensions.cpp settings.cpp editreview.cpp diff.cpp
#include "../src/ai.hpp"

#include <windows.h>
#include <psapi.h>

#include <cstdio>
#include <filesystem>
#include <string>
#include <thread>

namespace {

namespace fs = std::filesystem;

size_t privateBytes() {
    PROCESS_MEMORY_COUNTERS_EX counters{};
    counters.cb = sizeof(counters);
    GetProcessMemoryInfo(GetCurrentProcess(),
                         reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&counters),
                         sizeof(counters));
    return static_cast<size_t>(counters.PrivateUsage);
}

std::string tool(const std::wstring &workspace, const std::string &name,
                 const std::string &args) {
    return nc::aiExecuteToolForTest(workspace, name, args);
}

// Polls job_list until the flood job reports finished (job_list never drains
// `pending`, unlike job_output).
void waitForFinished(const std::wstring &workspace, int timeoutMs) {
    for (int waited = 0; waited < timeoutMs; waited += 500) {
        const std::string list = tool(workspace, "job_list", "{}");
        if (list.find("finished") != std::string::npos) {
            std::this_thread::sleep_for(std::chrono::milliseconds(1500));
            return;
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
    }
    std::printf("  WARNING: flood job never reported finished within %d ms\n", timeoutMs);
}

}  // namespace

int main() {
    std::printf("=== bench_backgroundjobs ===\n");

    const fs::path root =
        fs::temp_directory_path() / "nightcode-bench-jobs" / std::to_string(GetCurrentProcessId());
    fs::create_directories(root);
    const std::wstring workspace = root.wstring();

    const size_t baseline = privateBytes();

    // ---- 1: one flood job whose output is never consumed ------------------
    const std::string flood =
        "for /l %i in (1,1,400000) do @echo line-%i-012345678901234567890123456789";
    const std::string started = tool(workspace, "run_command",
                                     "{\"command\":\"" + flood + "\",\"run_in_background\":true}");
    std::printf("  run_command(run_in_background): %s", started.c_str());
    waitForFinished(workspace, 120000);

    const size_t afterFlood = privateBytes();
    std::printf("  flood job (never read):\n");
    std::printf("    baseline      = %.1f MB\n", baseline / 1048576.0);
    std::printf("    after flood   = %.1f MB\n", afterFlood / 1048576.0);
    std::printf("    delta         = %.1f MB\n", (afterFlood - baseline) / 1048576.0);

    // ---- 2: finished-job sweep -------------------------------------------
    for (int i = 0; i < 20; ++i) {
        tool(workspace, "run_command", "{\"command\":\"exit 0\",\"run_in_background\":true}");
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(1000));
    const std::string list = tool(workspace, "job_list", "{}");
    int reported = 0;
    for (size_t pos = list.find("job-"); pos != std::string::npos;
         pos = list.find("job-", pos + 4)) {
        ++reported;
    }
    const bool oldestGone = list.find("job-1:") == std::string::npos;
    std::printf("  sweep after 21 jobs (1 flood + 20 quick):\n");
    std::printf("    jobs in job_list = %d\n", reported);
    std::printf("    oldest finished job evicted = %s\n", oldestGone ? "yes" : "no");

    std::printf("done\n");
    return 0;
}
