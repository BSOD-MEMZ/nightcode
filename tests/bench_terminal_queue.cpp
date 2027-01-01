// A/B benchmark for the Terminal pending-output cap.
//
// Simulates the hidden-panel case: a shell floods ~20 MB of output while the
// panel never calls pump() (main.cpp kills the pump timer on hide). Old code:
// the reader thread's queue_ grows with the full stream. New code: queue_ is
// capped and the oldest bytes are dropped (reported by droppedBytes()).
//
// NIGHTCODE_BENCH_NEW selects the new-build-only diagnostics (droppedBytes);
// the old variant is compiled without it. Both print the same measurement
// lines so the numbers can be compared directly.
// deps: terminal.cpp
#include "../src/terminal.hpp"

#include <windows.h>
#include <psapi.h>

#include <chrono>
#include <cstdio>
#include <string>
#include <thread>

namespace {

size_t privateBytes() {
    PROCESS_MEMORY_COUNTERS_EX counters{};
    counters.cb = sizeof(counters);
    GetProcessMemoryInfo(GetCurrentProcess(),
                         reinterpret_cast<PROCESS_MEMORY_COUNTERS *>(&counters),
                         sizeof(counters));
    return static_cast<size_t>(counters.PrivateUsage);
}

}  // namespace

int main() {
    std::printf("=== bench_terminal_queue ===\n");
    if (!nc::Terminal::available()) {
        std::printf("SKIP: ConPTY unavailable\n");
        return 0;
    }

    const size_t baseline = privateBytes();
    nc::Terminal terminal;
    if (!terminal.start(80, 24, L"cmd.exe /d /q", std::wstring())) {
        std::printf("SKIP: Terminal::start failed\n");
        return 0;
    }

    // ~500k * 44 bytes of output, typed into the shell and never pumped while
    // it streams - the hidden-panel scenario.
    terminal.write("for /l %i in (1,1,500000) do @echo line-%i-012345678901234567890123456789\r");

    // The "panel hidden" window: no pump at all while the shell writes. Done
    // when the stream is quiet for 3 s (bursty ConPTY output needs a longer
    // stability window than a single poll) or after 90 s.
    size_t received = terminal.receivedBytes();
    int quiet = 0;
    for (int i = 0; i < 90; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(1000));
        const size_t now = terminal.receivedBytes();
        if (now == received) {
            if (++quiet >= 3 && i > 5) break;
        } else {
            quiet = 0;
            received = now;
        }
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(500));

    const size_t afterHidden = privateBytes();
    received = terminal.receivedBytes();
#ifdef NIGHTCODE_BENCH_NEW
    const size_t dropped = terminal.droppedBytes();
#endif
    std::printf("  hidden-panel window (no pump):\n");
    std::printf("    baseline         = %.1f MB\n", baseline / 1048576.0);
    std::printf("    after flood      = %.1f MB\n", afterHidden / 1048576.0);
    std::printf("    delta            = %.1f MB\n", (afterHidden - baseline) / 1048576.0);
    std::printf("    received bytes   = %.1f MB\n", received / 1048576.0);
#ifdef NIGHTCODE_BENCH_NEW
    std::printf("    dropped bytes    = %.1f MB\n", dropped / 1048576.0);
#endif

    // Reopen: pump until quiet, then confirm the screen still works.
    for (int i = 0; i < 20; ++i) {
        std::this_thread::sleep_for(std::chrono::milliseconds(200));
        const size_t before = terminal.receivedBytes();
        terminal.pump();
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
        if (terminal.receivedBytes() == before && !terminal.screen().dirty()) break;
    }
    bool hasText = false;
    for (int row = 0; row < terminal.screen().rows(); ++row) {
        if (!terminal.screen().lineText(row).empty()) {
            hasText = true;
            break;
        }
    }
    std::printf("  after reopen: screen has content = %s\n", hasText ? "yes" : "no");
    terminal.stop();

    const size_t finalBytes = privateBytes();
    std::printf("    final private    = %.1f MB\n", finalBytes / 1048576.0);
    std::printf("done\n");
    return 0;
}
