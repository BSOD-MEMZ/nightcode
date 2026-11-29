// KanadeAI backend model + tool tests. No network, no window: the SSE parser,
// edit semantics and workspace tools are exercised directly.
#include "../src/ai.hpp"

#include <windows.h>

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

namespace fs = std::filesystem;

int failures = 0;

void check(bool condition, const char *what) {
    if (!condition) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

void writeFile(const fs::path &path, const std::string &text) {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(text.data(), static_cast<std::streamsize>(text.size()));
}

std::string readFile(const fs::path &path) {
    std::ifstream file(path, std::ios::binary);
    return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
}

std::vector<std::string> collect(nc::SseParser &parser) {
    std::vector<std::string> events;
    std::string event;
    while (parser.next(event)) events.push_back(event);
    return events;
}

}  // namespace

int main() {
    using namespace nc;

    // UTF-8 round trip.
    const std::string chinese = "你好，KanadeAI";
    check(narrowUtf8(widenUtf8(chinese)) == chinese, "UTF-8 round trip");
    check(widenUtf8("abc") == L"abc", "ASCII widen");

    // SSE: arbitrary byte splits, CRLF and a [DONE] sentinel.
    {
        const std::string stream =
            "data: {\"a\":1}\r\n\r\n"
            "data: {\"b\":2}\r\n\r\n"
            "data: [DONE]\r\n\r\n";
        SseParser parser;
        std::vector<std::string> events;
        for (char c : stream) {
            parser.feed(&c, 1);
            for (const std::string &event : collect(parser)) events.push_back(event);
        }
        check(events.size() == 3, "SSE byte-split event count");
        check(events.size() == 3 && events[0] == "{\"a\":1}", "SSE first event");
        check(events.size() == 3 && events[1] == "{\"b\":2}", "SSE second event");
        check(events.size() == 3 && events[2] == "[DONE]", "SSE done sentinel");
    }

    // SSE: multi-line data is joined with '\n'; comments are ignored.
    {
        SseParser parser;
        parser.feed(": keepalive\ndata: first\ndata: second\n\n");
        std::vector<std::string> events = collect(parser);
        check(events.size() == 1, "SSE multi-line event count");
        check(events.size() == 1 && events[0] == "first\nsecond", "SSE multi-line join");
    }

    // SSE: a stream without a trailing blank line is flushed by finish().
    {
        SseParser parser;
        parser.feed("data: tail");
        check(collect(parser).empty(), "SSE waits for blank line");
        parser.finish();
        std::vector<std::string> events = collect(parser);
        check(events.size() == 1 && events[0] == "tail", "SSE finish flushes");
    }

    // Edit semantics: exact, ambiguous, missing, replace-all, CRLF tolerance.
    {
        std::string error;
        const std::string text = "alpha\nbeta\ngamma\n";
        check(applyStringReplacement(text, "beta", "BETA", false, error) ==
                  "alpha\nBETA\ngamma\n",
              "edit replaces one occurrence");
        check(error.empty(), "edit succeeds without error");
        check(applyStringReplacement("x x", "x", "y", false, error) == "x x",
              "ambiguous edit leaves content untouched");
        check(!error.empty(), "ambiguous edit reports an error");
        check(applyStringReplacement("x x", "x", "y", true, error) == "y y",
              "replace_all replaces every occurrence");
        error.clear();
        check(applyStringReplacement(text, "missing", "z", false, error) == text,
              "missing edit leaves content untouched");
        check(error.find("not found") != std::string::npos, "missing edit reports not found");

        const std::string crlf = "alpha\r\nbeta\r\ngamma\r\n";
        error.clear();
        check(applyStringReplacement(crlf, "alpha\nbeta", "ALPHA\nBETA", false, error) ==
                  "ALPHA\r\nBETA\r\ngamma\r\n",
              "LF old_string matches a CRLF file");
        check(error.empty(), "CRLF fallback has no error");
    }

    // Inline-chat fence extraction.
    {
        check(extractEditText("```cpp\nint x = 1;\n```") == "int x = 1;", "fence only");
        check(extractEditText("Here is the fix:\n```\nfoo();\n```\nDone.") == "foo();",
              "fence with short prose");
        check(extractEditText("  plain answer  ") == "plain answer", "plain answer trimmed");
    }

    // Tool summaries are what the chat tool row shows.
    {
        check(toolArgSummary("read_file", "{\"path\":\"src/main.cpp\"}") ==
                  "read_file \xC2\xB7 src/main.cpp",
              "read_file summary");
        check(toolArgSummary("run_command", "{\"command\":\"build.ps1 -Debug\"}") ==
                  "run_command \xC2\xB7 build.ps1 -Debug",
              "run_command summary");
        check(toolArgSummary("nope", "{}") == "nope", "unknown tool summary");
    }

    // Time context for the chat/inline prompt.
    {
        const std::wstring label = aiCurrentTimeLabel();
        check(label.find(L"UTC") != std::wstring::npos, "time label has a UTC offset");
        check(label.find(L"-") != std::wstring::npos, "time label has a date");
    }

    // System prompt names the workspace and the tool loop.
    {
        const std::string prompt = buildSystemPrompt("D:\\work", true);
        check(prompt.find("D:\\work") != std::string::npos, "prompt has workspace");
        check(prompt.find("edit_file") != std::string::npos, "prompt mentions edit_file");
        check(prompt.find("KanadeAI") != std::string::npos, "prompt has persona");
        const std::string plain = buildSystemPrompt("D:\\work", false);
        check(plain.find("不要调用工具") != std::string::npos, "plain prompt forbids tools");
    }

    check(aiProviderPresets().size() >= 5, "provider presets");
    const AiProviderPreset *deepseek = aiFindProviderPreset("deepseek");
    check(deepseek != nullptr && !deepseek->models.empty() &&
              deepseek->models.front().id == "deepseek-v4-pro",
          "DeepSeek V4 Pro preset");
    check(aiFindProviderPreset("claude") != nullptr && aiFindProviderPreset("openai") != nullptr &&
              aiFindProviderPreset("glm") != nullptr && aiFindProviderPreset("kimi") != nullptr,
          "Claude/OpenAI/GLM/Kimi presets");
    check(aiWireFromName("anthropic") == AiWire::Anthropic, "anthropic wire name");
    check(aiWireFromName("responses") == AiWire::Responses, "responses wire name");

    // Workspace tools against a real temporary directory.
    const fs::path root =
        fs::current_path() / "build" / ("ai-test-" + std::to_string(GetCurrentProcessId()));
    std::error_code ec;
    fs::remove_all(root, ec);
    fs::create_directories(root / "sub", ec);
    writeFile(root / "a.txt", "hello\r\nworld\r\n");
    writeFile(root / "sub" / "b.txt", "Hello world\nsecond line\n");
    const std::wstring workspace = root.wstring();

    {
        const std::string result =
            aiExecuteToolForTest(workspace, "read_file", "{\"path\":\"a.txt\"}");
        check(result.find("hello") != std::string::npos, "read_file returns content");

        const std::string missing =
            aiExecuteToolForTest(workspace, "read_file", "{\"path\":\"nope.txt\"}");
        check(missing.rfind("Error:", 0) == 0, "read_file reports a missing file");

        writeFile(root / "empty.txt", "");
        const std::string empty =
            aiExecuteToolForTest(workspace, "read_file", "{\"path\":\"empty.txt\"}");
        check(empty.find("empty file") != std::string::npos, "read_file handles an empty file");

        const std::string listing =
            aiExecuteToolForTest(workspace, "list_dir", "{\"path\":\".\"}");
        check(listing.find("sub/") != std::string::npos, "list_dir marks directories");
        check(listing.find("a.txt") != std::string::npos, "list_dir lists files");

        const std::string grep =
            aiExecuteToolForTest(workspace, "grep", "{\"pattern\":\"world\"}");
        check(grep.find("a.txt:2") != std::string::npos, "grep finds CRLF file");
        check(grep.find("sub/b.txt:1") != std::string::npos, "grep recurses");

        const std::string escaped =
            aiExecuteToolForTest(workspace, "read_file", "{\"path\":\"../outside.txt\"}");
        check(escaped.rfind("Error:", 0) == 0, "read_file rejects path escape");

        const std::string edit = aiExecuteToolForTest(
            workspace, "edit_file",
            "{\"path\":\"a.txt\",\"old_string\":\"hello\",\"new_string\":\"hi\"}");
        check(edit.rfind("Error:", 0) != 0, "edit_file succeeds");
        check(readFile(root / "a.txt") == "hi\r\nworld\r\n", "edit_file writes CRLF content");

        const std::string write = aiExecuteToolForTest(
            workspace, "write_file",
            "{\"path\":\"sub/new.txt\",\"content\":\"created\\n\"}");
        check(write.rfind("Error:", 0) != 0, "write_file succeeds");
        check(readFile(root / "sub" / "new.txt") == "created\n", "write_file content");

        const std::string command =
            aiExecuteToolForTest(workspace, "run_command", "{\"command\":\"echo kanade\"}");
        check(command.find("kanade") != std::string::npos, "run_command captures output");
        check(command.find("exit code: 0") != std::string::npos, "run_command reports exit code");

        const std::string blocked =
            aiExecuteToolForTest(workspace, "write_file", "{\"path\":\"x.txt\",\"content\":\"x\"}");
        check(blocked.rfind("Error:", 0) != 0, "write_file to a new root file succeeds");

        const std::string diagnostics =
            aiExecuteToolForTest(workspace, "get_diagnostics", "{}");
        check(diagnostics.find("No diagnostics") != std::string::npos,
              "diagnostics without a host is empty");
    }

    fs::remove_all(root, ec);

    if (failures == 0) {
        std::printf("ai_test: all checks passed\n");
        return 0;
    }
    std::printf("ai_test: %d failure(s)\n", failures);
    return 1;
}
