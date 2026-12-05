// NightCode - KanadeAI chat session store (Copilot-style history).
//
// VS Code's Copilot Chat keeps a list of chat sessions per workspace: the title is
// derived from the first request, the list is ordered by recency, sessions can be
// reopened from a picker, deleted, and renamed. NightCode persisted a single
// "newest wins" session before; this module owns the whole store so the panel only
// asks for a list and acts on one entry.
//
// It is deliberately Win32-free apart from the directory probe (which uses the
// same AppData-then-exe fallback as models.json), so the ordering, title and
// delete/rename rules can be unit tested (tests/chatsessions_test.cpp).
#pragma once

#include <string>
#include <vector>

namespace nc {

struct ChatSessionEntry {
    std::wstring id;        // file stem, stable across saves
    std::wstring title;     // derived from the first user message
    std::wstring path;      // absolute file path
    long long updated = 0;  // FILETIME ticks of the last save
    int messageCount = 0;
};

class ChatSessionStore {
public:
    // Directory the sessions live in. Probes %APPDATA%\NightCode\sessions, then
    // %LOCALAPPDATA%, then %USERPROFILE%\.nightcode, then `<exe>\sessions`, and
    // returns the first one that accepts a write (the agent sandbox denies AppData).
    static const std::wstring &directory();

    // Re-reads the directory, newest first, at most `limit` entries.
    void refresh(size_t limit = 50);
    const std::vector<ChatSessionEntry> &entries() const { return entries_; }

    // Removes one session file. Returns false when it could not be deleted (or
    // does not exist), leaving the list unchanged.
    bool remove(const std::wstring &id);

    // True when a session with that id exists in the last refresh().
    bool contains(const std::wstring &id) const;

    // The newest session's id, or empty when there is none.
    std::wstring newestId() const;

    // Title rules: the first user line, whitespace collapsed, cut to 60 chars with
    // an ellipsis. Falls back to `fallback` when the text is empty.
    static std::wstring deriveTitle(const std::wstring &firstUserMessage,
                                    const wchar_t *fallback);

    // A stable id from a FILETIME tick count: `session-<ticks>`.
    static std::wstring newId(long long ticks);

    // Path for an id, inside directory().
    static std::wstring pathForId(const std::wstring &id);

private:
    std::vector<ChatSessionEntry> entries_;
};

}  // namespace nc
