// Included in the shell's anonymous namespace. Command names and picker order:
// extensions/git/{package.nls.json,src/commands.ts} (VS Code 1.104.0).
namespace gitUi {
using nc::Str;
using nc::T;
using nc::InfobarSeverity;

enum Command {
    Clone = 3000, CloneRecursive, AddRemote, RemoveRemote, RenameRemote, SetRemoteUrl, FetchAll,
    Stash, StashUntracked, StashStaged, StashView, StashApply, ApplyLatest, StashPop, PopLatest,
    StashDrop, End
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
    {StashDrop, Str::GitStashDrop, L""}
};

void addCommands(std::vector<nc::PaletteItem> &items) {
    for (const auto &action : actions) {
        nc::PaletteItem item;
        item.command = action.command;
        item.label = action.label;
        item.category = Str::GitCategory;
        items.push_back(std::move(item));
    }
}

void showMenu(RECT anchor) {
    std::vector<nc::MenuItem> items;
    for (const auto &action : actions) {
        if (action.command == AddRemote || action.command == Stash) items.push_back({0, L"", L""});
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

void run(int command) {
    if (command == Clone || command == CloneRecursive) return cloneRepository(command == CloneRecursive);
    const auto repo = scmRepositoryRoot();
    if (repo.empty()) return notify(InfobarSeverity::Error, T(Str::GitNoRepo));
    if (command == FetchAll) return startTransfer(repo);
    if (command >= AddRemote && command <= SetRemoteUrl) return editRemote(repo, command);
    if (command >= Stash && command <= StashStaged) return createStash(repo, command);
    pickStash(repo, command);
}
} // namespace gitUi
