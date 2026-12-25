// Included after the editor/model helpers in main.cpp. Keep the LSP transport
// free of HWNDs: all model mutations and approval dialogs run on the UI thread.
void syncPendingDocument() {
    if (!g_lspReady || !g_editor || !lspHandlesPath(g_filePath)) return;
    auto *tab = searchEditor(g_filePath);
    if (!tab || visibleViewForTab(*tab) != g_editor) return;
    if (g_lsp.documentVersion(tab->path) < 0)
        g_lsp.didOpen(tab->path, nc::language(tab->language).vscodeId, editorText(g_editor));
    else if (tab->lspModified) g_lsp.didChange(tab->path, editorText(g_editor));
    tab->lspModified = false;
}

bool activeLspRevision(const std::wstring &path, int version) {
    const Tab *tab = searchEditor(path);
    return tab && visibleViewForTab(*tab) == g_editor && !tab->lspModified && version >= 0 &&
           g_lsp.documentVersion(path) == version;
}

void applyModelChanges(HWND editor, const std::vector<nc::ModelChange> &changes) {
    if (changes.empty()) return;
    SendMessageW(editor, SCI_BEGINUNDOACTION, 0, 0);
    for (const auto &change : changes) {
        SendMessageW(editor, SCI_SETTARGETRANGE, change.start, change.end);
        SendMessageW(editor, SCI_REPLACETARGET, change.text.size(), reinterpret_cast<LPARAM>(change.text.data()));
    }
    SendMessageW(editor, SCI_ENDUNDOACTION, 0, 0);
}

// Only existing text resources in the workspace or already opened by the user.
// A server-initiated applyEdit must be explicitly approved even for the active tab.
bool applyWorkspaceChanges(const std::vector<nc::LspRenameEdit> &edits, bool serverRequest) {
    if (edits.empty() || !g_lsp.editsCurrent(edits)) return false;
    struct Target {
        std::wstring path;
        uint64_t tabId = 0;
        std::vector<nc::LspTextEdit> edits;
        std::vector<nc::ModelChange> plan;
    };
    std::vector<Target> targets;
    std::error_code ec;
    const auto root = fs::weakly_canonical(g_rootDir, ec);
    if (ec) return false;
    for (const auto &e : edits) {
        const auto path = fs::canonical(e.path, ec);
        if (ec || !fs::is_regular_file(path, ec) || ec || isBinaryExtension(e.path) || isImageViewerPath(e.path)) return false;
        auto *tab = searchEditor(e.path);
        if (!tab) {
            auto relative = path.lexically_relative(root);
            if (g_rootDir.empty() || relative.empty() || *relative.begin() == L"..") return false;
        }
        const auto file = tab ? tab->path : path.wstring();
        auto it = std::find_if(targets.begin(), targets.end(), [&](const auto &t) {
            return _wcsicmp(t.path.c_str(), file.c_str()) == 0;
        });
        if (it == targets.end()) {
            targets.push_back({file});
            it = targets.end() - 1;
        }
        it->edits.push_back({e.startLine, e.startChar, e.endLine, e.endChar, e.newText});
    }
    if (serverRequest || targets.size() != 1 || _wcsicmp(targets[0].path.c_str(), g_filePath.c_str())) {
        std::wstring detail;
        for (const auto &t : targets) {
            if (detail.size() > 320) { detail += L"…"; break; }
            detail += t.path + L"\n";
        }
        if (g_dialog.visible() || showDialog(nc::T(nc::Str::LspApplyPrompt), detail, nc::DialogIcon::Info,
                {{nc::T(nc::Str::LspApply), IDYES, true, false}, {nc::T(nc::Str::Cancel), IDCANCEL, false, true}},
                IDCANCEL, IDCANCEL) != IDYES || !g_lsp.editsCurrent(edits)) return false;
    }
    // Open missing models without activating another language server. Do not write
    // files behind the user's back. All targets must validate before the first edit.
    for (auto &t : targets) {
        Tab *tab = searchEditor(t.path);
        if (!tab) {
            std::vector<char> bytes;
            if (!readWholeFile(t.path, &bytes)) return false;
            const auto language = nc::languageIdForPath(t.path);
            const auto settings = g_settings.forLanguage(nc::language(language).vscodeId);
            size_t skip = 0;
            const int encoding = detectEncoding(bytes.data(), bytes.size(), &skip,
                nc::encodingFromSetting(settings.encoding), settings.autoGuessEncoding);
            bool valid = false;
            const auto text = decodeToUtf8(bytes.empty() ? "" : bytes.data() + skip, bytes.size() - skip, encoding, &valid);
            if (!valid) return false;
            const sptr_t docPtr = createTabDocument();
            if (!docPtr) return false;
            g_tabs.push_back(makeTab(docPtr, t.path, fs::path(t.path).filename().wstring(), false,
                                     g_activeGroup, EditorText, language));
            tab = &g_tabs.back();
            tab->encoding = encoding;
            tab->eol = detectEol(text.data(), text.size());
            tab->tabSize = settings.tabSize;
            tab->insertSpaces = settings.insertSpaces;
            replaceTabText(*tab, text, tab->eol);
            recordDiskState(*tab);
            tab->lspModified = false;
        }
        t.tabId = tab->id;
        {
            ScopedTabEditor ed(*tab);
            if (!ed.view || tab->lspModified || tab->diskConflict || diskChangedSince(*tab) ||
                SendMessageW(ed, SCI_GETREADONLY, 0, 0) ||
                !nc::planModelChanges(editorText(ed), t.edits, t.plan)) return false;
        }
    }
    for (const auto &t : targets) {
        const int idx = tabIndexById(t.tabId);
        if (idx < 0) continue;
        Tab &tab = g_tabs[static_cast<size_t>(idx)];
        ScopedTabEditor ed(tab);
        if (!ed.view) continue;
        applyModelChanges(ed, t.plan);
        if (g_lsp.documentVersion(t.path) >= 0) {
            g_lsp.didChange(t.path, editorText(ed));
            tab.lspModified = false;
        }
    }
    layoutChildren();
    InvalidateRect(g_main, nullptr, FALSE);
    return true;
}

// codeAction.ts:300-323: resolve first, then apply edits, then run a server
// command. Never interpret a command identifier as an OS process or shell line.
void runCodeAction(nc::LspCodeAction action) {
    bool ok = g_lsp.isCurrent(action) && activeLspRevision(action.path, action.version);
    if (ok && action.needsResolve) {
        if (g_lsp.requestCodeActionResolve(action)) return;
        ok = false;
    }
    if (ok && action.appliesEdit()) ok = applyWorkspaceChanges(action.edits, false);
    if (ok && !action.command.empty()) ok = g_lsp.executeCommand(action, action.appliesEdit());
    if (!action.appliesEdit() && action.command.empty()) ok = false;
    g_statusMessage = ok ? widen(action.title) : nc::T(nc::Str::LspActionFailed);
    if (g_editor) SetFocus(g_editor);
    InvalidateRect(g_main, nullptr, FALSE);
}

void requestTypedFormatting(int ch) {
    if (!g_lspReady || !g_editor || !lspHandlesPath(g_filePath) || ch <= 0 || ch > 127) return;
    const std::string typed(1, static_cast<char>(ch));
    const auto &triggers = g_lsp.onTypeFormattingTriggerCharacters();
    if (std::find(triggers.begin(), triggers.end(), typed) == triggers.end() ||
        !g_settings.forLanguage(nc::language(activeLanguage()).vscodeId).formatOnType ||
        SendMessageW(g_editor, SCI_GETSELECTIONS, 0, 0) != 1 || !SendMessageW(g_editor, SCI_GETSELECTIONEMPTY, 0, 0)) return;
    syncPendingDocument();
    const auto pos = SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0);
    const int line = static_cast<int>(SendMessageW(g_editor, SCI_LINEFROMPOSITION, pos, 0));
    const int byte = static_cast<int>(pos - SendMessageW(g_editor, SCI_POSITIONFROMLINE, line, 0));
    g_lsp.requestOnTypeFormatting(g_filePath, line, byteToUtf16(lineUtf8(line), byte), typed,
        static_cast<int>(SendMessageW(g_editor, SCI_GETTABWIDTH, 0, 0)), !SendMessageW(g_editor, SCI_GETUSETABS, 0, 0));
}

void updateModelFolds(Tab &tab, const std::vector<nc::LspFoldingRange> &ranges, bool indentation) {
    HWND editor = visibleViewForTab(tab);
    if (!editor) return;
    const int lines = static_cast<int>(SendMessageW(editor, SCI_GETLINECOUNT, 0, 0));
    if (lines < 1 || (SendMessageW(editor, SCI_GETDOCUMENTOPTIONS, 0, 0) & SC_DOCUMENTOPTION_STYLES_NONE)) return;
    auto levels = nc::modelFolds(lines, ranges);
    if (indentation) {
        levels.resize(lines);
        int last = -1, prev = 0;
        std::vector<int> stack;
        for (int i = 0; i < lines; ++i) {
            const auto start = SendMessageW(editor, SCI_GETLINEINDENTPOSITION, i, 0);
            if (start == SendMessageW(editor, SCI_GETLINEENDPOSITION, i, 0)) continue;
            const int indent = static_cast<int>(SendMessageW(editor, SCI_GETLINEINDENTATION, i, 0));
            while (!stack.empty() && stack.back() >= indent) stack.pop_back();
            if (last >= 0 && indent > prev) { levels[last].header = true; stack.push_back(prev); }
            for (int j = last + 1; j <= i; ++j) levels[j].depth = static_cast<int>(stack.size());
            last = i;
            prev = indent;
        }
    }
    if (levels.empty()) {
        if (tab.providerFolds) {
            tab.providerFolds = false;
            applyFoldingToEditor(editor, tab.language);
            SendMessageW(editor, SCI_COLOURISE, 0, -1);
        }
        return;
    }
    if (!tab.providerFolds) {
        SendMessageW(editor, SCI_SETPROPERTY, reinterpret_cast<WPARAM>("fold"), reinterpret_cast<LPARAM>("0"));
        tab.providerFolds = true;
    }
    for (int line = 0; line < lines; ++line) {
        const auto &fold = levels[line];
        const int flags = (SC_FOLDLEVELBASE + std::min(fold.depth, SC_FOLDLEVELNUMBERMASK - SC_FOLDLEVELBASE)) |
                          (fold.header ? SC_FOLDLEVELHEADERFLAG : 0);
        if (SendMessageW(editor, SCI_GETFOLDLEVEL, line, 0) != flags)
            SendMessageW(editor, SCI_SETFOLDLEVEL, line, flags);
    }
}
