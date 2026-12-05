// Chat session store: title derivation, ordering and deletion.
//
// The store is what makes KanadeAI's history behave like Copilot Chat's: one entry
// per conversation, newest first, titled from the first request, reopenable and
// deletable. These checks cover the rules that do not need a window.
//
// deps: chatsessions.cpp

#include <cstdio>
#include <filesystem>
#include <string>

#include "../src/chatsessions.hpp"

namespace {

int g_failures = 0;

void check(bool condition, const char *what) {
    if (condition) return;
    std::printf("FAIL %s\n", what);
    ++g_failures;
}

void checkEqual(const std::wstring &actual, const std::wstring &expected, const char *what) {
    if (actual == expected) return;
    std::printf("FAIL %s: got \"%ls\" expected \"%ls\"\n", what, actual.c_str(),
                expected.c_str());
    ++g_failures;
}

void testTitleFromFirstLine() {
    checkEqual(nc::ChatSessionStore::deriveTitle(L"Fix the build", L"Chat"), L"Fix the build",
               "plain title");
    // Multi-line input: Copilot names a chat after its first line.
    checkEqual(nc::ChatSessionStore::deriveTitle(L"Explain scm.cpp\nand also main.cpp", L"Chat"),
               L"Explain scm.cpp", "first line only");
    // Runs of whitespace collapse, leading/trailing space is trimmed.
    checkEqual(nc::ChatSessionStore::deriveTitle(L"  tabs\t\t and   spaces  ", L"Chat"),
               L"tabs and spaces", "whitespace collapsed");
    // An empty prompt falls back to the caller's label.
    checkEqual(nc::ChatSessionStore::deriveTitle(L"   \n\n", L"Chat"), L"Chat", "empty fallback");
    checkEqual(nc::ChatSessionStore::deriveTitle(L"", L"New Chat"), L"New Chat", "blank fallback");
}

void testTitleTruncation() {
    std::wstring longText(120, L'a');
    const std::wstring title = nc::ChatSessionStore::deriveTitle(longText, L"Chat");
    check(title.size() == 60, "long title is 60 chars");
    check(title.back() == 0x2026, "long title ends with an ellipsis");
    checkEqual(title.substr(0, 59), std::wstring(59, L'a'), "long title keeps the prefix");
}

void testIds() {
    checkEqual(nc::ChatSessionStore::newId(12345), L"session-12345", "id from ticks");
    // Ids are distinct for distinct ticks (the panel relies on this to avoid
    // overwriting a session it just restored).
    check(nc::ChatSessionStore::newId(1) != nc::ChatSessionStore::newId(2), "ids differ");
    const std::wstring path = nc::ChatSessionStore::pathForId(L"session-1");
    check(path.size() > 13, "path is built");
    check(path.find(L"session-1.json") != std::wstring::npos, "path ends with the id + .json");
}

void testRefreshAndRemove() {
    using namespace nc;
    ChatSessionStore store;
    // Point the store at the directory the binary picks (AppData or the exe dir),
    // then write two sessions with known timestamps and check the ordering.
    const std::wstring dir = ChatSessionStore::directory();
    check(!dir.empty(), "a session directory resolves");

    auto writeSession = [&dir](const wchar_t *id, const wchar_t *title, long long updated) {
        const std::wstring path = dir + L"\\" + id + L".json";
        FILE *file = nullptr;
        if (_wfopen_s(&file, path.c_str(), L"w") != 0 || !file) return;
        std::fprintf(file,
                     "{\"version\":1,\"id\":\"%ls\",\"title\":\"%ls\",\"updated\":%lld,"
                     "\"mode\":0,\"messages\":[{\"role\":\"user\",\"text\":\"hi\"},"
                     "{\"role\":\"assistant\",\"text\":\"hello\"}]}\n",
                     id, title, updated);
        std::fclose(file);
    };
    writeSession(L"zz-test-older", L"Older chat", 1000);
    writeSession(L"zz-test-newer", L"Newer chat", 2000);

    store.refresh(50);
    bool sawOlder = false;
    bool sawNewer = false;
    size_t olderIndex = 0;
    size_t newerIndex = 0;
    for (size_t i = 0; i < store.entries().size(); ++i) {
        const ChatSessionEntry &entry = store.entries()[i];
        if (entry.id == L"zz-test-older") {
            sawOlder = true;
            olderIndex = i;
            checkEqual(entry.title, L"Older chat", "older title parsed");
            check(entry.messageCount == 2, "message count parsed");
        } else if (entry.id == L"zz-test-newer") {
            sawNewer = true;
            newerIndex = i;
            checkEqual(entry.title, L"Newer chat", "newer title parsed");
        }
    }
    check(sawOlder, "older session listed");
    check(sawNewer, "newer session listed");
    if (sawOlder && sawNewer) check(newerIndex < olderIndex, "newest session first");
    check(store.contains(L"zz-test-newer"), "contains reports an existing id");
    check(!store.contains(L"zz-test-missing"), "contains rejects an unknown id");

    // Deleting removes the file and the entry.
    check(store.remove(L"zz-test-newer"), "remove deletes a session");
    check(!store.contains(L"zz-test-newer"), "removed session leaves the list");
    check(!store.remove(L"zz-test-newer"), "removing twice fails");

    std::error_code ec;
    std::filesystem::remove(std::filesystem::path(dir + L"\\zz-test-older.json"), ec);
    store.refresh(50);
}

}  // namespace

int main() {
    testTitleFromFirstLine();
    testTitleTruncation();
    testIds();
    testRefreshAndRemove();
    if (g_failures == 0) {
        std::printf("chatsessions: all checks passed\n");
        return 0;
    }
    std::printf("chatsessions: %d failure(s)\n", g_failures);
    return 1;
}
