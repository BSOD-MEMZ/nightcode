// A/B benchmark for the chat streaming relayout.
//
// Simulates the real streaming cadence: a seeded conversation (12 user /
// assistant pairs with markdown answers), then one assistant reply that
// streams in 300 SSE-sized chunks, one drain per chunk - the same granularity
// the real panel gets (the AI worker posts one message per event).
//
// Old code: every drain rebuilt the layout of every message (a user bubble is
// measured twice). New code: the tail is throttled to 10 Hz and re-measures
// only the streaming message.
//
// Metrics (identical in both variants, provided by existing seams):
//   - chatMarkdownLayouts(): real parse+measure passes in chatmarkdown
//   - process CPU time (user+kernel) and wall time over the stream
//   - invariant: after the stream completes, the incremental layout spans must
//     equal a fresh full rebuild (geometry identical, pixel for pixel)
// deps: chatpanel.cpp chatmarkdown.cpp chatsessions.cpp mentionpopup.cpp touchwin.cpp ai.cpp context.cpp applypatch.cpp glob.cpp todolist.cpp terminal.cpp extensions.cpp settings.cpp editreview.cpp diff.cpp i18n.cpp wincompat.cpp
#include "../src/chatpanel.hpp"

#include <windows.h>

#include <cstdio>
#include <string>
#include <vector>

namespace {

long long cpuMicros() {
    FILETIME created{}, exited{}, kernel{}, user{};
    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
    ULARGE_INTEGER k{}, u{};
    k.LowPart = kernel.dwLowDateTime;
    k.HighPart = kernel.dwHighDateTime;
    u.LowPart = user.dwLowDateTime;
    u.HighPart = user.dwHighDateTime;
    return static_cast<long long>((k.QuadPart + u.QuadPart) / 10);  // 100 ns -> us
}

nc::AiEvent textEvent(const std::string &text) {
    nc::AiEvent event;
    event.kind = nc::AiEventKind::Text;
    event.text = text;
    return event;
}

// AiEvent text is UTF-8; the seeds below are wide literals for readability.
std::string utf8(const std::wstring &text) {
    if (text.empty()) return {};
    const int bytes = WideCharToMultiByte(CP_UTF8, 0, text.c_str(),
                                          static_cast<int>(text.size()), nullptr, 0,
                                          nullptr, nullptr);
    std::string out(static_cast<size_t>(bytes), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), static_cast<int>(text.size()),
                        out.data(), bytes, nullptr, nullptr);
    return out;
}

std::wstring answerSeed(int index) {
    // A realistic assistant reply: prose, a heading, a fenced code block, CJK.
    std::wstring text = L"## 说明 " + std::to_wstring(index) +
                        L"\n\n这个函数先把缓冲区按行切分，然后逐行扫描分隔符，最后把结果"
                        L"汇总成一个向量返回。注意最后的边界条件：\n\n```cpp\nint scan("
                        L"const char* data, size_t size) {\n    size_t pos = 0;\n    "
                        L"while (pos < size) {\n        if (data[pos] == '\\n') break;\n"
                        L"        ++pos;\n    }\n    return static_cast<int>(pos);\n}\n```\n\n"
                        L"时间复杂度 O(n)，额外空间 O(1)。";
    return text;
}

std::wstring userSeed(int index) {
    return L"帮我看一下第 " + std::to_wstring(index) + L" 个函数的写法有没有问题？";
}

}  // namespace

int main() {
    std::printf("=== bench_chat_relayout ===\n");

    HWND owner = CreateWindowExW(0, L"STATIC", L"", WS_POPUP, 0, 0, 0, 0, nullptr, nullptr,
                                 GetModuleHandleW(nullptr), nullptr);
    if (!owner) {
        std::printf("SKIP: no owner window\n");
        return 0;
    }

    nc::ChatPanel panel;
    if (!panel.create(owner, L"")) {
        std::printf("SKIP: ChatPanel::create failed\n");
        return 0;
    }
    const RECT bounds{0, 0, 900, 600};
    panel.reposition(bounds);

    // ---- seed: 12 user/assistant pairs ------------------------------------
    nc::AiEvent answer = textEvent(utf8(L""));
    for (int i = 0; i < 12; ++i) {
        panel.userMessageForTest(userSeed(i));
        answer.text = utf8(answerSeed(i));
        panel.aiEventsForTest({answer});
    }

    // ---- stream: 300 chunks over ~12 s of wall time, one drain each -------
    std::wstring chunk[6] = {
        L"接下来按顺序过一遍每个检查点：",
        L"\n\n```python\nresult = [line for line in lines if line.strip()]\n```\n\n",
        L"这里的列表推导式会一次性把所有行读进内存，文件很大时建议改成生成器，",
        L"并且注意编码参数要显式传给 open()，否则 Windows 上默认是本地代码页。",
        L"\n\n最后，把结果写回时保留原始换行符，避免 diff 出现全文件改动。",
        L"如果还有其它调用方依赖旧的返回值形状，记得同步更新它们的类型标注。",
    };
    const long long cpuBefore = cpuMicros();
    const ULONGLONG wallBefore = GetTickCount64();
    const int layoutsBefore = nc::chatMarkdownLayouts();
    for (int i = 0; i < 300; ++i) {
        panel.aiEventsForTest({textEvent(utf8(chunk[i % 6]))});
        Sleep(30);  // realistic SSE chunk cadence
    }
    // End the turn the way the worker does: one final event that completes the
    // message (Error/Done both do; Error avoids the session-file side effect).
    nc::AiEvent endEvent;
    endEvent.kind = nc::AiEventKind::Error;
    endEvent.text = "";
    panel.aiEventsForTest({endEvent});
    const long long cpuAfter = cpuMicros();
    const ULONGLONG wallAfter = GetTickCount64();
    const int layoutsAfter = nc::chatMarkdownLayouts();

    std::printf("  streaming turn (300 chunks, 12 seeded pairs, ~30 KB reply):\n");
    std::printf("    markdown layout passes = %d\n", layoutsAfter - layoutsBefore);
    std::printf("    cpu time               = %.0f ms\n", (cpuAfter - cpuBefore) / 1000.0);
    std::printf("    wall time              = %.0f ms\n", (wallAfter - wallBefore) / 1.0);

    // ---- invariant: fast-path geometry == fresh full rebuild --------------
    const std::vector<std::pair<int, int>> streamed = panel.messageSpansForTest();
    panel.relayoutMessagesForTest();
    const std::vector<std::pair<int, int>> rebuilt = panel.messageSpansForTest();
    bool identical = streamed.size() == rebuilt.size();
    for (size_t i = 0; identical && i < streamed.size(); ++i) {
        identical = streamed[i].first == rebuilt[i].first &&
                    streamed[i].second == rebuilt[i].second;
    }
    std::printf("    spans match full rebuild = %s (%zu messages)\n",
                identical ? "yes" : "NO", streamed.size());

    std::printf("done\n");
    return identical ? 0 : 1;
}
