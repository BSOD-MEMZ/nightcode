// Included in the shell's anonymous namespace. Command names and picker order:
// extensions/git/{package.nls.json,src/commands.ts} (VS Code 1.104.0).
namespace gitUi {
using nc::Str;
using nc::T;
using nc::InfobarSeverity;

enum Command {
    Clone = 3000, CloneRecursive, AddRemote, RemoveRemote, RenameRemote, SetRemoteUrl, FetchAll,
    Stash, StashUntracked, StashStaged, StashView, StashApply, ApplyLatest, StashPop, PopLatest,
    StashDrop, ShowLineBlame, LoadMoreCommits,
    MergeAcceptCurrent, MergeAcceptIncoming, MergeAcceptBoth,
    MergeAcceptAllCurrent, MergeAcceptAllIncoming, MergeAcceptAllBoth,
    MergeNextConflict, MergePrevConflict, End
};

constexpr MenuEntry actions[] = {
    {Clone, Str::GitClone, L""}, {CloneRecursive, Str::GitCloneRecursive, L""},
    {AddRemote, Str::GitAddRemote, L""}, {RemoveRemote, Str::GitRemoveRemote, L""},
    {RenameRemote, Str::GitRenameRemote, L""}, {SetRemoteUrl, Str::GitSetRemoteUrl, L""},
    {FetchAll, Str::GitFetchAll, L""},
    {Stash, Str::GitStash, L""}, {StashUntracked, Str::GitStashUntracked, L""},
    {StashStaged, Str::GitStashStaged, L""}, {StashView, Str::GitStashView, L""},
    {StashApply, Str::GitStashApply, L""}, {ApplyLatest, Str::GitStashApplyLatest, L""},
    {StashPop, Str::GitStashPop, L""}, {PopLatest, Str::GitStashPopLatest, L""},
    {StashDrop, Str::GitStashDrop, L""},
    {ShowLineBlame, Str::GitShowLineBlame, L""},
    {LoadMoreCommits, Str::GitLoadMoreCommits, L""}
};

constexpr MenuEntry mergeActions[] = {
    {MergeAcceptCurrent, Str::MergeAcceptCurrent, L""},
    {MergeAcceptIncoming, Str::MergeAcceptIncoming, L""},
    {MergeAcceptBoth, Str::MergeAcceptBoth, L""},
    {MergeAcceptAllCurrent, Str::MergeAcceptAllCurrent, L""},
    {MergeAcceptAllIncoming, Str::MergeAcceptAllIncoming, L""},
    {MergeAcceptAllBoth, Str::MergeAcceptAllBoth, L""},
    {MergeNextConflict, Str::MergeNextConflict, L""},
    {MergePrevConflict, Str::MergePrevConflict, L""}
};

void addCommands(std::vector<nc::PaletteItem> &items) {
    for (const auto &action : actions) {
        nc::PaletteItem item;
        item.command = action.command;
        item.label = action.label;
        item.category = Str::GitCategory;
        items.push_back(std::move(item));
    }
    for (const auto &action : mergeActions) {
        nc::PaletteItem item;
        item.command = action.command;
        item.label = action.label;
        item.category = Str::MergeConflictCategory;
        items.push_back(std::move(item));
    }
}

void showMenu(RECT anchor) {
    std::vector<nc::MenuItem> items;
    for (const auto &action : actions) {
        if (action.command == AddRemote || action.command == Stash || action.command == ShowLineBlame)
            items.push_back({0, L"", L""});
        items.push_back({action.command, T(action.label), L""});
    }
    POINT point{anchor.left, anchor.bottom};
    ClientToScreen(g_main, &point);
    const int id = nc::showMenuPopup(g_main, point.x, point.y, items.data(),
                                     static_cast<int>(items.size()), g_theme);
    if (id) executeCommand(id);
}

void input(Str prompt, std::function<void(std::wstring)> submit, bool optional = false) {
    if (!ensurePalette()) return;
    g_paletteMode = PaletteChoice;
    g_palette.setPrefix(L"");
    g_palette.setPlaceholder(T(prompt));
    g_palette.setInputHandler([optional, submit = std::move(submit)](std::wstring value) {
        value.erase(0, value.find_first_not_of(L" \t\r\n"));
        value.erase(value.find_last_not_of(L" \t\r\n") + 1);
        if (optional || !value.empty()) submit(std::move(value));
    });
    showPalette();
}

// Only git.exe and its configured helper handle authentication. Don't echo URLs
// (including Git's own stderr) or fetch implicitly when a remote is added.
struct Transfer {
    nc::GitResult result;
    std::wstring path;
    bool clone = false;
};
std::future<Transfer> transfer;
constexpr UINT_PTR transferTimer = 0x474954;

void finishTransfer() {
    if (!transfer.valid() || !IsWindowEnabled(g_main) || g_palette.visible() ||
        transfer.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    KillTimer(g_main, transferTimer);
    const auto done = transfer.get();
    if (!done.result.ok) {
        notify(InfobarSeverity::Error, done.result.error.empty()
            ? T(done.clone ? Str::GitCloneError : Str::GitFetchError) : done.result.error);
        return;
    }
    if (!done.clone) {
        if (done.path == scmRepositoryRoot()) refreshSourceControlView();
        return;
    }
    const int picked = showDialog(T(Str::GitOpenClone), done.path, nc::DialogIcon::Info,
        {{T(Str::GitOpen), IDYES, true, false}, {T(Str::GitOpenNew), IDNO, false, false},
         {T(Str::Cancel), IDCANCEL, false, true}}, IDYES, IDCANCEL);
    if (picked == IDYES) openWorkspaceFolder(done.path);
    if (picked == IDNO) {
        wchar_t exe[MAX_PATH]{};
        const DWORD length = GetModuleFileNameW(nullptr, exe, MAX_PATH);
        const std::wstring args = L"\"" + done.path + L"\"";
        if (!length || length >= MAX_PATH || reinterpret_cast<INT_PTR>(ShellExecuteW(
                g_main, L"open", exe, args.c_str(), nullptr, SW_SHOWNORMAL)) <= 32)
            notify(InfobarSeverity::Error, T(Str::GitOpenError));
    }
}

void startTransfer(std::wstring directory, std::wstring url = {}, bool recursive = false) {
    if (transfer.valid()) return notify(InfobarSeverity::Info, T(Str::GitBusy));
    const bool clone = !url.empty();
    if (!SetTimer(g_main, transferTimer, 150, nullptr))
        return notify(InfobarSeverity::Error, T(clone ? Str::GitCloneError : Str::GitFetchError));
    notify(InfobarSeverity::Info, T(clone ? Str::GitOpeningClone : Str::GitFetching));
    transfer = std::async(std::launch::async, [directory, url = std::move(url), recursive, clone] {
        Transfer done;
        done.clone = clone;
        done.path = directory;
        done.result = clone ? nc::gitClone(url, directory, &done.path, recursive) : nc::gitFetch(directory);
        done.result.output.clear();
        return done;
    });
}

void cloneRepository(bool recursive) {
    input(Str::GitSourceUrl, [recursive](std::wstring url) {
        if (url.starts_with(L"git clone ")) url.erase(0, 10);
        url.erase(0, url.find_first_not_of(L" \t"));
        if (url.empty()) return;
        const auto folder = pickFolderPath(T(Str::GitClone), T(Str::GitDestination));
        if (!folder.empty()) startTransfer(folder, std::move(url), recursive);
    });
}

void editRemote(const std::wstring &repo, int command) {
    if (command == AddRemote) {
        input(Str::GitSourceUrl, [repo](std::wstring url) {
            input(Str::GitRemoteName, [repo, url = std::move(url)](std::wstring name) {
                scmRunAndReload(nc::gitAddRemote(repo, name, url), T(Str::GitRemoteSaved));
            });
        });
        return;
    }
    std::wstring error;
    const auto names = nc::gitRemotes(repo, &error);
    if (names.empty()) return notify(InfobarSeverity::Error, error.empty() ? T(Str::GitNoRemotes) : error);
    std::vector<ChoiceQuickPickRow> rows;
    for (const auto &name : names) {
        rows.push_back({name, {}, [repo, name, command] {
            if (command == RemoveRemote) {
                if (confirmAction(T(Str::GitConfirmRemove) + (L"\n" + name), T(Str::GitRemoveRemote),
                                  nc::DialogIcon::Warning))
                    scmRunAndReload(nc::gitRemoveRemote(repo, name), T(Str::GitRemoteSaved));
                return;
            }
            input(command == RenameRemote ? Str::GitRemoteName : Str::GitSourceUrl,
                  [repo, name, command](std::wstring value) {
                scmRunAndReload(command == RenameRemote ? nc::gitRenameRemote(repo, name, value)
                                                        : nc::gitSetRemoteUrl(repo, name, value),
                                T(Str::GitRemoteSaved));
            });
        }});
    }
    showChoiceQuickPick(T(Str::GitPickRemote), std::move(rows));
}

void stashResult(const nc::GitResult &result) {
    // A failed pop can still have changed the working tree (conflicts).
    checkDiskChanges();
    scmRunAndReload(result, nullptr);
    if (result.ok && !result.output.empty()) {
        const auto first = result.output.substr(0, result.output.find_first_of("\r\n"));
        if (!first.empty()) notify(InfobarSeverity::Info, widen(first));
    }
}

void createStash(const std::wstring &repo, int command) {
    std::vector<int> dirty;
    for (size_t i = 0; i < g_tabs.size(); ++i) {
        if (g_tabs[i].dirty && !timelineRelativePath(repo, g_tabs[i].path).empty())
            dirty.push_back(static_cast<int>(i));
    }
    if (!dirty.empty()) {
        const int save = showDialog(T(Str::GitStashDirty), L"", nc::DialogIcon::Warning,
            {{T(Str::GitSaveStash), IDYES, true, false}, {T(Str::GitStashAnyway), IDNO, false, false},
             {T(Str::Cancel), IDCANCEL, false, true}}, IDYES, IDCANCEL);
        if (save == IDCANCEL) return;
        // A queued format-on-save is not a completed disk write.
        if (save == IDYES) for (int i : dirty) if (!saveTabNow(i, false)) return;
    }
    const bool staged = command == StashStaged, untracked = command == StashUntracked;
    std::wstring error;
    const auto changes = nc::scmChanges(repo, &error);
    if (!error.empty()) return notify(InfobarSeverity::Error, error);
    if (std::none_of(changes.begin(), changes.end(), [=](const nc::ScmChange &file) {
        return staged ? file.staged() : untracked || !file.untracked();
    })) return notify(InfobarSeverity::Info, T(staged ? Str::GitNoStaged : Str::GitNoStashChanges));
    input(Str::GitStashMessage, [repo, staged, untracked](std::wstring message) {
        stashResult(nc::gitStashPush(repo, message, untracked, staged));
    }, true);
}

std::wstring stashLabel(const nc::GitStash &stash) {
    return L"#" + std::to_wstring(stash.index) + L": " + stash.description;
}

void useStash(const std::wstring &repo, int command, const nc::GitStash &stash) {
    switch (command) {
        case StashView:
            openMultiDiffTab(repo, widen(stash.hash), std::wstring(T(Str::GitCategory)) + L" " +
                T(Str::GitStash) + L" " + stashLabel(stash),
                stash.parents.size() == 3 ? widen(stash.parents[2]) : L"");
            break;
        case StashDrop:
            if (confirmAction(T(Str::GitDropConfirm) + (L"\n" + stashLabel(stash)),
                              T(Str::GitDrop), nc::DialogIcon::Warning))
                stashResult(nc::gitStashDrop(repo, stash));
            break;
        case StashApply: case ApplyLatest: stashResult(nc::gitStashApply(repo, stash)); break;
        case StashPop: case PopLatest: stashResult(nc::gitStashPop(repo, stash)); break;
    }
}

void pickStash(const std::wstring &repo, int command) {
    std::wstring error;
    const auto stashes = nc::gitStashes(repo, &error);
    if (!error.empty()) return notify(InfobarSeverity::Error, error);
    if (stashes.empty()) return notify(InfobarSeverity::Info, T(Str::GitNoStashes));
    if (command == ApplyLatest || command == PopLatest) return useStash(repo, command, stashes.front());
    std::vector<ChoiceQuickPickRow> rows;
    for (const auto &stash : stashes) {
        rows.push_back({stashLabel(stash) + L"  " + stash.branchName, {},
                        [repo, command, stash] { useStash(repo, command, stash); }});
    }
    const Str prompt = command == StashView ? Str::GitPickView : command == StashApply ? Str::GitPickApply
                     : command == StashDrop ? Str::GitPickDrop : Str::GitPickPop;
    showChoiceQuickPick(T(prompt), std::move(rows));
}

uint64_t blameGen = 0;

void showLineBlame(const std::wstring &repo) {
    if (!g_editor || g_activeTab < 0 || g_activeTab >= static_cast<int>(g_tabs.size()))
        return notify(InfobarSeverity::Info, T(Str::GitBlameNoFile));
    const std::wstring rel = timelineRelativePath(repo, g_tabs[static_cast<size_t>(g_activeTab)].path);
    if (rel.empty()) return notify(InfobarSeverity::Info, T(Str::GitBlameNoFile));
    const auto pos = static_cast<Sci_Position>(SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0));
    const int line = static_cast<int>(SendMessageW(g_editor, SCI_LINEFROMPOSITION, static_cast<WPARAM>(pos), 0)) + 1;
    const uint64_t gen = ++blameGen;
    std::thread([repo, rel, line, gen] {
        std::wstring error;
        auto blames = nc::gitBlame(repo, rel, &error);
        postToUiThread([repo, line, gen, error = std::move(error), blames = std::move(blames)] {
            if (gen != blameGen) return;
            if (!error.empty()) return notify(InfobarSeverity::Error, error);
            const nc::GitBlame *blame = nc::gitBlameAt(blames, line);
            if (!blame || blame->uncommitted())
                return notify(InfobarSeverity::Info, T(Str::GitBlameUncommitted));
            const std::wstring shortHash = widen(blame->hash.substr(0, 8));
            std::wstring label = blame->authorName;
            if (!blame->subject.empty()) {
                if (!label.empty()) label += L" \u2014 ";
                label += blame->subject;
            }
            const std::wstring fullHash = widen(blame->hash);
            const std::wstring placeholder = L"Line " + std::to_wstring(line) + L" \u00B7 " + shortHash;
            std::vector<ChoiceQuickPickRow> rows;
            rows.push_back({label, "git-commit", [repo, fullHash, shortHash] {
                openMultiDiffTab(repo, fullHash, shortHash, {});
            }});
            showChoiceQuickPick(placeholder, std::move(rows));
        });
    }).detach();
}

void runMergeConflict(int command) {
    if (!g_editor) return notify(InfobarSeverity::Info, T(Str::MergeNoConflicts));
    const auto length = static_cast<size_t>(SendMessageW(g_editor, SCI_GETLENGTH, 0, 0));
    std::string text(length, '\0');
    if (length > 0) {
        SendMessageW(g_editor, SCI_GETTEXT, static_cast<WPARAM>(length + 1),
                     reinterpret_cast<LPARAM>(text.data()));
    }
    const auto conflicts = nc::parseMergeConflicts(text);
    if (conflicts.empty()) return notify(InfobarSeverity::Info, T(Str::MergeNoConflicts));
    const auto pos = static_cast<size_t>(SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0));
    if (command == MergeNextConflict || command == MergePrevConflict) {
        size_t target = conflicts.front().start;
        if (command == MergeNextConflict) {
            bool found = false;
            for (const auto &c : conflicts) {
                if (c.start > pos) { target = c.start; found = true; break; }
            }
            if (!found) target = conflicts.front().start;
        } else {
            bool found = false;
            for (auto it = conflicts.rbegin(); it != conflicts.rend(); ++it) {
                if (it->start < pos) { target = it->start; found = true; break; }
            }
            if (!found) target = conflicts.back().start;
        }
        SendMessageW(g_editor, SCI_GOTOPOS, static_cast<WPARAM>(target), 0);
        SendMessageW(g_editor, SCI_SCROLLCARET, 0, 0);
        return;
    }
    const auto choice = (command == MergeAcceptCurrent || command == MergeAcceptAllCurrent)
        ? nc::MergeChoice::Current
        : (command == MergeAcceptIncoming || command == MergeAcceptAllIncoming)
            ? nc::MergeChoice::Incoming
            : nc::MergeChoice::Both;
    if (command >= MergeAcceptAllCurrent && command <= MergeAcceptAllBoth) {
        SendMessageW(g_editor, SCI_BEGINUNDOACTION, 0, 0);
        for (auto it = conflicts.rbegin(); it != conflicts.rend(); ++it) {
            const std::string rep = nc::mergeReplacement(text, *it, choice);
            SendMessageW(g_editor, SCI_SETTARGETRANGE, static_cast<WPARAM>(it->start),
                         static_cast<LPARAM>(it->end));
            SendMessageW(g_editor, SCI_REPLACETARGET, static_cast<WPARAM>(rep.size()),
                         reinterpret_cast<LPARAM>(rep.c_str()));
        }
        SendMessageW(g_editor, SCI_ENDUNDOACTION, 0, 0);
        refreshMergeConflictDecorations(g_editor);
        return;
    }
    const nc::MergeConflict *active = nullptr;
    for (const auto &c : conflicts) {
        if (pos >= c.start && pos <= c.end) { active = &c; break; }
    }
    if (!active) return notify(InfobarSeverity::Info, T(Str::MergeCursorNotInConflict));
    const std::string rep = nc::mergeReplacement(text, *active, choice);
    SendMessageW(g_editor, SCI_BEGINUNDOACTION, 0, 0);
    SendMessageW(g_editor, SCI_SETTARGETRANGE, static_cast<WPARAM>(active->start),
                 static_cast<LPARAM>(active->end));
    SendMessageW(g_editor, SCI_REPLACETARGET, static_cast<WPARAM>(rep.size()),
                 reinterpret_cast<LPARAM>(rep.c_str()));
    SendMessageW(g_editor, SCI_ENDUNDOACTION, 0, 0);
    refreshMergeConflictDecorations(g_editor);
}

void run(int command) {
    if (command >= MergeAcceptCurrent && command <= MergePrevConflict) return runMergeConflict(command);
    if (command == LoadMoreCommits) {
        const std::wstring repo = g_gitGraph.repo();
        if (repo.empty() || !g_gitGraph.hasMore()) return;
        const int skip = static_cast<int>(g_gitGraph.commits().size());
        // The next page must come from the same ref filter as the rows already
        // loaded, otherwise "Load More" jumps to the whole repository history.
        std::vector<std::wstring> revs = g_gitGraph.revs();
        std::thread([repo, skip, revs = std::move(revs)] {
            std::wstring error;
            auto page = nc::gitLog(repo, 300, &error, skip, revs);
            postToUiThread([repo, revs, error = std::move(error), page = std::move(page)]() mutable {
                if (!error.empty()) return notify(InfobarSeverity::Error, error);
                if (g_gitGraph.repo() != repo || g_gitGraph.revs() != revs) return;
                if (g_gitGraph.appendPage(std::move(page))) {
                    InvalidateRect(g_main, nullptr, FALSE);
                }
            });
        }).detach();
        return;
    }
    if (command == Clone || command == CloneRecursive) return cloneRepository(command == CloneRecursive);
    const auto repo = scmRepositoryRoot();
    if (repo.empty()) return notify(InfobarSeverity::Error, T(Str::GitNoRepo));
    if (command == ShowLineBlame) return showLineBlame(repo);
    if (command == FetchAll) return startTransfer(repo);
    if (command >= AddRemote && command <= SetRemoteUrl) return editRemote(repo, command);
    if (command >= Stash && command <= StashStaged) return createStash(repo, command);
    pickStash(repo, command);
}
} // namespace gitUi
