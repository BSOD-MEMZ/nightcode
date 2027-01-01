// KanadeAI backend model + tool tests. No network, no window: the SSE parser,
// edit semantics and workspace tools are exercised directly.
// deps: context.cpp applypatch.cpp glob.cpp todolist.cpp terminal.cpp extensions.cpp settings.cpp editreview.cpp diff.cpp
#include "../src/ai.hpp"
#include "../src/terminal.hpp"
#include "../src/json.hpp"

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

// A host that answers ask_user_question without a window, so the tool's
// multi_select/description plumbing is testable: it records what the worker
// asked for and returns a fixed pick set.
class ScriptedAskHost : public nc::AiHost {
public:
    std::vector<std::wstring> options;
    std::vector<std::wstring> descriptions;
    bool multiSelect = false;
    std::vector<int> answer;

    std::wstring workspaceRoot() const override { return L"."; }
    std::wstring activeFile() const override { return L""; }
    std::string activeSelection() const override { return {}; }
    bool readOpenDocument(const std::wstring &, std::string &) const override { return false; }
    bool replaceOpenDocument(const std::wstring &, const std::string &) override { return false; }
    std::string diagnostics() const override { return {}; }
    bool confirm(const std::wstring &, const std::wstring &) override { return true; }
    bool applySelectionEdit(const std::string &) override { return false; }

    bool askChoices(const std::wstring &, const std::wstring &,
                    const std::vector<std::wstring> &labels,
                    const std::vector<std::wstring> &optionDescriptions, bool multi,
                    std::vector<int> &chosen) override {
        options = labels;
        descriptions = optionDescriptions;
        multiSelect = multi;
        chosen = answer;
        return true;
    }
};

// Every JSON-Schema array must describe its elements with one schema object.
// The provider rejects the request with HTTP 400 when `items` is an array; the
// todo_write schema shipped that way and broke every KanadeAI turn.
bool arrayItemsAreSchemas(const nc::Json &node, std::string &bad) {
    if (node.isObject()) {
        const nc::Json *type = node.find("type");
        const nc::Json *items = node.find("items");
        if (type && type->asString() == "array") {
            if (!items || !items->isObject()) {
                bad = "array property has no object items schema";
                return false;
            }
        }
        if (items && items->isArray()) {
            bad = "items is an array";
            return false;
        }
        for (const auto &entry : node.objectValue) {
            if (!arrayItemsAreSchemas(entry.second, bad)) return false;
        }
    } else if (node.isArray()) {
        for (const nc::Json &value : node.arrayValue) {
            if (!arrayItemsAreSchemas(value, bad)) return false;
        }
    }
    return true;
}

}  // namespace

int main() {
    using namespace nc;

    // UTF-8 round trip.
    const std::string chinese = "你好，KanadeAI";
    check(narrowUtf8(widenUtf8(chinese)) == chinese, "UTF-8 round trip");
    check(widenUtf8("abc") == L"abc", "ASCII widen");

    // Tool schemas: the provider validates them before the model sees the turn.
    // `items` must be one schema object, never an array of schemas.
    {
        std::string error;
        Json schemas = Json::parse(aiToolSchemasJsonForTest(), &error);
        check(error.empty() && schemas.isArray() && !schemas.arrayValue.empty(),
              "tool schemas: parse");
        std::string bad;
        check(arrayItemsAreSchemas(schemas, bad), "tool schemas: arrays use object items");
        bool todoOk = false, askOk = false, webOk = false;
        for (const Json &tool : schemas.arrayValue) {
            const Json *function = tool.find("function");
            const Json *name = function ? function->find("name") : nullptr;
            const Json *parameters = function ? function->find("parameters") : nullptr;
            const Json *properties = parameters ? parameters->find("properties") : nullptr;
            if (!name || !properties) continue;
            if (name->asString() == "todo_write") {
                const Json *todos = properties->find("todos");
                const Json *items = todos ? todos->find("items") : nullptr;
                const Json *itemProperties = items ? items->find("properties") : nullptr;
                todoOk = items && items->isObject() && itemProperties &&
                         itemProperties->find("content") && itemProperties->find("status");
            } else if (name->asString() == "ask_user_question") {
                const Json *questions = properties->find("questions");
                const Json *items = questions ? questions->find("items") : nullptr;
                const Json *itemProperties = items ? items->find("properties") : nullptr;
                const Json *options = itemProperties ? itemProperties->find("options") : nullptr;
                const Json *optionItems = options ? options->find("items") : nullptr;
                askOk = items && items->isObject() && itemProperties &&
                        itemProperties->find("question") && optionItems && optionItems->isObject() &&
                        optionItems->find("properties");
            } else if (name->asString() == "web_search") {
                const Json *queries = properties->find("queries");
                const Json *items = queries ? queries->find("items") : nullptr;
                webOk = items && items->isObject() && items->find("type") &&
                        items->find("type")->asString() == "string";
            }
        }
        check(todoOk, "tool schemas: todo_write items is an object with content/status");
        check(askOk, "tool schemas: ask_user_question option items is an object");
        check(webOk, "tool schemas: web_search query items is a string schema");
    }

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

        // ---- glob -------------------------------------------------------
        const std::string globAll =
            aiExecuteToolForTest(workspace, "glob", "{\"pattern\":\"*.txt\"}");
        check(globAll.find("a.txt") != std::string::npos, "glob: basename match");
        check(globAll.find("b.txt") != std::string::npos, "glob: matches at depth");

        const std::string globAnchored =
            aiExecuteToolForTest(workspace, "glob", "{\"pattern\":\"sub/*.txt\"}");
        check(globAnchored.find("sub/b.txt") != std::string::npos, "glob: anchored match");
        check(globAnchored.find("a.txt") == std::string::npos, "glob: anchored excludes the root");

        const std::string globNone =
            aiExecuteToolForTest(workspace, "glob", "{\"pattern\":\"*.nomatch\"}");
        check(globNone.find("No files matched") != std::string::npos, "glob: reports no match");

        const std::string globEscape =
            aiExecuteToolForTest(workspace, "glob", "{\"pattern\":\"../*\"}");
        check(globEscape.rfind("Error:", 0) == 0, "glob: rejects a path escape");

        // ---- apply_patch ------------------------------------------------
        // a.txt currently holds "hi\r\nworld\r\n" (the edit_file probe above), so
        // the hunk has to quote what is really there.
        const std::string patched = aiExecuteToolForTest(
            workspace, "apply_patch",
            "{\"input\":\"*** Begin Patch\\n*** Add File: patched/one.txt\\n+hello\\n"
            "*** Update File: a.txt\\n-hi\\n+HI\\n*** End Patch\\n\"}");
        check(patched.rfind("Error:", 0) != 0, "apply_patch: applies");
        check(readFile(root / "patched" / "one.txt") == "hello\n", "apply_patch: adds a file");
        check(patched.find("add patched/one.txt") != std::string::npos,
              "apply_patch: reports the add");
        check(readFile(root / "a.txt") == "HI\r\nworld\r\n",
              "apply_patch: keeps the CRLF endings");

        // A stale hunk rejects the whole patch, including the file it could have
        // added: that is the "checked first" promise.
        const std::string stale = aiExecuteToolForTest(
            workspace, "apply_patch",
            "{\"input\":\"*** Begin Patch\\n*** Add File: patched/two.txt\\n+x\\n"
            "*** Update File: a.txt\\n-not-there\\n+y\\n*** End Patch\\n\"}");
        check(stale.rfind("Error:", 0) == 0, "apply_patch: a stale hunk is rejected");
        check(!fs::exists(root / "patched" / "two.txt"),
              "apply_patch: a rejected patch writes nothing");

        const std::string patchEscape = aiExecuteToolForTest(
            workspace, "apply_patch",
            "{\"input\":\"*** Begin Patch\\n*** Add File: ../escaped.txt\\n+x\\n"
            "*** End Patch\\n\"}");
        check(patchEscape.rfind("Error:", 0) == 0, "apply_patch: rejects a path escape");
        check(!fs::exists(root.parent_path() / "escaped.txt"),
              "apply_patch: the escape writes nothing");

        // ---- todo_write -------------------------------------------------
        const std::string todos = aiExecuteToolForTest(
            workspace, "todo_write",
            "{\"todos\":[{\"content\":\"first\",\"status\":\"completed\"},"
            "{\"content\":\"second\",\"status\":\"in_progress\"}]}");
        check(todos.find("0 pending, 1 in progress, 1 completed") != std::string::npos,
              "todo_write: counts the statuses");
        check(nc::aiLatestTodoMarkdown().find("second") != std::string::npos,
              "todo_write: keeps the latest list");
        const std::string badTodos = aiExecuteToolForTest(
            workspace, "todo_write",
            "{\"todos\":[{\"content\":\"a\",\"status\":\"in_progress\"},"
            "{\"content\":\"b\",\"status\":\"in_progress\"}]}");
        check(badTodos.rfind("Error:", 0) == 0, "todo_write: rejects two in_progress items");

        // ---- ask_user_question without a host ---------------------------
        const std::string asked = aiExecuteToolForTest(
            workspace, "ask_user_question", "{\"questions\":[{\"question\":\"which?\"}]}");
        check(asked.find("No answer") != std::string::npos,
              "ask_user_question: degrades without a host");

        // ---- ask_user_question with multi_select + descriptions ----------
        {
            ScriptedAskHost host;
            host.answer = {0, 2};
            const std::string result = nc::aiExecuteToolForTest(
                workspace, "ask_user_question",
                "{\"questions\":[{\"question\":\"which checks?\",\"multi_select\":true,"
                "\"options\":[{\"label\":\"rebuild\",\"description\":\"slow\"},"
                "{\"label\":\"lint\",\"description\":\"fast\"},"
                "{\"label\":\"test\",\"description\":\"slower\"}]}]}",
                &host);
            check(host.multiSelect, "ask_user_question: multi_select reaches the host");
            check(host.options.size() == 3, "ask_user_question: every option is sent");
            check(host.descriptions.size() == 3 && host.descriptions[0] == L"slow",
                  "ask_user_question: option descriptions reach the host");
            check(result.find("rebuild") != std::string::npos &&
                      result.find("test") != std::string::npos,
                  "ask_user_question: every selected label is reported");
            check(result.find("lint") == std::string::npos,
                  "ask_user_question: an unselected label is not reported");
            check(result.rfind("Answers:", 0) == 0,
                  "ask_user_question: a multi-select answer is labelled plural");
        }

        // ---- background jobs --------------------------------------------
        const std::string started = aiExecuteToolForTest(
            workspace, "run_command",
            "{\"command\":\"echo background-ok\",\"run_in_background\":true}");
        check(started.find("Started") != std::string::npos, "run_command: starts a background job");
        const std::string jobList =
            aiExecuteToolForTest(workspace, "job_list", "{}");
        check(jobList.find("background-ok") != std::string::npos, "job_list: lists the job");
        const std::string killed = aiExecuteToolForTest(workspace, "job_kill", "{}");
        check(killed.find("Stopped") != std::string::npos, "job_kill: stops the jobs");

        // ---- read_image -------------------------------------------------
        // A 1x1 PNG is enough to prove the format sniffing and the base64 path.
        const unsigned char kPng[] = {
            0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0x00, 0x00, 0x00, 0x0D, 0x49, 0x48,
            0x44, 0x52, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x01, 0x08, 0x06, 0x00, 0x00,
            0x00, 0x1F, 0x15, 0xC4, 0x89, 0x00, 0x00, 0x00, 0x0A, 0x49, 0x44, 0x41, 0x54, 0x78,
            0x9C, 0x63, 0x00, 0x01, 0x00, 0x00, 0x05, 0x00, 0x01, 0x0D, 0x0A, 0x2D, 0xB4, 0x00,
            0x00, 0x00, 0x00, 0x49, 0x45, 0x4E, 0x44, 0xAE, 0x42, 0x60, 0x82};
        {
            std::ofstream file(root / "pixel.png", std::ios::binary | std::ios::trunc);
            file.write(reinterpret_cast<const char *>(kPng), sizeof(kPng));
        }
        nc::AiImage image;
        const std::string imageResult = nc::aiExecuteImageToolForTest(
            workspace, "read_image", "{\"path\":\"pixel.png\"}", image);
        check(imageResult.rfind("Error:", 0) != 0, "read_image: reads a PNG");
        check(image.mediaType == "image/png", "read_image: sniffs the media type");
        check(!image.base64.empty(), "read_image: returns base64 data");

        nc::AiImage notImage;
        const std::string notImageResult = nc::aiExecuteImageToolForTest(
            workspace, "read_image", "{\"path\":\"a.txt\"}", notImage);
        check(notImageResult.rfind("Error:", 0) == 0, "read_image: rejects a text file");
        check(notImage.base64.empty(), "read_image: no image data for a text file");

        // ---- persistent terminals ---------------------------------------
        // These need ConPTY, which every supported Windows has; skip rather than
        // fail on a host without it.
        if (nc::Terminal::available()) {
            const std::string opened =
                aiExecuteToolForTest(workspace, "terminal_open", "{}");
            check(opened.find("Opened term-") != std::string::npos,
                  "terminal_open: creates a session");
            // The id is assigned in creation order, so the first one is "term-1"
            // only if nothing opened a terminal earlier in this process.
            const std::string listed =
                aiExecuteToolForTest(workspace, "terminal_list", "{}");
            check(listed.find("term-") != std::string::npos, "terminal_list: lists it");

            std::string id;
            {
                const size_t at = opened.find("Opened ");
                if (at != std::string::npos) {
                    const size_t end = opened.find('.', at);
                    id = opened.substr(at + 7, end == std::string::npos ? std::string::npos
                                                                       : end - at - 7);
                }
            }
            check(!id.empty(), "terminal_open: reports an id");
            if (!id.empty()) {
                const std::string sent = aiExecuteToolForTest(
                    workspace, "terminal_send",
                    "{\"terminal_id\":\"" + id + "\",\"text\":\"echo terminal-ok\"}");
                check(sent.rfind("Error:", 0) != 0, "terminal_send: types into the shell");
                const std::string closed = aiExecuteToolForTest(
                    workspace, "terminal_close", "{\"terminal_id\":\"" + id + "\"}");
                check(closed.find("Closed") != std::string::npos, "terminal_close: closes it");
                const std::string missing = aiExecuteToolForTest(
                    workspace, "terminal_read", "{\"terminal_id\":\"term-999\"}");
                check(missing.rfind("Error:", 0) == 0,
                      "terminal_read: rejects an unknown terminal");
            }
        }
    }

    fs::remove_all(root, ec);

    if (failures == 0) {
        std::printf("ai_test: all checks passed\n");
        return 0;
    }
    std::printf("ai_test: %d failure(s)\n", failures);
    return 1;
}
