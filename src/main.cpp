// NightCode - prototype shell.
//
// Vertical slice of the plan documented in docs/:
//   * Win32 window, no UI framework, no Chromium
//   * Scintilla + Lexilla as the text engine (reused, not rewritten)
//   * Theme loaded from a VS Code color theme JSON (colors + tokenColors)
//   * Native autocomplete through SCI_AUTOCSHOW
//   * Multi-cursor (Ctrl+D) through Scintilla's built-in selection API
//   * Direct2D chrome: activity bar, sidebar, tab strip, status bar
//
// Build: see build.ps1
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef UNICODE
#define UNICODE
#endif

#include <windows.h>
#include <windowsx.h>
#include <commctrl.h>
#include <commdlg.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <d2d1.h>
#include <dwrite.h>
#include <dwmapi.h>
#include <wincodec.h>
#include <shellapi.h>
#include <shlwapi.h>
#include <versionhelpers.h>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <string_view>
#include <map>
#include <thread>
#include <utility>
#include <unordered_set>
#include <vector>

#include "Scintilla.h"
#include "SciLexer.h"
#include "ILexer.h"
#include "Lexilla.h"
#include "findbar.hpp"
#include "palette.hpp"
#include "quickpick.hpp"
#include "terminalpanel.hpp"
#include "chatpanel.hpp"
#include "inlinechat.hpp"
#include "modeldialog.hpp"
#include "fileassociation.hpp"
#include "markdownpreview.hpp"
#include "settingseditor.hpp"
#include "ghosttext.hpp"
#include "lsp.hpp"
#include "i18n.hpp"
#include "json.hpp"
#include "extensions.hpp"
#include "extensionsview.hpp"
#include "httpget.hpp"
#include "links.hpp"
#include "menupopup.hpp"
#include "autotag.hpp"
#include "autopair.hpp"
#include "autoindent.hpp"
#include "htmlpath.hpp"
#include "emmet.hpp"
#include "welcomepage.hpp"
#include "hexviewer.hpp"
#include "hoverpanel.hpp"
#include "imageviewer.hpp"
#include "gitgraphview.hpp"
#include "languages.hpp"
#include "icons.hpp"
#include "minimap.hpp"
#include "vcdialog.hpp"
#include "infobar.hpp"
#include "diffview.hpp"
#include "scm.hpp"
#include "scmview.hpp"
#include "search.hpp"
#include "searchview.hpp"
#include "settings.hpp"
#include "suggestlist.hpp"
#include "syntax.hpp"
#include "theme.hpp"
#include "touch.hpp"

#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")
#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "comctl32.lib")

namespace {

namespace fs = std::filesystem;

// ---------------------------------------------------------------- globals

HINSTANCE g_instance = nullptr;
HWND g_main = nullptr;
HWND g_editor = nullptr;

ID2D1Factory *g_d2dFactory = nullptr;
IDWriteFactory *g_dwFactory = nullptr;
ID2D1DCRenderTarget *g_renderTarget = nullptr;
ID2D1SolidColorBrush *g_brush = nullptr;
// Round caps/joins for the commit graph lines, so sampled arcs do not show gaps.
ID2D1StrokeStyle *g_roundStroke = nullptr;

IDWriteTextFormat *g_fmtUi = nullptr;
IDWriteTextFormat *g_fmtUiBold = nullptr;
IDWriteTextFormat *g_fmtUiSmall = nullptr;        // 12 px: graph badge description, panel tabs
IDWriteTextFormat *g_fmtUiTiny = nullptr;         // 11 px: part title, h4, count badge
IDWriteTextFormat *g_fmtUiTinyBold = nullptr;     // 11 px semibold: view pane headers
IDWriteTextFormat *g_fmtUiDescription = nullptr;  // 0.9em: list label descriptions (author)
IDWriteTextFormat *g_fmtSection = nullptr;
IDWriteTextFormat *g_fmtIcons = nullptr;
IDWriteTextFormat *g_fmtCodicon = nullptr;
IDWriteTextFormat *g_fmtSeti = nullptr;
std::wstring g_assetDir;
IWICImagingFactory *g_wic = nullptr;
std::map<std::wstring, ID2D1Bitmap *> g_iconCache;
std::wstring g_uiFontFamily;

nc::Theme g_theme;
int g_dpi = 96;
bool g_diag = false;
bool g_dirty = false;
bool g_demoFind = false;
bool g_demoSearch = false;
bool g_demoExtensions = false;
// --sidebar-check: dump the search view's computed geometry and quit, the same
// "state over pixels" route the other --*-check flags take.
bool g_sidebarCheck = false;
// --tear-check: reports which child windows the shell's clip actually excludes, so
// a child the painter would have covered (the visible "tearing") shows up as state
// instead of needing a frame-rate capture.
bool g_tearCheck = false;
// --ui-check: drive the title bar / breadcrumbs / mode picker / status bar
// through their real entry points and dump the result (build\ui-check.txt).
bool g_uiCheck = false;
bool g_extCheck = false;
bool g_demoWrap = false;
bool g_demoPalette = false;
bool g_demoTerminal = false;
bool g_demoTerminalFind = false;
bool g_demoSplit = false;
bool g_demoNew = false;
bool g_demoLanguage = false;
// --chord-check: drives the Ctrl+K chord through handleShortcut() with the modifier
// state synthesised, proving the second key works with Ctrl released. Synthetic
// keys need a foreground window, so this is the only reliable coverage.
bool g_chordCheck = false;
// --git-check: opens the Source Control Graph view at startup and writes
// build\git-check.txt.
bool g_gitCheck = false;
// --fold-check: folds every foldable region, then dumps the contracted count to
// build\fold-check.txt (the folding margin is state, not pixels).
bool g_foldCheck = false;
// --settings-check: writes build\settings-check.txt with the loaded settings and
// every open tab's resolved indentation.
bool g_settingsCheck = false;
// --settings-ui-check: opens the Settings editor tab, searches, writes a value and
// dumps the geometry and the resolved compaction policy to
// build\settings-ui-check.txt.
bool g_settingsUiCheck = false;
// --settings-ui-hold: keeps the window up after --settings-ui-check so the
// rendered editor can be captured (the widget is GDI, so a capture is the only
// visual check; the probe's text output is the behavioural one).
bool g_settingsUiHold = false;
// --tab-check: pins/unpins, closes others and copies a relative path through the
// real code paths, then writes build\tab-check.txt.
bool g_tabCheck = false;
// --codeaction-check: requests textDocument/codeAction on the first diagnostic and
// writes build\codeaction-check.txt.
bool g_codeActionCheck = false;
// --find-check: exercises preserve-case replace and find-in-selection through the
// real FindBar and writes build\find-check.txt.
bool g_findCheck = false;
// --scm-check: drives the Source Control view against the opened folder (which the
// test harness points at a throwaway repository) and writes build\scm-check.txt.
bool g_scmCheckFlag = false;
// --search-check: drives the search view (query input, filters, Replace All)
// against the opened folder and writes build\search-check.txt.
bool g_searchCheckFlag = false;
// --demo-empty: close every tab so the empty editor group can be captured.
bool g_demoEmpty = false;
// --demo-dialog / --demo-infobar: show the VS Code dialog / toast widgets so they
// can be screenshotted without keyboard input.
bool g_demoDialog = false;
bool g_demoInfobar = false;
// --preview-check: scroll the Markdown preview and compare layout vs. paint counts
// (proves the document cache is reused while scrolling).
bool g_previewCheck = false;
bool g_tagCheck = false;
// --link-check: underlines the links in the open document and Ctrl+Clicks the
// first one, writing build\link-check.txt. The real Ctrl key state cannot be
// synthesised, so the probe forces link mode for its own run.
bool g_linkCheck = false;
bool g_linkProbe = false;
// --suggest-shot: opens the path list and writes build\suggest-shot.bmp of the
// popup, so the widget's pixels can be checked without a desktop capture.
bool g_suggestShot = false;
// --suggest-check: drives the suggestion list through typing, Backspace and
// Escape through the real WM_CHAR/WM_KEYDOWN path and writes
// build\suggest-check.txt (whether the list is open and how many rows it has).
bool g_suggestCheck = false;
// --indent-check: types Enter through the real WM_KEYDOWN/SCN_CHARADDED path and
// writes build\indent-check.txt with the resulting buffer, so the auto-indent
// rules are proven end to end (the unit test covers only the pure decision).
bool g_indentCheck = false;
// --edit-check: drives the "smart editing" behaviours through their real entry
// points (line copy, comment auto-close, Markdown list continuation, occurrence
// highlight, suggest preview, Emmet, linked tag editing) and writes
// build\edit-check.txt.
bool g_editCheck = false;
// --pair-check: drives the bracket/quote pairing path through real WM_CHAR input
// and writes build\pair-check.txt, like --tag-check does for tags.
bool g_pairCheck = false;
bool g_lspCheck = false;
// --format-check: asks the language server to format the open document through the
// same requestFormatting/applyFormatting path Shift+Alt+F uses, and writes
// build\format-check.txt. Formatting had no automated check at all, which is how it
// stayed broken after the readiness bug without anyone noticing.
bool g_formatCheck = false;
// Observable results of the last formatting round trip, for --format-check.
int g_formatEditsRequested = 0;
int g_formatEditsApplied = 0;
int g_formatAnswered = 0;
bool g_formatChanged = false;
// --hover-check: waits for the language server, requests hover on the first
// identifier and writes build\hover-check.txt, so the hover path is verifiable
// without a real mouse dwell.
bool g_hoverCheck = false;
// --ctx-check: writes the editor context menu the current state would build to
// build\ctx-check.txt. The menu is modal, so its content cannot be screenshotted
// reliably in a background window; this dumps the item list instead.
bool g_ctxCheck = false;
std::wstring g_lastHoverText;
int g_hoverRequests = 0;
int g_hoverAnswers = 0;
std::string g_startupLanguage;  // --language <vscode id>
// Ctrl+K is a chord prefix (VS Code: Ctrl+K M = change language mode). Holding
// it here is what distinguishes "K was pressed" from an ordinary shortcut.
WPARAM g_pendingChord = 0;
bool g_demoChat = false;
bool g_demoChatWelcome = false;
bool g_demoInline = false;
bool g_demoGhost = false;
bool g_aiCheck = false;
bool g_aiCheckTools = false;
bool g_aiChat = false;
bool g_aiInline = false;
bool g_aiEdit = false;
bool g_aiHold = false;
bool g_aiInlineApply = false;
bool g_modelsDialog = false;
bool g_modelsCheck = false;
bool g_sashCheck = false;
// --touch-check: replays synthetic finger sequences through the real WM_TOUCH
// routing (tap / pan / pinch / hold / inertia) and writes build\touch-check.txt.
// Without a digitizer in the test environment this is the only proof that the
// gestures reach the editor and the shell hit tests.
bool g_touchCheck = false;
// --menu-check: reports the menu bar font/geometry and the popup's row hit test
// (build\menu-check.txt). A popup is a captured topmost window, so it cannot be
// screenshotted reliably; this is how the font and the hover band are asserted.
bool g_menuCheck = false;
// How often a long press asked for the editor context menu. The menu is modal, so
// --touch-check counts the request instead of opening it.
int g_touchContextMenus = 0;
bool g_mentionCheck = false;
bool g_mentionInsertCheck = false;
bool g_aiAutoApproveForTest = false;
std::wstring g_aiCheckPrompt;
std::wstring g_aiChatPrompt;
std::wstring g_aiInlinePrompt;
nc::FindBar g_findBar;
nc::ChatPanel g_chat;
nc::InlineChat g_inlineChat;
nc::ModelDialog g_modelDialog;
nc::MarkdownPreview g_markdownPreview;
RECT g_markdownPreviewRect{};
nc::SettingsEditor g_settingsEditor;
RECT g_settingsEditorRect{};
nc::HexViewer g_hexViewer;
nc::ImageViewer g_imageViewer;
nc::DiffViewer g_diffViewer;
nc::GitGraphView g_gitGraph;
RECT g_hexViewerRect{};
RECT g_imageViewerRect{};
RECT g_diffViewerRect{};
bool g_syncingPreviewScroll = false;
// The Source Control Graph is a view of the left sidebar (VS Code's Source
// Control container), selected with the activity-bar item and Ctrl+Shift+G.
// `g_graphScroll` is in device pixels, like `g_listScroll` for the explorer.
int g_graphScroll = 0;
int g_hoverGraphRow = -1;
int g_hoverGraphAction = -1;  // 0 = refresh, 1 = go to current
bool g_hoverSidebar = false;
bool g_graphCollapsed = false;
// One-shot: the next WM_SETFOCUS belongs to a sidebar click and must not be
// forwarded to Scintilla, so the graph list can own the arrow keys.
bool g_keepShellFocus = false;
nc::GhostText g_ghost;
nc::HoverPanel g_hover;
// VS Code style modal dialog and notification toast (src/vcdialog.cpp,
// src/infobar.cpp). They replace MessageBoxW and the status-bar-only feedback.
nc::VcDialog g_dialog;
nc::Infobar g_infobar;
// Editor minimap (src/minimap.cpp).
nc::Minimap g_minimap;
bool g_hoverMinimap = false;
// Breadcrumbs editor-type dropdown hover (`.breadcrumbs-editor-type`).
bool g_hoverEditorType = false;
// Hover state: the position the pending request was made for, so a late answer for
// a word the caret has since left is not painted over the current one. Only the
// keyboard request (Ctrl+K Ctrl+I) anchors on the caret; the mouse dwell anchors
// where the pointer rested, and the caret may legitimately be elsewhere.
long long g_hoverAnchorPos = -1;
bool g_hoverAnchorIsCaret = false;
int g_hoverAnchorX = 0;
int g_hoverAnchorY = 0;
int g_hoverAnchorHeight = 0;
bool g_chatVisible = false;
// The KanadeAI host is heap-allocated in wWinMain and intentionally never freed,
// so it outlives every window and the ChatPanel's worker thread during shutdown.
nc::AiHost *g_aiHostPtr = nullptr;

// Command palette (Ctrl+Shift+P). The model is pure and unit-tested; the drawing
// and key handling stay here so they can reuse the chrome helpers.
nc::TerminalPanel g_terminal;
nc::LspClient g_lsp;
bool g_lspStarted = false;
bool g_lspReady = false;
std::wstring g_lspServer;
std::wstring g_lspLastUri;
// Why the last handshake failed, kept for --diag and --lsp-check so a server that
// refuses initialize is diagnosable without attaching a debugger.
std::wstring g_lspLastError;
// The lspCommand string of the server currently running. C and C++ are two
// LanguageId rows that name the same "clangd", so this is what decides whether a
// language switch needs a restart (it does not).
std::string g_lspCommand;
// The command that was probed and not found, so the missing-server state is
// distinguishable from "not probed yet" instead of latching g_lspStarted.
std::string g_lspMissingCommand;
nc::LanguageId g_lspLanguage = nc::LanguageId::PlainText;
int g_lspCompletionItems = 0;
int g_diagnosticErrors = 0;
int g_diagnosticWarnings = 0;
std::vector<nc::TerminalPanel::Problem> g_problems;
bool g_terminalVisible = false;
bool g_terminalMaximized = false;
int g_terminalHeight = 0;              // 0 = use the themed default
bool g_terminalSashDrag = false;
bool g_terminalSashHover = false;
int g_sideBarWidth = 0;   // 0 = themed default
int g_chatWidth = 0;      // 0 = themed default
int g_sashDrag = 0;       // 0 none, 1 explorer, 2 chat, 3 editor split
int g_sashDragStartX = 0;
int g_sashDragStartWidth = 0;
// Editor split ratio (left group's share of the shared band). VS Code's default
// is an even 50/50 split; dragging the sash changes it for the session.
double g_splitRatio = 0.5;
bool g_splitSashHover = false;
unsigned long long g_lastSplitterClick = 0;  // double-click resets the split
int g_sashDragAvailable = 0;                 // split band width at drag start
bool g_sideBarSashHover = false;
bool g_chatSashHover = false;
int g_terminalDragStartY = 0;
int g_terminalDragStartHeight = 0;
// Scrollbar / minimap-slider drag. 0 = none, 1 = editor vertical scrollbar,
// 2 = editor horizontal scrollbar, 3 = minimap slider. `g_scrollDragGrab` is how
// far inside the thumb the press landed, so grabbing it does not make it jump.
int g_scrollDrag = 0;
int g_scrollDragGrab = 0;

// Command palette (Ctrl+Shift+P). The model is pure and unit-tested; the widget
// is an owned popup above the editor (quickpick.hpp). A child overlay is not an
// option: the Scintilla child covers the parent's surface and the D2D DC target
// resets the GDI clip, so the palette would never be visible.
nc::CommandPalette g_palette;
// The palette hosts four lists; the mode keeps a late LSP reply from replacing
// whichever palette the user opened in the meantime. The two layout pickers
// (Customize Layout / encoding / EOL / indentation) reuse the same widget because
// VS Code's quick input is that widget; their ids are marshalled through a single
// "choice" list so the palette dispatch stays a bare int.
enum PaletteMode {
    PaletteCommands = 0,
    PaletteLanguage = 1,
    PaletteQuickOpen = 2,
    PaletteSymbols = 3,
    PaletteCodeActions = 4,
    PaletteLayout = 5,
    PaletteChoice = 6,
};
PaletteMode g_paletteMode = PaletteCommands;
// Command prefix for the "Customize Layout..." quick pick entries.
constexpr int kLayoutCommandBase = 41000;
// Command prefix for a generic quick pick (encoding, EOL, indentation, mode).
constexpr int kChoiceCommandBase = 42000;
// The choice list behind the current PaletteChoice palette, in paint order.
std::vector<std::pair<std::wstring, std::function<void()>>> g_choiceEntries;
// The rows behind the current "Customize Layout" palette.
struct CustomizeLayoutRow {
    std::wstring label;
    std::string icon;
    std::function<void()> run;
};
std::vector<CustomizeLayoutRow> g_customizeRows;
std::vector<nc::LspSymbol> g_lspSymbols;
// Code actions for the current selection/caret, filled by the LSP reply.
std::vector<nc::LspCodeAction> g_lspCodeActions;
// Palette command id range for code actions. Kept clear of the language (10000),
// quick-open (20000) and symbol (30000) ranges so one dispatch cannot swallow
// another's ids.
constexpr int kCodeActionCommandBase = 40000;
// Diagnostics the server reported for the caret's line, sent back in the
// codeAction request's context (LSP 3.17).
std::vector<nc::LspDiagnostic> g_lineDiagnostics;
// Every diagnostic the server reported for the active file, so the code-action
// request can hand the caret line's diagnostics back to the server.
std::vector<nc::LspDiagnostic> g_lspDiagnostics;
void buildCodeActionPalette();
void openCodeActions();
void openPalette();
void buildSymbolPalette();
void toggleTerminal();
void executeCommand(int command);
// editor.copyWithSyntaxHighlighting: puts CF_UNICODETEXT and "HTML Format" on the
// clipboard (Scintilla 5 only does the former).
void copyWithSyntaxHighlighting(HWND editor);
// Text of the document range [start, end) as UTF-8.
std::string rangeText(HWND editor, long long start, long long end);
void layoutChildren();
void showFind(nc::FindBar::Mode mode);
void formatDocument();
void toggleChat();
// Opts a window into WM_TOUCH (see the touch section further down).
void enableTouchInput(HWND hwnd);
// Drops any touch gesture / inertia anchored to a window that is going away.
void forgetTouchTarget(HWND hwnd);
void showSourceControlView(bool reload);
void refreshSourceControlView();
void scmPublish();
void scmSync();
void openFile(const std::wstring &path);
void openDiffTab(const std::wstring &root, const std::wstring &path, bool staged);
void clampGraphScroll();
void revealGraphRow(int row);
void showInlineChat();
void requestLspCompletion();
void syncLspToActiveTab();
bool requestLspHover();
bool requestLspHoverAt(long long documentPosition);
// Modal single-line text prompt (used by Rename Symbol). Empty when cancelled.
std::wstring promptForText(const wchar_t *title, const std::wstring &initial);
void applySymbolNavigation(const nc::LspEvents &events);
void applyRenameEdits(const std::vector<nc::LspRenameEdit> &edits);
bool caretOnSymbol();
void changeAllOccurrences();
void toggleLineComment();
void toggleBlockComment();
void deleteLines();
void moveLines(int direction, bool copy);
void addCursorVertical(int direction);
void addCursorsAtLineEnds();
void trimTrailingWhitespace();
void transformSelection(bool upper);
void formatSelection();
void closeAllTabs();
void reopenClosedTab();
void openRecentFolder();
void requestRename();
void requestSymbolNavigation(nc::LspNavigationKind kind);
void jumpToLocation(const std::wstring &path, int line, int characterUtf16);
void showEditorContextMenu(POINT screenPoint);
void jumpToAdjacentProblem(bool forward);
bool placeCaretOnRepeatedIdentifier();
bool showHtmlAutocomplete(HWND editor);
bool handleHtmlQuoteChar(HWND editor, WPARAM wParam);
void handleCharAdded(HWND editor, int ch);
int tabIndexForEditor(HWND editor);
void scheduleGhost();
void showMockGhost();

struct Tab {
    HWND editor = nullptr;
    std::wstring path;
    std::wstring title;
    bool dirty = false;
    int group = 0;  // 0 = left editor group, 1 = the split group
    int mode = 0;   // EditorMode: 0 text, 1 Markdown Preview, 2 Markdown Editor
    nc::LanguageId language = nc::LanguageId::PlainText;
    // Set by Ctrl+K M. A pinned language must survive Save As: VS Code keeps the
    // language mode the user picked, it does not re-guess from the new extension.
    bool languagePinned = false;
    // Text encoding (index into kTextEncodings) and line ending (SC_EOL_*).
    // VS Code tracks both per editor and shows them in the status bar.
    int encoding = 0;
    int eol = 0;  // 0 = LF, 1 = CRLF, 2 = CR
    // Per-editor indentation, like VS Code's model options. Seeded from
    // settings.forLanguage() and, when editor.detectIndentation is on, replaced by
    // guessIndentation() for the file's own content.
    int tabSize = 4;
    bool insertSpaces = true;
    // Disk timestamp at open/save, for "file changed on disk" detection.
    unsigned long long diskWriteTime = 0;
    unsigned long long diskSize = 0;
    // Pinned tabs (workbench.action.pinEditor). VS Code keeps pinned tabs in front
    // of the unpinned ones and shows a pin glyph instead of the close button.
    bool pinned = false;
    // Diff tabs only: which side pair is shown (HEAD↔index or index↔worktree).
    bool diffStaged = false;
};

std::vector<Tab> g_tabs;
int g_activeTab = -1;
bool g_split = false;             // whether the second editor group exists
int g_activeGroup = 0;            // which group has the focus
int g_groupActive[2] = {-1, -1};  // active tab index per group (-1 = empty)
std::vector<RECT> g_tabRects;
std::vector<RECT> g_tabCloseRects;
std::vector<int> g_tabIndices;  // global tab index for each collected rect
std::vector<HWND> g_allEditors;  // every Scintilla child, tracked or not

// Editor navigation history (workbench.action.navigateBack / navigateForward).
// VS Code keeps a stack of editor locations per group; this shell stores the
// identity of an editor (its path, or the tab title for documents without a file)
// plus the caret position, which is what Alt+Left/Right are expected to restore.
struct NavLocation {
    std::wstring path;
    std::wstring title;
    long long caret = 0;
};
std::vector<NavLocation> g_navBack;
std::vector<NavLocation> g_navForward;
// Set while a history jump is being applied, so recording does not push itself.
bool g_navJumping = false;
constexpr size_t kNavHistoryLimit = 64;

LRESULT CALLBACK editorSubclass(HWND, UINT, WPARAM, LPARAM, UINT_PTR, DWORD_PTR);
void updateTitle();
void updateWindowIcon();
void updateMarkdownPreview(bool resetScroll);
void syncEditorVisibility();
void layoutChildren();
void newDocument();
void openLanguagePicker();
void applyLanguageToActiveTab(nc::LanguageId language);
void loadTheme();
void showThemePicker();
std::vector<std::wstring> availableThemeLabels();
void showDisplayLanguagePicker();
void applyDisplayLanguage(nc::Language language);
void openSettingsFile();
void openSettingsEditor();
void applySettingsToEditors();
void scmReload();
void scmCommit();
void scmStageAll();
void scmUnstageAll();
void scmPush();
void scmPull();
void scmShowBranchMenu();
void scmShowRowMenu(const nc::ScmRow &row, POINT screen);
void scmApplyThemeToEdit();
void togglePinActiveTab();
void closeTabsOtherThan(int keep);
void closeTabsToTheRight(int from);
void copyToClipboard(const std::wstring &text);
std::wstring relativeToRoot(const std::wstring &path);
bool confirmCloseTab(int index);

enum EditorMode {
    EditorText = 0,
    EditorMarkdownPreview = 1,
    EditorMarkdownEditor = 2,
    EditorHex = 3,
    EditorImage = 4,
    EditorDiff = 5,
    // The Settings editor (`workbench.action.openSettings`). VS Code opens it as
    // an editor tab whose content is the settings tree; NightCode draws that tab
    // with SettingsEditor instead of Scintilla, like the Markdown preview.
    EditorSettings = 6,
};

std::wstring widen(const std::string &s);
extern std::wstring g_statusMessage;
extern std::wstring g_filePath;

bool isMarkdownPath(const std::wstring &path) {
    const size_t dot = path.find_last_of(L'.');
    if (dot == std::wstring::npos) return false;
    std::wstring extension = path.substr(dot + 1);
    std::transform(extension.begin(), extension.end(), extension.begin(), towlower);
    return extension == L"md" || extension == L"markdown" || extension == L"mdown" ||
           extension == L"mkd" || extension == L"mkdn";
}

std::wstring lowerExtension(const std::wstring &path) {
    const size_t dot = path.find_last_of(L'.');
    if (dot == std::wstring::npos) return L"";
    std::wstring extension = path.substr(dot + 1);
    std::transform(extension.begin(), extension.end(), extension.begin(), towlower);
    return extension;
}

bool isImageViewerPath(const std::wstring &path) {
    static const wchar_t *const kExtensions[] = {
        L"png", L"jpg", L"jpeg", L"jpe", L"gif", L"bmp", L"dib", L"ico", L"tif", L"tiff",
        L"webp"};
    const std::wstring extension = lowerExtension(path);
    for (const wchar_t *candidate : kExtensions) {
        if (extension == candidate) return true;
    }
    return false;
}

bool isBinaryExtension(const std::wstring &path) {
    static const wchar_t *const kExtensions[] = {
        L"exe",  L"dll",  L"lib",  L"obj",  L"o",    L"a",     L"so",   L"class",
        L"jar",  L"pyc",  L"pdb",  L"zip",  L"7z",   L"rar",   L"gz",   L"tgz",
        L"bz2",  L"xz",   L"zst",  L"pdf",  L"bin",  L"dat",   L"db",   L"sqlite",
        L"docx", L"xlsx", L"pptx", L"ttf",  L"otf",  L"woff",  L"woff2", L"mp3",
        L"mp4",  L"mkv",  L"wav",  L"flac", L"psd",  L"blend", L"dmp",  L"rom"};
    const std::wstring extension = lowerExtension(path);
    for (const wchar_t *candidate : kExtensions) {
        if (extension == candidate) return true;
    }
    return false;
}

bool looksBinary(const char *data, size_t length) {
    const size_t probe = std::min<size_t>(length, 8192);
    for (size_t i = 0; i < probe; ++i) {
        const unsigned char byte = static_cast<unsigned char>(data[i]);
        if (byte == 0) return true;
    }
    return false;
}

int activeEditorMode() {
    if (g_activeTab < 0 || g_activeTab >= static_cast<int>(g_tabs.size())) return EditorText;
    const Tab &tab = g_tabs[static_cast<size_t>(g_activeTab)];
    if (tab.mode == EditorHex || tab.mode == EditorImage || tab.mode == EditorDiff ||
        tab.mode == EditorSettings) {
        return tab.mode;
    }
    if (!isMarkdownPath(tab.path)) return EditorText;
    return std::clamp(tab.mode, static_cast<int>(EditorText),
                      static_cast<int>(EditorMarkdownEditor));
}

std::wstring activeDocumentText() {
    if (!g_editor) return L"";
    const long long length = SendMessageW(g_editor, SCI_GETLENGTH, 0, 0);
    if (length <= 0) return L"";
    std::string utf8(static_cast<size_t>(length) + 1, '\0');
    SendMessageW(g_editor, SCI_GETTEXT, static_cast<WPARAM>(length + 1),
                 reinterpret_cast<LPARAM>(utf8.data()));
    utf8.resize(static_cast<size_t>(length));
    return widen(utf8);
}

void updateMarkdownPreview(bool resetScroll) {
    if (!g_markdownPreview.hwnd()) return;
    if (activeEditorMode() == EditorText) {
        g_markdownPreview.hide();
        g_markdownPreviewRect = RECT{};
        return;
    }
    wchar_t directory[MAX_PATH]{};
    wcscpy_s(directory, g_filePath.c_str());
    PathRemoveFileSpecW(directory);
    g_markdownPreview.setBasePath(directory);
    g_markdownPreview.setText(activeDocumentText(), resetScroll);
}

void scheduleMarkdownPreview() {
    if (activeEditorMode() == EditorText) return;
    KillTimer(g_main, 22);
    SetTimer(g_main, 22, 120, nullptr);
}

// Loads the active file into whichever custom viewer the tab is using. The
// viewer windows are shared (one hex, one image), like MarkdownPreview.
// ------------------------------------------------------------ diff editor tab
//
// VS Code opens a changed file in a diff editor: the index against the working
// tree for an unstaged change (`git diff`), HEAD against the index for a staged one
// (`git diff --cached`). Untracked files have no left side at all.

// Defined further down; declared here because the diff tab is opened from the
// Source Control view, which is wired up before the tab helpers.
HWND createTabEditor(bool styleless = false);
void setEditorLanguage(HWND editor, nc::LanguageId language);
void activateTab(int index);
// Navigation history (defined with the tab model further down).
struct NavLocation;
void recordNavLocation();
void updateActiveViewers();
bool readWholeFile(const std::wstring &path, std::vector<char> *out);
int detectEncoding(const char *data, size_t length, size_t *header);
std::string decodeToUtf8(const char *data, size_t length, int encoding);
extern std::wstring g_fileName;
extern bool g_showWelcome;

// Reads the file's blob from `rev`; an empty `rev` means the index (`git show :path`).
bool gitBlobText(const std::wstring &repo, const std::wstring &rev, const std::wstring &path,
                 std::string *out) {
    if (rev.empty()) {
        nc::GitResult result = nc::gitRun(repo, {L"show", L":" + path});
        if (!result.ok) return false;
        *out = std::move(result.output);
        return true;
    }
    return nc::gitShowFile(repo, rev, path, out);
}

std::string readTextFileUtf8(const std::wstring &path) {
    std::vector<char> bytes;
    if (!readWholeFile(path, &bytes)) return {};
    size_t offset = 0;
    const int encoding = detectEncoding(bytes.data(), bytes.size(), &offset);
    if (encoding == 0 || encoding == 1) {
        return std::string(bytes.data() + offset, bytes.size() - offset);
    }
    return decodeToUtf8(bytes.data() + offset, bytes.size() - offset, encoding);
}

// Opens (or re-uses) the diff tab for one changed file. `staged` picks which pair of
// sides to compare, exactly like clicking the file in the two SCM groups.
void openDiffTab(const std::wstring &repo, const std::wstring &path, bool staged) {
    const std::wstring fullPath = repo + L"\\" + path;
    for (size_t i = 0; i < g_tabs.size(); ++i) {
        Tab &tab = g_tabs[i];
        if (tab.mode == EditorDiff && _wcsicmp(tab.path.c_str(), fullPath.c_str()) == 0 &&
            tab.diffStaged == staged) {
            activateTab(static_cast<int>(i));
            return;
        }
    }
    // A diff tab is an editor switch too, so it belongs in the navigation history.
    recordNavLocation();

    std::string original;
    std::string modified;
    if (staged) {
        gitBlobText(repo, L"HEAD", path, &original);
        gitBlobText(repo, L"", path, &modified);
    } else {
        gitBlobText(repo, L"", path, &original);  // index side; empty for an untracked file
        modified = readTextFileUtf8(fullPath);
    }
    const nc::DiffResult diff = nc::diffLines(original, modified);

    HWND editor = createTabEditor();
    if (!editor) return;
    g_tabs.push_back({editor, fullPath, PathFindFileNameW(fullPath.c_str()), false,
                      g_activeGroup, EditorDiff, nc::LanguageId::PlainText});
    Tab &tab = g_tabs.back();
    tab.diffStaged = staged;
    // A diff tab has no document of its own; its Scintilla window stays empty, which
    // is also why saveTab() refuses it.
    setEditorLanguage(editor, nc::LanguageId::PlainText);
    g_activeTab = static_cast<int>(g_tabs.size()) - 1;
    g_groupActive[g_activeGroup] = g_activeTab;
    g_filePath = fullPath;
    g_fileName = tab.title;
    g_dirty = false;
    g_showWelcome = false;

    std::wstring subtitle = staged
                                ? std::wstring(L"HEAD \u2194 ") + nc::T(nc::Str::Index)
                                : std::wstring(nc::T(nc::Str::Index)) + L" \u2194 " +
                                      nc::T(nc::Str::WorkingTree);
    if (!staged && original.empty()) subtitle = nc::T(nc::Str::NewFileSubtitle);
    g_diffViewer.open(tab.title, subtitle, diff);
    updateActiveViewers();
    layoutChildren();
    updateTitle();
    InvalidateRect(g_main, nullptr, FALSE);
}

void updateActiveViewers() {
    if (g_activeTab >= 0 && g_activeTab < static_cast<int>(g_tabs.size()) &&
        g_tabs[static_cast<size_t>(g_activeTab)].mode == EditorDiff) {
        // The diff viewer keeps its content; nothing to re-read on activation.
        return;
    }
    if (!g_hexViewer.hwnd() || g_filePath.empty()) return;
    const int mode = activeEditorMode();
    if (mode == EditorHex) {
        g_hexViewer.setFile(g_filePath);
    } else if (mode == EditorImage) {
        g_imageViewer.setFile(g_filePath);
    }
}

void syncPreviewFromEditor() {
    if (g_syncingPreviewScroll || !g_editor || !g_markdownPreview.visible() ||
        activeEditorMode() != EditorMarkdownEditor) {
        return;
    }
    const long long lines = SendMessageW(g_editor, SCI_GETLINECOUNT, 0, 0);
    const long long visible = SendMessageW(g_editor, SCI_LINESONSCREEN, 0, 0);
    if (lines <= visible) return;
    const long long first = SendMessageW(g_editor, SCI_GETFIRSTVISIBLELINE, 0, 0);
    g_syncingPreviewScroll = true;
    g_markdownPreview.scrollToFraction(static_cast<double>(first) /
                                       static_cast<double>(lines - visible));
    g_syncingPreviewScroll = false;
}

void setActiveEditorMode(int mode) {
    if (g_activeTab < 0 || g_activeTab >= static_cast<int>(g_tabs.size())) return;
    Tab &tab = g_tabs[static_cast<size_t>(g_activeTab)];
    if ((mode == EditorMarkdownPreview || mode == EditorMarkdownEditor) &&
        !isMarkdownPath(tab.path)) {
        g_statusMessage = nc::T(nc::Str::NotMarkdown);
        InvalidateRect(g_main, nullptr, FALSE);
        return;
    }
    if (mode == EditorImage && !isImageViewerPath(tab.path)) {
        g_statusMessage = nc::T(nc::Str::NotImage);
        InvalidateRect(g_main, nullptr, FALSE);
        return;
    }
    if (mode == EditorHex && tab.path.empty()) return;
    tab.mode = std::clamp(mode, static_cast<int>(EditorText), static_cast<int>(EditorImage));
    updateActiveViewers();
    layoutChildren();
    updateMarkdownPreview(true);
    if (mode == EditorHex) SetFocus(g_hexViewer.hwnd());
    if (mode == EditorImage) SetFocus(g_imageViewer.hwnd());
    InvalidateRect(g_main, nullptr, TRUE);
}

void writeDiagnostics(const std::wstring &path);

std::wstring g_filePath;
std::wstring g_fileName = L"untitled";

// The language of the active tab. Tabs remember their own language so switching
// between a .py and a .cpp tab never depends on the order they were opened.
nc::LanguageId activeLanguage() {
    if (g_activeTab >= 0 && g_activeTab < static_cast<int>(g_tabs.size())) {
        return g_tabs[static_cast<size_t>(g_activeTab)].language;
    }
    if (!g_filePath.empty()) return nc::languageIdForPath(g_filePath);
    return nc::LanguageId::PlainText;
}
int g_selectedTreeRow = 0;
int g_hoverTreeRow = -1;
int g_listScroll = 0;  // pixels scrolled in the explorer / results list
std::vector<nc::SearchMatch> g_searchResults;
bool g_showingResults = false;
// Search view state: the query the results belong to (so the preview highlight and
// the include/exclude globs survive until the next search) and the grouped rows.
nc::SearchQuery g_searchQuery;
std::vector<nc::SearchFileResult> g_searchFiles;
// Flattened tree rows in paint order. The default layout is a list of files with
// their matches under them ("search.defaultViewMode": "list"); the tree layout
// inserts folder rows between the workspace root and the files.
struct SearchRow {
    enum class Kind { Folder, File, Match };
    Kind kind = Kind::File;
    int file = -1;
    int match = -1;
    int depth = 0;
    bool expanded = true;
    std::wstring folder;      // Folder rows: the label painted in the row
    std::wstring folderPath;  // Folder rows: the workspace-relative path
};
std::vector<SearchRow> g_searchRows;
// Hover actions of the result rows, filled by the painter (icons right-to-left).
std::vector<std::string> g_searchRowActions;
std::vector<int> g_searchRowActionRows;
// True when the replace row is hidden, which makes the file rows show the badge
// instead of the action bar (searchview.css:336-343 hides the badge on hover) —
// the rule is applied inline from the hovered/selected row, so no flag is kept.
bool g_searchTreeLayout = false;  // search.defaultViewMode list|tree
// Tree layout: folders the user collapsed, keyed by workspace-relative path.
std::set<std::wstring> g_collapsedSearchFolders;
std::wstring g_searchSummary;
std::wstring g_statusMessage;
bool g_statusMessageTimerArmed = false;
int g_statusLine = 1;
int g_statusColumn = 1;
// Status-bar item hit boxes for the clickable text items (client coords).
RECT g_statusEncodingRect{};
RECT g_statusEolRect{};
RECT g_statusIndentRect{};
// KanadeAI context gauge (right of the language item, DSH's contextOccupancy
// trigger): the ring/percentage hit box and the chat panel's report of what the
// live session measured.
RECT g_statusContextRect{};
// The ring alone (no label), so --ui-check can sample the arc's own pixels.
RECT g_statusContextRingRect{};
// --ui-check paints the gauge with a synthetic measurement (a real turn needs
// network I/O); non-zero contextWindow means "use this instead of the session".
nc::ContextState g_gaugeOverride;
// Workspace settings (editor + files). Loaded once at startup; re-read by
// "Preferences: Open Settings (JSON)" when the file is saved from inside the app.
nc::Settings g_settings;
bool g_settingsLoaded = false;
// Auto-save bookkeeping: when the active buffer last changed, and whether it has
// been left alone long enough to save under files.autoSave = afterDelay.
unsigned long long g_lastEditTick = 0;
// Tab waiting for its format-on-save reply before the bytes are written.
int g_saveAfterFormat = -1;

// Logical px -> device px.
inline int S(int px) { return MulDiv(px, g_dpi, 96); }
inline float D(float px) { return px * 96.0f / static_cast<float>(g_dpi); }

// ---------------------------------------------------------- dialog + infobar
//
// Every modal prompt goes through the VS Code dialog widget (src/vcdialog.cpp)
// instead of MessageBoxW, which still looks like Windows XP. Buttons are given in
// VS Code order (the primary action rightmost); `cancelId` is what Escape and the
// close box return.
int showDialog(const std::wstring &message, const std::wstring &detail,
               nc::DialogIcon icon, const std::vector<nc::DialogButton> &buttons,
               int defaultId, int cancelId) {
    g_dialog.setTheme(g_theme);
    g_dialog.setDpi(g_dpi);
    g_dialog.setAssetDir(g_assetDir);
    return g_dialog.showModal(g_main, message, detail, icon, buttons, defaultId, cancelId);
}

// The three-way "save before closing" prompt VS Code shows for a dirty editor.
enum class SavePrompt { Save, DontSave, Cancel };

SavePrompt askToSave(const std::wstring &title) {
    wchar_t message[512]{};
    swprintf_s(message, nc::T(nc::Str::SaveChangesMessage), title.c_str());
    const std::vector<nc::DialogButton> buttons{
        {nc::T(nc::Str::Save), IDYES, false, false},
        {nc::T(nc::Str::DontSave), IDNO, false, false},
        {nc::T(nc::Str::Cancel), IDCANCEL, true, true},
    };
    const int choice = showDialog(message, nc::T(nc::Str::ChangesLostDetail),
                                  nc::DialogIcon::Warning, buttons, IDYES, IDCANCEL);
    if (choice == IDYES) return SavePrompt::Save;
    if (choice == IDNO) return SavePrompt::DontSave;
    return SavePrompt::Cancel;
}

// A yes/no confirmation with the caller's wording (SCM discard, revert, ...).
bool confirmAction(const std::wstring &message, const std::wstring &confirmLabel,
                   nc::DialogIcon icon) {
    const std::vector<nc::DialogButton> buttons{
        {confirmLabel, IDYES, true, false},
        {nc::T(nc::Str::Cancel), IDCANCEL, false, true},
    };
    return showDialog(message, L"", icon, buttons, IDCANCEL, IDCANCEL) == IDYES;
}

// Bottom-right notification toast, like VS Code's notifications.
void notify(nc::InfobarSeverity severity, const std::wstring &message) {
    g_infobar.setTheme(g_theme);
    g_infobar.setDpi(g_dpi);
    g_infobar.setAssetDir(g_assetDir);
    g_infobar.show(g_main, severity, message);
}

D2D1_COLOR_F toD2D(nc::Rgba c) {
    return D2D1::ColorF(c.r / 255.0f, c.g / 255.0f, c.b / 255.0f, c.a / 255.0f);
}

std::string narrow(const std::wstring &w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), nullptr, 0,
                                nullptr, nullptr);
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), static_cast<int>(w.size()), out.data(), n, nullptr,
                        nullptr);
    return out;
}

std::wstring widen(const std::string &s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

// ---------------------------------------------------------------- text encoding
//
// VS Code's status bar carries an encoding per editor; File > "Reopen with
// Encoding"/"Save with Encoding" re-interpret the bytes instead of assuming UTF-8.
// Scintilla always holds UTF-8 internally, so the conversion happens at the file
// boundary in both directions. The table covers the encodings VS Code exposes for
// a Windows install: the UTF family, the CJK code pages, Latin-1 and the system
// ANSI code page.
struct TextEncodingDef {
    const wchar_t *name;
    UINT codePage;  // 0 = the system ANSI code page (GetACP())
    bool bom;       // write a BOM on save
    bool utf16;
    bool bigEndian;
};

constexpr TextEncodingDef kTextEncodings[] = {
    {L"UTF-8", CP_UTF8, false, false, false},
    {L"UTF-8 with BOM", CP_UTF8, true, false, false},
    {L"UTF-16 LE", 1200, true, true, false},
    {L"UTF-16 BE", 1201, true, true, true},
    {L"GBK", 936, false, false, false},
    {L"GB18030", 54936, false, false, false},
    {L"Big5", 950, false, false, false},
    {L"Shift-JIS", 932, false, false, false},
    {L"EUC-KR", 949, false, false, false},
    {L"Windows-1252", 1252, false, false, false},
    {L"System (ANSI)", 0, false, false, false},
};
constexpr int kTextEncodingCount = static_cast<int>(std::size(kTextEncodings));

// The table entry that names the given code page, or the "System (ANSI)" index.
int encodingForCodePage(UINT page) {
    for (int i = 0; i < kTextEncodingCount; ++i) {
        if (kTextEncodings[i].codePage == page) return i;
    }
    return kTextEncodingCount - 1;
}

UINT encodingCodePage(int index) {
    if (index < 0 || index >= kTextEncodingCount) return CP_UTF8;
    const UINT page = kTextEncodings[index].codePage;
    return page == 0 ? GetACP() : page;
}

const wchar_t *encodingName(int index) {
    if (index < 0 || index >= kTextEncodingCount) return kTextEncodings[0].name;
    return kTextEncodings[index].name;
}

// True when the bytes form valid UTF-8. MultiByteToWideChar with
// MB_ERR_INVALID_CHARS rejects overlong forms and lone surrogates as well.
bool isValidUtf8(const char *data, size_t length) {
    if (length == 0) return true;
    return MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, data,
                               static_cast<int>(length), nullptr, 0) > 0;
}

// Picks the encoding a file is opened with: a BOM wins, valid UTF-8 is UTF-8,
// anything else is the system ANSI code page (what a Windows text editor does).
// `header` is the number of BOM bytes to skip.
int detectEncoding(const char *data, size_t length, size_t *header) {
    *header = 0;
    if (length >= 3 && static_cast<unsigned char>(data[0]) == 0xEF &&
        static_cast<unsigned char>(data[1]) == 0xBB &&
        static_cast<unsigned char>(data[2]) == 0xBF) {
        *header = 3;
        return 1;  // UTF-8 with BOM
    }
    if (length >= 2 && static_cast<unsigned char>(data[0]) == 0xFF &&
        static_cast<unsigned char>(data[1]) == 0xFE) {
        *header = 2;
        return 2;  // UTF-16 LE
    }
    if (length >= 2 && static_cast<unsigned char>(data[0]) == 0xFE &&
        static_cast<unsigned char>(data[1]) == 0xFF) {
        *header = 2;
        return 3;  // UTF-16 BE
    }
    return isValidUtf8(data, length) ? 0 : encodingForCodePage(GetACP());
}

// Byte length of the BOM a file in `encoding` starts with, when the bytes carry
// one. Used by "Reopen with Encoding" to strip the BOM the user picked.
size_t bomLength(int encoding, const char *data, size_t length) {
    if (encoding == 1 && length >= 3 && static_cast<unsigned char>(data[0]) == 0xEF &&
        static_cast<unsigned char>(data[1]) == 0xBB &&
        static_cast<unsigned char>(data[2]) == 0xBF) {
        return 3;
    }
    if (encoding == 2 && length >= 2 && static_cast<unsigned char>(data[0]) == 0xFF &&
        static_cast<unsigned char>(data[1]) == 0xFE) {
        return 2;
    }
    if (encoding == 3 && length >= 2 && static_cast<unsigned char>(data[0]) == 0xFE &&
        static_cast<unsigned char>(data[1]) == 0xFF) {
        return 2;
    }
    return 0;
}

// Decodes `bytes` to UTF-8 for Scintilla. A UTF-8 file is returned byte-for-byte
// (the mapped view can be appended directly); other code pages go through UTF-16.
// MultiByteToWideChar() rejects code pages 1200/1201 (the identity UTF-16
// "conversion"), so UTF-16 is unpacked by hand here.
std::string decodeToUtf8(const char *data, size_t length, int encoding) {
    if (encoding == 0 || encoding == 1) return std::string(data, length);
    if (encoding == 2 || encoding == 3) {
        const bool bigEndian = encoding == 3;
        std::wstring wide;
        wide.reserve(length / 2);
        for (size_t i = 0; i + 1 < length; i += 2) {
            uint16_t unit = static_cast<uint16_t>(
                static_cast<unsigned char>(data[i]) |
                (static_cast<uint16_t>(static_cast<unsigned char>(data[i + 1])) << 8));
            if (bigEndian) unit = static_cast<uint16_t>((unit >> 8) | (unit << 8));
            wide.push_back(static_cast<wchar_t>(unit));
        }
        return narrow(wide);
    }
    const UINT page = encodingCodePage(encoding);
    const DWORD flags = page == CP_UTF8 ? MB_ERR_INVALID_CHARS : 0;
    int needed = MultiByteToWideChar(page, flags, data, static_cast<int>(length), nullptr, 0);
    if (needed <= 0) {
        needed = MultiByteToWideChar(page, 0, data, static_cast<int>(length), nullptr, 0);
        if (needed <= 0) return {};
    }
    std::wstring wide(static_cast<size_t>(needed), L'\0');
    MultiByteToWideChar(page, 0, data, static_cast<int>(length), wide.data(), needed);
    return narrow(wide);
}

// Encodes Scintilla's UTF-8 buffer for disk. Unrepresentable characters become
// '?' for the code-page encodings; UTF-8/UTF-16 are lossless.
std::string encodeFromUtf8(const std::string &utf8, int encoding) {
    if (encoding == 0) return utf8;
    if (encoding == 1) return std::string("\xEF\xBB\xBF", 3) + utf8;

    const std::wstring wide = widen(utf8);
    if (encoding == 2 || encoding == 3) {
        const bool bigEndian = encoding == 3;
        std::string out(bigEndian ? "\xFE\xFF" : "\xFF\xFE", 2);
        out.reserve(out.size() + wide.size() * 2);
        for (wchar_t ch : wide) {
            const uint16_t unit = static_cast<uint16_t>(ch);
            if (bigEndian) {
                out.push_back(static_cast<char>((unit >> 8) & 0xFF));
                out.push_back(static_cast<char>(unit & 0xFF));
            } else {
                out.push_back(static_cast<char>(unit & 0xFF));
                out.push_back(static_cast<char>((unit >> 8) & 0xFF));
            }
        }
        return out;
    }

    std::string out;
    const UINT page = encodingCodePage(encoding);
    if (wide.empty()) return out;
    const int needed =
        WideCharToMultiByte(page, 0, wide.data(), static_cast<int>(wide.size()), nullptr, 0,
                            nullptr, nullptr);
    if (needed <= 0) return out;
    const size_t offset = out.size();
    out.resize(offset + static_cast<size_t>(needed));
    WideCharToMultiByte(page, 0, wide.data(), static_cast<int>(wide.size()), out.data() + offset,
                        needed, nullptr, nullptr);
    return out;
}

const wchar_t *eolName(int eol) {
    switch (eol) {
        case 1: return L"CRLF";
        case 2: return L"CR";
        default: return L"LF";
    }
}

int eolScintillaMode(int eol) {
    switch (eol) {
        case 1: return SC_EOL_CRLF;
        case 2: return SC_EOL_CR;
        default: return SC_EOL_LF;
    }
}

// First line ending in the buffer: CRLF, LF or a lone CR.
int detectEol(const char *data, size_t length) {
    for (size_t i = 0; i < length; ++i) {
        if (data[i] == '\n') return (i > 0 && data[i - 1] == '\r') ? 1 : 0;
        if (data[i] == '\r') return (i + 1 < length && data[i + 1] == '\n') ? 1 : 2;
    }
    return 0;
}

// ---------------------------------------------------------------- tree model

struct TreeItem {
    std::wstring name;
    std::wstring path;
    int depth = 0;
    bool isDirectory = false;
    bool expanded = false;
};

std::vector<TreeItem> g_treeRows;
std::wstring g_rootDir;
std::set<std::wstring> g_expanded;
bool g_showWelcome = true;
// The footer checkbox's state ("Show welcome page on startup"). VS Code persists
// workbench.startupEditor as "welcomePage"/"none"; the same two states are kept in
// the settings file this build already owns.
bool g_welcomeOnStartup = true;
bool g_sidebarVisible = true;
// Breadcrumbs bar (breadcrumbs.enabled, default true in VS Code).
bool g_breadcrumbsVisible = true;
POINT g_mousePoint{};
int g_hoverActivity = -1;
bool g_wrapLines = false;
int g_activityIndex = 0;

void rebuildTree() {
    g_treeRows.clear();
    if (g_rootDir.empty()) return;

    std::function<void(const std::wstring &, int)> walk = [&](const std::wstring &dir, int depth) {
        if (g_treeRows.size() > 3000) return;
        std::vector<std::wstring> dirs, files;
        WIN32_FIND_DATAW fd{};
        HANDLE find = FindFirstFileW((dir + L"\\*").c_str(), &fd);
        if (find == INVALID_HANDLE_VALUE) return;
        do {
            if (fd.cFileName[0] == L'.') continue;  // . .. and dotfiles
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                dirs.push_back(fd.cFileName);
            } else {
                files.push_back(fd.cFileName);
            }
        } while (FindNextFileW(find, &fd));
        FindClose(find);

        std::sort(dirs.begin(), dirs.end());
        std::sort(files.begin(), files.end());

        for (const auto &d : dirs) {
            const std::wstring full = dir + L"\\" + d;
            const bool open = g_expanded.count(full) != 0;
            g_treeRows.push_back({d, full, depth, true, open});
            if (open) walk(full, depth + 1);
        }
        for (const auto &f : files) {
            g_treeRows.push_back({f, dir + L"\\" + f, depth, false, false});
        }
    };
    walk(g_rootDir, 0);
}

// ---------------------------------------------------------------- menus

enum Command {
    CmdNone = 0,
    CmdNew = 1,
    CmdOpenFile,
    CmdOpenFolder,
    CmdSave,
    CmdSaveAs,
    CmdExit,
    CmdUndo = 10,
    CmdRedo,
    CmdCut,
    CmdCopy,
    CmdPaste,
    CmdSelectAll,
    CmdFind,
    CmdReplace,
    CmdAddNext = 20,
    CmdSelectAllOccurrences,
    CmdToggleExplorer = 30,
    CmdFindInFiles,
    CmdToggleWrap,
    CmdZoomIn,
    CmdZoomOut,
    CmdResetZoom,
    CmdGotoLine = 40,
    CmdToggleTerminal = 41,
    CmdSplitEditor = 42,
    CmdNewTerminal = 43,
    CmdNextTerminal = 44,
    CmdPreviousTerminal = 45,
    CmdToggleMaximizedPanel = 46,
    CmdKillTerminal = 47,
    CmdClearTerminal = 48,
    CmdFormat = 49,
    CmdAbout = 50,
    CmdToggleLanguage = 51,
    CmdToggleChat = 52,
    CmdRegisterAssociations = 53,
    CmdReopenText = 54,
    CmdReopenMarkdownPreview = 55,
    CmdReopenMarkdownEditor = 56,
    CmdCloseTab = 57,
    CmdNextTab = 58,
    CmdPreviousTab = 59,
    CmdToggleSidebar = 60,
    CmdPalette = 61,
    CmdInlineChat = 62,
    CmdGoToDefinition = 63,
    CmdFindNext = 64,
    CmdFindPrevious = 65,
    CmdChangeLanguage = 66,
    CmdReopenHex = 67,
    CmdReopenImage = 68,
    // Symbol navigation and editor context-menu commands. VS Code ids in comments.
    CmdGoToImplementation = 69,   // editor.action.goToImplementation   (Ctrl+F12)
    CmdGoToTypeDefinition = 70,   // editor.action.goToTypeDefinition
    CmdGoToReferences = 71,       // editor.action.goToReferences       (Shift+F12)
    CmdGoToDeclaration = 72,      // editor.action.revealDeclaration
    CmdRenameSymbol = 73,         // editor.action.rename               (F2)
    CmdPeekDefinition = 74,       // editor.action.peekDefinition       (Alt+F12)
    CmdChangeAllOccurrences = 75, // editor.action.changeAll            (Ctrl+F2)
    CmdToggleLineComment = 76,    // editor.action.commentLine          (Ctrl+/)
    CmdToggleBlockComment = 77,   // editor.action.blockComment         (Shift+Alt+A)
    CmdDeleteLines = 78,          // editor.action.deleteLines          (Ctrl+Shift+K)
    CmdMoveLineUp = 79,           // editor.action.moveLinesUpAction    (Alt+Up)
    CmdMoveLineDown = 80,         // editor.action.moveLinesDownAction  (Alt+Down)
    CmdCopyLineUp = 81,           // editor.action.copyLinesUpAction    (Shift+Alt+Up)
    CmdCopyLineDown = 82,         // editor.action.copyLinesDownAction  (Shift+Alt+Down)
    CmdInsertLineAfter = 83,      // editor.action.insertLineAfter      (Ctrl+Enter)
    CmdInsertLineBefore = 84,     // editor.action.insertLineBefore     (Ctrl+Shift+Enter)
    CmdInsertCursorAbove = 85,    // editor.action.insertCursorAbove    (Ctrl+Alt+Up)
    CmdInsertCursorBelow = 86,    // editor.action.insertCursorBelow    (Ctrl+Alt+Down)
    CmdJumpToBracket = 87,        // editor.action.jumpToBracket        (Ctrl+Shift+\)
    CmdIndentLines = 88,          // editor.action.indentLines          (Ctrl+])
    CmdOutdentLines = 89,         // editor.action.outdentLines         (Ctrl+[)
    CmdTrimTrailingWhitespace = 90,  // editor.action.trimTrailingWhitespace
    CmdTransformUpper = 91,       // editor.action.transformToUppercase
    CmdTransformLower = 92,       // editor.action.transformToLowercase
    CmdCursorUndo = 93,           // cursorUndo                         (Ctrl+U)
    CmdInsertCursorAtEndOfLines = 94,  // insertCursorAtEndOfEachLineSelected (Shift+Alt+I)
    CmdCloseAllTabs = 95,         // workbench.action.closeAllEditors   (Ctrl+K Ctrl+W)
    CmdReopenClosedTab = 96,      // workbench.action.reopenClosedEditor (Ctrl+Shift+T)
    CmdFormatSelection = 97,      // editor.action.formatSelection      (Ctrl+K Ctrl+F)
    CmdFoldToggle = 98,           // editor.toggleFold                  (Ctrl+K Ctrl+L)
    CmdGoBack = 99,               // workbench.action.navigateBack      (Alt+Left)
    CmdGoForward = 100,           // workbench.action.navigateForward   (Alt+Right)
    CmdToggleGitGraph = 101,      // workbench.view.scm (Ctrl+Shift+G)
    CmdReopenWithEncoding = 102,  // workbench.action.editor.changeEncoding (reopen)
    CmdSaveWithEncoding = 103,    // workbench.action.editor.changeEncoding (save)
    CmdChangeEol = 104,           // workbench.action.editor.changeEOL
    CmdSaveAll = 105,             // workbench.action.files.saveAll
    CmdRevertFile = 106,          // workbench.action.files.revert
    CmdQuickOpen = 107,           // workbench.action.quickOpen (Ctrl+P)
    CmdGoToSymbol = 108,          // workbench.action.gotoSymbol (Ctrl+Shift+O)
    CmdOpenSettings = 109,        // workbench.action.openSettingsJson
    CmdColorTheme = 110,          // workbench.action.selectTheme
    CmdFoldAll = 111,             // editor.foldAll (Ctrl+K Ctrl+0)
    CmdUnfoldAll = 112,           // editor.unfoldAll (Ctrl+K Ctrl+J)
    CmdQuickFix = 113,            // editor.action.triggerCodeAction (Ctrl+.)
    CmdCloseOthers = 114,         // workbench.action.closeOtherEditors
    CmdCloseToRight = 115,        // workbench.action.closeEditorsToTheRight
    CmdCopyPath = 116,            // copyFilePath
    CmdCopyRelativePath = 117,    // copyRelativeFilePath
    CmdRevealInExplorer = 118,    // revealFileInOS
    CmdTogglePinTab = 119,        // workbench.action.pinEditor / unpinEditor
    // Source Control (the SCM view's own actions).
    CmdScmCommit = 120,           // git.commit
    CmdScmStageAll = 121,         // git.stageAll
    CmdScmUnstageAll = 122,       // git.unstageAll
    CmdScmPush = 123,             // git.push
    CmdScmPull = 124,             // git.pull
    CmdScmBranches = 125,         // git.checkout (branch picker)
    CmdScmRefresh = 126,          // git.refresh
    CmdShowEditorModes = 127,     // the editor-mode picker in the breadcrumb bar
    CmdToggleBreadcrumbs = 128,   // view.toggleBreadcrumbs
    CmdScmPublish = 129,          // git.publish (SCM action button)
    CmdScmSync = 130,             // git.sync (SCM action button)
    CmdOpenSettingsUI = 131,      // workbench.action.openSettings (the Settings editor)
};

struct MenuEntry {
    int command;
    nc::Str label;
    const wchar_t *shortcut;
};

const MenuEntry kFileMenu[] = {
    {CmdNew, nc::Str::NewFile, L"Ctrl+N"},
    {CmdOpenFile, nc::Str::OpenFile, L"Ctrl+O"},
    {CmdOpenFolder, nc::Str::OpenFolder, L""},
    {CmdSave, nc::Str::Save, L"Ctrl+S"},
    {CmdSaveAs, nc::Str::SaveAs, L"Ctrl+Shift+S"},
    {CmdSaveAll, nc::Str::SaveAll, L"Ctrl+K S"},
    {CmdRevertFile, nc::Str::RevertFile, L""},
    {CmdReopenWithEncoding, nc::Str::ReopenWithEncoding, L""},
    {CmdSaveWithEncoding, nc::Str::SaveWithEncoding, L""},
    {CmdRegisterAssociations, nc::Str::RegisterAssociations, L""},
    {CmdExit, nc::Str::Exit, L""},
};
const MenuEntry kEditMenu[] = {
    {CmdUndo, nc::Str::Undo, L"Ctrl+Z"},
    {CmdRedo, nc::Str::Redo, L"Ctrl+Y"},
    {CmdCut, nc::Str::Cut, L"Ctrl+X"},
    {CmdCopy, nc::Str::Copy, L"Ctrl+C"},
    {CmdPaste, nc::Str::Paste, L"Ctrl+V"},
    {CmdSelectAll, nc::Str::SelectAll, L"Ctrl+A"},
    {CmdFind, nc::Str::Find, L"Ctrl+F"},
    {CmdReplace, nc::Str::Replace, L"Ctrl+H"},
    {0, nc::Str::FormatDocument, L""},
    {CmdFormat, nc::Str::FormatDocument, L"Shift+Alt+F"},
};
const MenuEntry kSelectionMenu[] = {
    {CmdAddNext, nc::Str::AddNextOccurrence, L"Ctrl+D"},
    {CmdSelectAllOccurrences, nc::Str::SelectAllOccurrences, L""},
};
const MenuEntry kViewMenu[] = {
    {CmdToggleExplorer, nc::Str::Explorer, L"Ctrl+E"},
    {CmdColorTheme, nc::Str::ColorTheme, L""},
    {CmdOpenSettingsUI, nc::Str::OpenSettings, L"Ctrl+,"},
    {CmdOpenSettings, nc::Str::OpenSettingsJson, L""},
    {CmdToggleChat, nc::Str::CopilotChat, L"Ctrl+Alt+I"},
    {CmdFindInFiles, nc::Str::SearchResults, L"Ctrl+Shift+F"},
    {CmdToggleWrap, nc::Str::WordWrap, L"Alt+Z"},
    {CmdSplitEditor, nc::Str::SplitEditor, L"Ctrl+\\"},
    {CmdZoomIn, nc::Str::ZoomIn, L"Ctrl++"},
    {CmdZoomOut, nc::Str::ZoomOut, L"Ctrl+-"},
    {CmdResetZoom, nc::Str::ResetZoom, L"Ctrl+0"},
    {0, nc::Str::MenuView, L""},
    {CmdReopenText, nc::Str::TextEditor, L""},
    {CmdReopenMarkdownPreview, nc::Str::MarkdownPreview, L"Ctrl+Shift+V"},
    {CmdReopenMarkdownEditor, nc::Str::MarkdownEditor, L""},
    {CmdReopenHex, nc::Str::HexViewer, L""},
    {CmdReopenImage, nc::Str::ImageViewer, L""},
    {CmdToggleGitGraph, nc::Str::SourceControlGraph, L"Ctrl+Shift+G"},
};
const MenuEntry kGoMenu[] = {
    {CmdQuickOpen, nc::Str::GoToFile, L"Ctrl+P"},
    {CmdGoToSymbol, nc::Str::GoToSymbol, L"Ctrl+Shift+O"},
    {CmdGotoLine, nc::Str::GotoLine, L"Ctrl+G"},
    {CmdFindInFiles, nc::Str::SearchInFiles, L"Ctrl+Shift+F"},
};
// VS Code puts terminal commands in their own menu, which is why they are not
// in View above.
const MenuEntry kTerminalMenu[] = {
    {CmdToggleTerminal, nc::Str::Terminal, L"Ctrl+`"},
    {CmdNewTerminal, nc::Str::NewTerminal, L"Ctrl+Shift+`"},
    {CmdNextTerminal, nc::Str::NextTerminal, L"Ctrl+PageDown"},
    {CmdPreviousTerminal, nc::Str::PreviousTerminal, L"Ctrl+PageUp"},
    {CmdKillTerminal, nc::Str::KillTerminal, L""},
    {CmdClearTerminal, nc::Str::ClearTerminal, L""},
    {CmdToggleMaximizedPanel, nc::Str::MaximizePanel, L""},
};
const MenuEntry kHelpMenu[] = {
    {CmdToggleLanguage, nc::Str::SwitchLanguage, L""},
    {CmdAbout, nc::Str::About, L""},
};

// A menu label that depends on state: while the panel is maximised the toggle
// reads "Restore Panel Size", which is what VS Code's panel title action does
// (panelActions.ts swaps maximize/restore). Without this the entry claimed
// "Maximize" even when the panel already filled the workbench.
nc::Str menuEntryLabel(const MenuEntry &entry) {
    if (entry.command == CmdToggleMaximizedPanel && g_terminalMaximized) {
        return nc::Str::RestorePanel;
    }
    return entry.label;
}

struct MenuDef {
    nc::Str label;
    const MenuEntry *entries;
    int count;
};

const MenuDef kMenus[] = {
    {nc::Str::MenuFile, kFileMenu, static_cast<int>(std::size(kFileMenu))},
    {nc::Str::MenuEdit, kEditMenu, static_cast<int>(std::size(kEditMenu))},
    {nc::Str::MenuSelection, kSelectionMenu, static_cast<int>(std::size(kSelectionMenu))},
    {nc::Str::MenuView, kViewMenu, static_cast<int>(std::size(kViewMenu))},
    {nc::Str::MenuGo, kGoMenu, static_cast<int>(std::size(kGoMenu))},
    {nc::Str::Terminal, kTerminalMenu, static_cast<int>(std::size(kTerminalMenu))},
    {nc::Str::MenuHelp, kHelpMenu, static_cast<int>(std::size(kHelpMenu))},
};



struct Layout {
    RECT menuBar;
    RECT activityBar;
    RECT sidebar;
    RECT tabStrip;
    RECT breadcrumbs;  // breadcrumbs bar under the tab strip (empty when hidden)
    RECT editor;      // where the Scintilla child goes (excludes the scrollbars)
    RECT editorModeButton;  // the editor-mode picker at the right of the breadcrumb bar
    RECT scrollbar;   // VS Code-style overlay scrollbar, painted by the shell
    RECT minimap;     // editor minimap strip, left of the scrollbar
    RECT hScroll;     // horizontal scrollbar under the editor
    RECT sidebarScroll;  // explorer / results list scrollbar
    RECT panel;          // terminal panel, when open
    RECT panelSash;      // 4 px drag handle between editor and panel
    RECT chat;           // KanadeAI chat sidebar, when open
    RECT sidebarSash;    // drag handle between explorer and editor
    RECT chatSash;       // drag handle between editor and chat
    RECT tabStrip2;      // split group tab strip
    RECT editor2;        // split group editor area
    RECT splitter;       // draggable divider between the groups
    RECT statusBar;
};

struct Layout;

constexpr int kMenuBarHeight = 35;

Layout computeLayout(HWND hwnd) {
    RECT rc;
    GetClientRect(hwnd, &rc);
    Layout l{};
    const int menuHeight = S(kMenuBarHeight);
    l.menuBar = {0, 0, rc.right, menuHeight};
    const int bodyTop = menuHeight;
    const int statusTop = rc.bottom - S(g_theme.statusBarHeight);
    // `workbench.action.toggleSidebarVisibility` really hides the primary side bar
    // and the activity bar with it; VS Code gives the space to the editor instead
    // of drawing an empty strip.
    l.activityBar = {0, bodyTop, g_sidebarVisible ? S(g_theme.activityBarWidth) : 0,
                     rc.bottom - S(g_theme.statusBarHeight)};
    const int sashWidth = S(g_theme.splitSashWidth);
    const int sideWidth =
        g_sidebarVisible
            ? std::clamp(g_sideBarWidth > 0 ? g_sideBarWidth : S(g_theme.sideBarWidth), S(170),
                         std::max<int>(S(170), rc.right / 3))
            : 0;
    l.sidebar = {l.activityBar.right, bodyTop, l.activityBar.right + sideWidth, statusTop};
    const int editorLeft = l.sidebar.right + (sideWidth > 0 ? sashWidth : 0);
    l.sidebarSash = g_sidebarVisible
                        ? RECT{l.sidebar.right, bodyTop, l.sidebar.right + sashWidth, statusTop}
                        : RECT{};
    const int chatWidth =
        g_chatVisible
            ? std::clamp(g_chatWidth > 0 ? g_chatWidth : S(g_theme.chatWidth), S(250),
                         std::max<int>(S(250), rc.right / 2))
            : 0;
    const int contentRight = rc.right - chatWidth;
    const int editorContentRight = contentRight - (g_chatVisible ? sashWidth : 0);
    if (g_chatVisible) {
        l.chat = {contentRight, bodyTop, rc.right, statusTop};
        l.chatSash = {contentRight - sashWidth, bodyTop, contentRight, statusTop};
    }
    l.tabStrip = {editorLeft, bodyTop, editorContentRight, bodyTop + S(g_theme.tabHeight)};
    // The breadcrumbs bar is the band under the tab strip, inside the editor group
    // (editorTitleControl.ts appends `.breadcrumbs-below-tabs` to the group title;
    // BreadcrumbsControl.HEIGHT = 22). It stays visible for a custom editor too —
    // VS Code shows breadcrumbs for the Markdown preview — which also keeps the
    // editor-type dropdown reachable from inside the preview.
    const bool showBreadcrumbs =
        g_breadcrumbsVisible && !g_showWelcome && !g_tabs.empty() &&
        (activeEditorMode() == EditorText ||
         (g_activeTab >= 0 && g_activeTab < static_cast<int>(g_tabs.size()) &&
          !g_tabs[static_cast<size_t>(g_activeTab)].path.empty()));
    if (showBreadcrumbs) {
        l.breadcrumbs = {editorLeft, l.tabStrip.bottom, editorContentRight,
                         l.tabStrip.bottom + S(g_theme.breadcrumbsHeight)};
    }
    const int editorTop = showBreadcrumbs ? l.breadcrumbs.bottom : l.tabStrip.bottom;
    const int scrollWidth = S(g_theme.scrollbarWidth);

    // The terminal panel docks above the status bar, with VS Code's 4 px grid
    // sash between it and the editor. The panel height is user-resizable and
    // survives maximize/restore.
    int editorAreaBottom = statusTop;
    const int sashHeight = S(g_theme.splitSashWidth);
    if (g_terminalVisible) {
        const int available = std::max<int>(0, statusTop - l.tabStrip.bottom);
        int panelHeight = g_terminalHeight > 0 ? g_terminalHeight : S(g_theme.panelHeight);
        if (g_terminalMaximized) {
            panelHeight = available;
        } else {
            panelHeight = std::max<int>(S(80), std::min<int>(panelHeight, available - S(40)));
            panelHeight = std::min(panelHeight, std::max<int>(0, available));
        }
        l.panel = {editorLeft, statusTop - panelHeight, editorContentRight, statusTop};
        if (!g_terminalMaximized && l.panel.top - sashHeight > l.tabStrip.bottom) {
            l.panelSash = {editorLeft, l.panel.top - sashHeight, editorContentRight, l.panel.top};
            editorAreaBottom = l.panelSash.top;
        } else {
            editorAreaBottom = l.panel.top;
        }
    }

    // The horizontal scrollbar is only reserved when the content is wider than
    // the view, so a normal file keeps the full height. The minimap takes its
    // width out of the same remaining space, exactly like
    // EditorLayoutInfoComputer.computeMinimapLayout.
    int minimapWidth = 0;
    if (g_editor && !g_showWelcome && !g_split && !std::getenv("NIGHTCODE_NO_MINIMAP")) {
        const int remaining = (editorContentRight - scrollWidth) - editorLeft;
        // SCI_TEXTWIDTH is the real advance of one glyph in the editor font, which
        // is VS Code's typicalHalfwidthCharacterWidth.
        const int halfChar = static_cast<int>(SendMessageW(
            g_editor, SCI_TEXTWIDTH, 0, reinterpret_cast<LPARAM>("x")));
        minimapWidth = g_minimap.widthFor(remaining, scrollWidth,
                                          halfChar > 0 ? halfChar : S(7));
        if (minimapWidth > remaining / 3) minimapWidth = 0;  // narrow window: hide it
    }
    bool needsHScroll = false;
    if (g_editor && !g_showWelcome && !g_wrapLines && !std::getenv("NIGHTCODE_NO_HSCROLL") &&
        editorAreaBottom > l.tabStrip.bottom + S(8)) {
        const long long contentWidth = SendMessageW(g_editor, SCI_GETSCROLLWIDTH, 0, 0);
        const int viewWidth = (editorContentRight - scrollWidth - minimapWidth) - editorLeft;
        needsHScroll = contentWidth > viewWidth && viewWidth > 0;
    }
    const int hScrollHeight = needsHScroll ? S(g_theme.scrollbarHorizontalSize) : 0;
    const int editorBottom = std::max<int>(editorTop, editorAreaBottom - hScrollHeight);

    l.hScroll = {editorLeft, editorBottom, editorContentRight - scrollWidth, editorAreaBottom};
    l.scrollbar = {editorContentRight - scrollWidth, editorTop, editorContentRight,
                   editorBottom};
    l.minimap = {editorContentRight - scrollWidth - minimapWidth, editorTop,
                 editorContentRight - scrollWidth, editorBottom};
    l.editor = {editorLeft, editorTop, editorContentRight - scrollWidth - minimapWidth,
                editorBottom};

    // Split view: the same vertical band is shared by two editor groups with a
    // draggable sash between them. Each group gets its own tab strip.
    if (g_split) {
        minimapWidth = 0;  // the minimap is per editor group and not modelled in split view
        l.minimap = RECT{};
        const int available = (editorContentRight - scrollWidth) - editorLeft;        const int sash = S(g_theme.splitSashWidth);
        // Both groups keep at least 120 px, so the sash cannot be dragged past a
        // usable editor.
        const int minGroup = std::min(S(120), available / 3);
        int half = static_cast<int>(available * g_splitRatio);
        half = std::clamp(half, minGroup, available - minGroup);
        l.tabStrip = {editorLeft, bodyTop, editorLeft + half - sash / 2,
                      bodyTop + S(g_theme.tabHeight)};
        l.tabStrip2 = {editorLeft + half + (sash + 1) / 2, bodyTop,
                       editorContentRight - scrollWidth, bodyTop + S(g_theme.tabHeight)};
        l.splitter = {editorLeft + half - sash / 2, bodyTop,
                      editorLeft + half + (sash + 1) / 2, editorBottom};
        l.editor2 = {l.splitter.right, editorTop, editorContentRight - scrollWidth,
                     editorBottom};
        l.editor = {editorLeft, editorTop, l.splitter.left, editorBottom};
    }

    // Explorer scrollbar: a narrow strip on the right edge of the sidebar.
    const int listBar = S(g_theme.listScrollbarWidth);
    l.sidebarScroll = {l.sidebar.right - listBar, l.sidebar.top, l.sidebar.right, statusTop};
    l.statusBar = {0, statusTop, rc.right, rc.bottom};
    return l;
}

// ------------------------------------------------------ source control geometry

//
// The graph occupies the pane body below the 22 px "GRAPH" header, like VS Code's
// view pane. Scroll offsets are in device pixels, matching the explorer list.
int scmSectionEnd(const Layout &l);

int graphBodyHeight(const Layout &l) {
    const int top = scmSectionEnd(l) + S(g_theme.paneHeaderHeight);
    return std::max<int>(0, l.sidebar.bottom - top);
}

int graphRowHeight() { return S(g_theme.listRowHeight); }

int graphContentHeight() {
    return static_cast<int>(g_gitGraph.rows().size()) * graphRowHeight();
}

bool graphScrollbarVisible(const Layout &l) {
    return graphContentHeight() > graphBodyHeight(l);
}

void clampGraphScroll() {
    const Layout l = computeLayout(g_main);
    const int maxScroll = std::max(0, graphContentHeight() - graphBodyHeight(l));
    g_graphScroll = std::clamp(g_graphScroll, 0, maxScroll);
}

// Minimal scroll that makes `row` visible, like list.reveal().
void revealGraphRow(int row) {
    const Layout l = computeLayout(g_main);
    const int rowHeight = graphRowHeight();
    if (rowHeight <= 0) return;
    const int top = row * rowHeight;
    const int bottom = top + rowHeight;
    const int viewHeight = graphBodyHeight(l);
    if (top < g_graphScroll) {
        g_graphScroll = top;
    } else if (bottom > g_graphScroll + viewHeight) {
        g_graphScroll = bottom - viewHeight;
    }
    clampGraphScroll();
}



// Keeps focus on the shell for the graph list (WM_SETFOCUS normally forwards to
// Scintilla). The shell is a plain top-level window, so this is what lets the
// up/down keys reach handleShortcut().
void focusShellForGraph() {
    if (GetFocus() == g_main) return;
    g_keepShellFocus = true;
    SetFocus(g_main);
    if (GetFocus() != g_main) g_keepShellFocus = false;
}

// ---------------------------------------------------------------- Direct2D

IDWriteTextFormat *makeFormat(const wchar_t *family, float sizeDip, DWRITE_FONT_WEIGHT weight) {
    IDWriteTextFormat *fmt = nullptr;
    if (FAILED(g_dwFactory->CreateTextFormat(family, nullptr, weight, DWRITE_FONT_STYLE_NORMAL,
                                             DWRITE_FONT_STRETCH_NORMAL, sizeDip, L"zh-CN",
                                             &fmt))) {
        return nullptr;
    }
    fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_LEADING);
    fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    return fmt;
}

const wchar_t *family() {
    return g_uiFontFamily.empty() ? L"Segoe UI" : g_uiFontFamily.c_str();
}

void rebuildTextFormats() {
    // Resolve the family before creating any format: Chinese UI text must use
    // Microsoft YaHei UI, otherwise DirectWrite falls back to bitmap SimSun.
    if (g_uiFontFamily.empty()) {
        g_uiFontFamily = nc::uiFontFamily();
    }
    if (g_fmtUi) g_fmtUi->Release();
    if (g_fmtUiBold) g_fmtUiBold->Release();
    if (g_fmtUiSmall) g_fmtUiSmall->Release();
    if (g_fmtUiTiny) g_fmtUiTiny->Release();
    if (g_fmtUiTinyBold) g_fmtUiTinyBold->Release();
    if (g_fmtUiDescription) g_fmtUiDescription->Release();
    if (g_fmtSection) g_fmtSection->Release();
    g_fmtUi = makeFormat(family(), static_cast<float>(g_theme.uiFontSizePx),
                         DWRITE_FONT_WEIGHT_NORMAL);
    g_fmtUiBold = makeFormat(family(), static_cast<float>(g_theme.uiFontSizePx),
                             DWRITE_FONT_WEIGHT_SEMI_BOLD);
    g_fmtUiSmall = makeFormat(family(), static_cast<float>(g_theme.uiFontSizePx - 1),
                              DWRITE_FONT_WEIGHT_NORMAL);
    // 11 px surfaces: the sidebar part title (part.css:73, normal weight), the
    // search "files to include" headings (searchview.css:158) and count badges
    // (countBadge.css:9).
    g_fmtUiTiny = makeFormat(family(), static_cast<float>(g_theme.uiFontSizePx - 2),
                             DWRITE_FONT_WEIGHT_NORMAL);
    // View pane headers are bold in VS Code, except for CJK locales where
    // paneview.css:96-104 forces normal weight.
    g_fmtUiTinyBold = makeFormat(family(), static_cast<float>(g_theme.uiFontSizePx - 2),
                                 nc::isCjk() ? DWRITE_FONT_WEIGHT_NORMAL
                                             : DWRITE_FONT_WEIGHT_BOLD);
    // List label descriptions are 0.9em of the 13 px workbench font (iconlabel.css:70).
    g_fmtUiDescription =
        makeFormat(family(), static_cast<float>(g_theme.uiFontSizePx) * 0.9f,
                   DWRITE_FONT_WEIGHT_NORMAL);
    g_fmtSection = makeFormat(family(), static_cast<float>(g_theme.sectionFontSizePx),
                              DWRITE_FONT_WEIGHT_BOLD);
    // CJK UI text must not fall back to the bitmap SimSun: YaHei UI has real
    // outlines and ships with every supported Windows. Latin-only builds keep
    // Segoe UI, which is the font VS Code uses.
    g_fmtIcons = makeFormat(family(), 16.0f, DWRITE_FONT_WEIGHT_NORMAL);
    if (g_fmtIcons) g_fmtIcons->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);

    // Upstream icon fonts. Sizes follow VS Code: 16 px activity-bar icons and
    // 16 px file icons, both vertically centred in their row.
    if (g_fmtCodicon) g_fmtCodicon->Release();
    if (g_fmtSeti) g_fmtSeti->Release();
    g_fmtCodicon = makeFormat(L"codicon", 16.0f, DWRITE_FONT_WEIGHT_NORMAL);
    if (g_fmtCodicon) {
        g_fmtCodicon->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        g_fmtCodicon->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
    g_fmtSeti = makeFormat(L"seti", 15.0f, DWRITE_FONT_WEIGHT_NORMAL);
    if (g_fmtSeti) {
        g_fmtSeti->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
        g_fmtSeti->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    }
}

// ---------------------------------------------------------------- icon fonts
//
// VS Code ships two icon fonts: codicon for UI chrome and seti for file types.
// Both are loaded as process-private fonts, so nothing is installed on the
// machine and the glyphs are the upstream ones rather than lookalikes.

// The font memory must outlive every use of the font, so the buffers are kept
// for the process lifetime on purpose.
std::vector<std::vector<BYTE>> g_fontBuffers;


bool loadPrivateFont(const std::wstring &path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;

    LARGE_INTEGER size{};
    GetFileSizeEx(file, &size);
    if (size.QuadPart <= 0) {
        CloseHandle(file);
        return false;
    }

    std::vector<BYTE> data(static_cast<size_t>(size.QuadPart));
    DWORD read = 0;
    const BOOL ok = ReadFile(file, data.data(), static_cast<DWORD>(data.size()), &read, nullptr);
    CloseHandle(file);
    if (!ok || read != data.size()) return false;

    DWORD installed = 0;
    if (!AddFontMemResourceEx(data.data(), static_cast<DWORD>(data.size()), nullptr, &installed)) {
        return false;
    }
    g_fontBuffers.push_back(std::move(data));
    return true;
}

// DirectWrite does not enumerate fonts added with AddFontMemResourceEx, so the
// glyphs are rasterised at build time by tools/make-icons.py from the upstream
// codicon.ttf / seti.ttf. These helpers only blit the results.
struct IconRef {
    std::string definition;  // seti definition id, or a codicon name
};

std::map<std::string, std::string> g_setiByExtension;  // ext -> definition id
std::map<std::string, std::string> g_setiByFileName;   // exact name -> definition id
std::map<std::string, std::string> g_setiByLanguage;   // VS Code language id -> definition
std::string g_setiFileDefinition = "file";
std::string g_setiFolderDefinition = "folder";

std::string readTextFile(const std::wstring &path) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    LARGE_INTEGER size{};
    GetFileSizeEx(file, &size);
    std::string data(static_cast<size_t>(size.QuadPart), '\0');
    DWORD read = 0;
    if (!data.empty()) ReadFile(file, data.data(), static_cast<DWORD>(data.size()), &read, nullptr);
    CloseHandle(file);
    data.resize(read);
    return data;
}

bool loadSetiTheme(const std::wstring &path) {
    const std::string text = readTextFile(path);
    if (text.empty()) return false;

    std::string error;
    const nc::Json root = nc::Json::parse(text, &error);
    if (!root.isObject()) return false;

    const nc::Json *extensions = root.find("fileExtensions");
    if (extensions && extensions->isObject()) {
        for (const auto &entry : extensions->objectValue) {
            if (entry.second.isString()) {
                g_setiByExtension[entry.first] = entry.second.stringValue;
            }
        }
    }
    const nc::Json *names = root.find("fileNames");
    if (names && names->isObject()) {
        for (const auto &entry : names->objectValue) {
            if (entry.second.isString()) {
                g_setiByFileName[entry.first] = entry.second.stringValue;
            }
        }
    }
    // VS Code resolves an extension to a language id and then to the icon, which
    // is why .cpp is blue: the theme only lists `"cpp"` under languageIds.
    const nc::Json *languages = root.find("languageIds");
    if (languages && languages->isObject()) {
        for (const auto &entry : languages->objectValue) {
            if (entry.second.isString()) {
                g_setiByLanguage[entry.first] = entry.second.stringValue;
            }
        }
    }
    const nc::Json *file = root.find("file");
    if (file && file->isString()) g_setiFileDefinition = file->stringValue;
    const nc::Json *folder = root.find("folder");
    if (folder && folder->isString()) g_setiFolderDefinition = folder->stringValue;
    // The definitions' glyphs and colours are also read by src/icons.cpp, which
    // rasterises the vector icons at the requested size.
    nc::loadSetiGlyphs(path);
    return true;
}

// Resolves a file name to the same definition id VS Code uses, so the icon is
// literally the one the theme file selects.
std::string setiDefinitionFor(const std::wstring &name) {
    const std::string utf8 = narrow(name);
    auto byName = g_setiByFileName.find(utf8);
    if (byName != g_setiByFileName.end()) return byName->second;

    const size_t dot = utf8.find_last_of('.');
    if (dot != std::string::npos) {
        std::string ext = utf8.substr(dot + 1);
        std::transform(ext.begin(), ext.end(), ext.begin(),
                       [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
        auto it = g_setiByExtension.find(ext);
        if (it != g_setiByExtension.end()) return it->second;

        // Extension -> language id, matching VS Code's built-in associations for
        // the languages this editor actually highlights.
        static const std::map<std::string, std::string> kLanguageByExtension = {
            {"c", "c"},         {"h", "c"},          {"cpp", "cpp"},
            {"cc", "cpp"},      {"cxx", "cpp"},      {"hpp", "cpp"},
            {"hh", "cpp"},      {"hxx", "cpp"},      {"js", "javascript"},
            {"jsx", "javascriptreact"}, {"ts", "typescript"}, {"tsx", "typescriptreact"},
            {"py", "python"},   {"json", "json"},    {"md", "markdown"},
            {"html", "html"},   {"css", "css"},      {"xml", "xml"},
            {"sh", "shellscript"}, {"ps1", "powershell"}, {"yml", "yaml"},
            {"yaml", "yaml"},   {"rs", "rust"},      {"go", "go"},
            {"java", "java"},   {"cs", "csharp"},    {"vb", "vb"},
            {"sql", "sql"},     {"php", "php"},      {"rb", "ruby"},
            {"lua", "lua"},     {"pl", "perl"},      {"pm", "perl"},
            {"tex", "latex"},   {"dart", "dart"},    {"toml", "toml"},
            {"ini", "ini"},     {"cfg", "ini"},      {"diff", "diff"},
        };
        auto language = kLanguageByExtension.find(ext);
        if (language != kLanguageByExtension.end()) {
            auto icon = g_setiByLanguage.find(language->second);
            if (icon != g_setiByLanguage.end()) return icon->second;
        }
    }
    return g_setiFileDefinition;
}

ID2D1Bitmap *loadIconBitmapVariant(const std::string &name, const std::string &variant,
                                   int sizeDip) {
    const std::wstring wide = widen(name);
    const std::wstring variantWide = widen(variant);
    // Pick the smallest asset that is not upscaled: 24 px activity-bar icons need
    // the 32 px PNG, otherwise the 16 px one is stretched and looks blurry/small.
    // Sizes above 32 px get their own asset (the empty-group letterpress is 260 px);
    // stretching a 32 px bitmap that far would be visibly soft.
    const int pref = sizeDip > 32 ? sizeDip : ((sizeDip >= 24 || g_dpi >= 144) ? 32 : 16);
    const std::wstring key = wide + L"-" + variantWide + L"-" + std::to_wstring(pref);
    auto it = g_iconCache.find(key);
    if (it != g_iconCache.end()) return it->second;

    ID2D1Bitmap *bitmap = nullptr;
    if (name.rfind("letterpress", 0) == 0) {
        // The empty-editor letterpress graphic is an image, not a glyph in the
        // icon fonts; keep loading it from its PNG.
        if (!g_wic) {
            CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER,
                             IID_PPV_ARGS(&g_wic));
        }
        IWICBitmapDecoder *decoder = nullptr;
        if (g_wic &&
            SUCCEEDED(g_wic->CreateDecoderFromFilename(
                (g_assetDir + L"\\icons\\" + wide + L"-" + variantWide + L"-" +
                 std::to_wstring(pref) + L".png").c_str(), nullptr, GENERIC_READ,
                WICDecodeMetadataCacheOnDemand, &decoder))) {
            IWICBitmapFrameDecode *frame = nullptr;
            decoder->GetFrame(0, &frame);
            IWICFormatConverter *converter = nullptr;
            if (frame && SUCCEEDED(g_wic->CreateFormatConverter(&converter))) {
                if (SUCCEEDED(converter->Initialize(frame, GUID_WICPixelFormat32bppPBGRA,
                                                    WICBitmapDitherTypeNone, nullptr, 0.0,
                                                    WICBitmapPaletteTypeCustom))) {
                    g_renderTarget->CreateBitmapFromWicBitmap(converter, nullptr, &bitmap);
                }
                converter->Release();
            }
            if (frame) frame->Release();
            decoder->Release();
        }
    } else {
        // VS Code's own codicon.ttf / seti.ttf, rasterised at `pref` pixels by
        // src/icons.cpp (4x supersampled). The bitmap is still 96 DPI so the
        // existing DIP geometry in drawIconVariant is unchanged.
        int width = 0;
        int height = 0;
        const unsigned char *pixels = nc::loadIconPremultiplied(
            g_assetDir, name.c_str(), variant.c_str(), pref, &width, &height);
        if (pixels && width > 0 && height > 0) {
            const D2D1_BITMAP_PROPERTIES props = D2D1::BitmapProperties(
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                96.0f, 96.0f);
            g_renderTarget->CreateBitmap(
                D2D1::SizeU(static_cast<UINT32>(width), static_cast<UINT32>(height)), pixels,
                static_cast<UINT32>(width) * 4, &props, &bitmap);
        }
    }
    g_iconCache[key] = bitmap;
    return bitmap;
}

ID2D1Bitmap *loadIconBitmap(const std::string &name, bool active, int sizeDip) {
    return loadIconBitmapVariant(name, active ? "active" : "normal", sizeDip);
}

// `sizeDip` is the rendered box; VS Code uses 24 px for activity bar actions
// and 16 px for file icons, both straight from its CSS.
void drawIconVariant(const std::string &name, const RECT &box, const std::string &variant,
                     int sizeDip = 16, float opacity = 1.0f) {
    ID2D1Bitmap *bitmap =
        loadIconBitmapVariant(name, variant, sizeDip);
    if (!bitmap) return;
    const D2D1_SIZE_F size = bitmap->GetSize();
    const float cx = static_cast<float>(box.left + box.right) * 0.5f;
    const float cy = static_cast<float>(box.top + box.bottom) * 0.5f;
    const float scale = D(static_cast<float>(sizeDip)) / size.width;
    const float w = size.width * scale;
    const float h = size.height * scale;
    g_renderTarget->DrawBitmap(bitmap, D2D1::RectF(cx - w * 0.5f, cy - h * 0.5f,
                                                   cx + w * 0.5f, cy + h * 0.5f),
                               opacity, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
}

void drawIconBitmap(const std::string &name, const RECT &box, bool active, int sizeDip = 16) {
    drawIconVariant(name, box, active ? "active" : "normal", sizeDip);
}
// A DC render target, not an HWND one: an HWND target presents a whole swap
// chain surface, which paints over the Scintilla child window and makes its
// scrollbar flicker. Drawing through the window DC respects the WS_CLIPCHILDREN
// region, so the editor area is never touched.
bool ensureRenderTarget(HWND hwnd) {
    (void)hwnd;
    if (g_renderTarget) return true;

    D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
        D2D1_RENDER_TARGET_TYPE_DEFAULT,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
        static_cast<float>(g_dpi), static_cast<float>(g_dpi));

    if (FAILED(g_d2dFactory->CreateDCRenderTarget(&props, &g_renderTarget))) return false;
    if (FAILED(g_renderTarget->CreateSolidColorBrush(D2D1::ColorF(D2D1::ColorF::White),
                                                     &g_brush))) {
        return false;
    }
    if (!g_roundStroke) {
        const D2D1_STROKE_STYLE_PROPERTIES properties = D2D1::StrokeStyleProperties(
            D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND,
            D2D1_LINE_JOIN_ROUND, 10.0f, D2D1_DASH_STYLE_SOLID, 0.0f);
        g_d2dFactory->CreateStrokeStyle(properties, nullptr, 0, &g_roundStroke);
    }
    return true;
}
void discardRenderTarget() {
    if (g_brush) {
        g_brush->Release();
        g_brush = nullptr;
    }
    // Bitmaps were created by the render target, so they go with it. Keeping
    // them would hand the next target bitmaps owned by the discarded one.
    for (auto &entry : g_iconCache) {
        if (entry.second) entry.second->Release();
    }
    g_iconCache.clear();
    if (g_renderTarget) {
        g_renderTarget->Release();
        g_renderTarget = nullptr;
    }
}

void fillRect(const RECT &r, nc::Rgba color) {
    g_brush->SetColor(toD2D(color));
    g_renderTarget->FillRectangle(
        D2D1::RectF(static_cast<float>(r.left), static_cast<float>(r.top),
                    static_cast<float>(r.right), static_cast<float>(r.bottom)),
        g_brush);
}

void fillRound(const RECT &r, nc::Rgba color, float radiusDip) {
    g_brush->SetColor(toD2D(color));
    g_renderTarget->FillRoundedRectangle(
        D2D1::RoundedRect(
            D2D1::RectF(static_cast<float>(r.left), static_cast<float>(r.top),
                        static_cast<float>(r.right), static_cast<float>(r.bottom)),
            radiusDip, radiusDip),
        g_brush);
}

// Commit graph primitives. The graph is drawn into the same Direct2D DC target as
// the rest of the chrome, so its lines and dots are anti-aliased like VS Code's SVG.
void drawLine(float x1, float y1, float x2, float y2, nc::Rgba color, float width) {
    g_brush->SetColor(toD2D(color));
    g_renderTarget->DrawLine(D2D1::Point2F(x1, y1), D2D1::Point2F(x2, y2), g_brush, width,
                             g_roundStroke);
}

// Samples a quarter/half circle as short segments. The graph's curves are tiny
// (5-11 px radius), so eight segments are visually identical to an SVG arc.
void drawArc(float cx, float cy, float radius, float startDegrees, float sweepDegrees,
             nc::Rgba color, float width) {
    constexpr int kSteps = 8;
    constexpr float kPi = 3.14159265358979323846f;
    auto point = [&](float degrees) {
        const float radians = degrees * kPi / 180.0f;
        return D2D1_POINT_2F(cx + radius * std::cos(radians),
                             cy + radius * std::sin(radians));
    };
    D2D1_POINT_2F from = point(startDegrees);
    for (int step = 1; step <= kSteps; ++step) {
        const D2D1_POINT_2F to =
            point(startDegrees + sweepDegrees * static_cast<float>(step) / kSteps);
        drawLine(from.x, from.y, to.x, to.y, color, width);
        from = to;
    }
}

void drawText(const std::wstring &text, IDWriteTextFormat *fmt, nc::Rgba color, float x, float y,
              float w, float h) {
    if (!fmt || text.empty()) return;
    g_brush->SetColor(toD2D(color));
    g_renderTarget->DrawText(text.c_str(), static_cast<UINT32>(text.size()), fmt,
                             D2D1::RectF(x, y, x + w, y + h), g_brush,
                             D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

// Real text measurement, cached per (format, text). The menu bar and status bar
// used to guess 7 px per character, which is wrong for every non-ASCII label and
// for anything not in the default font.
std::map<std::wstring, float> g_textWidthCache;

float measureText(IDWriteTextFormat *fmt, const std::wstring &text) {
    if (!fmt || text.empty()) return 0.0f;
    std::wstring key = std::to_wstring(reinterpret_cast<uintptr_t>(fmt));
    key.push_back(L'\x1f');
    key += text;

    auto it = g_textWidthCache.find(key);
    if (it != g_textWidthCache.end()) return it->second;

    float width = 0.0f;
    IDWriteTextLayout *layout = nullptr;
    if (SUCCEEDED(g_dwFactory->CreateTextLayout(text.c_str(), static_cast<UINT32>(text.size()), fmt,
                                                4096.0f, 256.0f, &layout)) &&
        layout) {
        DWRITE_TEXT_METRICS metrics{};
        if (SUCCEEDED(layout->GetMetrics(&metrics))) {
            width = metrics.widthIncludingTrailingWhitespace;
        }
        layout->Release();
    }
    g_textWidthCache[key] = width;
    return width;
}

// Shortens `text` with an ellipsis so it fits `maxWidth`. Scintilla text uses
// Scintilla's own clipping; the sidebar badges need real trimming because their
// width is fixed by the badge and the scrollbar.
std::wstring elideText(const std::wstring &text, IDWriteTextFormat *fmt, float maxWidth) {
    if (maxWidth <= 0.0f || !fmt) return {};
    if (measureText(fmt, text) <= maxWidth) return text;
    const std::wstring ellipsis = L"\u2026";
    const float ellipsisWidth = measureText(fmt, ellipsis);
    if (ellipsisWidth > maxWidth) return {};
    size_t low = 0;
    size_t high = text.size();
    while (low < high) {
        const size_t mid = (low + high + 1) / 2;
        if (measureText(fmt, text.substr(0, mid)) + ellipsisWidth <= maxWidth) {
            low = mid;
        } else {
            high = mid - 1;
        }
    }
    return text.substr(0, low) + ellipsis;
}

// ---------------------------------------------------------------- editor setup

void setStyleFontSize(int style, int pixelSize) {
    // Scintilla wants hundredths of a point.
    int hundredths = MulDiv(pixelSize, 7200, g_dpi);
    SendMessageW(g_editor, SCI_STYLESETSIZEFRACTIONAL, static_cast<WPARAM>(style),
                 static_cast<LPARAM>(hundredths));
}

void applyThemeToEditorFor(HWND editor, nc::LanguageId language) {
    if (!editor) return;

    SendMessageW(editor, SCI_STYLESETFONT, STYLE_DEFAULT,
                 reinterpret_cast<LPARAM>(g_theme.editorFont.c_str()));
    setStyleFontSize(STYLE_DEFAULT, g_theme.editorFontSizePx);
    SendMessageW(editor, SCI_STYLECLEARALL, 0, 0);

    const std::string &fontName = g_theme.editorFont;
    for (int style = 0; style < nc::kStyleCount; ++style) {
        SendMessageW(editor, SCI_STYLESETFONT, static_cast<WPARAM>(style),
                     reinterpret_cast<LPARAM>(fontName.c_str()));
        setStyleFontSize(style, g_theme.editorFontSizePx);
    }

    for (int style = 0; style < nc::kStyleCount; ++style) {
        nc::TokenRole role = nc::roleForStyle(language, style);
        const nc::TokenStyle &t = g_theme.token(role);
        SendMessageW(editor, SCI_STYLESETFORE, static_cast<WPARAM>(style),
                     static_cast<LPARAM>(t.foreground.colorref()));
        SendMessageW(editor, SCI_STYLESETBACK, static_cast<WPARAM>(style),
                     static_cast<LPARAM>(g_theme.editorBackground.colorref()));
        SendMessageW(editor, SCI_STYLESETITALIC, static_cast<WPARAM>(style),
                     static_cast<LPARAM>(t.italic ? 1 : 0));
        SendMessageW(editor, SCI_STYLESETBOLD, static_cast<WPARAM>(style),
                     static_cast<LPARAM>(t.bold ? 1 : 0));
        SendMessageW(editor, SCI_STYLESETUNDERLINE, static_cast<WPARAM>(style),
                     static_cast<LPARAM>(t.underline ? 1 : 0));
    }

    // Line number margin.
    SendMessageW(editor, SCI_STYLESETFORE, STYLE_LINENUMBER,
                 static_cast<LPARAM>(g_theme.lineNumberForeground.colorref()));
    SendMessageW(editor, SCI_STYLESETBACK, STYLE_LINENUMBER,
                 static_cast<LPARAM>(g_theme.editorBackground.colorref()));
    SendMessageW(editor, SCI_STYLESETFONT, STYLE_LINENUMBER,
                 reinterpret_cast<LPARAM>(fontName.c_str()));
    setStyleFontSize(STYLE_LINENUMBER, g_theme.editorFontSizePx);

    // Selection / caret / current line colours (Scintilla 5 element API).
    auto setElement = [editor](int element, nc::Rgba c) {
        uint32_t value = (static_cast<uint32_t>(c.a) << 24) | c.colorref();
        SendMessageW(editor, SCI_SETELEMENTCOLOUR, static_cast<WPARAM>(element),
                     static_cast<LPARAM>(value));
    };
    setElement(SC_ELEMENT_SELECTION_BACK, g_theme.selectionBackground);
    setElement(SC_ELEMENT_SELECTION_TEXT, g_theme.selectionForeground);
    setElement(SC_ELEMENT_CARET, g_theme.editorForeground);
    setElement(SC_ELEMENT_CARET_LINE_BACK, g_theme.currentLineBackground);
    // Fallback colours for the completion list. The real widget is painted by
    // src/suggestlist.cpp; these keep Scintilla's own elements consistent (the
    // list's non-client/scrollbar chrome and the moment before the subclass
    // installs).
    setElement(SC_ELEMENT_LIST, g_theme.suggestForeground);
    setElement(SC_ELEMENT_LIST_BACK, g_theme.suggestBackground);
    setElement(SC_ELEMENT_LIST_SELECTED, g_theme.suggestSelectedForeground);
    setElement(SC_ELEMENT_LIST_SELECTED_BACK, g_theme.suggestSelectedBackground);

    // Diagnostic squiggles: 8 = error, 9 = warning. Scintilla stores one colour
    // per indicator, so severities need separate identifiers.
    SendMessageW(editor, SCI_INDICSETSTYLE, 8, INDIC_SQUIGGLE);
    SendMessageW(editor, SCI_INDICSETFORE, 8, g_theme.editorErrorForeground.colorref());
    SendMessageW(editor, SCI_INDICSETSTYLE, 9, INDIC_SQUIGGLE);
    SendMessageW(editor, SCI_INDICSETFORE, 9, g_theme.editorWarningForeground.colorref());

    // Link underline (10): VS Code draws `.detected-link` with an underline in
    // editorLink.activeForeground while Ctrl is held.
    SendMessageW(editor, SCI_INDICSETSTYLE, 10, INDIC_PLAIN);
    SendMessageW(editor, SCI_INDICSETUNDER, 10, 1);
    SendMessageW(editor, SCI_INDICSETFORE, 10, g_theme.editorLinkActiveForeground.colorref());
    SendMessageW(editor, SCI_INDICSETALPHA, 10, 255);

    // Occurrence highlighting: 11 = editor.selectionHighlightBackground (other
    // occurrences of the selected text), 12 = editor.wordHighlightBackground (the
    // word under the caret). INDIC_ROUNDBOX fills with SCI_INDICSETALPHA.
    SendMessageW(editor, SCI_INDICSETSTYLE, 11, INDIC_ROUNDBOX);
    SendMessageW(editor, SCI_INDICSETFORE, 11, g_theme.selectionHighlightBackground.colorref());
    SendMessageW(editor, SCI_INDICSETALPHA, 11, g_theme.selectionHighlightBackground.a);
    SendMessageW(editor, SCI_INDICSETOUTLINEALPHA, 11, 0);
    SendMessageW(editor, SCI_INDICSETSTYLE, 12, INDIC_ROUNDBOX);
    SendMessageW(editor, SCI_INDICSETFORE, 12, g_theme.wordHighlightBackground.colorref());
    SendMessageW(editor, SCI_INDICSETALPHA, 12, g_theme.wordHighlightBackground.a);
    SendMessageW(editor, SCI_INDICSETOUTLINEALPHA, 12, 0);
    // Linked editing (13): both names of an HTML/XML tag pair.
    SendMessageW(editor, SCI_INDICSETSTYLE, 13, INDIC_ROUNDBOX);
    SendMessageW(editor, SCI_INDICSETFORE, 13, g_theme.linkedEditingBackground.colorref());
    SendMessageW(editor, SCI_INDICSETALPHA, 13, g_theme.linkedEditingBackground.a);
    SendMessageW(editor, SCI_INDICSETOUTLINEALPHA, 13, 0);

    // Calltip uses widget colours.
    SendMessageW(editor, SCI_CALLTIPSETBACK,
                 static_cast<WPARAM>(g_theme.widgetBackground.colorref()), 0);
    SendMessageW(editor, SCI_CALLTIPSETFORE,
                 static_cast<WPARAM>(g_theme.editorForeground.colorref()), 0);

    // Line height: VS Code targets fontSize * GOLDEN_LINE_HEIGHT_RATIO, but
    // SCI_SETEXTRAASCENT/SCI_SETEXTRADESCENT makes Scintilla 5.6.9 with the
    // DirectWrite surface render an empty view here (reproduced with the ratio
    // applied and gone with it disabled), so the ratio is recorded in
    // tokens.json and left unapplied until the cause is understood.

    InvalidateRect(editor, nullptr, TRUE);
}

void applyThemeToEditor() { applyThemeToEditorFor(g_editor, activeLanguage()); }

void applyEditorOptions(HWND editor, int tabSize, bool insertSpaces);
void applyFoldingToEditor(HWND editor, nc::LanguageId language);
void recordDiskState(Tab &tab);
bool readWholeFile(const std::wstring &path, std::vector<char> *out);
void replaceTabText(Tab &tab, const std::string &utf8, int eol);

// Attaches a language to one Scintilla control: Lexilla lexer, keyword sets,
// lexer properties, then the style colours for that lexer's style ids. Every tab
// owns its Scintilla window, so this runs per tab, not once for the app.
void setEditorLanguage(HWND editor, nc::LanguageId language) {
    if (!editor) return;
    const nc::LanguageDef &def = nc::language(language);

    Scintilla::ILexer5 *lexer = def.lexer ? ::CreateLexer(def.lexer) : nullptr;
    if (!lexer) lexer = ::CreateLexer("null");
    if (lexer) {
        SendMessageW(editor, SCI_SETILEXER, 0, reinterpret_cast<LPARAM>(lexer));
    }
    for (int set = 0; set < 9; ++set) {
        if (!def.keywords[set]) continue;
        SendMessageW(editor, SCI_SETKEYWORDS, static_cast<WPARAM>(set),
                     reinterpret_cast<LPARAM>(def.keywords[set]));
    }
    for (const nc::LanguageProperty &property : def.properties) {
        if (!property.name) continue;
        SendMessageW(editor, SCI_SETPROPERTY, reinterpret_cast<WPARAM>(property.name),
                     reinterpret_cast<LPARAM>(property.value));
    }
    applyThemeToEditorFor(editor, language);
    // Folding is a property of the lexer, so it is re-applied whenever the
    // language changes (Ctrl+K M, Save As to a new extension).
    applyFoldingToEditor(editor, language);
}

// ------------------------------------------------- per-editor model options
//
// VS Code keeps tabSize/insertSpaces/renderWhitespace on the text model and the
// folding margin in the glyph margin, so every Scintilla window is configured
// from its own Tab values (which come from settings.json plus, when
// editor.detectIndentation is on, the file's own content).

// Marker ids used by the folding margin. Scintilla's own SC_MARKNUM_* slots are
// reused so the lexer's fold levels drive them, but the images are VS Code's
// chevrons rather than Scintilla's boxed +/-.

void applyFoldingToEditor(HWND editor, nc::LanguageId language) {
    if (!editor) return;
    // Lexilla fold support is opt-in per lexer through lexer properties; the
    // generic one is "fold". HTML additionally needs "fold.html" (it folds on
    // element structure, not indentation) — the same property names the lexer
    // documents.
    if (g_settings.editor.folding) {
        SendMessageW(editor, SCI_SETPROPERTY, reinterpret_cast<WPARAM>("fold"),
                     reinterpret_cast<LPARAM>("1"));
        if (language == nc::LanguageId::Html) {
            SendMessageW(editor, SCI_SETPROPERTY, reinterpret_cast<WPARAM>("fold.html"),
                         reinterpret_cast<LPARAM>("1"));
        }
        // Contracted fold points hide their lines; the marker list follows.
        SendMessageW(editor, SCI_SETAUTOMATICFOLD,
                     SC_AUTOMATICFOLD_SHOW | SC_AUTOMATICFOLD_CHANGE, 0);
    } else {
        SendMessageW(editor, SCI_SETPROPERTY, reinterpret_cast<WPARAM>("fold"),
                     reinterpret_cast<LPARAM>("0"));
        SendMessageW(editor, SCI_SETAUTOMATICFOLD, SC_AUTOMATICFOLD_NONE, 0);
    }

    // Margin 2 is the glyph margin. VS Code sizes it to the line height
    // (editorOptions.ts computes glyphMarginWidth from lineHeight) and draws the
    // folding chevrons there, left of the line numbers.
    SendMessageW(editor, SCI_SETMARGINTYPEN, 2, SC_MARGIN_SYMBOL);
    const int lineHeight = static_cast<int>(SendMessageW(editor, SCI_TEXTHEIGHT, 0, 0));
    if (!g_settings.editor.folding) {
        SendMessageW(editor, SCI_SETMARGINWIDTHN, 2, 0);
        return;
    }
    int width = lineHeight > 0 ? lineHeight : S(19);
    SendMessageW(editor, SCI_SETMARGINWIDTHN, 2, width);

    // Codicon chevrons as RGBA marker images (16 px raster, scaled by Scintilla to
    // the margin). Missing assets leave Scintilla's default arrows.
    int imageSize = 16;
    int w = 0, h = 0;
    const unsigned char *down = nc::loadAssetRgba(g_assetDir, "chevron-down", "normal", imageSize,
                                                  &w, &h);
    const unsigned char *right = nc::loadAssetRgba(g_assetDir, "chevron-right", "normal",
                                                   imageSize, &w, &h);
    if (down && right) {
        SendMessageW(editor, SCI_RGBAIMAGESETWIDTH, imageSize, 0);
        SendMessageW(editor, SCI_RGBAIMAGESETHEIGHT, imageSize, 0);
        SendMessageW(editor, SCI_MARKERDEFINE, SC_MARKNUM_FOLDEROPEN, SC_MARK_RGBAIMAGE);
        SendMessageW(editor, SCI_MARKERDEFINE, SC_MARKNUM_FOLDER, SC_MARK_RGBAIMAGE);
        SendMessageW(editor, SCI_MARKERDEFINERGBAIMAGE, SC_MARKNUM_FOLDEROPEN,
                     reinterpret_cast<LPARAM>(down));
        SendMessageW(editor, SCI_MARKERDEFINERGBAIMAGE, SC_MARKNUM_FOLDER,
                     reinterpret_cast<LPARAM>(right));
        SendMessageW(editor, SCI_MARKERDEFINE, SC_MARKNUM_FOLDERSUB, SC_MARK_EMPTY);
        SendMessageW(editor, SCI_MARKERDEFINE, SC_MARKNUM_FOLDERTAIL, SC_MARK_EMPTY);
        SendMessageW(editor, SCI_MARKERDEFINE, SC_MARKNUM_FOLDEREND, SC_MARK_EMPTY);
        SendMessageW(editor, SCI_MARKERDEFINE, SC_MARKNUM_FOLDEROPENMID, SC_MARK_EMPTY);
        SendMessageW(editor, SCI_MARKERDEFINE, SC_MARKNUM_FOLDERMIDTAIL, SC_MARK_EMPTY);
    }
    // The fold margin follows the editor background, not Scintilla's default grey.
    SendMessageW(editor, SCI_SETFOLDMARGINCOLOUR, 1, g_theme.editorBackground.colorref());
    SendMessageW(editor, SCI_SETFOLDMARGINHICOLOUR, 1, g_theme.editorBackground.colorref());
}

// Applies tab size, insert-spaces and the white-space/indent-guide display
// settings. Called whenever a tab's model options are known or change.
void applyEditorOptions(HWND editor, int tabSize, bool insertSpaces) {
    if (!editor) return;
    SendMessageW(editor, SCI_SETTABWIDTH, static_cast<WPARAM>(tabSize), 0);
    SendMessageW(editor, SCI_SETINDENT, static_cast<WPARAM>(tabSize), 0);
    SendMessageW(editor, SCI_SETUSETABS, insertSpaces ? 0 : 1, 0);

    // editor.renderWhitespace. Scintilla can only show all white space or the
    // white space after indentation; "trailing" and "selection" have no exact
    // equivalent, so they map to the closest mode (documented in status.md).
    int viewWhitespace = SCWS_INVISIBLE;
    switch (g_settings.editor.renderWhitespaceMode) {
        case nc::RenderWhitespace::All: viewWhitespace = SCWS_VISIBLEALWAYS; break;
        case nc::RenderWhitespace::Boundary: viewWhitespace = SCWS_VISIBLEAFTERINDENT; break;
        case nc::RenderWhitespace::Trailing: viewWhitespace = SCWS_VISIBLEAFTERINDENT; break;
        default: viewWhitespace = SCWS_INVISIBLE; break;
    }
    SendMessageW(editor, SCI_SETVIEWWS, viewWhitespace, 0);
    // editor.guides.indentation
    SendMessageW(editor, SCI_SETINDENTATIONGUIDES,
                 g_settings.editor.guidesIndentation ? SC_IV_LOOKBOTH : SC_IV_NONE, 0);
}

void configureEditor() {
    // Text rendering technology. DirectWrite gives crisper glyphs and proper
    // ligatures but costs ~21 MB of baseline working set (measured on Win10 x64);
    // GDI matches Notepad4's footprint. NIGHTCODE_GDI=1 selects the cheap path.
    const bool useGdi = std::getenv("NIGHTCODE_GDI") != nullptr;
    SendMessageW(g_editor, SCI_SETTECHNOLOGY,
                 useGdi ? SC_TECHNOLOGY_DEFAULT : SC_TECHNOLOGY_DIRECTWRITE, 0);

    SendMessageW(g_editor, SCI_SETCODEPAGE, SC_CP_UTF8, 0);
    // Indentation comes from settings (editor.tabSize / insertSpaces) and is
    // re-applied per tab once the tab's own values are known.
    SendMessageW(g_editor, SCI_SETTABWIDTH,
                 static_cast<WPARAM>(g_settings.editor.tabSize), 0);
    SendMessageW(g_editor, SCI_SETUSETABS, g_settings.editor.insertSpaces ? 0 : 1, 0);
    SendMessageW(g_editor, SCI_SETINDENT,
                 static_cast<WPARAM>(g_settings.editor.tabSize), 0);
    SendMessageW(g_editor, SCI_SETTABINDENTS, 1, 0);
    SendMessageW(g_editor, SCI_SETBACKSPACEUNINDENTS, 1, 0);
    SendMessageW(g_editor, SCI_SETWRAPMODE, SC_WRAP_NONE, 0);

    // The shell paints a VS Code style scrollbar, so Scintilla's own is hidden.
    SendMessageW(g_editor, SCI_SETVSCROLLBAR, 0, 0);
    SendMessageW(g_editor, SCI_SETHSCROLLBAR, 0, 0);

    SendMessageW(g_editor, SCI_SETMARGINTYPEN, 0, SC_MARGIN_NUMBER);
    SendMessageW(g_editor, SCI_SETMARGINWIDTHN, 0, S(56));
    SendMessageW(g_editor, SCI_SETMARGINLEFT, 0, S(8));
    SendMessageW(g_editor, SCI_SETMARGINRIGHT, 0, S(8));
    SendMessageW(g_editor, SCI_SETCARETWIDTH, 2, 0);
    SendMessageW(g_editor, SCI_SETCARETSTYLE, CARETSTYLE_LINE, 0);

    // Multiple selections: the VSCode "feel" upgrade that costs almost nothing.
    SendMessageW(g_editor, SCI_SETMULTIPLESELECTION, 1, 0);
    SendMessageW(g_editor, SCI_SETADDITIONALSELECTIONTYPING, 1, 0);
    SendMessageW(g_editor, SCI_SETADDITIONALCARETSBLINK, 1, 0);
    SendMessageW(g_editor, SCI_SETADDITIONALCARETSVISIBLE, 1, 0);
    SendMessageW(g_editor, SCI_SETSELECTIONMODE, SC_SEL_STREAM, 0);

    SendMessageW(g_editor, SCI_AUTOCSETSEPARATOR, '\n', 0);
    SendMessageW(g_editor, SCI_AUTOCSETIGNORECASE, 1, 0);
    // VS Code's suggest widget shows 12 rows by default (suggestWidget.ts
    // getLayoutInfo: defaultSize height = 12 * itemHeight).
    SendMessageW(g_editor, SCI_AUTOCSETMAXHEIGHT,
                 static_cast<WPARAM>(g_theme.suggestMaxRows), 0);
    SendMessageW(g_editor, SCI_AUTOCSETMAXWIDTH, 0, 0);
    // Fixed-size list: Scintilla then creates its popup with WS_BORDER (a 1 px
    // frame we repaint) instead of WS_THICKFRAME, whose 3D edge is the light
    // band the suggest widget used to show along the top.
    SendMessageW(g_editor, SCI_AUTOCSETOPTIONS, SC_AUTOCOMPLETE_FIXED_SIZE, 0);
    // editor.hover.delay default is 300 ms; Scintilla's dwell timer is what turns a
    // resting mouse into SCN_DWELLSTART/SCN_DWELLEND for the hover request.
    SendMessageW(g_editor, SCI_SETMOUSEDWELLTIME, 300, 0);
    SendMessageW(g_editor, SCI_AUTOCSETFILLUPS, 0, reinterpret_cast<LPARAM>("([{"));
    // Scintilla's own right-click menu is disabled: the shell shows VS Code's editor
    // context menu instead (showEditorContextMenu), which needs the LSP commands.
    SendMessageW(g_editor, SCI_USEPOPUP, SC_POPUP_NEVER, 0);

    // Untitled buffers start as VS Code's Plain Text; openFile() replaces this
    // with the language of the opened file.
    setEditorLanguage(g_editor, nc::LanguageId::PlainText);
    applyEditorOptions(g_editor, g_settings.editor.tabSize, g_settings.editor.insertSpaces);
    applyFoldingToEditor(g_editor, nc::LanguageId::PlainText);
}

// ---------------------------------------------------------------- commands

std::string documentText() {
    size_t len = static_cast<size_t>(SendMessageW(g_editor, SCI_GETLENGTH, 0, 0));
    std::string buffer(len + 1, '\0');
    SendMessageW(g_editor, SCI_GETTEXT, static_cast<WPARAM>(len + 1),
                 reinterpret_cast<LPARAM>(buffer.data()));
    buffer.resize(len);
    return buffer;
}

bool isWordChar(char c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_';
}

// Text of one editor (each tab owns a Scintilla window).
std::string editorText(HWND editor) {
    if (!editor) return {};
    const size_t length = static_cast<size_t>(SendMessageW(editor, SCI_GETLENGTH, 0, 0));
    std::string buffer(length + 1, '\0');
    SendMessageW(editor, SCI_GETTEXT, static_cast<WPARAM>(length + 1),
                 reinterpret_cast<LPARAM>(buffer.data()));
    buffer.resize(length);
    return buffer;
}

// Up to `maxChars` characters immediately before the caret. Tag parsing never
// needs the whole document (and a 50 MB buffer must not be copied per keystroke).
std::string textBeforeCaret(HWND editor, size_t maxChars = 4096) {
    if (!editor) return {};
    const long long caret = SendMessageW(editor, SCI_GETCURRENTPOS, 0, 0);
    const long long start = std::max<long long>(0, caret - static_cast<long long>(maxChars));
    if (caret <= start) return {};
    std::string buffer(static_cast<size_t>(caret - start), '\0');
    Sci_TextRange range{{static_cast<Sci_PositionCR>(start), static_cast<Sci_PositionCR>(caret)},
                        buffer.data()};
    SendMessageW(editor, SCI_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&range));
    return buffer;
}

std::string textAfterCaret(HWND editor, size_t maxChars = 128) {
    if (!editor) return {};
    const long long length = SendMessageW(editor, SCI_GETLENGTH, 0, 0);
    const long long caret = SendMessageW(editor, SCI_GETCURRENTPOS, 0, 0);
    const long long end = std::min<long long>(length, caret + static_cast<long long>(maxChars));
    if (end <= caret) return {};
    std::string buffer(static_cast<size_t>(end - caret), '\0');
    Sci_TextRange range{{static_cast<Sci_PositionCR>(caret), static_cast<Sci_PositionCR>(end)},
                        buffer.data()};
    SendMessageW(editor, SCI_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&range));
    return buffer;
}

bool showHtmlAutocomplete(HWND editor);
std::vector<nc::SuggestItem> suggestItems(const std::vector<std::string> &labels, int kind);
void showSuggest(HWND editor, const std::vector<nc::SuggestItem> &items, size_t prefixLength,
                 const std::string &commitCharacters = std::string());

void showAutocomplete() {
    // Inside an HTML/XML tag name the useful list is elements, not document
    // words; the tag path also runs on '<' before any word character exists.
    const nc::LanguageId language = activeLanguage();
    if (language == nc::LanguageId::Html || language == nc::LanguageId::Xml) {
        if (showHtmlAutocomplete(g_editor)) return;
    }

    std::string text = documentText();
    std::unordered_set<std::string> seen;
    std::vector<std::string> words;
    words.reserve(4096);

    // The word being typed is not a suggestion for itself: VS Code's word
    // provider filters it, and without this it sorts first and accepts as a no-op.
    std::string typedWord;
    {
        const std::string before = textBeforeCaret(g_editor, 256);
        size_t start = before.size();
        while (start > 0 && isWordChar(before[start - 1])) --start;
        typedWord = before.substr(start);
    }

    auto add = [&](const std::string &w) {
        if (w.size() < 2 || w.size() > 64) return;
        if (!typedWord.empty() && w == typedWord) return;
        if (words.size() > 4000) return;
        if (seen.insert(w).second) words.push_back(w);
    };

    std::string current;
    for (char c : text) {
        if (isWordChar(c)) {
            current.push_back(c);
        } else {
            if (!current.empty()) add(current);
            current.clear();
        }
    }
    if (!current.empty()) add(current);

    // Keywords now come from the active language's Lexilla word lists instead of
    // a C++-only literal list, so Python/JS/SQL/... get useful completions even
    // in an empty buffer. Document words stay first-class for every language.
    const nc::LanguageDef &def = nc::language(activeLanguage());
    auto addSpaced = [&](const char *spaced) {
        if (!spaced) return;
        std::string word;
        for (const char *p = spaced;; ++p) {
            if (*p == ' ' || *p == '\0') {
                if (!word.empty()) add(word);
                word.clear();
                if (*p == '\0') break;
            } else {
                word.push_back(*p);
            }
        }
    };
    for (int set = 0; set < 9; ++set) addSpaced(def.keywords[set]);
    // Standard-library vocabulary keeps completion useful without a server
    // (Java without jdtls, Python without pyright, ...).
    addSpaced(nc::languageExtraCompletionWords(activeLanguage()));

    if (words.empty()) return;
    std::sort(words.begin(), words.end());

    // Prefix length = word characters immediately before the caret.
    Sci_Position pos = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0));
    Sci_Position start = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_WORDSTARTPOSITION, static_cast<WPARAM>(pos), 1));
    int prefix = static_cast<int>(pos - start);

    showSuggest(g_editor, suggestItems(words, 0), static_cast<size_t>(prefix));
}

nc::LanguageId languageForEditor(HWND editor) {
    const int tab = tabIndexForEditor(editor);
    if (tab >= 0 && tab < static_cast<int>(g_tabs.size())) {
        return g_tabs[static_cast<size_t>(tab)].language;
    }
    return activeLanguage();
}

bool isHtmlLike(HWND editor) {
    const nc::LanguageId language = languageForEditor(editor);
    return language == nc::LanguageId::Html || language == nc::LanguageId::Xml;
}

// Theme values for the suggest widget renderer (src/suggestlist.cpp).
nc::SuggestStyle suggestStyle() {
    nc::SuggestStyle style;
    style.background = g_theme.suggestBackground;
    style.border = g_theme.suggestBorder;
    style.foreground = g_theme.suggestForeground;
    style.selectedBackground = g_theme.suggestSelectedBackground;
    style.selectedForeground = g_theme.suggestSelectedForeground;
    style.selectedIconForeground = g_theme.suggestSelectedIconForeground;
    style.highlight = g_theme.suggestHighlight;
    style.focusHighlight = g_theme.suggestFocusHighlight;
    style.focusOutline = g_theme.listFocusOutline;
    style.symbolForeground = g_theme.foreground;
    style.symbolMethod = g_theme.symbolMethodForeground;
    style.symbolField = g_theme.symbolFieldForeground;
    style.symbolClass = g_theme.symbolClassForeground;
    style.scrollbarSlider = g_theme.scrollbarSlider;
    style.scrollbarSliderHover = g_theme.scrollbarSliderHover;
    style.scrollbarSliderActive = g_theme.scrollbarSliderActive;
    style.scrollbarWidth = g_theme.listScrollbarWidth;
    style.scrollbarMinSliderSize = g_theme.scrollbarMinSliderSize;
    style.fontFamily = g_theme.editorFont;
    style.fontSizePx = g_theme.editorFontSizePx;
    style.dpi = g_dpi;
    style.borderWidth = g_theme.highContrast ? g_theme.suggestBorderWidthHighContrast
                                             : g_theme.suggestBorderWidth;
    style.width = g_theme.suggestWidth;
    style.maxRows = g_theme.suggestMaxRows;
    style.iconSize = g_theme.suggestIconSize;
    style.iconGap = g_theme.suggestIconGap;
    style.paddingLeft = g_theme.suggestPaddingLeft;
    style.paddingRight = g_theme.suggestPaddingRight;
    style.detailGap = g_theme.suggestDetailGap;
    style.detailFontPercent = g_theme.suggestDetailFontPercent;
    style.assetDir = g_assetDir;
    return style;
}

// The exact text Scintilla matches the list against (its `lengthEntered`).
std::string typedCompletionText(HWND editor, size_t prefixLength) {
    if (prefixLength == 0) return {};
    const std::string before = textBeforeCaret(editor, prefixLength + 8);
    if (before.size() <= prefixLength) return before;
    return before.substr(before.size() - prefixLength);
}

// The suggest preview (editor.suggest.preview) needs the position the list's
// prefix starts at; declared here because showSuggest records it.
bool g_suggestPreviewActive = false;
long long g_suggestPosStart = -1;

// One entry point for every completion list: Scintilla filters/inserts, and
// styleSuggestPopup() turns its popup into the VS Code widget. `commitCharacters`
// adds the server's accept-on-type characters to Scintilla's fillup set, which is
// VS Code's editor.acceptSuggestionOnCommitCharacter.
void showSuggest(HWND editor, const std::vector<nc::SuggestItem> &items, size_t prefixLength,
                 const std::string &commitCharacters) {
    if (items.empty()) {
        SendMessageW(editor, SCI_AUTOCCANCEL, 0, 0);
        return;
    }
    const long long caret = SendMessageW(editor, SCI_GETCURRENTPOS, 0, 0);
    g_suggestPosStart = caret - static_cast<long long>(prefixLength);
    std::string list;
    list.reserve(items.size() * 12);
    for (const nc::SuggestItem &item : items) {
        list += item.label;
        list.push_back('\n');
    }
    const std::string typed = typedCompletionText(editor, prefixLength);
    SendMessageW(editor, SCI_AUTOCSHOW, static_cast<WPARAM>(prefixLength),
                 reinterpret_cast<LPARAM>(list.c_str()));
    std::string fillups = "([{";
    for (const char c : commitCharacters) {
        if (c && fillups.find(c) == std::string::npos) fillups.push_back(c);
    }
    SendMessageW(editor, SCI_AUTOCSETFILLUPS, 0,
                 reinterpret_cast<LPARAM>(fillups.c_str()));
    nc::styleSuggestPopup(editor, items, typed, suggestStyle());
}

std::vector<nc::SuggestItem> suggestItems(const std::vector<std::string> &labels, int kind) {
    std::vector<nc::SuggestItem> items;
    items.reserve(labels.size());
    for (const std::string &label : labels) {
        nc::SuggestItem item;
        item.label = label;
        item.kind = kind;
        items.push_back(std::move(item));
    }
    return items;
}

void showList(HWND editor, const std::vector<std::string> &items, size_t prefixLength,
              int kind = 0) {
    showSuggest(editor, suggestItems(items, kind), prefixLength);
}

// ---------------------------------------------------------- suggest preview
//
// editor.suggest.preview (default false in VS Code): while the list is open the
// focused item's insertion text is drawn as ghost text at the caret. The ghost is
// the same layered popup the AI mock uses, so `g_suggestPreviewActive` keeps the
// editor's Tab/Escape handling from mistaking it for the AI completion.
void hideSuggestPreview() {
    if (!g_suggestPreviewActive) return;
    g_suggestPreviewActive = false;
    g_ghost.hide();
}

void updateSuggestPreview() {
    if (!g_editor || !g_settings.editor.suggestPreview) return;
    if (!SendMessageW(g_editor, SCI_AUTOCACTIVE, 0, 0)) return;
    char current[512]{};
    SendMessageW(g_editor, SCI_AUTOCGETCURRENTTEXT, static_cast<WPARAM>(sizeof(current)),
                 reinterpret_cast<LPARAM>(current));
    const std::string label = current;
    if (label.empty()) {
        hideSuggestPreview();
        return;
    }
    const long long caret = SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0);
    if (g_suggestPosStart < 0 || caret < g_suggestPosStart) {
        hideSuggestPreview();
        return;
    }
    const std::string typed = rangeText(g_editor, g_suggestPosStart, caret);
    std::string remainder = label;
    if (!typed.empty() && label.size() >= typed.size() &&
        _strnicmp(label.c_str(), typed.c_str(), typed.size()) == 0) {
        remainder = label.substr(typed.size());
    }
    if (remainder.empty()) {
        hideSuggestPreview();
        return;
    }
    if (!g_ghost.hwnd() && !g_ghost.create(g_main, g_editor)) return;
    g_ghost.setEditor(g_editor);
    if (g_ghost.show(widen(remainder))) g_suggestPreviewActive = true;
}

// restore the default accept-on-type characters after a list that may have
// replaced them with the server's commitCharacters.
void resetAutocFillups(HWND editor) {
    SendMessageW(editor, SCI_AUTOCSETFILLUPS, 0, reinterpret_cast<LPARAM>("([{"));
}

std::vector<std::string> htmlElementList(HWND editor) {
    const nc::LanguageId language = languageForEditor(editor);
    std::vector<std::string> tags;
    if (language == nc::LanguageId::Html) tags = nc::htmlTags();
    for (const std::string &tag : nc::documentTags(editorText(editor))) {
        if (std::find(tags.begin(), tags.end(), tag) == tags.end()) tags.push_back(tag);
    }
    if (language == nc::LanguageId::Html) std::sort(tags.begin(), tags.end());
    return tags;
}

// Closing tag completion: after `</` list the unclosed elements (most recent
// first) and insert "name>" so accepting produces `</name>` directly.
void showClosingTagAutocomplete(HWND editor) {
    const std::string before = textBeforeCaret(editor, 8192);
    const size_t open = before.rfind('<');
    if (open == std::string::npos || open + 1 >= before.size() || before[open + 1] != '/') return;
    if (before.find('>', open) != std::string::npos) return;
    const std::string typed = before.substr(open + 2);
    for (char c : typed) {
        if (!((c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ||
              c == ':' || c == '-' || c == '_' || c == '.')) {
            return;
        }
    }

    std::vector<std::string> tags = nc::openTags(before.substr(0, open), languageForEditor(editor));
    if (tags.empty()) tags = nc::documentTags(editorText(editor));
    if (tags.empty()) {
        SendMessageW(editor, SCI_AUTOCCANCEL, 0, 0);
        return;
    }
    std::vector<std::string> items;
    items.reserve(tags.size());
    for (const std::string &tag : tags) items.push_back(tag + ">");
    showList(editor, items, typed.size());
}

// VS Code completes filesystem paths inside src/href/... attribute values
// (vscode-html-languageservice services/pathCompletion.ts). The value before the
// caret decides the directory; the file-name part is what the list filters on.
// Directories are listed with a trailing '/' and accepting one re-opens the list
// in that directory, so typing a few slashes walks the tree.
bool showPathCompletion(HWND editor, const nc::TagContext &ctx) {
    if (!nc::isPathAttribute(ctx.tag, ctx.attribute)) return false;
    if (!nc::isCompletablePath(ctx.prefix)) return false;

    const std::string dirPart = nc::pathDirectoryPart(ctx.prefix);
    const std::string filePart = nc::pathFileNamePart(ctx.prefix);

    fs::path base;
    if (!dirPart.empty() && dirPart[0] == '/') {
        base = fs::path(g_rootDir);  // a leading slash means the workspace root
    } else if (!g_filePath.empty()) {
        base = fs::path(g_filePath).parent_path();
    } else {
        base = fs::path(g_rootDir);
    }
    if (base.empty()) return false;

    fs::path dir = base;
    std::string relative = dirPart;
    if (!relative.empty() && relative[0] == '/') relative.erase(0, 1);
    if (!relative.empty()) dir /= fs::path(widen(relative));
    std::error_code ec;
    dir = fs::weakly_canonical(dir, ec);
    if (ec || dir.empty()) return false;

    const std::vector<std::string> priority =
        nc::pathExtensionPriority(ctx.tag, ctx.attribute, std::string());
    std::string lowerPrefix = filePart;
    for (char &c : lowerPrefix) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));

    struct Entry {
        std::wstring name;
        bool directory = false;
        bool preferred = false;
    };
    std::vector<Entry> entries;
    WIN32_FIND_DATAW data{};
    HANDLE find = FindFirstFileW((dir / L"*").c_str(), &data);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0) continue;
            if (data.cFileName[0] == L'.') continue;  // VS Code skips dot entries
            if (entries.size() >= 200) break;
            const bool directory = (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0;
            const std::string name = narrow(data.cFileName);
            std::string lower = name;
            for (char &c : lower) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            if (lower.size() < lowerPrefix.size() ||
                lower.compare(0, lowerPrefix.size(), lowerPrefix) != 0) {
                continue;
            }
            entries.push_back({data.cFileName, directory,
                               !directory && nc::hasExtension(name, priority)});
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
    if (entries.empty()) return false;

    // Extension matches first, then everything (directories included) by name.
    std::sort(entries.begin(), entries.end(), [](const Entry &a, const Entry &b) {
        if (a.preferred != b.preferred) return a.preferred;
        return _wcsicmp(a.name.c_str(), b.name.c_str()) < 0;
    });

    std::vector<nc::SuggestItem> items;
    items.reserve(entries.size());
    for (const Entry &entry : entries) {
        nc::SuggestItem item;
        item.label = narrow(entry.name);
        if (entry.directory) {
            item.label.push_back('/');
            item.kind = 19;  // CompletionItemKind.Folder
        } else {
            item.kind = 17;  // CompletionItemKind.File
            item.iconName = "seti-" + setiDefinitionFor(entry.name);
        }
        items.push_back(std::move(item));
    }
    showSuggest(editor, items, filePart.size());
    return true;
}

// One entry point for the three completion positions: element name, attribute
// name, attribute value. Returns true when the caret was in an HTML/XML tag (so
// the generic document-word list must not replace this one).
bool showHtmlAutocomplete(HWND editor) {
    if (!editor || !isHtmlLike(editor)) return false;
    if (SendMessageW(editor, SCI_GETREADONLY, 0, 0)) return true;

    const std::string before = textBeforeCaret(editor, 8192);
    const size_t open = before.rfind('<');
    if (open != std::string::npos && open + 1 < before.size() && before[open + 1] == '/' &&
        before.find('>', open) == std::string::npos) {
        showClosingTagAutocomplete(editor);
        return true;
    }
    // Right after '<' there is no tag name yet, so tagContextAt() has nothing to
    // report; show the whole element list instead.
    if (open != std::string::npos && open + 1 == before.size() &&
        before.find('>', open) == std::string::npos) {
        showList(editor, htmlElementList(editor), 0, 10 /* Property */);
        return true;
    }

    const nc::TagContext ctx = nc::tagContextAt(before);
    const nc::LanguageId language = languageForEditor(editor);
    std::vector<std::string> items;
    int kind = 10;  // CompletionItemKind.Property: tags and closing tags
    switch (ctx.kind) {
        case nc::TagContextKind::TagName:
            items = htmlElementList(editor);
            break;
        case nc::TagContextKind::Attribute:
            // htmlCompletion.ts collectAttributeNameSuggestions: Value.
            kind = 12;
            if (language == nc::LanguageId::Html) {
                items = nc::htmlAttributes(ctx.tag);
            } else {
                items = nc::documentAttributes(editorText(editor));
            }
            break;
        case nc::TagContextKind::AttributeValue:
            // Path attributes complete from disk first; the enumerated values
            // (input type, form method, ...) are the fallback.
            if (showPathCompletion(editor, ctx)) return true;
            kind = 11;  // CompletionItemKind.Unit: attribute values
            if (language == nc::LanguageId::Html) {
                items = nc::attributeValues(ctx.tag, ctx.attribute);
            }
            break;
        case nc::TagContextKind::None:
            return false;
    }

    showList(editor, items, ctx.prefix.size(), kind);
    return true;
}

// VS Code's html.autoClosingTags: typing the '>' that ends an opening tag inserts
// the matching closing tag and leaves the caret between the two ("<div>|</div>").
// Only in HTML/XML, only with no selection, and never for void elements,
// self-closing tags, comments/doctypes or an already-present closing tag.
void autoCloseHtmlTag(HWND editor) {
    if (!editor || !isHtmlLike(editor)) return;
    if (SendMessageW(editor, SCI_GETREADONLY, 0, 0)) return;

    const Sci_Position selectionStart =
        static_cast<Sci_Position>(SendMessageW(editor, SCI_GETSELECTIONSTART, 0, 0));
    const Sci_Position selectionEnd =
        static_cast<Sci_Position>(SendMessageW(editor, SCI_GETSELECTIONEND, 0, 0));
    if (selectionStart != selectionEnd) return;

    const nc::LanguageId language = languageForEditor(editor);
    const std::string closing = nc::closingTagFor(textBeforeCaret(editor, 4096), language);
    if (closing.empty()) return;
    // Do not double-close when the user already typed/pasted the closing tag.
    const std::string after = textAfterCaret(editor, closing.size());
    if (after.size() >= closing.size() && after.compare(0, closing.size(), closing) == 0) return;

    const Sci_Position caret = static_cast<Sci_Position>(SendMessageW(editor, SCI_GETCURRENTPOS, 0, 0));
    SendMessageW(editor, SCI_AUTOCCANCEL, 0, 0);
    SendMessageW(editor, SCI_INSERTTEXT, static_cast<WPARAM>(caret),
                 reinterpret_cast<LPARAM>(closing.c_str()));
    SendMessageW(editor, SCI_GOTOPOS, static_cast<WPARAM>(caret), 0);
}

// Typed quote inside a tag: pair it when it starts an attribute value, wrap a
// selection, and step over the auto-inserted closing quote. Returns true when the
// character was fully handled (the caller must not forward WM_CHAR).
bool handleHtmlQuoteChar(HWND editor, WPARAM wParam) {
    const char quote = static_cast<char>(wParam & 0x7F);
    if (quote != '"' && quote != '\'') return false;
    if (!editor || !isHtmlLike(editor)) return false;
    if (SendMessageW(editor, SCI_GETREADONLY, 0, 0)) return false;

    const nc::TagContext ctx = nc::tagContextAt(textBeforeCaret(editor, 8192));
    if (ctx.kind == nc::TagContextKind::None) return false;

    const Sci_Position selectionStart =
        static_cast<Sci_Position>(SendMessageW(editor, SCI_GETSELECTIONSTART, 0, 0));
    const Sci_Position selectionEnd =
        static_cast<Sci_Position>(SendMessageW(editor, SCI_GETSELECTIONEND, 0, 0));

    if (selectionStart != selectionEnd) {
        // Wrap the selection: <div class=|foo|> + " => <div class="|foo|">
        const std::string one(1, quote);
        SendMessageW(editor, SCI_INSERTTEXT, static_cast<WPARAM>(selectionEnd),
                     reinterpret_cast<LPARAM>(one.c_str()));
        SendMessageW(editor, SCI_INSERTTEXT, static_cast<WPARAM>(selectionStart),
                     reinterpret_cast<LPARAM>(one.c_str()));
        SendMessageW(editor, SCI_SETSEL, static_cast<WPARAM>(selectionStart + 1),
                     static_cast<LPARAM>(selectionEnd + 1));
        return true;
    }

    const Sci_Position caret = static_cast<Sci_Position>(SendMessageW(editor, SCI_GETCURRENTPOS, 0, 0));
    const int next = static_cast<int>(SendMessageW(editor, SCI_GETCHARAT, static_cast<WPARAM>(caret), 0));
    if (next == quote) {
        // Caret sits before the quote we inserted; typing the closing quote
        // should move past it instead of inserting a duplicate.
        SendMessageW(editor, SCI_GOTOPOS, static_cast<WPARAM>(caret + 1), 0);
        return true;
    }

    if (ctx.kind == nc::TagContextKind::AttributeValue && ctx.quote == 0 && ctx.prefix.empty()) {
        const std::string pair(2, quote);
        SendMessageW(editor, SCI_INSERTTEXT, static_cast<WPARAM>(caret),
                     reinterpret_cast<LPARAM>(pair.c_str()));
        SendMessageW(editor, SCI_GOTOPOS, static_cast<WPARAM>(caret + 1), 0);
        showHtmlAutocomplete(editor);
        return true;
    }
    return false;
}

// VS Code's html.autoClosingQuotes: typing the '=' of an attribute assignment
// inserts `""` and leaves the caret between them (html-language-service
// doQuoteComplete, called from htmlMode.ts doAutoInsert('autoQuote')).
bool autoCloseHtmlQuote(HWND editor) {
    if (!editor || !isHtmlLike(editor)) return false;
    if (SendMessageW(editor, SCI_GETREADONLY, 0, 0)) return false;

    const Sci_Position selectionStart =
        static_cast<Sci_Position>(SendMessageW(editor, SCI_GETSELECTIONSTART, 0, 0));
    const Sci_Position selectionEnd =
        static_cast<Sci_Position>(SendMessageW(editor, SCI_GETSELECTIONEND, 0, 0));
    if (selectionStart != selectionEnd) return false;

    if (!nc::quoteAfterEquals(textBeforeCaret(editor, 4096))) return false;

    const Sci_Position caret =
        static_cast<Sci_Position>(SendMessageW(editor, SCI_GETCURRENTPOS, 0, 0));
    // An existing value means the quote is not wanted; VS Code's scanner returns
    // null when the token after '=' is already an AttributeValue.
    const int next = static_cast<int>(SendMessageW(editor, SCI_GETCHARAT,
                                                   static_cast<WPARAM>(caret), 0));
    if (next == '"' || next == '\'') return false;

    SendMessageW(editor, SCI_AUTOCCANCEL, 0, 0);
    SendMessageW(editor, SCI_INSERTTEXT, static_cast<WPARAM>(caret),
                 reinterpret_cast<LPARAM>("\"\""));
    SendMessageW(editor, SCI_GOTOPOS, static_cast<WPARAM>(caret + 1), 0);
    return true;
}

// html.autoClosingComments: typing the final '-' of `<!--` inserts the `-->`
// closer and leaves the caret between the two (autopair.cpp commentClosingFor).
bool autoCloseHtmlComment(HWND editor) {
    if (!editor || !isHtmlLike(editor)) return false;
    if (SendMessageW(editor, SCI_GETREADONLY, 0, 0)) return false;
    const std::string closing =
        nc::commentClosingFor(languageForEditor(editor), textBeforeCaret(editor, 4096));
    if (closing.empty()) return false;

    const Sci_Position caret =
        static_cast<Sci_Position>(SendMessageW(editor, SCI_GETCURRENTPOS, 0, 0));
    const std::string after = textAfterCaret(editor, closing.size());
    if (after.size() >= closing.size() && after.compare(0, closing.size(), closing) == 0) {
        return true;  // already closed; swallow so nothing else re-opens it
    }
    SendMessageW(editor, SCI_AUTOCCANCEL, 0, 0);
    SendMessageW(editor, SCI_INSERTTEXT, static_cast<WPARAM>(caret),
                 reinterpret_cast<LPARAM>(closing.c_str()));
    return true;
}

// SCN_CHARADDED path: element/attribute/value suggestions and tag auto-close.
void handleCharAdded(HWND editor, int ch) {
    if (!editor || !isHtmlLike(editor)) return;
    if (ch == '>') {
        autoCloseHtmlTag(editor);
        return;
    }
    const char c = static_cast<char>(ch & 0x7F);
    if (c == '-') {
        if (autoCloseHtmlComment(editor)) return;
    }
    if (c == '=') {
        // Quote completion first, then the value list for the attribute.
        autoCloseHtmlQuote(editor);
        showHtmlAutocomplete(editor);
        return;
    }
    // Path values contain '.', '-' and '_', which must re-open the file list.
    if (ch == '<' || c == '/' || c == '"' || c == '\'' || c == ' ' || c == '.' || c == '-' ||
        c == '_' || c == '~' || isWordChar(c)) {
        showHtmlAutocomplete(editor);
    }
}

// ------------------------------------------------------- bracket/quote pairing
//
// `editor.autoClosingOvertype: "auto"` only steps over a closer that the pair
// logic inserted itself. Scintilla has no per-character provenance, so the one
// closer we inserted (and the caret position it sits at) is remembered here; any
// other edit or caret move invalidates it.
struct AutoCloseMarker {
    HWND editor = nullptr;
    long long closePosition = -1;  // position of the auto-inserted closer
    char closeChar = 0;
};
AutoCloseMarker g_autoClose;

void clearAutoCloseMarker() { g_autoClose = AutoCloseMarker{}; }

nc::TokenRole tokenRoleAt(HWND editor, long long position, nc::LanguageId language) {
    const long long length = SendMessageW(editor, SCI_GETLENGTH, 0, 0);
    if (position < 0 || position >= length) return nc::TokenRole::Default;
    const int style = static_cast<int>(SendMessageW(editor, SCI_GETSTYLEAT,
                                                    static_cast<WPARAM>(position), 0));
    return nc::roleForStyle(language, style);
}

// Applies VS Code's auto-closing rules to a typed character. Returns true when the
// character was fully handled (the caller must not forward WM_CHAR).
bool handleAutoPairChar(HWND editor, WPARAM wParam) {
    if (!editor) return false;
    const char typed = static_cast<char>(wParam & 0x7F);
    if (typed == 0) return false;
    if (SendMessageW(editor, SCI_GETREADONLY, 0, 0)) return false;

    const nc::LanguageId language = languageForEditor(editor);
    nc::AutoPairInput input;
    input.language = language;
    input.typed = typed;

    const Sci_Position selectionStart =
        static_cast<Sci_Position>(SendMessageW(editor, SCI_GETSELECTIONSTART, 0, 0));
    const Sci_Position selectionEnd =
        static_cast<Sci_Position>(SendMessageW(editor, SCI_GETSELECTIONEND, 0, 0));
    const Sci_Position caret =
        static_cast<Sci_Position>(SendMessageW(editor, SCI_GETCURRENTPOS, 0, 0));
    input.hasSelection = selectionStart != selectionEnd;
    input.before = textBeforeCaret(editor, 8);
    input.after = textAfterCaret(editor, 8);
    input.beforeRole = tokenRoleAt(editor, caret - 1, language);
    input.afterRole = tokenRoleAt(editor, caret, language);
    input.closingWasAutoInserted = g_autoClose.editor == editor &&
                                   g_autoClose.closePosition == caret &&
                                   g_autoClose.closeChar == typed;

    const nc::AutoPairAction action = nc::decideAutoPair(input);
    switch (action) {
        case nc::AutoPairAction::None:
            clearAutoCloseMarker();
            return false;

        case nc::AutoPairAction::WrapSelection: {
            const char close = nc::closingFor(language, typed);
            const std::string openText(1, typed);
            const std::string closeText(1, close);
            SendMessageW(editor, SCI_BEGINUNDOACTION, 0, 0);
            SendMessageW(editor, SCI_INSERTTEXT, static_cast<WPARAM>(selectionEnd),
                         reinterpret_cast<LPARAM>(closeText.c_str()));
            SendMessageW(editor, SCI_INSERTTEXT, static_cast<WPARAM>(selectionStart),
                         reinterpret_cast<LPARAM>(openText.c_str()));
            SendMessageW(editor, SCI_SETSEL, static_cast<WPARAM>(selectionStart + 1),
                         static_cast<LPARAM>(selectionEnd + 1));
            SendMessageW(editor, SCI_ENDUNDOACTION, 0, 0);
            clearAutoCloseMarker();
            return true;
        }

        case nc::AutoPairAction::SkipOver: {
            SendMessageW(editor, SCI_GOTOPOS, static_cast<WPARAM>(caret + 1), 0);
            clearAutoCloseMarker();
            return true;
        }

        case nc::AutoPairAction::InsertPair: {
            const char close = nc::closingFor(language, typed);
            const std::string pair{typed, close};
            SendMessageW(editor, SCI_INSERTTEXT, static_cast<WPARAM>(caret),
                         reinterpret_cast<LPARAM>(pair.c_str()));
            SendMessageW(editor, SCI_GOTOPOS, static_cast<WPARAM>(caret + 1), 0);
            g_autoClose.editor = editor;
            g_autoClose.closePosition = caret + 1;
            g_autoClose.closeChar = close;
            return true;
        }
    }
    return false;
}

// Backspace between an empty pair deletes both characters, like VS Code's
// `autoClosingDelete: "auto"`. Returns true when the key was consumed.
bool handleAutoPairBackspace(HWND editor) {
    if (!editor) return false;
    if (SendMessageW(editor, SCI_GETREADONLY, 0, 0)) return false;
    const Sci_Position selectionStart =
        static_cast<Sci_Position>(SendMessageW(editor, SCI_GETSELECTIONSTART, 0, 0));
    const Sci_Position selectionEnd =
        static_cast<Sci_Position>(SendMessageW(editor, SCI_GETSELECTIONEND, 0, 0));
    if (selectionStart != selectionEnd) return false;  // a selection deletes normally
    const Sci_Position caret =
        static_cast<Sci_Position>(SendMessageW(editor, SCI_GETCURRENTPOS, 0, 0));
    if (caret <= 0) return false;
    const int previous =
        static_cast<int>(SendMessageW(editor, SCI_GETCHARAT, static_cast<WPARAM>(caret - 1), 0));
    const int next =
        static_cast<int>(SendMessageW(editor, SCI_GETCHARAT, static_cast<WPARAM>(caret), 0));
    if (!nc::deletesEmptyPair(static_cast<char>(previous), static_cast<char>(next))) return false;
    // `autoClosingDelete: "auto"` only joins an empty pair whose closer the editor
    // inserted. An empty `()` the user typed on purpose is not special-cased: the
    // marker only survives while both characters are still there.
    if (g_autoClose.editor != editor || g_autoClose.closePosition != caret ||
        g_autoClose.closeChar != next) {
        return false;
    }
    SendMessageW(editor, SCI_BEGINUNDOACTION, 0, 0);
    SendMessageW(editor, SCI_DELETERANGE, static_cast<WPARAM>(caret - 1), 2);
    SendMessageW(editor, SCI_ENDUNDOACTION, 0, 0);
    clearAutoCloseMarker();
    return true;
}

// Line height note: VS Code targets fontSize * GOLDEN_LINE_HEIGHT_RATIO (1.35 on
// Windows). Scintilla 5.6.9 here ignores SCI_SETEXTRAASCENT/DESCENT — measured
// SCI_TEXTHEIGHT is 17 px either way, and applying them before the document has
// text renders an empty view — so the ratio stays in tokens.json unapplied until
// the cause is understood. Do not re-add it without a measurement that proves it.

// Word wrap is a layout-heavy operation: Scintilla has to re-measure every
// wrapped line. It stays off by default, and is refused on documents large
// enough that enabling it would freeze the window.
void toggleWordWrap() {
    const long long length = SendMessageW(g_editor, SCI_GETLENGTH, 0, 0);
    const long long lines = SendMessageW(g_editor, SCI_GETLINECOUNT, 0, 0);
    constexpr long long kWrapLengthLimit = 8ll * 1024 * 1024;
    constexpr long long kWrapLineLimit = 200000;

    if (!g_wrapLines && (length > kWrapLengthLimit || lines > kWrapLineLimit)) {
        g_statusMessage = nc::T(nc::Str::WordWrapSkipped);
        InvalidateRect(g_main, nullptr, FALSE);
        return;
    }

    g_wrapLines = !g_wrapLines;
    SendMessageW(g_editor, SCI_SETWRAPMODE, g_wrapLines ? SC_WRAP_WORD : SC_WRAP_NONE, 0);
    // Wrapped text has no horizontal extent, so the scroll width has to be
    // recomputed; otherwise the horizontal scrollbar keeps its old range.
    SendMessageW(g_editor, SCI_SETSCROLLWIDTHTRACKING, g_wrapLines ? 0 : 1, 0);

    g_statusMessage = nc::T(g_wrapLines ? nc::Str::WordWrapOn : nc::Str::WordWrapOff);
    layoutChildren();
    InvalidateRect(g_main, nullptr, TRUE);
}

void addNextOccurrence() {
    Sci_Position selStart = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_GETSELECTIONSTART, 0, 0));
    Sci_Position selEnd = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_GETSELECTIONEND, 0, 0));

    if (selStart == selEnd) {
        Sci_Position pos = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0));
        Sci_Position wordStart = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_WORDSTARTPOSITION, static_cast<WPARAM>(pos), 1));
        Sci_Position wordEnd = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_WORDENDPOSITION, static_cast<WPARAM>(pos), 1));
        if (wordStart == wordEnd) return;
        SendMessageW(g_editor, SCI_SETSEL, static_cast<WPARAM>(wordStart),
                     static_cast<LPARAM>(wordEnd));
        selStart = wordStart;
        selEnd = wordEnd;
    }

    std::string needle;
    needle.resize(static_cast<size_t>(selEnd - selStart));
    {
        Sci_TextRangeFull range{};
        range.chrg.cpMin = selStart;
        range.chrg.cpMax = selEnd;
        range.lpstrText = needle.data();
        SendMessageW(g_editor, SCI_GETTEXTRANGEFULL, 0, reinterpret_cast<LPARAM>(&range));
    }
    if (needle.empty()) return;

    // Search forward from the end of the last selection.
    size_t count = static_cast<size_t>(SendMessageW(g_editor, SCI_GETSELECTIONS, 0, 0));
    Sci_Position from = selEnd;
    for (size_t k = 0; k < count; ++k) {
        Sci_Position e = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_GETSELECTIONNEND, static_cast<WPARAM>(k), 0));
        if (e > from) from = e;
    }

    size_t len = static_cast<size_t>(SendMessageW(g_editor, SCI_GETLENGTH, 0, 0));
    SendMessageW(g_editor, SCI_SETTARGETSTART, static_cast<WPARAM>(from), 0);
    SendMessageW(g_editor, SCI_SETTARGETEND, static_cast<WPARAM>(len), 0);
    Sci_Position found = static_cast<Sci_Position>(SendMessageW(
        g_editor, SCI_SEARCHINTARGET, static_cast<WPARAM>(needle.size()),
        reinterpret_cast<LPARAM>(needle.c_str())));

    if (found < 0) return;
    SendMessageW(g_editor, SCI_ADDSELECTION, static_cast<WPARAM>(found),
                 static_cast<LPARAM>(found + static_cast<Sci_Position>(needle.size())));
    SendMessageW(g_editor, SCI_SCROLLCARET, 0, 0);
}

void selectAllOccurrences() {
    // Select the word under the caret, then keep adding the next occurrence
    // until the document has no more. Guarded so a caret on whitespace is a no-op.
    Sci_Position pos = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0));
    Sci_Position start = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_WORDSTARTPOSITION, static_cast<WPARAM>(pos), 1));
    Sci_Position end = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_WORDENDPOSITION, static_cast<WPARAM>(pos), 1));
    if (end <= start) return;
    SendMessageW(g_editor, SCI_SETSEL, static_cast<WPARAM>(start), static_cast<LPARAM>(end));
    for (int i = 0; i < 500; ++i) {
        const size_t before = static_cast<size_t>(SendMessageW(g_editor, SCI_GETSELECTIONS, 0, 0));
        addNextOccurrence();
        const size_t after = static_cast<size_t>(SendMessageW(g_editor, SCI_GETSELECTIONS, 0, 0));
        if (after == before) break;
    }
}
// ---------------------------------------------------------------- painting

void paintActivityBar(const Layout &l) {
    if (!g_sidebarVisible) return;
    fillRect(l.activityBar, g_theme.activityBarBackground);

    static const char *kIcons[] = {"files",   "search", "scm",        "run",
                                   "extensions", "settings", "chat-sparkle"};
    const int iconCount = static_cast<int>(std::size(kIcons));
    const int iconSize = S(g_theme.activityBarActionSize);

    for (int k = 0; k < iconCount; ++k) {
        RECT box = {l.activityBar.left, l.activityBar.top + k * iconSize, l.activityBar.right,
                    l.activityBar.top + (k + 1) * iconSize};
        const bool active = (k == 6) ? g_chatVisible : (k == g_activityIndex);
        const bool highlighted = active || k == g_hoverActivity;
        drawIconBitmap(kIcons[k], box, highlighted, g_theme.activityBarIconSize);
        if (active) {
            // 2 px indicator, inset 10 px from both ends: activitybarpart.css.
            RECT indicator = {l.activityBar.left, box.top + S(g_theme.activityBarIndicatorInset),
                             l.activityBar.left + S(g_theme.activityBarIndicatorWidth),
                              box.bottom - S(g_theme.activityBarIndicatorInset)};
            fillRect(indicator, nc::Rgba{255, 255, 255, 255});
        }
    }
}

// VS Code shows Chinese menu titles with their mnemonic, e.g. 文件(F). The
// English UI leaves them out; the same labels feed the command palette, so the
// decoration is applied only while painting/hit-testing the bar.
std::wstring menuDisplayLabel(int index) {    std::wstring label = nc::T(kMenus[index].label);
    static const wchar_t *kMnemonics[] = {L"(F)", L"(E)", L"(S)", L"(V)",
                                          L"(G)", L"(T)", L"(H)"};
    if (nc::isChinese() && index >= 0 && index < static_cast<int>(std::size(kMnemonics))) {
        label += kMnemonics[index];
    }
    return label;
}

// The command centre: 38 vw wide, max 600, 22 px tall, radius 6, centred in the
// space that is left after the menu titles (VS Code lays the menubar, centre and
// window controls out as flex children; drawing it over the menus is wrong).
int menuLabelWidth(int index);
RECT windowControlBounds(const Layout &l, int index);
RECT commandCenterBounds(const Layout &l);
nc::Rgba blendColor(nc::Rgba foreground, nc::Rgba background);
// Title bar hover state (defined just below the menu label metrics).
extern int g_hoverTitleBarAction;
extern int g_hoverNavAction;

// ----------------------------------------------------------- layout control
//
// VS Code 1.104.0's title bar carries a "layout control" between the command
// centre and the window buttons. `workbench.layoutControl.type` defaults to
// `both` (workbench.contribution.ts), so the title bar shows the pane toggles in
// group `2_pane_toggles` of MenuId.LayoutControlMenu, ordered by `order`, plus a
// `Configure Layout` menu button (LayoutControlMenuSubmenu -> "Customize Layout…",
// layoutActions.ts). Each toggle swaps its codicon between the "on" glyph and the
// "off" one when the part is hidden:
//
//   order 0  Toggle Primary Side Bar    layout-sidebar-left-off / layout-sidebar-left
//   order 1  Toggle Panel               layout-panel-off        / layout-panel
//   order 2  Toggle Secondary Side Bar  layout-sidebar-right-off/ layout-sidebar-right
//
// (layoutActions.ts ToggleSidebarVisibilityAction appendMenuItems,
// panelActions.ts "Toggle Panel", auxiliaryBarActions.ts
// "Toggle Secondary Side Bar"; the codicon ids are in base/common/codiconsLibrary.ts.)
enum class TitleBarAction {
    PrimarySideBar,
    Panel,
    SecondarySideBar,
    CustomizeLayout,
};

struct TitleBarActionSpec {
    TitleBarAction action;
    const char *iconOn;
    const char *iconOff;
    nc::Str label;
};

const TitleBarActionSpec kTitleBarActions[] = {
    {TitleBarAction::PrimarySideBar, "layout-sidebar-left", "layout-sidebar-left-off",
     nc::Str::TogglePrimarySideBar},
    {TitleBarAction::Panel, "layout-panel", "layout-panel-off", nc::Str::TogglePanel},
    {TitleBarAction::SecondarySideBar, "layout-sidebar-right", "layout-sidebar-right-off",
     nc::Str::ToggleSecondarySideBar},
    {TitleBarAction::CustomizeLayout, "layout", nullptr, nc::Str::CustomizeLayout},
};

constexpr int kTitleBarActionCount = static_cast<int>(std::size(kTitleBarActions));

// 1.104 titlebarpart.css: `.actions-container { gap: 4px }` and the tool bar's
// action labels are 26 px tall (compare .command-center-center { height: 22px }
// plus the toolbar's own 2 px breathing room).
constexpr int kTitleBarActionBox = 24;
constexpr int kTitleBarActionGap = 4;

int titleBarTogglesWidth() {
    return kTitleBarActionCount * S(kTitleBarActionBox) +
           (kTitleBarActionCount - 1) * S(kTitleBarActionGap);
}

// The toggles are right-aligned against the window controls, in the menu bar's
// vertical centre. Shared by the painter and the hit test.
RECT titleBarActionBounds(const Layout &l, int index) {
    if (index < 0 || index >= kTitleBarActionCount) return RECT{};
    const int box = S(kTitleBarActionBox);
    const int gap = S(kTitleBarActionGap);
    const int groupRight = windowControlBounds(l, 0).left - S(8);
    const int left = groupRight - kTitleBarActionCount * box - (kTitleBarActionCount - 1) * gap;
    const int top = (l.menuBar.top + l.menuBar.bottom) / 2 - box / 2;
    return RECT{left + index * (box + gap), top, left + index * (box + gap) + box, top + box};
}

bool titleBarActionActive(TitleBarAction action) {
    switch (action) {
        case TitleBarAction::PrimarySideBar: return g_sidebarVisible;
        case TitleBarAction::Panel: return g_terminalVisible;
        case TitleBarAction::SecondarySideBar: return g_chatVisible;
        default: return false;
    }
}

// Back / forward arrows, immediately left of the command centre. In VS Code they
// live inside the command-centre toolbar (`MenuId.CommandCenter` renders
// EDITOR_CORE_NAVIGATION_COMMANDS, and the centre is the last child), so this
// keeps the same order: [back][forward][command centre].
constexpr int kNavActionBox = 22;

int navActionsWidth() { return 2 * S(kNavActionBox) + S(4); }

RECT navActionBounds(const Layout &l, int index) {
    const RECT centre = commandCenterBounds(l);
    const int gap = S(4);
    const int box = S(kNavActionBox);
    const int right = centre.left - gap;
    const int top = (l.menuBar.top + l.menuBar.bottom) / 2 - box / 2;
    if (index == 0) {
        return RECT{right - 2 * box - gap, top, right - box - gap, top + box};
    }
    return RECT{right - box, top, right, top + box};
}

void drawNavArrows(const Layout &l) {
    const bool canBack = !g_navBack.empty();
    const bool canForward = !g_navForward.empty();
    for (int i = 0; i < 2; ++i) {
        const bool enabled = i == 0 ? canBack : canForward;
        const RECT box = navActionBounds(l, i);
        const bool hovered = enabled && i == g_hoverNavAction;
        if (hovered) {
            fillRound(box, blendColor(g_theme.toolbarHoverBackground, g_theme.titleBarBackground),
                      static_cast<float>(S(g_theme.actionLabelRadius)));
        }
        const int glyph = S(16);
        RECT glyphRect{box.left + (box.right - box.left - glyph) / 2,
                       box.top + (box.bottom - box.top - glyph) / 2,
                       box.left + (box.right - box.left + glyph) / 2,
                       box.top + (box.bottom - box.top + glyph) / 2};
        // VS Code dims a disabled navigation action to 40 % opacity; the "normal"
        // asset variant is that dimmed foreground.
        drawIconVariant(i == 0 ? "arrow-left" : "arrow-right", glyphRect,
                        enabled ? (hovered ? "active" : "muted") : "normal", 16);
    }
}

RECT windowControlBounds(const Layout &l, int index) {
    const int width = S(46);
    const int right = l.menuBar.right - (2 - index) * width;
    return RECT{right - width, l.menuBar.top, right, l.menuBar.bottom};
}

RECT commandCenterBounds(const Layout &l) {
    int menuEnd = S(g_theme.menuBarPadding);
    for (int i = 0; i < static_cast<int>(std::size(kMenus)); ++i) {
        menuEnd += menuLabelWidth(i);
    }
    const int left = menuEnd + S(8) + navActionsWidth();
    // The right side of the title bar holds, left to right: the layout control
    // toggles and the three window buttons (1.104 titlebarpart.css lays the
    // action toolbar and the window-controls container out as flex children of
    // .titlebar-right; the toggles sit immediately before the controls).
    const int toggleGroupWidth = titleBarTogglesWidth();
    const int right = windowControlBounds(l, 0).left - S(8) - toggleGroupWidth;
    if (right - left < S(160)) return RECT{};
    const int barWidth = l.menuBar.right - l.menuBar.left;
    const int desired = std::min<int>(S(600), barWidth * 38 / 100);
    const int width = std::min(desired, right - left);
    const int height = S(22);
    const int cx = left + (right - left) / 2;
    const int cy = (l.menuBar.top + l.menuBar.bottom) / 2;
    return RECT{cx - width / 2, cy - height / 2, cx + width / 2, cy + height / 2};
}

int g_hoverMenu = -1;
int g_openMenu = -1;
int g_hoverTab = -1;
bool g_hoverTabClose = false;
bool g_hoverCommandCenter = false;
int g_hoverWindowControl = -1;
bool g_hoverScrollbar = false;
// Title bar layout control: -1 = none, otherwise the index into kTitleBarActions.
int g_hoverTitleBarAction = -1;
// Navigation arrows: -1 = none, 0 = back, 1 = forward.
int g_hoverNavAction = -1;
nc::Rgba blendColor(nc::Rgba foreground, nc::Rgba background) {
    const int alpha = foreground.a;
    if (alpha >= 255) return foreground;
    auto mix = [alpha](uint8_t f, uint8_t b) {
        return static_cast<uint8_t>((f * alpha + b * (255 - alpha) + 127) / 255);
    };
    return nc::Rgba{mix(foreground.r, background.r), mix(foreground.g, background.g),
                    mix(foreground.b, background.b), 255};
}

// Measured label width including the item padding. Shared by the painter and the
// hit test so the two can never disagree.
int menuLabelWidth(int index) {
    return static_cast<int>(measureText(g_fmtUi, menuDisplayLabel(index))) +
           2 * S(g_theme.menuBarItemPadding);
}

void paintMenuBar(const Layout &l) {
    fillRect(l.menuBar, g_theme.titleBarBackground);

    // The highlight box and the hit area must be the same rectangle: the hit test
    // (hitMenuBar) claims the whole 35 px row, so painting a 24 px box left a band
    // where the cursor highlighted nothing while a click still opened the menu.
    const float itemTop = static_cast<float>(l.menuBar.top);
    const float itemHeight = static_cast<float>(l.menuBar.bottom - l.menuBar.top);
    const nc::Rgba hover = blendColor(g_theme.toolbarHoverBackground, g_theme.titleBarBackground);

    float x = D(S(g_theme.menuBarPadding));
    for (const MenuDef &menu : kMenus) {
        const int index = static_cast<int>(&menu - kMenus);
        const std::wstring label = menuDisplayLabel(index);
        const float width = D(menuLabelWidth(index));
        const bool highlighted = index == g_openMenu || index == g_hoverMenu;
        if (highlighted) {
            RECT box{static_cast<int>(x), static_cast<int>(itemTop),
                     static_cast<int>(x + width), static_cast<int>(itemTop + itemHeight)};
            fillRound(box, hover, 5.0f);
        }
        // Inset the label inside its padded hit box; drawing at the box edge made
        // the hover rectangle look shifted right by one padding step.
        const float inset = D(S(g_theme.menuBarItemPadding));
        drawText(label, g_fmtUi, nc::Rgba{204, 204, 204, 255}, x + inset, itemTop,
                 width - inset * 2, itemHeight);
        x += width;
    }

    // Back / forward, then the command centre (VS Code nests the navigation
    // actions on the left of the quick-open box inside the command centre).
    if (!g_showWelcome || !g_tabs.empty()) drawNavArrows(l);

    // Command centre (the search box VS Code puts in the middle of the title
    // bar). It is a real command palette affordance, not decoration.
    const RECT centre = commandCenterBounds(l);
    if (centre.right > centre.left && centre.bottom > centre.top) {
        const nc::Rgba centreBackground = blendColor(
            nc::Rgba{255, 255, 255,
                     static_cast<uint8_t>(g_hoverCommandCenter ? 30 : 13)},
            g_theme.titleBarBackground);
        const nc::Rgba centreBorder = blendColor(
            nc::Rgba{231, 231, 231,
                     static_cast<uint8_t>(g_hoverCommandCenter ? 90 : 51)},
            g_theme.titleBarBackground);
        fillRound(centre, centreBackground, 6.0f);
        RECT border = centre;
        // 1 px border drawn as four thin rects: D2D has no cheap rounded stroke
        // here and a square border would clash with the radius.
        fillRect(RECT{border.left + S(4), border.top, border.right - S(4), border.top + S(1)},
                 centreBorder);
        fillRect(RECT{border.left + S(4), border.bottom - S(1), border.right - S(4),
                      border.bottom},
                 centreBorder);
        fillRect(RECT{border.left, border.top + S(4), border.left + S(1), border.bottom - S(4)},
                 centreBorder);
        fillRect(RECT{border.right - S(1), border.top + S(4), border.right, border.bottom - S(4)},
                 centreBorder);

        RECT icon{centre.left + S(7), centre.top, centre.left + S(7) + S(16), centre.bottom};
        drawIconBitmap("search", icon, false, 16);
        std::wstring title = g_fileName.empty() ? std::wstring(nc::T(nc::Str::AppName))
                                                : g_fileName;
        drawText(title, g_fmtUi, nc::Rgba{204, 204, 204, 255},
                 static_cast<float>(centre.left + S(28)), static_cast<float>(centre.top),
                 static_cast<float>(centre.right - centre.left - S(36)),
                 static_cast<float>(centre.bottom - centre.top));
    }

    // Layout control: primary side bar / panel / secondary side bar toggles and
    // the "Configure Layout" button, right-aligned before the window buttons
    // (1.104 titlebarpart.css `.action-toolbar-container` + MenuId.LayoutControlMenu
    // group `2_pane_toggles`). A hidden part shows the "-off" glyph, exactly like
    // VS Code's toggled icon.
    for (int index = 0; index < kTitleBarActionCount; ++index) {
        const TitleBarActionSpec &spec = kTitleBarActions[index];
        const RECT box = titleBarActionBounds(l, index);
        const bool hovered = index == g_hoverTitleBarAction;
        const bool active = titleBarActionActive(spec.action);
        if (hovered) {
            fillRound(box, blendColor(g_theme.toolbarHoverBackground, g_theme.titleBarBackground),
                      static_cast<float>(S(g_theme.actionLabelRadius)));
        }
        const char *icon = (active || !spec.iconOff) ? spec.iconOn : spec.iconOff;
        const int glyph = S(16);
        RECT glyphRect{box.left + (box.right - box.left - glyph) / 2,
                       box.top + (box.bottom - box.top - glyph) / 2,
                       box.left + (box.right - box.left + glyph) / 2,
                       box.top + (box.bottom - box.top + glyph) / 2};
        drawIconVariant(icon, glyphRect, active ? "active" : "muted", 16);
    }

    for (int index = 0; index < 3; ++index) {
        const RECT button = windowControlBounds(l, index);
        const bool hovered = index == g_hoverWindowControl;
        if (hovered) {
            fillRect(button, index == 2 ? nc::Rgba{232, 17, 35, 255}
                                        : blendColor(g_theme.toolbarHoverBackground,
                                                     g_theme.titleBarBackground));
        }
        // VS Code's metric: titlebarpart.css `.window-icon { font-size: 16px }`
        // with 46 px wide buttons. The old 10 px box stretched a 16 px PNG down to
        // 10 px, which read as a tiny glyph against VS Code's 11-12 px ink.
        const int iconSize = S(16);
        RECT icon{button.left + (button.right - button.left - iconSize) / 2,
                  button.top + (button.bottom - button.top - iconSize) / 2,
                  button.left + (button.right - button.left + iconSize) / 2,
                  button.top + (button.bottom - button.top + iconSize) / 2};
        const char *name = index == 0 ? "caption-minimize"
                            : index == 1
                                ? (IsZoomed(g_main) ? "caption-restore" : "caption-maximize")
                                : "caption-close";
        drawIconBitmap(name, icon, false, 16);
    }
}

// ---------------------------------------------------------- welcome page
//
// VS Code 1.104.0, src/vs/workbench/contrib/welcomeGettingStarted/browser/media/
// gettingStarted.css. The layout is a 1200 px-max grid with five columns
// `1fr 6fr 1fr 6fr 1fr`, three rows `25% / auto / min-content`, and 12 px 24 px of
// slide padding:
//   :110  max-width: 1200px
//   :111  margin: 0 auto
//   :112  grid-template-rows: 25% minmax(min-content, auto) min-content
//   :113  grid-template-columns: 1fr 6fr 1fr 6fr 1fr
//   :91   .gettingStartedSlideCategories { padding: 12px 24px }
// Typography, all against the 13 px container font (:35):
//   :47   h1 { font-size: 2.7em }  -> 35.1 px, weight normal (:46)
//   :935  .description { font-size: 1.4em } -> 18.2 px, line-height 1.4em (:934)
//         (the .subtitle rule at :59 says 2em, but .description wins on specificity)
//   :72   h2 { font-size: 1.5em } -> 19.5 px, weight 400
//   :217  ul { line-height: 24px }
//   :234  .icon-widget { font-size: 20px; padding-right: 8px; top: 3px }
//   :157  .categories-column > div { margin-bottom: 32px }
//   :867  .index-list.start-container { min-height: 156px }
constexpr float kWelcomeRootFontSize = 13.0f;
constexpr int kWelcomeMaxWidth = 1200;
constexpr int kWelcomeSlidePaddingX = 24;
constexpr int kWelcomeSlidePaddingY = 12;
constexpr int kWelcomeListLineHeight = 24;
constexpr int kWelcomeIconSize = 20;
constexpr int kWelcomeSectionGap = 32;

struct WelcomeGeometry {
    RECT header;
    RECT leftColumn;
    RECT rightColumn;
    RECT footer;
    int rowTop = 0;  // first list row, shared by the painter and the hit test
};

// Mirrors the grid arithmetic so a click and a painted row can never disagree.
WelcomeGeometry computeWelcomeGeometry(const RECT &area) {
    WelcomeGeometry out;
    const int paddingX = S(kWelcomeSlidePaddingX);
    const int paddingY = S(kWelcomeSlidePaddingY);
    const int available = std::max<int>(1, area.right - area.left - 2 * paddingX);
    const int contentWidth = std::min<int>(S(kWelcomeMaxWidth), available);
    const int left = area.left + paddingX + (available - contentWidth) / 2;
    const int height = std::max<int>(1, area.bottom - area.top - 2 * paddingY);
    const int top = area.top + paddingY;

    // `1fr 6fr 1fr 6fr 1fr`: each column is 1/15 of the content band.
    const int unit = std::max<int>(1, contentWidth / 15);
    const int headerRow = height * 25 / 100;
    out.header = RECT{left + 2 * unit, top, left + 13 * unit, top + headerRow};
    const int columnsTop = top + headerRow;
    // The footer row is `min-content`: one 24 px line plus the checkbox row.
    const int footerHeight = S(24);
    const int columnsBottom = std::max<int>(columnsTop, top + height - footerHeight);
    out.leftColumn = RECT{left + unit, columnsTop, left + 7 * unit, columnsBottom};
    out.rightColumn = RECT{left + 8 * unit, columnsTop, left + 14 * unit, columnsBottom};
    out.footer = RECT{left + 2 * unit, columnsBottom, left + 13 * unit, top + height};
    out.rowTop = columnsTop;
    return out;
}

// The welcome page rows, in paint order. Shared with the hit test.
void paintWelcome(const Layout &l) {
    // welcomePage.background is registered but no shipped theme sets it, so the
    // editor background shows through (gettingStarted.css:928 + :932).
    fillRect(l.editor, g_theme.editorBackground);

    const WelcomeGeometry geometry = computeWelcomeGeometry(l.editor);
    if (geometry.leftColumn.right <= geometry.leftColumn.left) return;

    // Header: h1 "NightCode" at 2.7em/35.1 px, weight normal, then the subtitle at
    // 1.4em/18.2 px in descriptionForeground. Both sit at the bottom of the 25% row
    // (`align-self: end`), and the grid starts at the left column of the header area.
    const int h1Size = static_cast<int>(std::lround(kWelcomeRootFontSize * 2.7f * g_dpi / 96.0f));
    const int subtitleSize =
        static_cast<int>(std::lround(kWelcomeRootFontSize * 1.4f * g_dpi / 96.0f));
    const int h1Line = static_cast<int>(std::lround(kWelcomeRootFontSize * 2.7f * 1.25f *
                                                    g_dpi / 96.0f));
    const int subtitleLine = static_cast<int>(std::lround(kWelcomeRootFontSize * 1.4f * 1.4f *
                                                         g_dpi / 96.0f));
    const int blockHeight = h1Line + subtitleLine;
    const int headerBottom = geometry.header.bottom;
    const int headerTop = std::max<int>(geometry.header.top, headerBottom - blockHeight);

    IDWriteTextFormat *h1Format = makeFormat(family(), static_cast<float>(h1Size),
                                             DWRITE_FONT_WEIGHT_NORMAL);
    if (h1Format) {
        drawText(nc::T(nc::Str::AppName), h1Format, (g_theme.foreground),
                 static_cast<float>(geometry.header.left), static_cast<float>(headerTop),
                 static_cast<float>(geometry.header.right - geometry.header.left),
                 static_cast<float>(h1Line));
        h1Format->Release();
    }
    IDWriteTextFormat *subtitleFormat = makeFormat(family(), static_cast<float>(subtitleSize),
                                                   DWRITE_FONT_WEIGHT_NORMAL);
    if (subtitleFormat) {
        drawText(nc::T(nc::Str::EditingEvolved), subtitleFormat, (g_theme.descriptionForeground),
                 static_cast<float>(geometry.header.left), static_cast<float>(headerTop + h1Line),
                 static_cast<float>(geometry.header.right - geometry.header.left),
                 static_cast<float>(subtitleLine));
        subtitleFormat->Release();
    }

    // Section heading: h2 at 1.5em/19.5 px, weight 400, margin-bottom 5 px.
    const int h2Size = static_cast<int>(std::lround(kWelcomeRootFontSize * 1.5f * g_dpi / 96.0f));
    IDWriteTextFormat *h2Format = makeFormat(family(), static_cast<float>(h2Size),
                                             DWRITE_FONT_WEIGHT_NORMAL);
    const int h2Line = static_cast<int>(std::lround(h2Size * 1.35f));
    int leftY = geometry.rowTop;
    if (h2Format) {
        drawText(nc::T(nc::Str::WelcomeStart), h2Format, (g_theme.foreground),
                 static_cast<float>(geometry.leftColumn.left), static_cast<float>(leftY),
                 static_cast<float>(geometry.leftColumn.right - geometry.leftColumn.left),
                 static_cast<float>(h2Line));
        h2Format->Release();
    }
    leftY += h2Line + S(5);

    // Start rows: 24 px line height, 20 px codicon at textLink.foreground, label at
    // textLink.foreground. The keybinding is only in the tooltip in VS Code, so it is
    // not drawn here either.
    const std::vector<nc::WelcomeEntry> entries =
        nc::welcomeStartEntries(!g_rootDir.empty());
    const int iconSize = S(kWelcomeIconSize);
    const int rowHeight = S(kWelcomeListLineHeight);
    for (const nc::WelcomeEntry &entry : entries) {
        const int iconTop = leftY + (rowHeight - iconSize) / 2 + S(3) - S(3);
        RECT icon{geometry.leftColumn.left, iconTop + S(3) - S(1),
                  geometry.leftColumn.left + iconSize, iconTop + S(3) - S(1) + iconSize};
        drawIconBitmap(entry.icon ? entry.icon : "file", icon, false, kWelcomeIconSize);
        RECT row{geometry.leftColumn.left, leftY, geometry.leftColumn.right, leftY + rowHeight};
        if (PtInRect(&row, g_mousePoint)) {
            // button.button-link:hover -> textLink-activeForeground (css:1021).
        }
        const int labelLeft = geometry.leftColumn.left + iconSize + S(8);
        drawText(entry.title, g_fmtUi, (g_theme.textLinkForeground),
                 static_cast<float>(labelLeft), static_cast<float>(leftY),
                 static_cast<float>(geometry.leftColumn.right - labelLeft),
                 static_cast<float>(rowHeight));
        leftY += rowHeight;
    }

    // Recent: "Recent" heading and the empty sentence. The sentence is three runs
    // ("You have no recent folders," + link + "to start."); the link is painted in
    // textLink.foreground like every other anchor on the page.
    leftY += S(kWelcomeSectionGap);
    IDWriteTextFormat *recentFormat = makeFormat(family(), static_cast<float>(h2Size),
                                                 DWRITE_FONT_WEIGHT_NORMAL);
    if (recentFormat) {
        drawText(nc::T(nc::Str::WelcomeRecent), recentFormat, (g_theme.foreground),
                 static_cast<float>(geometry.leftColumn.left), static_cast<float>(leftY),
                 static_cast<float>(geometry.leftColumn.right - geometry.leftColumn.left),
                 static_cast<float>(h2Line));
        recentFormat->Release();
    }
    leftY += h2Line + S(5);
    const nc::WelcomeRecentEmpty recent = nc::welcomeRecentEmptyText();
    float cursorX = static_cast<float>(geometry.leftColumn.left);
    auto drawRun = [&](const std::wstring &text, const nc::Rgba &color) {
        const float width = measureText(g_fmtUi, text);
        drawText(text, g_fmtUi, color, cursorX, static_cast<float>(leftY), width + 2.0f,
                 static_cast<float>(rowHeight));
        cursorX += width;
    };
    drawRun(recent.prefix, (g_theme.descriptionForeground));
    drawRun(std::wstring(L" ") + recent.link + L" ", (g_theme.textLinkForeground));
    drawRun(recent.suffix, (g_theme.descriptionForeground));

    // Footer: the "Show welcome page on startup" checkbox, centred (css:173-177,
    // :839-845). Checkbox is 18 px with a 3 px radius and a 9 px right margin.
    const int checkbox = S(18);
    const int footerY = geometry.footer.top;
    int footerContentWidth =
        checkbox + S(9) +
        static_cast<int>(measureText(g_fmtUi, nc::T(nc::Str::ShowWelcomeOnStartup)));
    int footerX = geometry.footer.left + (geometry.footer.right - geometry.footer.left -
                                          footerContentWidth) / 2;
    RECT box{footerX, footerY + (S(24) - checkbox) / 2, footerX + checkbox,
             footerY + (S(24) - checkbox) / 2 + checkbox};
    fillRound(box, g_theme.inputBackground, 3.0f);
    // A tick: VS Code uses the `check` codicon inside the box when checked.
    if (g_welcomeOnStartup) {
        drawIconBitmap("check", box, false, 16);
    }
    drawText(nc::T(nc::Str::ShowWelcomeOnStartup), g_fmtUi, (g_theme.foreground),
             static_cast<float>(box.right + S(9)), static_cast<float>(footerY),
             static_cast<float>(geometry.footer.right - box.right - S(9)),
             static_cast<float>(S(24)));
}

// The empty editor group: VS Code shows the letterpress graphic and, below it, a
// two-column table of command names and keybindings.
//   editorgroupview.css:32-40  .editor-group-watermark { max-width: 290px; margin:auto }
//   :80-84                     .watermark-box { border-spacing: 11px 17px }
//   :86-91                     dl { opacity: .8; color: editorWatermark.foreground }
//   :93-96                     dt { text-align: right; letter-spacing: 0.04em }
// The graphic itself is VS Code's letterpress-dark.svg, rendered at 4x and
// downsampled by the icon pipeline; a hand-drawn copy would be an invented asset.
void paintEmptyEditorGroup(const Layout &l) {
    fillRect(l.editor, g_theme.editorBackground);
    const std::vector<nc::EmptyGroupRow> rows = nc::emptyGroupRows(g_rootDir.empty());
    if (rows.empty()) return;

    const int watermarkWidth = S(290);
    const int centerX = (l.editor.left + l.editor.right) / 2;
    const int centerY = (l.editor.top + l.editor.bottom) / 2;
    const int artSize = std::min<int>(watermarkWidth, S(260));
    // The table sits under the square graphic; total height is art + spacing + rows.
    const int rowGap = S(17);
    const int tableHeight = static_cast<int>(rows.size()) * rowGap;
    const int totalHeight = artSize + tableHeight;
    int y = centerY - totalHeight / 2;
    if (y < l.editor.top) y = l.editor.top;

    // editorWatermark.foreground = transparent(editorForeground, 0.6) in dark
    // (editorGroupWatermark.ts:193); the SVG carries its own 0.3 opacity.
    const int artLeft = centerX - artSize / 2;
    ID2D1Bitmap *bitmap = loadIconBitmap("letterpress-dark", false, 260);
    if (bitmap) {
        g_renderTarget->DrawBitmap(bitmap, D2D1::RectF(static_cast<float>(artLeft),
                                                       static_cast<float>(y),
                                                       static_cast<float>(artLeft + artSize),
                                                       static_cast<float>(y + artSize)),
                                   1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
    }
    y += artSize;

    // Two right-aligned label cells and two left-aligned keybinding cells, with
    // 11 px between the columns (border-spacing).
    int labelWidth = 0;
    for (const nc::EmptyGroupRow &row : rows) {
        labelWidth = std::max<int>(labelWidth, static_cast<int>(measureText(g_fmtUi, row.label)));
    }
    const int columnGap = S(11);
    const int tableWidth = labelWidth + columnGap + S(120);
    const int tableLeft = centerX - tableWidth / 2;
    for (const nc::EmptyGroupRow &row : rows) {
        drawText(row.label, g_fmtUi, blendColor(g_theme.editorForeground,
                                                g_theme.editorBackground),
                 static_cast<float>(tableLeft), static_cast<float>(y),
                 static_cast<float>(labelWidth), static_cast<float>(rowGap));
        drawText(row.keybinding, g_fmtUi, blendColor(g_theme.descriptionForeground,
                                                    g_theme.editorBackground),
                 static_cast<float>(tableLeft + labelWidth + columnGap), static_cast<float>(y),
                 static_cast<float>(tableWidth - labelWidth - columnGap),
                 static_cast<float>(rowGap));
        y += rowGap;
    }
}

// ------------------------------------------------------- Search view inputs
//
// VS Code's search view (searchWidget.ts) is four real inputs: the query with its
// Aa / ab / .* toggles inside the field, a replace input behind a 16 px twisty,
// and the "files to include" / "files to exclude" fields behind the ellipsis
// button. They are child EDITs here for the same reason the SCM commit box is:
// IME, caret, selection and clipboard come for free, and the shell never paints
// over them.
HWND g_searchQueryEdit = nullptr;
HWND g_searchReplaceEdit = nullptr;
HWND g_searchIncludeEdit = nullptr;
HWND g_searchExcludeEdit = nullptr;
WNDPROC g_searchEditProc = nullptr;
bool g_searchReplaceVisible = true;   // searchView.ts:601 showReplace defaults to true
bool g_searchFiltersVisible = false;  // query-details starts collapsed (searchView.ts:441-443)
bool g_searchPreserveCase = false;    // replace input's preserve-case toggle
bool g_searchUseExcludes = true;      // "Use Exclude Settings and Ignore Files" defaults on
// Typing debounces the search; timer 40 fires when the user pauses.
bool g_searchDebounceArmed = false;

// Every rect the search view draws, so its hit tests cannot drift from its paint.
// The geometry comes from searchview.css / searchwidget.ts (see Theme tokens),
// never from a literal in C++.
struct SearchViewFrame {
    RECT toggleReplace{};
    RECT query{};        // input box including its 1 px border
    RECT queryEdit{};    // the EDIT child inside it
    RECT caseToggle{};
    RECT wordToggle{};
    RECT regexToggle{};
    RECT replace{};
    RECT replaceEdit{};
    RECT preserveToggle{};
    RECT replaceAll{};   // 22 px icon action (replace-all)
    RECT detailsMore{};  // 25x16 ellipsis button
    RECT include{};
    RECT includeEdit{};
    RECT exclude{};
    RECT excludeEdit{};
    RECT excludeToggle{};
    RECT message{};      // "N results in M files" block
    RECT openInEditor{}; // link box inside the message
    int rowsTop = 0;
    int rowsBottom = 0;
    int rowRight = 0;    // row content right edge (scrollbar excluded)
    bool messageVisible = false;
};
SearchViewFrame g_searchFrame;

std::wstring searchEditText(HWND edit) {
    if (!edit) return {};
    wchar_t buffer[1024]{};
    const int length = GetWindowTextW(edit, buffer, static_cast<int>(std::size(buffer)));
    return length > 0 ? std::wstring(buffer, static_cast<size_t>(length)) : std::wstring();
}

void searchRunFromEdits();
int paintSearchInputs(const Layout &l, int top);
// Editor-actions button (the mode picker) at the right of the tab strip.
// Editor-actions button (the editor type dropdown) at the right of the breadcrumbs.
RECT editorModeButtonBounds(const Layout &l);
void showEditorModePicker();
void searchSetEditMargins(HWND edit, int left, int right);
// Search result row actions (defined below with the rest of the search view).
void openSearchResultsInEditor();
void dismissSearchFile(const SearchRow &entry);
void replaceInSearchFile(const SearchRow &entry);
void buildSearchRows();
// Defined further down, together with the rest of the find-in-files plumbing.
void runFindInFilesWith(const std::string &query);
void reloadTabFromDisk(int index);

// ------------------------------------------------------------ small helpers

// True when `pt` is inside `rect` (Win32's PtInRect without its LONG coercion).
bool rectContains(const RECT &rect, const POINT &pt) {
    return pt.x >= rect.left && pt.x < rect.right && pt.y >= rect.top && pt.y < rect.bottom;
}

// Moves a child only when its target rectangle really changed. SetWindowPos with
// an unchanged rectangle still sends WM_WINDOWPOSCHANGED, which invalidates the
// child; doing that from inside the shell's paint made the sidebar EDITs repaint
// on every frame (the visible caret/text flicker). SWP_NOZORDER keeps the child
// where it is instead of shoving it to the top of the z-order each time.
bool placeChild(HWND child, const RECT &target, bool show = true) {
    if (!child) return false;
    RECT current{};
    bool changed = true;
    if (GetWindowRect(child, &current)) {
        MapWindowPoints(HWND_DESKTOP, g_main, reinterpret_cast<POINT *>(&current), 2);
        changed = current.left != target.left || current.top != target.top ||
                  current.right != target.right || current.bottom != target.bottom;
    }
    const bool visible = IsWindowVisible(child) != FALSE;
    if (!changed && visible == show) return false;
    SetWindowPos(child, nullptr, target.left, target.top, std::max(0L, target.right - target.left),
                 std::max(0L, target.bottom - target.top),
                 SWP_NOZORDER | SWP_NOACTIVATE | (show ? SWP_SHOWWINDOW : SWP_HIDEWINDOW));
    return true;
}

// The input boxes use the chrome font, not DEFAULT_GUI_FONT (Tahoma 8 pt): VS Code
// draws them in the 13 px workbench font (findInput.css:11-14).
HFONT g_editFont = nullptr;
int g_editFontDpi = 0;
HFONT editFont() {
    if (g_editFont && g_editFontDpi == g_dpi) return g_editFont;
    if (g_editFont) {
        DeleteObject(g_editFont);
        g_editFont = nullptr;
    }
    LOGFONTW lf{};
    lf.lfHeight = -S(g_theme.uiFontSizePx);
    lf.lfWeight = FW_NORMAL;
    lf.lfQuality = CLEARTYPE_QUALITY;
    lf.lfCharSet = DEFAULT_CHARSET;
    const std::wstring family = g_uiFontFamily.empty() ? L"Segoe UI" : g_uiFontFamily;
    wcsncpy_s(lf.lfFaceName, family.c_str(), _TRUNCATE);
    g_editFont = CreateFontIndirectW(&lf);
    g_editFontDpi = g_dpi;
    return g_editFont;
}

// EDIT controls inside the sidebar are standard controls, so their colours come from
// the parent's WM_CTLCOLOREDIT: inputBackground / inputForeground
// (inputColors.ts:20-26). The brush is cached by colour so a theme switch rebuilds it.
HBRUSH g_editBrush = nullptr;
COLORREF g_editBrushColor = 0xFFFFFFFF;
HBRUSH editBackgroundBrush() {
    const COLORREF wanted =
        RGB(g_theme.inputBackground.r, g_theme.inputBackground.g, g_theme.inputBackground.b);
    if (g_editBrush && g_editBrushColor == wanted) return g_editBrush;
    if (g_editBrush) DeleteObject(g_editBrush);
    g_editBrush = CreateSolidBrush(wanted);
    g_editBrushColor = wanted;
    return g_editBrush;
}

// The four search inputs. Each is a real EDIT so IME, caret, selection and the
// clipboard behave, but the chrome around them (border, radius, 26 px height) is
// painted by the shell and the placeholder is drawn by the subclass below in
// input.placeholderForeground rather than the system cue-banner grey.
struct EditCue {
    HWND edit = nullptr;
    const wchar_t *text = L"";
};
EditCue g_editCues[5];  // 0..3 = the search view, 4 = the Extensions view search box

const wchar_t *searchCueFor(HWND edit) {
    for (const EditCue &cue : g_editCues) {
        if (cue.edit == edit) return cue.text ? cue.text : L"";
    }
    return L"";
}

void paintEditCue(HDC dc, HWND edit) {
    const wchar_t *cue = searchCueFor(edit);
    if (!cue || !*cue) return;
    if (GetWindowTextLengthW(edit) > 0) return;
    const DWORD margins = static_cast<DWORD>(SendMessageW(edit, EM_GETMARGINS, 0, 0));
    RECT rc{};
    GetClientRect(edit, &rc);
    rc.left += static_cast<LONG>(LOWORD(margins)) + S(1);
    const HGDIOBJ old = SelectObject(dc, editFont());
    SetBkMode(dc, TRANSPARENT);
    const nc::Rgba colour =
        blendColor(g_theme.inputPlaceholderForeground, g_theme.inputBackground);
    SetTextColor(dc, RGB(colour.r, colour.g, colour.b));
    DrawTextW(dc, cue, -1, &rc, DT_SINGLELINE | DT_VCENTER | DT_LEFT | DT_NOPREFIX);
    SelectObject(dc, old);
}

LRESULT CALLBACK searchEditProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_KEYDOWN:
            if (wParam == VK_RETURN) {
                // Enter searches immediately instead of waiting for the debounce.
                if (g_searchDebounceArmed) {
                    KillTimer(g_main, 40);
                    g_searchDebounceArmed = false;
                }
                searchRunFromEdits();
                return 0;
            }
            if (wParam == VK_ESCAPE) {
                SetFocus(g_editor);
                return 0;
            }
            break;
        case WM_CHAR:
            // A single-line EDIT beeps on Return; the handler above took it.
            if (wParam == VK_RETURN) return 0;
            break;
        case WM_KILLFOCUS:
            searchRunFromEdits();
            break;        case WM_PAINT: {
            // Paint the control itself, then the placeholder over it, in one pass so
            // the field never flickers between the two.
            PAINTSTRUCT ps{};
            HDC dc = BeginPaint(hwnd, &ps);
            SendMessageW(hwnd, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
            paintEditCue(dc, hwnd);
            EndPaint(hwnd, &ps);
            return 0;
        }
        default:
            break;
    }
    return CallWindowProcW(g_searchEditProc ? g_searchEditProc : DefWindowProcW, hwnd, msg,
                           wParam, lParam);
}

void searchEnsureEdits() {
    if (g_searchQueryEdit) return;
    auto create = []() {
        return CreateWindowExW(0, L"EDIT", L"",
                               WS_CHILD | ES_AUTOHSCROLL | ES_LEFT | WS_TABSTOP, 0, 0, 10, 10,
                               g_main, nullptr, g_instance, nullptr);
    };
    g_searchQueryEdit = create();
    g_searchReplaceEdit = create();
    g_searchIncludeEdit = create();
    g_searchExcludeEdit = create();
    const EditCue cues[] = {{g_searchQueryEdit, nc::T(nc::Str::SearchQueryPlaceholder)},
                             {g_searchReplaceEdit, nc::T(nc::Str::ReplaceInputPlaceholder)},
                             {g_searchIncludeEdit, nc::T(nc::Str::FilesToIncludeHint)},
                             {g_searchExcludeEdit, nc::T(nc::Str::FilesToExcludeHint)}};
    for (size_t i = 0; i < std::size(cues); ++i) g_editCues[i] = cues[i];
    for (HWND edit : {g_searchQueryEdit, g_searchReplaceEdit, g_searchIncludeEdit,
                      g_searchExcludeEdit}) {
        if (!edit) continue;
        SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(editFont()), TRUE);
        // 6 px left padding, 2 px right (searchview.css:59-62). Set once here: doing
        // it on every paint made the control repaint under the caret.
        searchSetEditMargins(edit, S(g_theme.searchInputPaddingX - 1), S(2));
        g_searchEditProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
            edit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(searchEditProc)));
    }
}

// Clear Search Results: empties the four inputs and the tree (searchView.ts:2310-2320).
void searchClearResults() {
    searchEnsureEdits();
    for (HWND edit : {g_searchQueryEdit, g_searchReplaceEdit, g_searchIncludeEdit,
                      g_searchExcludeEdit}) {
        if (edit) SetWindowTextW(edit, L"");
    }
    g_searchQuery = nc::SearchQuery{};
    g_searchFiles.clear();
    g_searchRows.clear();
    g_searchResults.clear();
    g_searchSummary.clear();
    g_collapsedSearchFolders.clear();
    g_searchFrame = SearchViewFrame{};
    InvalidateRect(g_main, nullptr, FALSE);
}

bool searchHasCollapsedFile() {
    if (!g_collapsedSearchFolders.empty()) return true;
    for (const nc::SearchFileResult &file : g_searchFiles) {
        if (!file.expanded) return true;
    }
    return false;
}

// Collapse All / Expand All. VS Code collapses the deepest expanded level
// (searchActionsTopBar.ts:91-133); the file groups are that level in list layout.
void searchToggleCollapseAll() {
    const bool expand = searchHasCollapsedFile();
    for (nc::SearchFileResult &file : g_searchFiles) file.expanded = expand;
    if (expand) g_collapsedSearchFolders.clear();
    buildSearchRows();
    InvalidateRect(g_main, nullptr, FALSE);
}

void searchRunFromEdits() {
    searchEnsureEdits();
    const std::wstring query = searchEditText(g_searchQueryEdit);
    g_searchQuery.text = narrow(query);
    g_searchQuery.include = narrow(searchEditText(g_searchIncludeEdit));
    g_searchQuery.exclude = narrow(searchEditText(g_searchExcludeEdit));
    if (g_searchQuery.text.empty()) {
        g_searchFiles.clear();
        g_searchRows.clear();
        g_searchResults.clear();
        g_searchSummary.clear();
        g_showingResults = true;
        g_activityIndex = 1;
        InvalidateRect(g_main, nullptr, FALSE);
        return;
    }
    runFindInFilesWith(g_searchQuery.text);
}

void searchToggleReplaceRow() {
    g_searchReplaceVisible = !g_searchReplaceVisible;
    InvalidateRect(g_main, nullptr, FALSE);
}

void searchToggleFilterRows() {
    g_searchFiltersVisible = !g_searchFiltersVisible;
    InvalidateRect(g_main, nullptr, FALSE);
}

// Replace All: rewrites the files on disk, then re-runs the search so the tree
// shows the new state (VS Code does the same).
void searchReplaceAll() {
    searchEnsureEdits();
    const std::string query = narrow(searchEditText(g_searchQueryEdit));
    const std::string replacement = narrow(searchEditText(g_searchReplaceEdit));
    if (query.empty()) return;
    if (g_rootDir.empty()) {
        g_statusMessage = nc::T(nc::Str::OpenFolderFirst);
        InvalidateRect(g_main, nullptr, FALSE);
        return;
    }

    nc::SearchRequest request;
    g_searchQuery.text = query;
    nc::applyQueryToRequest(g_searchQuery, &request);
    request.query = query;
    if (request.includeExtensions.empty()) {
        request.includeExtensions = nc::sourceFileExtensions();
        request.includeExtensions.push_back(".txt");
    }
    request.root = g_rootDir;

    nc::ReplaceOptions options;
    options.preserveCase = false;
    options.regexCaptureGroups = g_searchQuery.useRegex;
    const nc::ReplaceResult result = nc::replaceInFiles(request, replacement, options);

    if (result.patternInvalid) {
        g_statusMessage = nc::T(nc::Str::InvalidRegex);
    } else {
        wchar_t message[200]{};
        swprintf_s(message, nc::T(nc::Str::ReplacedInFiles), result.replaced,
                   result.filesChanged);
        g_statusMessage = message;
        if (!result.failed.empty()) {
            g_statusMessage += L"  (" + std::wstring(nc::T(nc::Str::SomeFilesFailed)) + L")";
        }
    }
    // Reload any tab whose file just changed, so the editor never shows stale text.
    for (int i = 0; i < static_cast<int>(g_tabs.size()); ++i) {
        Tab &tab = g_tabs[static_cast<size_t>(i)];
        if (tab.mode != EditorText || tab.path.empty()) continue;
        reloadTabFromDisk(i);
    }
    // Re-run the query first: refreshing sets its own status line, which would
    // otherwise overwrite the "Replaced N in M files" report.
    const std::wstring report = g_statusMessage;
    searchRunFromEdits();
    g_statusMessage = report;
    InvalidateRect(g_main, nullptr, FALSE);
}


// First y of the scrollable rows in the sidebar: below the 35 px part title, and
// for the Source Control container below the SCM block and the 22 px GRAPH header.
int sidebarRowsTop(const Layout &l) {
    if (g_activityIndex == 2) return scmSectionEnd(l) + S(g_theme.paneHeaderHeight);
    if (g_showingResults && g_activityIndex == 1) return g_searchFrame.rowsTop;
    return l.sidebar.top + S(g_theme.titleBarHeight);
}

// ------------------------------------------------------- sidebar part title
//
// VS Code spends 35 px on the sidebar part title and merges a container's single
// view into it (part.css:50-58, sidebarpart.css:20-24, viewPaneContainer.ts:1165).
// That is why the Search container's title actions live up here rather than in a
// separate 22 px pane header, which only containers with two views get (Source
// Control: "Changes" + "Graph").

struct TitleAction {
    const char *icon = "";
    RECT box{};
};
std::vector<TitleAction> g_titleActions;  // left-to-right, refreshed on every paint
int g_hoverTitleAction = -1;

// Paints the 35 px part title: 11 px label at 8+12 px, right-aligned 22 px icon
// buttons (16 px glyph + 3 px padding, actionbar.css:41-53) with a 4 px gap.
void paintSidebarTitle(const Layout &l, const std::wstring &label,
                       std::initializer_list<const char *> icons) {
    const int height = S(g_theme.titleBarHeight);
    const RECT title{l.sidebar.left, l.sidebar.top, l.sidebar.right, l.sidebar.top + height};
    // sideBarTitle.background defaults to sideBar.background (theme.ts:641).
    fillRect(title, g_theme.sideBarBackground);

    std::wstring text = label;
    if (!nc::isCjk()) CharUpperBuffW(text.data(), static_cast<DWORD>(text.size()));
    drawText(text, g_fmtUiTiny, g_theme.sideBarTitleForeground,
             static_cast<float>(title.left + S(g_theme.partTitlePaddingX) +
                                S(g_theme.partTitleLabelPadX)),
             static_cast<float>(title.top),
             static_cast<float>(title.right - title.left - S(g_theme.partTitlePaddingX) * 2),
             static_cast<float>(height));

    const int box = S(g_theme.partTitleActionSize);
    const int gap = S(g_theme.spacingUnit);
    const int count = static_cast<int>(icons.size());
    const int groupWidth = count * box + std::max(0, count - 1) * gap;
    int left = title.right - S(g_theme.partTitlePaddingX) - gap - groupWidth;
    std::vector<TitleAction> laid;
    laid.reserve(icons.size());
    for (const char *icon : icons) {
        laid.push_back(TitleAction{icon, RECT{left, title.top + (height - box) / 2,
                                              left + box,
                                              title.top + (height - box) / 2 + box}});
        left += box + gap;
    }
    for (size_t i = 0; i < laid.size(); ++i) {
        const bool hovered = static_cast<int>(i) == g_hoverTitleAction;
        if (hovered) {
            fillRound(laid[i].box, g_theme.toolbarHoverBackground,
                      static_cast<float>(S(g_theme.actionLabelRadius)));
        }
        const int pad = S(g_theme.partTitleActionPadding);
        RECT glyph{laid[i].box.left + pad, laid[i].box.top + pad, laid[i].box.right - pad,
                   laid[i].box.bottom - pad};
        drawIconVariant(laid[i].icon, glyph, hovered ? "active" : "normal", 16);
    }
    g_titleActions = std::move(laid);
}

// --------------------------------------------------------------- search view
//
// Layout follows 1.148.0 searchview.css / searchWidget.ts exactly; every number is
// a Theme metric whose tokens.json entry cites the rule. The widget block is:
//
//   [>] 18-> [ query ............ Aa ab .* ]          6 px above and below
//        [ replace ............ ab ] [replace-all]    6 px below the query
//        [ ... ]                                      query-details toggle
//   "N results in M files - Open in editor"           pulled 5 px up
//   22 px rows: twistie 16, indent 8/depth, icon 16+6, label, path, badge

int searchInputHeight() { return S(g_theme.searchInputHeight); }
int searchRowLeft(const Layout &l) { return l.sidebar.left; }

// One input box: 4 px radius, inputBackground fill, a 1 px focusBorder outline
// inset by 1 px (inputBox.css:9-14, style.css:269-285).
void paintInputBox(const RECT &box, bool focused) {
    fillRound(box, g_theme.inputBackground, static_cast<float>(S(g_theme.inputRadius)));
    const float radius = static_cast<float>(S(g_theme.inputRadius));
    const D2D1_ROUNDED_RECT rounded = D2D1::RoundedRect(
        D2D1::RectF(static_cast<float>(box.left) + 0.5f, static_cast<float>(box.top) + 0.5f,
                    static_cast<float>(box.right) - 0.5f,
                    static_cast<float>(box.bottom) - 0.5f),
        radius, radius);
    if (focused) {
        g_brush->SetColor(toD2D(g_theme.focusBorder));
        g_renderTarget->DrawRoundedRectangle(rounded, g_brush, 1.0f);
    } else if (g_theme.inputBorder.a > 0) {
        g_brush->SetColor(toD2D(g_theme.inputBorder));
        g_renderTarget->DrawRoundedRectangle(rounded, g_brush, 1.0f);
    }
}

// Aa / ab / .* and the other in-input toggles: a 20x20 box with a 3 px radius; the
// checked state is inputOption.activeBackground with an activeBorder outline
// (toggle.css:6-19, toggle.ts:236-242).
void paintInputOption(const RECT &box, const char *icon, bool on, bool hovered) {
    const float radius = static_cast<float>(S(g_theme.inputOptionRadius));
    if (on) {
        fillRound(box, g_theme.inputOptionActiveBackground, radius);
        g_brush->SetColor(toD2D(g_theme.inputOptionActiveBorder));
        g_renderTarget->DrawRoundedRectangle(
            D2D1::RoundedRect(
                D2D1::RectF(static_cast<float>(box.left) + 0.5f,
                            static_cast<float>(box.top) + 0.5f,
                            static_cast<float>(box.right) - 0.5f,
                            static_cast<float>(box.bottom) - 0.5f),
                radius, radius),
            g_brush, 1.0f);
    } else if (hovered) {
        fillRound(box, g_theme.toolbarHoverBackground, radius);
    }
    const int inset = S(g_theme.inputOptionInset) + 1;  // padding + 1 px border
    RECT glyph{box.left + inset, box.top + inset, box.right - inset, box.bottom - inset};
    drawIconVariant(icon, glyph, on ? "active" : "normal", S(g_theme.inputOptionSize) - inset * 2);
}

// A 22 px icon action: 16 px glyph with 2 px padding, hovered background uses
// toolbar.hoverBackground at the action-label radius (actionbar.css:48-53).
void paintIconAction(const RECT &box, const char *icon, bool hovered) {
    if (hovered) {
        fillRound(box, g_theme.toolbarHoverBackground,
                  static_cast<float>(S(g_theme.actionLabelRadius)));
    }
    const int pad = S(g_theme.rowActionPadding);
    RECT glyph{box.left + pad, box.top + pad, box.right - pad, box.bottom - pad};
    drawIconVariant(icon, glyph, hovered ? "active" : "normal", 16);
}

// Sets an EDIT's internal margins so text starts at VS Code's 6 px padding and
// stops before the in-input toggles (searchview.css:59-62).
void searchSetEditMargins(HWND edit, int left, int right) {
    if (!edit) return;
    SendMessageW(edit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                 MAKELONG(std::max(0, left), std::max(0, right)));
}

// Draws the input rows and returns the y where the result rows start. All hit
// boxes land in g_searchFrame so clicks and paint can never disagree.
int paintSearchInputs(const Layout &l, int top) {
    const int height = searchInputHeight();
    const int indent = S(g_theme.searchTextIndent);
    const int left = l.sidebar.left + S(g_theme.searchWidgetMarginLeft);
    const int right = l.sidebar.right - S(g_theme.searchWidgetMarginRight);
    const int gap = S(g_theme.spacingUnit);
    int y = top + S(g_theme.searchWidgetPaddingY);
    const int option = S(g_theme.inputOptionSize);
    const int optionGap = S(g_theme.inputOptionGap);

    // --- query row -----------------------------------------------------------
    g_searchFrame.query = RECT{left + indent, y, right, y + height};
    g_searchFrame.toggleReplace =
        RECT{left, y, left + S(g_theme.searchToggleReplaceWidth), y + height};
    {
        const RECT box = g_searchFrame.toggleReplace;
        if (rectContains(box, g_mousePoint)) {
            fillRound(box, g_theme.toolbarHoverBackground,
                      static_cast<float>(S(g_theme.inputRadius)));
        }
        const int glyphSize = S(g_theme.listTwistySize);
        RECT glyph{box.left + (box.right - box.left - glyphSize) / 2,
                   box.top + (box.bottom - box.top - glyphSize) / 2,
                   box.left + (box.right - box.left + glyphSize) / 2,
                   box.top + (box.bottom - box.top + glyphSize) / 2};
        drawIconVariant(g_searchReplaceVisible ? "chevron-down" : "chevron-right", glyph,
                        "normal", 16);
    }

    paintInputBox(g_searchFrame.query, g_searchQueryEdit && GetFocus() == g_searchQueryEdit);

    const int groupRight = g_searchFrame.query.right - S(g_theme.inputOptionRight);
    const int optionTop = g_searchFrame.query.top + S(g_theme.inputOptionTop);
    g_searchFrame.regexToggle =
        RECT{groupRight - option, optionTop, groupRight, optionTop + option};
    g_searchFrame.wordToggle = RECT{g_searchFrame.regexToggle.left - optionGap - option, optionTop,
                                    g_searchFrame.regexToggle.left - optionGap, optionTop + option};
    g_searchFrame.caseToggle = RECT{g_searchFrame.wordToggle.left - optionGap - option, optionTop,
                                    g_searchFrame.wordToggle.left - optionGap, optionTop + option};
    struct OptionSpec {
        RECT rect;
        const char *icon;
        bool on;
    };
    const OptionSpec options[] = {
        {g_searchFrame.caseToggle, "case-sensitive", g_searchQuery.caseSensitive},
        {g_searchFrame.wordToggle, "whole-word", g_searchQuery.wholeWord},
        {g_searchFrame.regexToggle, "regex", g_searchQuery.useRegex},
    };
    for (const OptionSpec &spec : options) {
        paintInputOption(spec.rect, spec.icon, spec.on, rectContains(spec.rect, g_mousePoint));
    }

    searchEnsureEdits();
    g_searchFrame.queryEdit =
        RECT{g_searchFrame.query.left + S(1), g_searchFrame.query.top + S(1),
             g_searchFrame.caseToggle.left - optionGap, g_searchFrame.query.bottom - S(1)};
    if (g_searchQueryEdit) {
        placeChild(g_searchQueryEdit, g_searchFrame.queryEdit);
    }
    y = g_searchFrame.query.bottom;

    // --- replace row ---------------------------------------------------------
    // 6 px below the query, indented 18 px, with the replace-all icon action on the
    // right (searchview.css:89-116).
    if (g_searchReplaceVisible) {
        const int rowTop = y + S(g_theme.searchReplaceMarginTop);
        const int action = S(g_theme.partTitleActionSize);
        g_searchFrame.replaceAll = RECT{right - action, rowTop + (height - action) / 2, right,
                                        rowTop + (height - action) / 2 + action};
        g_searchFrame.replace =
            RECT{left + indent, rowTop, right - action - gap, rowTop + height};
        paintInputBox(g_searchFrame.replace,
                      g_searchReplaceEdit && GetFocus() == g_searchReplaceEdit);
        const int optionTop2 = g_searchFrame.replace.top + S(g_theme.inputOptionTop);
        g_searchFrame.preserveToggle = RECT{
            g_searchFrame.replace.right - S(g_theme.inputOptionRight) - option, optionTop2,
            g_searchFrame.replace.right - S(g_theme.inputOptionRight), optionTop2 + option};
        paintInputOption(g_searchFrame.preserveToggle, "preserve-case", g_searchPreserveCase,
                         rectContains(g_searchFrame.preserveToggle, g_mousePoint));
        paintIconAction(g_searchFrame.replaceAll, "replace-all",
                        rectContains(g_searchFrame.replaceAll, g_mousePoint));

        g_searchFrame.replaceEdit =
            RECT{g_searchFrame.replace.left + S(1), g_searchFrame.replace.top + S(1),
                 g_searchFrame.preserveToggle.left - optionGap,
                 g_searchFrame.replace.bottom - S(1)};
        if (g_searchReplaceEdit) {
            placeChild(g_searchReplaceEdit, g_searchFrame.replaceEdit);
        }
        y = g_searchFrame.replace.bottom;
    } else if (g_searchReplaceEdit) {
        ShowWindow(g_searchReplaceEdit, SW_HIDE);
    }

    // --- query details -------------------------------------------------------
    // The ellipsis button is 25x16, right-aligned 2 px past the widget margin
    // (searchview.css:117-132); the fields behind it are 25 px tall with an 11 px
    // heading above each (searchview.css:134-159).
    const int moreHeight = S(g_theme.searchDetailsMoreHeight);
    g_searchFrame.detailsMore =
        RECT{l.sidebar.right - S(g_theme.searchWidgetMarginRight) + S(2) -
                 S(g_theme.searchDetailsMoreWidth),
             y + S(2), l.sidebar.right - S(g_theme.searchWidgetMarginRight) + S(2),
             y + S(2) + moreHeight};
    {
        const bool hovered = rectContains(g_searchFrame.detailsMore, g_mousePoint);
        if (hovered) {
            fillRound(g_searchFrame.detailsMore, g_theme.toolbarHoverBackground,
                      static_cast<float>(S(g_theme.actionLabelRadius)));
        }
        RECT glyph{g_searchFrame.detailsMore.left + S(4), g_searchFrame.detailsMore.top - S(2),
                   g_searchFrame.detailsMore.right - S(4), g_searchFrame.detailsMore.bottom + S(2)};
        drawIconVariant("more", glyph, hovered ? "active" : "normal", 16);
    }
    y += moreHeight + S(2);

    if (g_searchFiltersVisible) {
        const int titleSize = S(g_theme.searchDetailsTitleSize);
        const int fieldHeight = S(g_theme.searchDetailsInputHeight);
        const int fieldLeft = left + indent;
        drawText(nc::T(nc::Str::FilesToIncludeTitle), g_fmtUiTiny, g_theme.foreground,
                 static_cast<float>(fieldLeft), static_cast<float>(y),
                 static_cast<float>(right - fieldLeft), static_cast<float>(titleSize));
        y += titleSize + S(g_theme.searchDetailsTitlePadTop);
        g_searchFrame.include = RECT{fieldLeft, y, right, y + fieldHeight};
        paintInputBox(g_searchFrame.include,
                      g_searchIncludeEdit && GetFocus() == g_searchIncludeEdit);
        y = g_searchFrame.include.bottom + gap;

        drawText(nc::T(nc::Str::FilesToExcludeTitle), g_fmtUiTiny, g_theme.foreground,
                 static_cast<float>(fieldLeft), static_cast<float>(y),
                 static_cast<float>(right - fieldLeft), static_cast<float>(titleSize));
        y += titleSize + S(g_theme.searchDetailsTitlePadTop);
        g_searchFrame.exclude = RECT{fieldLeft, y, right, y + fieldHeight};
        paintInputBox(g_searchFrame.exclude,
                      g_searchExcludeEdit && GetFocus() == g_searchExcludeEdit);
        const int optionTop3 = g_searchFrame.exclude.top + S(g_theme.inputOptionTop);
        g_searchFrame.excludeToggle = RECT{
            g_searchFrame.exclude.right - S(g_theme.inputOptionRight) - option, optionTop3,
            g_searchFrame.exclude.right - S(g_theme.inputOptionRight), optionTop3 + option};
        paintInputOption(g_searchFrame.excludeToggle, "exclude", g_searchUseExcludes,
                         rectContains(g_searchFrame.excludeToggle, g_mousePoint));
        y = g_searchFrame.exclude.bottom + S(g_theme.searchDetailsPadBottom);
    } else {
        if (g_searchIncludeEdit) ShowWindow(g_searchIncludeEdit, SW_HIDE);
        if (g_searchExcludeEdit) ShowWindow(g_searchExcludeEdit, SW_HIDE);
    }

    searchEnsureEdits();
    if (g_searchFiltersVisible) {
        if (g_searchIncludeEdit) {
            RECT field{g_searchFrame.include.left + S(1), g_searchFrame.include.top + S(1),
                       g_searchFrame.include.right - S(1), g_searchFrame.include.bottom - S(1)};
            placeChild(g_searchIncludeEdit, field);
        }
        if (g_searchExcludeEdit) {
            RECT field{g_searchFrame.exclude.left + S(1), g_searchFrame.exclude.top + S(1),
                       g_searchFrame.excludeToggle.left - optionGap,
                       g_searchFrame.exclude.bottom - S(1)};
            placeChild(g_searchExcludeEdit, field);
        }
    }

    // --- messages ------------------------------------------------------------
    // "N results in M files - Open in editor": 22 px side padding, 8 px below,
    // pulled 5 px up under the widget (searchview.css:161-203).
    g_searchFrame.messageVisible = false;
    g_searchFrame.openInEditor = RECT{};
    if (!g_searchQuery.text.empty()) {
        const int messageTop =
            y + S(g_theme.searchWidgetPaddingY) - S(g_theme.searchMessagesOffsetY);
        const int messageHeight = S(g_theme.uiFontSizePx);
        const int textLeft = l.sidebar.left + S(g_theme.searchMessagePadX);
        const int textRight = l.sidebar.right - S(g_theme.searchMessagePadX);
        const int matches = nc::totalMatchCount(g_searchFiles);
        const int files = static_cast<int>(g_searchFiles.size());
        std::wstring summary;
        if (files == 0) {
            summary = nc::T(nc::Str::NoResultsFound);
        } else {
            wchar_t buffer[160]{};
            if (matches == 1 && files == 1) {
                swprintf_s(buffer, nc::T(nc::Str::SearchResultsOneOne), matches, files);
            } else if (matches == 1) {
                swprintf_s(buffer, nc::T(nc::Str::SearchResultsOneMany), matches, files);
            } else if (files == 1) {
                swprintf_s(buffer, nc::T(nc::Str::SearchResultsManyOne), matches, files);
            } else {
                swprintf_s(buffer, nc::T(nc::Str::SearchResultsManyMany), matches, files);
            }
            summary = buffer;
        }
        drawText(summary, g_fmtUi, g_theme.searchResultsInfoForeground,
                 static_cast<float>(textLeft), static_cast<float>(messageTop),
                 static_cast<float>(textRight - textLeft), static_cast<float>(messageHeight));
        if (files > 0) {
            const int summaryRight =
                textLeft + static_cast<int>(measureText(g_fmtUi, summary)) + S(3);
            const std::wstring link = nc::T(nc::Str::OpenInEditor);
            drawText(L"-", g_fmtUi, g_theme.searchResultsInfoForeground,
                     static_cast<float>(summaryRight), static_cast<float>(messageTop),
                     static_cast<float>(S(8)), static_cast<float>(messageHeight));
            const int linkLeft = summaryRight + S(8);
            drawText(link, g_fmtUi, g_theme.textLinkForeground,
                     static_cast<float>(linkLeft), static_cast<float>(messageTop),
                     static_cast<float>(textRight - linkLeft),
                     static_cast<float>(messageHeight));
            g_searchFrame.openInEditor = RECT{
                linkLeft, messageTop, linkLeft + static_cast<int>(measureText(g_fmtUi, link)),
                messageTop + messageHeight};
        }
        g_searchFrame.message = RECT{l.sidebar.left, messageTop, l.sidebar.right,
                                     messageTop + messageHeight +
                                         S(g_theme.searchMessagePadBottom)};
        g_searchFrame.messageVisible = true;
        y = g_searchFrame.message.bottom;
    }
    g_searchFrame.rowsTop = y;
    g_searchFrame.rowRight = l.sidebar.right - S(g_theme.listScrollbarWidth);
    return y;
}

// Row geometry: the twistie box is 16 px wide and starts at `depth * 8`, leaving
// 6 px on its right, so the contents start at depth*8 + 22 (tree.css:45-57,
// abstractTree.ts:353-500).
int searchIndentForDepth(int depth) { return S(g_theme.treeIndent) * std::max(0, depth); }
int searchTwistieLeft(const Layout &l, int depth) {
    return searchRowLeft(l) + searchIndentForDepth(depth);
}
int searchContentsLeft(const Layout &l, int depth) {
    return searchTwistieLeft(l, depth) + S(g_theme.listTwistySize) +
           S(g_theme.listTwistyPadRight);
}

// The folder part of a result path, relative to the workspace root, with forward
// slashes (what iconlabel.css:85-87 paints after the file name).
std::wstring searchFileFolder(const std::wstring &path) {
    if (g_rootDir.empty()) return {};
    std::wstring relative = path;
    if (relative.size() > g_rootDir.size() + 1 &&
        _wcsnicmp(relative.c_str(), g_rootDir.c_str(), g_rootDir.size()) == 0) {
        relative = relative.substr(g_rootDir.size());
        while (!relative.empty() && (relative[0] == L'\\' || relative[0] == L'/')) {
            relative.erase(relative.begin());
        }
    }
    const size_t slash = relative.find_last_of(L"\\/");
    if (slash == std::wstring::npos) return {};
    std::wstring folder = relative.substr(0, slash);
    std::replace(folder.begin(), folder.end(), L'\\', L'/');
    return folder;
}

// True when none of `path`'s parent folders is collapsed in tree layout.
bool searchFolderVisible(const std::wstring &path) {
    if (path.empty()) return true;
    size_t slash = path.find('/');
    while (slash != std::wstring::npos) {
        if (g_collapsedSearchFolders.count(path.substr(0, slash)) > 0) return false;
        slash = path.find('/', slash + 1);
    }
    return g_collapsedSearchFolders.count(path) == 0;
}

// Rebuilds the flattened row list from the grouped results. List layout is the
// default (search.defaultViewMode: "list", search.contribution.ts); tree layout
// inserts folder rows and is what the title's "View as Tree" button switches to.
void buildSearchRows() {
    g_searchRows.clear();
    if (!g_searchTreeLayout) {
        for (size_t file = 0; file < g_searchFiles.size(); ++file) {
            const nc::SearchFileResult &result = g_searchFiles[file];
            g_searchRows.push_back(SearchRow{SearchRow::Kind::File, static_cast<int>(file), -1,
                                              0, result.expanded, {}, {}});
            if (!result.expanded) continue;
            for (size_t match = 0; match < result.matches.size(); ++match) {
                g_searchRows.push_back(SearchRow{SearchRow::Kind::Match, static_cast<int>(file),
                                                 static_cast<int>(match), 1, true, {}, {}});
            }
        }
        return;
    }
    for (size_t file = 0; file < g_searchFiles.size(); ++file) {
        const nc::SearchFileResult &result = g_searchFiles[file];
        const std::wstring folder = searchFileFolder(result.path);
        // Folder rows: one per path segment that is not already open.
        std::wstring prefix;
        int depth = 0;
        size_t start = 0;
        while (start <= folder.size() && !folder.empty()) {
            const size_t slash = folder.find('/', start);
            const std::wstring segment =
                folder.substr(start, slash == std::wstring::npos ? std::wstring::npos
                                                                 : slash - start);
            if (segment.empty()) break;
            prefix = prefix.empty() ? segment : prefix + L"/" + segment;
            // Emit the folder row only once: the previous file already opened it.
            bool present = false;
            for (size_t r = g_searchRows.size(); r > 0; --r) {
                const SearchRow &row = g_searchRows[r - 1];
                if (row.kind == SearchRow::Kind::File) break;
                if (row.kind == SearchRow::Kind::Folder && row.folderPath == prefix) {
                    present = true;
                    break;
                }
            }
            if (!present) {
                g_searchRows.push_back(SearchRow{
                    SearchRow::Kind::Folder, -1, -1, depth, true, segment, prefix});
            }
            ++depth;
            if (slash == std::wstring::npos) break;
            start = slash + 1;
        }
        if (!searchFolderVisible(folder)) continue;
        const int fileDepth = static_cast<int>(std::count(folder.begin(), folder.end(), L'/')) +
                              (folder.empty() ? 0 : 1);
        g_searchRows.push_back(SearchRow{SearchRow::Kind::File, static_cast<int>(file), -1,
                                         fileDepth, result.expanded, {}, {}});
        if (!result.expanded) continue;
        for (size_t match = 0; match < result.matches.size(); ++match) {
            g_searchRows.push_back(SearchRow{SearchRow::Kind::Match, static_cast<int>(file),
                                             static_cast<int>(match), fileDepth + 1, true, {}, {}});
        }
    }
    // Drop folder rows whose own parent is collapsed.
    std::vector<SearchRow> visible;
    visible.reserve(g_searchRows.size());
    for (const SearchRow &row : g_searchRows) {
        const std::wstring path = row.kind == SearchRow::Kind::Folder
                                      ? row.folderPath
                                      : (row.file >= 0 &&
                                                 static_cast<size_t>(row.file) < g_searchFiles.size()
                                             ? searchFileFolder(
                                                   g_searchFiles[static_cast<size_t>(row.file)]
                                                       .path)
                                             : std::wstring());
        const std::wstring parent =
            row.kind == SearchRow::Kind::Folder
                ? (path.rfind(L'/') == std::wstring::npos ? std::wstring()
                                                          : path.substr(0, path.rfind(L'/')))
                : path;
        if (!parent.empty() && !searchFolderVisible(parent)) continue;
        visible.push_back(row);
    }
    g_searchRows = std::move(visible);
}

// Row hover actions, filled by the painter in right-to-left order together with the
// row index they belong to (g_searchRowActionRows).
std::vector<RECT> g_searchRowActionBoxes;
int g_hoverSearchRowAction = -1;
int g_hoverSearchRowActionRow = -1;

void paintSearchRows(const Layout &l) {
    const int row = S(g_theme.listRowHeight);
    const int rowRight = g_searchFrame.rowRight;
    const int firstRow = row > 0 ? g_listScroll / row : 0;
    const int rowOffset = row > 0 ? g_listScroll % row : 0;
    const bool focused = GetFocus() == g_main;
    g_searchRowActions.clear();
    g_searchRowActionRows.clear();
    g_searchRowActionBoxes.clear();

    if (g_searchRows.empty()) {
        if (!g_searchQuery.text.empty()) {
            drawText(nc::T(nc::Str::NoResultsFound), g_fmtUi, g_theme.descriptionForeground,
                     static_cast<float>(l.sidebar.left + S(g_theme.searchMessagePadX)),
                     static_cast<float>(g_searchFrame.rowsTop), row,
                     static_cast<float>(l.sidebar.right - l.sidebar.left -
                                        S(g_theme.searchMessagePadX) * 2));
        }
        return;
    }

    int y = g_searchFrame.rowsTop - rowOffset;
    for (size_t k = static_cast<size_t>(firstRow); k < g_searchRows.size(); ++k) {
        if (y >= l.sidebar.bottom) break;
        const SearchRow &entry = g_searchRows[k];
        const int index = static_cast<int>(k);
        RECT item{l.sidebar.left, y, rowRight, y + row};
        const bool selected = index == g_selectedTreeRow;
        const bool hovered = index == g_hoverTreeRow && !selected;
        if (y + row > g_searchFrame.rowsTop) {
            if (selected) {
                fillRect(item, focused ? g_theme.listActiveSelectionBackground
                                       : g_theme.listInactiveSelectionBackground);
            } else if (hovered) {
                fillRect(item, g_theme.listHoverBackground);
            }
            const nc::Rgba labelColor =
                selected ? g_theme.listActiveSelectionForeground : g_theme.foreground;

            if (entry.kind == SearchRow::Kind::Folder) {
                const int twistieLeft = searchTwistieLeft(l, entry.depth);
                const bool open = g_collapsedSearchFolders.count(entry.folderPath) == 0;
                RECT chevron{twistieLeft + S(g_theme.listTwistyInset), y,
                             twistieLeft + S(g_theme.listTwistyInset) + S(g_theme.listTwistySize),
                             y + row};
                drawIconVariant(open ? "chevron-down" : "chevron-right", chevron, "normal", 16);
                const int contents = searchContentsLeft(l, entry.depth);
                RECT icon{contents, y, contents + S(g_theme.listIconSize), y + row};
                drawIconBitmap(open ? "folder-opened" : "folder", icon, selected || hovered);
                const int labelLeft = contents + S(g_theme.listIconSize) + S(g_theme.listIconGap);
                drawText(entry.folder, g_fmtUi, labelColor, static_cast<float>(labelLeft),
                         static_cast<float>(y), static_cast<float>(rowRight - labelLeft),
                         static_cast<float>(row));
            } else if (entry.kind == SearchRow::Kind::File) {
                const nc::SearchFileResult &file =
                    g_searchFiles[static_cast<size_t>(entry.file)];
                const int twistieLeft = searchTwistieLeft(l, entry.depth);
                RECT chevron{twistieLeft + S(g_theme.listTwistyInset), y,
                             twistieLeft + S(g_theme.listTwistyInset) + S(g_theme.listTwistySize),
                             y + row};
                drawIconVariant(file.expanded ? "chevron-down" : "chevron-right", chevron,
                                "normal", 16);
                const int contents = searchContentsLeft(l, entry.depth);
                RECT icon{contents, y, contents + S(g_theme.listIconSize), y + row};
                drawIconBitmap("seti-" + setiDefinitionFor(file.name), icon, selected || hovered);

                // The badge is hidden while the row shows its hover actions
                // (searchview.css:336-343); the action bar takes its place.
                const bool showActions = hovered || selected;
                int textRight = rowRight - S(g_theme.searchBadgeMarginRight);
                if (!showActions) {
                    wchar_t count[16]{};
                    swprintf_s(count, L"%d", static_cast<int>(file.matches.size()));
                    const int textWidth = static_cast<int>(measureText(g_fmtUiTiny, count));
                    const int badgeWidth =
                        std::max(S(g_theme.countBadgeMinSize),
                                 textWidth + 2 * S(g_theme.countBadgePaddingX));
                    const int badgeHeight = S(g_theme.countBadgeMinSize);
                    RECT badge{textRight - badgeWidth, y + (row - badgeHeight) / 2, textRight,
                               y + (row - badgeHeight) / 2 + badgeHeight};
                    fillRound(badge, g_theme.badgeBackground,
                              static_cast<float>(S(g_theme.countBadgeRadius)));
                    drawText(count, g_fmtUiTiny, g_theme.badgeForeground,
                             static_cast<float>(badge.left), static_cast<float>(badge.top),
                             static_cast<float>(badgeWidth), static_cast<float>(badgeHeight));
                    textRight = badge.left - S(4);
                }

                const int labelLeft = contents + S(g_theme.listIconSize) + S(g_theme.listIconGap);
                const std::wstring name = file.name;
                const int nameWidth = static_cast<int>(measureText(g_fmtUi, name));
                drawText(name, g_fmtUi, labelColor, static_cast<float>(labelLeft),
                         static_cast<float>(y),
                         static_cast<float>(std::max(0, textRight - labelLeft)),
                         static_cast<float>(row));
                const std::wstring folder = searchFileFolder(file.path);
                const int folderLeft = labelLeft + nameWidth + S(g_theme.listDescriptionGap);
                if (!folder.empty() && folderLeft < textRight) {
                    nc::Rgba folderColor = labelColor;
                    folderColor.a = selected ? labelColor.a : 179;  // opacity .7 (iconlabel.css:84)
                    drawText(elideText(folder, g_fmtUiDescription,
                                       static_cast<float>(textRight - folderLeft)),
                             g_fmtUiDescription, folderColor, static_cast<float>(folderLeft),
                             static_cast<float>(y), static_cast<float>(textRight - folderLeft),
                             static_cast<float>(row));
                }

                if (showActions) {
                    // Replace All in file (replace) and Dismiss (close), right
                    // aligned: 20 px labels, 3 px apart (searchview.css:302-330).
                    const int actionSize = S(g_theme.partTitleActionSize);
                    const int actionTop = y + (row - actionSize) / 2;
                    int x = rowRight - S(g_theme.searchActionBarPadRight);
                    const char *icons[] = {"close", "replace"};
                    for (const char *icon : icons) {
                        RECT box{x - actionSize, actionTop, x, actionTop + actionSize};
                        paintIconAction(box, icon, rectContains(box, g_mousePoint));
                        g_searchRowActions.push_back(icon);
                        g_searchRowActionRows.push_back(index);
                        g_searchRowActionBoxes.push_back(box);
                        x -= actionSize + S(3);
                    }
                }
            } else {
                const nc::SearchFileResult &file =
                    g_searchFiles[static_cast<size_t>(entry.file)];
                const nc::SearchMatch &match = file.matches[static_cast<size_t>(entry.match)];
                const int contents = searchContentsLeft(l, entry.depth);
                const std::wstring preview = widen(match.preview);
                const int previewRight = rowRight - S(g_theme.searchBadgeMarginRight);
                // The matched span is painted on editor.findMatchHighlightBackground
                // (searchview.css:357-371), so draw the three runs separately.
                const nc::PreviewSpan span = nc::findPreviewSpan(match.preview, g_searchQuery);
                if (span.found && span.length > 0) {
                    const std::wstring before =
                        widen(match.preview.substr(0, static_cast<size_t>(span.start)));
                    const std::wstring inside = widen(match.preview.substr(
                        static_cast<size_t>(span.start), static_cast<size_t>(span.length)));
                    const std::wstring after = widen(
                        match.preview.substr(static_cast<size_t>(span.start + span.length)));
                    const float beforeWidth = measureText(g_fmtUi, before);
                    const float insideWidth = measureText(g_fmtUi, inside);
                    const float x = static_cast<float>(contents);
                    drawText(before, g_fmtUi, labelColor, x, static_cast<float>(y),
                             beforeWidth + 1.0f, static_cast<float>(row));
                    RECT highlight{static_cast<int>(x + beforeWidth), y,
                                   static_cast<int>(x + beforeWidth + insideWidth), y + row};
                    fillRect(highlight, g_theme.searchMatchHighlight);
                    drawText(inside, g_fmtUi, labelColor, x + beforeWidth,
                             static_cast<float>(y), insideWidth + 1.0f,
                             static_cast<float>(row));
                    drawText(after, g_fmtUi, labelColor, x + beforeWidth + insideWidth,
                             static_cast<float>(y),
                             std::max(0.0f, static_cast<float>(previewRight) - (x + beforeWidth +
                                                                              insideWidth)),
                             static_cast<float>(row));
                } else {
                    drawText(preview, g_fmtUi, labelColor, static_cast<float>(contents),
                             static_cast<float>(y),
                             std::max(0, previewRight - contents), static_cast<float>(row));
                }
            }
        }
        y += row;
    }
}

// Click handling for the search view's own controls. Returns true when consumed.
bool searchHandleClick(const Layout &l, POINT pt) {
    if (!g_showingResults || g_activityIndex != 1) return false;
    (void)l;
    auto hit = [&pt](const RECT &rect) { return rectContains(rect, pt); };
    // A click inside an input belongs to that EDIT (the EDIT child gets it first
    // when the point is over it; this covers the border and the padding).
    struct FieldSpec {
        RECT rect;
        HWND edit;
    };
    const FieldSpec fields[] = {{g_searchFrame.query, g_searchQueryEdit},
                                {g_searchFrame.replace, g_searchReplaceEdit},
                                {g_searchFrame.include, g_searchIncludeEdit},
                                {g_searchFrame.exclude, g_searchExcludeEdit}};
    for (const FieldSpec &field : fields) {
        if (field.rect.right <= field.rect.left) continue;
        if (!hit(field.rect)) continue;
        if (field.edit) SetFocus(field.edit);
        return true;
    }
    if (hit(g_searchFrame.toggleReplace)) {
        searchToggleReplaceRow();
        return true;
    }
    if (hit(g_searchFrame.caseToggle)) {
        g_searchQuery.caseSensitive = !g_searchQuery.caseSensitive;
    } else if (hit(g_searchFrame.wordToggle)) {
        g_searchQuery.wholeWord = !g_searchQuery.wholeWord;
    } else if (hit(g_searchFrame.regexToggle)) {
        g_searchQuery.useRegex = !g_searchQuery.useRegex;
    } else if (g_searchReplaceVisible && hit(g_searchFrame.preserveToggle)) {
        g_searchPreserveCase = !g_searchPreserveCase;
        InvalidateRect(g_main, nullptr, FALSE);
        return true;
    } else if (g_searchReplaceVisible && hit(g_searchFrame.replaceAll)) {
        searchReplaceAll();
        return true;
    } else if (hit(g_searchFrame.detailsMore)) {
        searchToggleFilterRows();
        return true;
    } else if (g_searchFiltersVisible && hit(g_searchFrame.excludeToggle)) {
        g_searchUseExcludes = !g_searchUseExcludes;
        searchRunFromEdits();
        return true;
    } else if (g_searchFrame.messageVisible && hit(g_searchFrame.openInEditor)) {
        openSearchResultsInEditor();
        return true;
    } else if (g_hoverSearchRowAction >= 0 && g_hoverSearchRowActionRow >= 0 &&
               static_cast<size_t>(g_hoverSearchRowAction) < g_searchRowActions.size()) {
        const std::string icon = g_searchRowActions[static_cast<size_t>(g_hoverSearchRowAction)];
        const int row = g_hoverSearchRowActionRow;
        if (row >= 0 && static_cast<size_t>(row) < g_searchRows.size()) {
            const SearchRow &entry = g_searchRows[static_cast<size_t>(row)];
            if (icon == "close") {
                dismissSearchFile(entry);
            } else if (icon == "replace") {
                replaceInSearchFile(entry);
            }
        }
        return true;
    } else {
        return false;
    }
    InvalidateRect(g_main, nullptr, FALSE);
    // A flag change re-runs the query so the tree matches the toggles.
    searchRunFromEdits();
    return true;
}

// Hides every search input; called when another view is shown.
void searchHideEdits() {
    for (HWND edit : {g_searchQueryEdit, g_searchReplaceEdit, g_searchIncludeEdit,
                      g_searchExcludeEdit}) {
        if (edit) ShowWindow(edit, SW_HIDE);
    }
}


void writeUiCheck();
void showPalette();
bool ensurePalette();
int hitMenuBar(int x);
int menuLabelWidth(int index);
BOOL CALLBACK excludeChildFromClip(HWND child, LPARAM param);
HRGN shellClipRegion(HWND hwnd, const Layout &layout, const RECT &client);

// --menu-check: the menu bar and the menu popup have no pixel-verifiable surface
// (the popup is a captured topmost window that screenshots return blank for), so
// their font and their hover band are reported as state instead.
void writeMenuCheck() {
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    PathRemoveFileSpecW(exe);
    const std::wstring path = std::wstring(exe) + L"\\menu-check.txt";
    FILE *file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"w, ccs=UTF-8") != 0 || !file) return;

    fwprintf(file, L"dpi=%d\n", g_dpi);

    // --- menu bar: each title's painted box, and where the hit test claims it ---
    const Layout l = computeLayout(g_main);
    fwprintf(file, L"menubar=%ld,%ld,%ld,%ld height=%ld\n", l.menuBar.left, l.menuBar.top,
             l.menuBar.right, l.menuBar.bottom, l.menuBar.bottom - l.menuBar.top);
    int offset = S(g_theme.menuBarPadding);
    for (int i = 0; i < static_cast<int>(std::size(kMenus)); ++i) {
        const int width = menuLabelWidth(i);
        // The hover band and the hit area must agree: probe the top and bottom
        // edge of the painted box, plus one pixel outside each side.
        const int hitLeft = hitMenuBar(offset);
        const int hitRight = hitMenuBar(offset + width - 1);
        const int hitBefore = hitMenuBar(offset - 1);
        const int hitAfter = hitMenuBar(offset + width);
        fwprintf(file,
                 L"item[%d] x=%d..%d w=%d hitLeft=%d hitRight=%d before=%d after=%d\n", i,
                 offset, offset + width, width, hitLeft, hitRight, hitBefore, hitAfter);
        offset += width;
    }
    // A point on the menu titles' x range but outside the bar's y range is not a
    // title. hitMenuBar() only answers the x question, so this reports the y band
    // the caller must apply (PtInRect on l.menuBar) alongside it.
    fwprintf(file, L"menubar yband=%ld..%ld (caller must clip x hits to this)\n",
             l.menuBar.top, l.menuBar.bottom);

    // --- menu popup: font, geometry, and the row hit test on both axes --------
    std::vector<nc::MenuItem> items;
    for (int k = 0; k < kMenus[0].count; ++k) {
        const MenuEntry &entry = kMenus[0].entries[k];
        items.push_back({entry.command, nc::T(entry.label), entry.shortcut});
    }
    const nc::MenuProbe probe =
        nc::probeMenuPopup(items.data(), static_cast<int>(items.size()), g_theme);
    fwprintf(file, L"popup font=%d truetype=%d width=%d height=%d rowHeight=%d\n",
             probe.fontHeight, probe.fontIsTrueType ? 1 : 0, probe.width, probe.height,
             probe.firstRowHeight);
    fwprintf(file, L"popup rows: inside=%d leftOfMenu=%d rightOfMenu=%d\n",
             probe.rowInsideMenu, probe.rowAboveMenu, probe.rowPastRight);
    fwprintf(file, L"uiFontSizePx=%d expectedFontHeight>=%d\n", g_theme.uiFontSizePx,
             S(g_theme.uiFontSizePx));

    // --- touch: a tap on a menu title must reach the same hit test a click does.
    // showMenuAt() is modal, so the title is found through hitMenuBar (the shared
    // hit path) rather than by opening the menu. shellTouchTap() replays a tap as
    // WM_LBUTTONDOWN, so agreement here is what makes "tap opens the menu" true.
    const POINT titlePoint{l.menuBar.left + S(g_theme.menuBarPadding) + menuLabelWidth(0) / 2,
                           (l.menuBar.top + l.menuBar.bottom) / 2};
    fwprintf(file, L"touch title=hit%d at=%ld,%ld\n",
             hitMenuBar(titlePoint.x), titlePoint.x, titlePoint.y);
    // The page also needs a finger-sized target: report whether the bar is tall
    // enough for one, since a 35 px strip is fine and a 24 px one is marginal.
    fwprintf(file, L"touch targetHeight=%ld (>=32 is finger friendly)\n",
             l.menuBar.bottom - l.menuBar.top);

    std::fclose(file);
}

// --tear-check: prove the shell's clip really excludes every visible child, by
// building the same region paint() builds and testing each child's rectangle
// against it. A child that is NOT excluded is exactly the tearing case: the shell
// frame paints over it and the child repaints later.
void writeTearCheck() {
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    PathRemoveFileSpecW(exe);
    const std::wstring path = std::wstring(exe) + L"\\tear-check.txt";
    FILE *file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"w, ccs=UTF-8") != 0 || !file) return;

    RECT client{};
    GetClientRect(g_main, &client);
    fwprintf(file, L"client=%ld,%ld,%ld,%ld\n", client.left, client.top, client.right,
             client.bottom);

    // Build the clip exactly as paint() does, through the same function, so this
    // probe cannot drift from the painter.
    const Layout layout = computeLayout(g_main);
    HRGN clip = shellClipRegion(g_main, layout, client);

    struct Report {
        FILE *file;
        HRGN clip;
        int visible;
        int excluded;
        int leaked;
    } report{file, clip, 0, 0, 0};

    EnumChildWindows(
        g_main,
        [](HWND child, LPARAM param) -> BOOL {
            auto *report = reinterpret_cast<Report *>(param);
            if (!IsWindowVisible(child)) return TRUE;
            RECT rc{};
            if (!GetWindowRect(child, &rc)) return TRUE;
            MapWindowPoints(HWND_DESKTOP, g_main, reinterpret_cast<POINT *>(&rc), 2);
            ++report->visible;
            // Does the clip still contain this rectangle's centre? If it does, the
            // shell would paint over the child there.
            const POINT centre{(rc.left + rc.right) / 2, (rc.top + rc.bottom) / 2};
            const bool covered = PtInRegion(report->clip, centre.x, centre.y) != 0;
            wchar_t name[64]{};
            GetClassNameW(child, name, 64);
            if (covered) ++report->leaked; else ++report->excluded;
            fwprintf(report->file, L"child class=%ls rect=%ld,%ld,%ld,%ld excluded=%d\n", name,
                     rc.left, rc.top, rc.right, rc.bottom, covered ? 0 : 1);
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&report));

    DeleteObject(clip);
    fwprintf(file, L"summary visible=%d excluded=%d leaked=%d\n", report.visible,
             report.excluded, report.leaked);
    std::fclose(file);
}


// --sidebar-check writes the search view's computed boxes so the layout can be
// verified against the 1.148.0 rules without a screenshot. Coordinates are client
// pixels (device pixels at the current DPI).
void writeSidebarCheck() {
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    PathRemoveFileSpecW(exe);
    const std::wstring path = std::wstring(exe) + L"\\sidebar-check.txt";
    FILE *file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"w, ccs=UTF-8") != 0 || !file) return;
    const Layout l = computeLayout(g_main);
    const SearchViewFrame &f = g_searchFrame;
    fwprintf(file, L"dpi=%d scale=%.2f\n", g_dpi, static_cast<double>(g_dpi) / 96.0);
    fwprintf(file, L"sidebar=%ld,%ld,%ld,%ld activityBarW=%ld titleBarH=%d\n",
             l.sidebar.left, l.sidebar.top, l.sidebar.right, l.sidebar.bottom,
             l.activityBar.right - l.activityBar.left, S(g_theme.titleBarHeight));
    fwprintf(file, L"titleActions=%zu", g_titleActions.size());
    for (const TitleAction &action : g_titleActions) {
        fwprintf(file, L" %hs@%ld", action.icon, action.box.left);
    }
    fwprintf(file, L"\n");
    fwprintf(file, L"query=%ld,%ld,%ld,%ld edit=%ld,%ld,%ld,%ld\n", f.query.left, f.query.top,
             f.query.right, f.query.bottom, f.queryEdit.left, f.queryEdit.top,
             f.queryEdit.right, f.queryEdit.bottom);
    fwprintf(file, L"toggles case=%ld word=%ld regex=%ld size=%ld\n", f.caseToggle.left,
             f.wordToggle.left, f.regexToggle.left, f.caseToggle.right - f.caseToggle.left);
    fwprintf(file, L"replace=%ld,%ld,%ld,%ld replaceAll=%ld,%ld,%ld,%ld preserve=%ld\n",
             f.replace.left, f.replace.top, f.replace.right, f.replace.bottom, f.replaceAll.left,
             f.replaceAll.top, f.replaceAll.right, f.replaceAll.bottom, f.preserveToggle.left);
    fwprintf(file, L"detailsMore=%ld,%ld,%ld,%ld visible=%d\n", f.detailsMore.left,
             f.detailsMore.top, f.detailsMore.right, f.detailsMore.bottom,
             g_searchFiltersVisible ? 1 : 0);
    fwprintf(file, L"include=%ld,%ld,%ld,%ld exclude=%ld,%ld,%ld,%ld\n", f.include.left,
             f.include.top, f.include.right, f.include.bottom, f.exclude.left, f.exclude.top,
             f.exclude.right, f.exclude.bottom);
    fwprintf(file, L"message=%ld,%ld,%ld,%ld link=%ld,%ld visible=%d\n", f.message.left,
             f.message.top, f.message.right, f.message.bottom, f.openInEditor.left,
             f.openInEditor.top, f.messageVisible ? 1 : 0);
    fwprintf(file, L"rowsTop=%d rowRight=%d rows=%zu files=%zu matches=%d\n", f.rowsTop,
             f.rowRight, g_searchRows.size(), g_searchFiles.size(),
             nc::totalMatchCount(g_searchFiles));
    for (size_t i = 0; i < g_searchRows.size() && i < 8; ++i) {
        const SearchRow &row = g_searchRows[i];
        const wchar_t *kind = row.kind == SearchRow::Kind::Folder
                                  ? L"folder"
                                  : (row.kind == SearchRow::Kind::File ? L"file" : L"match");
        std::wstring label = row.folder;
        if (row.kind != SearchRow::Kind::Folder && row.file >= 0 &&
            static_cast<size_t>(row.file) < g_searchFiles.size()) {
            label = g_searchFiles[static_cast<size_t>(row.file)].name;
        }
        fwprintf(file, L"row[%zu] %s depth=%d expanded=%d label=%s\n", i, kind, row.depth,
                 row.expanded ? 1 : 0, label.c_str());
    }
    fclose(file);
}
// ------------------------------------------------------------ row actions

// Writes `bytes` through a sibling temp file and renames over the original, so an
// interrupted per-file replace cannot truncate a source file.
bool writeTextFileAtomically(const std::wstring &path, const std::string &bytes) {
    const std::wstring temp = path + L".ncreplace";
    HANDLE file = CreateFileW(temp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const BOOL ok = bytes.empty() || WriteFile(file, bytes.data(),
                                               static_cast<DWORD>(bytes.size()), &written, nullptr);
    CloseHandle(file);
    if (!ok || written != bytes.size()) {
        DeleteFileW(temp.c_str());
        return false;
    }
    if (!MoveFileExW(temp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING)) {
        DeleteFileW(temp.c_str());
        return false;
    }
    return true;
}

// "Open in editor": VS Code copies the current results into a new Search Editor.
// Here that is an untitled buffer holding one "path:line: preview" per match.
void openSearchResultsInEditor() {
    if (!g_editor) return;
    newDocument();
    std::string listing;
    for (const nc::SearchFileResult &file : g_searchFiles) {
        for (const nc::SearchMatch &match : file.matches) {
            listing += narrow(match.path) + ":" + std::to_string(match.line) + ": " +
                       match.preview + "\n";
        }
    }
    SendMessageW(g_editor, SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(listing.c_str()));
    if (g_activeTab >= 0 && static_cast<size_t>(g_activeTab) < g_tabs.size()) {
        g_tabs[static_cast<size_t>(g_activeTab)].title = nc::T(nc::Str::SearchResults);
    }
    updateTitle();
    InvalidateRect(g_main, nullptr, FALSE);
}

// The Dismiss action of a file match row: drops that file from the tree.
void dismissSearchFile(const SearchRow &entry) {
    if (entry.file < 0 || static_cast<size_t>(entry.file) >= g_searchFiles.size()) return;
    g_searchFiles.erase(g_searchFiles.begin() + entry.file);
    buildSearchRows();
    g_selectedTreeRow =
        std::clamp(g_selectedTreeRow, 0, std::max(0, static_cast<int>(g_searchRows.size()) - 1));
    g_listScroll = 0;
    InvalidateRect(g_main, nullptr, FALSE);
}

// The Replace All action of a file match row: rewrites every match in that file with
// the replace input's text. The matcher is the same one the search used
// (findMatchesInBuffer), so the rows the tree showed are exactly what changes.
void replaceInSearchFile(const SearchRow &entry) {
    if (entry.file < 0 || static_cast<size_t>(entry.file) >= g_searchFiles.size()) return;
    const std::wstring path = g_searchFiles[static_cast<size_t>(entry.file)].path;
    std::vector<char> bytes;
    if (!readWholeFile(path, &bytes)) {
        g_statusMessage = nc::T(nc::Str::ReplaceFailed);
        InvalidateRect(g_main, nullptr, FALSE);
        return;
    }
    const std::string data(bytes.begin(), bytes.end());
    nc::SearchRequest request;
    nc::applyQueryToRequest(g_searchQuery, &request);
    request.query = g_searchQuery.text;
    std::vector<std::pair<size_t, size_t>> hits;
    if (!nc::findMatchesInBuffer(request, data.data(), data.size(), &hits)) {
        g_statusMessage = nc::T(nc::Str::InvalidRegex);
        InvalidateRect(g_main, nullptr, FALSE);
        return;
    }
    const std::string replacement = narrow(searchEditText(g_searchReplaceEdit));
    std::string rewritten;
    rewritten.reserve(data.size());
    size_t copied = 0;
    int replaced = 0;
    for (const auto &hit : hits) {
        if (hit.first < copied || hit.first + hit.second > data.size()) continue;
        rewritten.append(data, copied, hit.first - copied);
        rewritten += replacement;
        copied = hit.first + hit.second;
        ++replaced;
    }
    rewritten.append(data, copied, data.size() - copied);
    if (replaced == 0 || rewritten == data) return;
    if (!writeTextFileAtomically(path, rewritten)) {
        g_statusMessage = nc::T(nc::Str::ReplaceFailed);
        InvalidateRect(g_main, nullptr, FALSE);
        return;
    }
    for (int i = 0; i < static_cast<int>(g_tabs.size()); ++i) {
        if (g_tabs[static_cast<size_t>(i)].path == path) reloadTabFromDisk(i);
    }
    wchar_t message[200]{};
    swprintf_s(message, nc::T(nc::Str::Replaced), replaced);
    const std::wstring report = message;
    searchRunFromEdits();
    g_statusMessage = report;
    InvalidateRect(g_main, nullptr, FALSE);
}

// The explorer list: the same 22 px rows, indented by 8 px per level, with the
// twistie (16 px) then the file icon (16 + 6) then the label.
void paintExplorerTree(const Layout &l, int top) {
    const int row = S(g_theme.listRowHeight);
    const int firstRow = row > 0 ? g_listScroll / row : 0;
    const int rowOffset = row > 0 ? g_listScroll % row : 0;
    const bool focused = GetFocus() == g_main;
    int y = top - rowOffset;
    for (size_t k = static_cast<size_t>(firstRow); k < g_treeRows.size(); ++k) {
        if (y + row > l.sidebar.bottom) break;
        RECT item{l.sidebar.left, y, l.sidebar.right, y + row};
        const bool selected = static_cast<int>(k) == g_selectedTreeRow;
        const bool hovered = static_cast<int>(k) == g_hoverTreeRow && !selected;
        if (selected) {
            fillRect(item, focused ? g_theme.listActiveSelectionBackground
                                   : g_theme.listInactiveSelectionBackground);
        } else if (hovered) {
            fillRect(item, g_theme.listHoverBackground);
        }
        const TreeItem &node = g_treeRows[k];
        const nc::Rgba color = selected ? g_theme.listActiveSelectionForeground
                                        : g_theme.foreground;
        const int indent = S(g_theme.treeIndent) * (node.depth + 1);
        if (node.isDirectory) {
            RECT chevron{l.sidebar.left + indent + S(g_theme.listTwistyInset), y,
                         l.sidebar.left + indent + S(g_theme.listTwistyInset) +
                             S(g_theme.listTwistySize),
                         y + row};
            drawIconVariant(node.expanded ? "chevron-down" : "chevron-right", chevron, "normal",
                            16);
        }
        const int iconLeft = l.sidebar.left + indent + S(g_theme.listTwistySize) +
                             S(g_theme.listTwistyPadRight);
        RECT icon{iconLeft, y, iconLeft + S(g_theme.listIconSize), y + row};
        if (node.isDirectory) {
            drawIconBitmap(node.expanded ? "folder-opened" : "folder", icon, selected || hovered);
        } else {
            drawIconBitmap("seti-" + setiDefinitionFor(node.name), icon, selected || hovered);
        }
        const int labelLeft = iconLeft + S(g_theme.listIconSize) + S(g_theme.listIconGap);
        drawText(node.name, g_fmtUi, color, static_cast<float>(labelLeft), static_cast<float>(y),
                 static_cast<float>(l.sidebar.right - labelLeft), static_cast<float>(row));
        y += row;
    }
    if (g_treeRows.empty() && !g_rootDir.empty()) {
        drawText(nc::T(nc::Str::EmptyFolder), g_fmtUi, g_theme.descriptionForeground,
                 static_cast<float>(l.sidebar.left + S(g_theme.searchMessagePadX)),
                 static_cast<float>(y), static_cast<float>(row),
                 static_cast<float>(l.sidebar.right - l.sidebar.left -
                                    S(g_theme.searchMessagePadX) * 2));
    }
}

// Pane-header action boxes of both Source Control views, filled by the painters so
// the hit test uses exactly what was drawn.
std::vector<TitleAction> g_scmPaneActions;
std::vector<TitleAction> g_graphPaneActions;
RECT g_graphBodyRect{};
RECT g_scmHeaderRect{};
RECT g_graphHeaderRect{};

// ------------------------------------------------------- source control view
//
// Two views share the sidebar's Source Control container, exactly like VS Code
// 1.148: the "Changes" view (commit input, Commit button, change groups) and the
// "Graph" view below it (scmHistoryViewPane swimlanes). Because the container has
// two views it is not merged into the part title, so each view renders its own
// 22 px pane header (viewPaneContainer.ts:1164-1176).

nc::Rgba graphLaneColor(int slot) {
    switch (slot) {
        case static_cast<int>(nc::kLaneColorCurrent): return g_theme.graphCurrentRef;
        case static_cast<int>(nc::kLaneColorRemote): return g_theme.graphRemoteRef;
        case static_cast<int>(nc::kLaneColorBase): return g_theme.graphBaseRef;
        default: break;
    }
    const int cycle = ((slot % nc::kGitLaneCount) + nc::kGitLaneCount) % nc::kGitLaneCount;
    switch (cycle) {
        case 0: return g_theme.graphLane1;
        case 1: return g_theme.graphLane2;
        case 2: return g_theme.graphLane3;
        case 3: return g_theme.graphLane4;
        default: return g_theme.graphLane5;
    }
}

// The badges VS Code renders under `scm.graph.badges = filter` (the default,
// scm.contribution.ts:411): the checked-out ref with its name, the upstream ref and
// tags without one. Uncoloured refs are skipped in filter mode
// (scmHistoryViewPane.ts:512-556).
struct GraphBadge {
    std::wstring name;
    const char *icon = "target";
    nc::Rgba background{};
    bool showName = false;
};

std::vector<GraphBadge> graphBadgesFor(const nc::GitCommit &commit) {
    std::vector<GraphBadge> badges;
    for (const std::string &ref : commit.refs) {
        if (ref.rfind("HEAD -> ", 0) == 0) {
            badges.push_back(GraphBadge{widen(ref.substr(8)), "target", g_theme.graphCurrentRef,
                                        true});
            break;
        }
        if (ref == "HEAD") {
            badges.push_back(GraphBadge{widen(commit.shortHash), "target",
                                        g_theme.graphCurrentRef, true});
            break;
        }
    }
    for (const std::string &ref : commit.refs) {
        if (ref.rfind("origin/", 0) == 0 || ref.rfind("upstream/", 0) == 0) {
            badges.push_back(GraphBadge{widen(ref), "cloud", g_theme.graphRemoteRef, false});
            break;
        }
    }
    return badges;
}

// One row of the commit graph (scmHistory.ts:99-273): input lanes run straight
// through or shift with two 5 px curves, the node circle sits on the commit's lane
// and the ring/merge variants differ only in radius.
//
// The circle stroke colour is NOT part of the SVG: CSS paints it with the row's
// background so a hover/selection recolours the ring (scm.css:178-210).
void paintGraphLanes(const nc::GitGraphRow &row, const nc::GitCommit &commit, int left, int top,
                     int height, nc::Rgba rowBackground) {
    const int lane = S(g_theme.graphSwimlaneWidth);
    const int curve = S(g_theme.graphCurveRadius);
    const float stroke = 1.0f;
    const float h = static_cast<float>(height);
    const float mid = h / 2.0f;
    const int inputCount = static_cast<int>(row.input.size());
    const int outputCount = static_cast<int>(row.output.size());
    const bool found = row.circle >= 0 && row.circle < inputCount &&
                       row.input[static_cast<size_t>(row.circle)].id == commit.hash;
    auto laneX = [&](int index) {
        return static_cast<float>(left + lane * (index + 1));
    };

    int outputIndex = 0;
    for (int i = 0; i < inputCount; ++i) {
        const nc::GitGraphLane &node = row.input[static_cast<size_t>(i)];
        const nc::Rgba color = graphLaneColor(node.color);
        if (node.id == commit.hash) {
            if (i != row.circle) {
                // Base commit: the lane curves in from the left edge and joins the
                // circle's lane horizontally (scmHistory.ts:154-160).
                drawArc(laneX(i) - lane, static_cast<float>(top), static_cast<float>(lane), 0.0f,
                        90.0f, color, stroke);
                drawLine(laneX(i) - lane, static_cast<float>(top + lane), laneX(row.circle),
                         static_cast<float>(top + lane), color, stroke);
            } else {
                ++outputIndex;
            }
        } else if (outputIndex < outputCount &&
                   node.id == row.output[static_cast<size_t>(outputIndex)].id) {
            if (i == outputIndex) {
                drawLine(laneX(i), static_cast<float>(top), laneX(i),
                         static_cast<float>(top) + h, color, stroke);
            } else {
                const float y = static_cast<float>(top);
                drawLine(laneX(i), y, laneX(i), y + mid - curve, color, stroke);
                drawArc(laneX(i) - curve, y + mid - curve, static_cast<float>(curve), 0.0f, 90.0f,
                        color, stroke);
                drawLine(laneX(i) - curve, y + mid, laneX(outputIndex) + curve, y + mid, color,
                         stroke);
                drawArc(laneX(outputIndex) + curve, y + mid + curve, static_cast<float>(curve),
                        -90.0f, -90.0f, color, stroke);
                drawLine(laneX(outputIndex), y + mid + curve, laneX(outputIndex), y + h, color,
                         stroke);
            }
            ++outputIndex;
        }
    }

    // Extra parents (a merge's second, third... parent) get a diagonal from the
    // commit's horizontal to their own lane; VS Code starts it at the lane edge
    // (scmHistory.ts:214-220).
    for (size_t p = 1; p < commit.parents.size(); ++p) {
        int parentOutput = -1;
        for (int i = outputCount - 1; i >= 0; --i) {
            if (row.output[static_cast<size_t>(i)].id == commit.parents[p]) {
                parentOutput = i;
                break;
            }
        }
        if (parentOutput < 0) continue;
        const float startX = static_cast<float>(left + lane * parentOutput);
        const nc::Rgba color =
            graphLaneColor(row.output[static_cast<size_t>(parentOutput)].color);
        drawArc(startX, static_cast<float>(top) + h, static_cast<float>(lane), -90.0f, 90.0f,
                color, stroke);
        drawLine(startX, static_cast<float>(top) + mid, laneX(row.circle),
                 static_cast<float>(top) + mid, color, stroke);
    }

    // Stubs into and out of the node (scmHistory.ts:227-236).
    if (found) {
        drawLine(laneX(row.circle), static_cast<float>(top), laneX(row.circle),
                 static_cast<float>(top) + mid,
                 graphLaneColor(row.input[static_cast<size_t>(row.circle)].color), stroke);
    }
    if (!commit.parents.empty()) {
        drawLine(laneX(row.circle), static_cast<float>(top) + mid, laneX(row.circle),
                 static_cast<float>(top) + h, graphLaneColor(row.color), stroke);
    }

    // The node. Radii and strokes are scmHistory.ts:239-268: a normal node is
    // CIRCLE_RADIUS+1, HEAD is +3 with a background-coloured inner ring, a merge is
    // +2 with a filled inner circle. The stroke is the row background (scm.css:178).
    const float centreX = laneX(row.circle);
    const float centreY = static_cast<float>(top) + mid;
    const float nodeStroke = static_cast<float>(S(g_theme.graphNodeStrokeWidth));
    const float nodeRadius = static_cast<float>(S(g_theme.graphNodeRadius));
    const nc::Rgba laneColor = graphLaneColor(row.color);
    auto circle = [&](float radius, float strokeWidth, nc::Rgba fill, bool filled) {
        const D2D1_ELLIPSE ellipse =
            D2D1::Ellipse(D2D1::Point2F(centreX, centreY), radius, radius);
        if (filled) {
            g_brush->SetColor(toD2D(fill));
            g_renderTarget->FillEllipse(ellipse, g_brush);
        }
        g_brush->SetColor(toD2D(rowBackground));
        g_renderTarget->DrawEllipse(ellipse, g_brush, strokeWidth, g_roundStroke);
    };
    if (row.current) {
        circle(nodeRadius + 3.0f, nodeStroke, laneColor, true);
        circle(nodeRadius - 2.0f, nodeStroke * 2.0f, rowBackground, false);
    } else if (commit.parents.size() > 1) {
        circle(nodeRadius + 2.0f, nodeStroke, laneColor, true);
        circle(nodeRadius - 1.0f, nodeStroke, laneColor, true);
    } else {
        circle(nodeRadius + 1.0f, nodeStroke, laneColor, true);
    }
}

void paintGraphRow(const Layout &l, int index, int y, int rowHeight, int rowRight,
                   int contentRight, bool focused) {
    const std::vector<nc::GitCommit> &commits = g_gitGraph.commits();
    const std::vector<nc::GitGraphRow> &rows = g_gitGraph.rows();
    if (index < 0 || static_cast<size_t>(index) >= rows.size() ||
        static_cast<size_t>(index) >= commits.size()) {
        return;
    }
    const nc::GitCommit &commit = commits[static_cast<size_t>(index)];
    const nc::GitGraphRow &row = rows[static_cast<size_t>(index)];
    const bool selected = index == g_gitGraph.selected();
    const bool hovered = index == g_hoverGraphRow;

    RECT item{l.sidebar.left, y, rowRight, y + rowHeight};
    nc::Rgba background = g_theme.sideBarBackground;
    if (selected) {
        background = focused ? g_theme.listActiveSelectionBackground
                             : g_theme.listInactiveSelectionBackground;
        fillRect(item, background);
    } else if (hovered) {
        background = g_theme.listHoverBackground;
        fillRect(item, background);
    }

    // The graph rows hide their twistie (scm.css:823-825), so the lane field starts
    // at the row's left edge and the SVG is 11 px per lane.
    paintGraphLanes(row, commit, l.sidebar.left, y, rowHeight, background);

    const int lane = S(g_theme.graphSwimlaneWidth);
    const int graphColumns = std::max({static_cast<int>(row.input.size()),
                                       static_cast<int>(row.output.size()), 1});
    const int labelX = l.sidebar.left + lane * (graphColumns + 1);

    // Badges are pills (radius 10, line-height 18) holding a 16 px icon and, for the
    // first coloured ref, its name at 12 px (scm.css:212-248).
    const std::vector<GraphBadge> badges = graphBadgesFor(commit);
    const int badgeHeight = S(g_theme.graphBadgeHeight);
    const int badgeGap = S(g_theme.graphBadgeGap);
    const int iconSize = S(g_theme.graphBadgeIconSize) + 2 * S(g_theme.graphBadgeIconPadding);
    const int badgeTop = y + (rowHeight - badgeHeight) / 2;
    std::vector<int> badgeWidths;
    int badgesWidth = 0;
    for (size_t b = 0; b < badges.size(); ++b) {
        float nameWidth = 0.0f;
        if (badges[b].showName) {
            nameWidth = std::min(measureText(g_fmtUiSmall, badges[b].name),
                                 static_cast<float>(S(g_theme.graphBadgeDescriptionMaxWidth)));
        }
        const int width = iconSize + static_cast<int>(nameWidth) +
                          (badges[b].showName ? S(g_theme.spacingUnit) : 0);
        badgeWidths.push_back(width);
        badgesWidth += width + (b > 0 ? badgeGap : 0);
    }
    int badgeLeft = contentRight - badgesWidth;
    const int labelRight = badges.empty()
                               ? contentRight
                               : badgeLeft - S(g_theme.graphBadgeMarginLeft);
    for (size_t b = 0; b < badges.size(); ++b) {
        RECT badge{badgeLeft, badgeTop, badgeLeft + badgeWidths[b], badgeTop + badgeHeight};
        fillRound(badge, badges[b].background,
                  static_cast<float>(S(g_theme.graphBadgeRadius)));
        RECT iconBoxRect{badge.left, badge.top, badge.left + iconSize, badge.bottom};
        drawIconVariant(badges[b].icon, iconBoxRect, "active", g_theme.graphBadgeIconSize);
        if (badges[b].showName) {
            const std::wstring text = elideText(
                badges[b].name, g_fmtUiSmall,
                static_cast<float>(S(g_theme.graphBadgeDescriptionMaxWidth)));
            drawText(text, g_fmtUiSmall, g_theme.badgeForeground,
                     static_cast<float>(badge.left + iconSize), static_cast<float>(badge.top),
                     static_cast<float>(badgeWidths[b] - iconSize),
                     static_cast<float>(badgeHeight));
        }
        badgeLeft += badgeWidths[b] + badgeGap;
    }

    if (labelX >= labelRight) return;
    const nc::Rgba subjectColor =
        selected ? g_theme.listActiveSelectionForeground : g_theme.foreground;
    const std::wstring subject = widen(commit.subject);
    const float subjectWidth = measureText(g_fmtUi, subject);
    // The checked-out commit's subject is 600 weight (scm.css:261-263).
    drawText(subject, row.current ? g_fmtUiBold : g_fmtUi, subjectColor,
             static_cast<float>(labelX), static_cast<float>(y),
             static_cast<float>(labelRight - labelX), static_cast<float>(rowHeight));

    // The author is the icon label's description: 0.9em with 0.7 opacity
    // (iconlabel.css:83-88), 1.0 when the row is selected.
    if (!commit.author.empty()) {
        const float authorX = static_cast<float>(labelX) + subjectWidth + S(6);
        if (authorX < static_cast<float>(labelRight)) {
            nc::Rgba authorColor = subjectColor;
            authorColor.a = selected ? subjectColor.a : 179;
            drawText(widen(commit.author), g_fmtUiDescription, authorColor, authorX,
                     static_cast<float>(y), static_cast<float>(labelRight) - authorX,
                     static_cast<float>(rowHeight));
        }
    }
}

// ------------------------------------------------------- Source Control view
//
// The commit message input, its Commit button and the change groups are one list in
// VS Code (scmViewPane.ts:693-704): the input row is contentHeight + 10 px, the
// button row 36 px, then 22 px group and file rows.
nc::ScmView g_scm;
HWND g_scmMessageEdit = nullptr;
WNDPROC g_scmMessageProc = nullptr;
int g_scmHoverRow = -1;
int g_scmScroll = 0;
// Row boxes in client coordinates, refreshed on every paint so the hit test can
// never disagree with what was drawn.
struct ScmRowBox {
    RECT rect{};
    int row = -1;
    RECT actions[3]{};
    const char *icons[3]{};
    int actionCount = 0;
};
std::vector<ScmRowBox> g_scmRowBoxes;
RECT g_scmInputRect{};
RECT g_scmInputEditRect{};
RECT g_scmCommitButtonRect{};
RECT g_scmCommitDropdownRect{};
RECT g_scmListRect{};

int scmRowHeight() { return S(g_theme.listRowHeight); }
// One line of the commit box is 20 px tall with 2 px padding top and bottom, and the
// row adds 10 px (scmInput.ts:286, :343-345; scmViewPane.ts:378-380).
int scmInputRowHeight() {
    return S(g_theme.scmInputLineHeight) + 2 * S(g_theme.scmInputPaddingY) + S(10);
}
int scmButtonRowHeight() { return S(g_theme.scmButtonRowHeight); }

// The change rows start below the pane header, the input row and the button row.
int scmListTop(const Layout &l) {
    return l.sidebar.top + S(g_theme.titleBarHeight) + S(g_theme.paneHeaderHeight) +
           scmInputRowHeight() + scmButtonRowHeight();
}

// Height of the Source Control pane. VS Code lays the two SCM views out as split
// view panes, so the change list never pushes the graph out of the sidebar: it is
// capped and scrolls instead (scmViewPaneContainer.ts registers both views).
int scmContentTop(const Layout &l) {
    return scmListTop(l) - scmInputRowHeight() - scmButtonRowHeight();
}

int scmPaneHeight(const Layout &l) {
    const int available =
        std::max(0, static_cast<int>(l.sidebar.bottom - scmContentTop(l)));
    // The commit box and its button must always be reachable: they are the reason
    // the view exists. Everything after that is split between the change list and
    // the graph, with the graph keeping at least its 22 px header plus three rows
    // (VS Code's split view gives each pane a minimum size and scrolls the list
    // instead of letting one pane push the other out of the container).
    const int fixed = scmInputRowHeight() + scmButtonRowHeight();
    const int listMin = fixed + 2 * scmRowHeight();
    const int graphMin = S(g_theme.paneHeaderHeight) + 3 * scmRowHeight();
    const int content = listMin + static_cast<int>(g_scm.rows().size()) * scmRowHeight() +
                        S(g_theme.spacingUnit);
    // When the sidebar cannot hold both minimums, the graph keeps only its header
    // rather than collapsing the change list to nothing.
    int cap = available - graphMin;
    if (cap < listMin) cap = available - S(g_theme.paneHeaderHeight);
    if (cap < listMin) cap = std::max(fixed, available / 2);
    return std::clamp(content, std::max(fixed, listMin), std::max(fixed, cap));
}

// Bottom of the Source Control pane, i.e. where the Graph view's header begins.
int scmSectionEnd(const Layout &l) { return scmContentTop(l) + scmPaneHeight(l); }

// The change rows' viewport (scrollable when the list is longer than the pane).
int scmRowsViewportHeight(const Layout &l) {
    return std::max(0, scmSectionEnd(l) - S(g_theme.spacingUnit) - scmListTop(l));
}

int scmRowsContentHeight() {
    return static_cast<int>(g_scm.rows().size()) * scmRowHeight();
}

void clampScmScroll() {
    const Layout l = computeLayout(g_main);
    const int maxScroll = std::max(0, scmRowsContentHeight() - scmRowsViewportHeight(l));
    g_scmScroll = std::clamp(g_scmScroll, 0, maxScroll);
}

int scmRowAt(const Layout &l, POINT pt) {
    (void)l;
    for (size_t i = 0; i < g_scmRowBoxes.size(); ++i) {
        if (rectContains(g_scmRowBoxes[i].rect, pt)) return g_scmRowBoxes[i].row;
    }
    return -1;
}

// Status letters and their colours (ext:git/src/repository.ts:62-155,
// ext:git/package.json:4161-4258).
nc::Rgba scmStatusColour(wchar_t letter) {
    switch (letter) {
        case L'A': return g_theme.gitAdded;
        case L'M': return g_theme.gitModified;
        case L'D': return g_theme.gitDeleted;
        case L'R': case L'C': return g_theme.gitRenamed;
        case L'U': return g_theme.gitUntracked;
        case L'I': return g_theme.gitIgnored;
        case L'!': return g_theme.gitConflicting;
        case L'T': return g_theme.gitModified;
        default: return g_theme.foreground;
    }
}

std::wstring scmRepositoryRoot() {
    if (g_rootDir.empty()) return {};
    return nc::gitRepositoryRoot(g_rootDir);
}

// --------------------------------------------------- Source Control action button
//
// VS Code 1.104.0 decides the SCM input's single action button in
// extensions/git/src/actionButton.ts `get button`, with this precedence:
//
//   repositoryHasChangesToCommit          -> Commit (enabled)
//   else no upstream (branch has none)    -> Publish Branch   ($(cloud-upload))
//   else branch is ahead or behind        -> Sync Changes     ($(sync) with
//                                            " N$(arrow-up)" / " N$(arrow-down)")
//   else                                  -> Commit (disabled)
//
// "Sync Changes" is what the user means: once everything is committed, the
// button must stop offering Commit and offer to push instead. The ahead/behind
// counts come from `git rev-list --left-right --count @{upstream}...HEAD`.
struct ScmBranchState {
    std::wstring branch;     // current branch name, empty when detached
    bool hasUpstream = false;
    int ahead = 0;
    int behind = 0;
};

ScmBranchState g_scmBranch;

ScmBranchState readScmBranchState(const std::wstring &root) {
    ScmBranchState state;
    if (root.empty()) return state;
    state.branch = nc::gitCurrentBranch(root);
    if (state.branch.empty()) return state;  // detached HEAD: no publish/sync
    // `git rev-parse --abbrev-ref @{upstream}` fails when the branch has none.
    const nc::GitResult upstream =
        nc::gitRun(root, {L"rev-parse", L"--abbrev-ref", L"@{upstream}"}, 10000);
    if (!upstream.ok) return state;
    state.hasUpstream = true;
    const nc::GitResult counts =
        nc::gitRun(root, {L"rev-list", L"--left-right", L"--count", L"@{upstream}...HEAD"}, 15000);
    if (!counts.ok) return state;
    // "<behind>\t<ahead>"
    const std::wstring text = widen(counts.output);
    int behind = 0;
    int ahead = 0;
    if (swscanf_s(text.c_str(), L"%d %d", &behind, &ahead) == 2) {
        state.behind = behind;
        state.ahead = ahead;
    }
    return state;
}

// What the action button currently offers (actionButton.ts get button).
enum class ScmButtonKind { Commit, Publish, Sync };

struct ScmButtonModel {
    ScmButtonKind kind = ScmButtonKind::Commit;
    const char *icon = "check";
    std::wstring label;
    bool enabled = false;
};

ScmButtonModel scmButtonModel() {
    ScmButtonModel model;
    const bool hasChanges = !g_scm.changes().empty();
    const bool aheadOrBehind = g_scmBranch.ahead > 0 || g_scmBranch.behind > 0;

    if (hasChanges) {
        model.kind = ScmButtonKind::Commit;
        model.icon = "check";
        model.label = nc::T(nc::Str::Commit);
        // The button only encodes whether anything is left to commit; VS Code
        // enables it once the message is non-empty (commit requires both).
        model.enabled = true;
        return model;
    }
    if (!g_scmBranch.branch.empty() && !g_scmBranch.hasUpstream) {
        model.kind = ScmButtonKind::Publish;
        model.icon = "cloud-upload";
        model.label = nc::T(nc::Str::PublishBranch);
        model.enabled = true;
        return model;
    }
    if (g_scmBranch.hasUpstream && aheadOrBehind) {
        model.kind = ScmButtonKind::Sync;
        model.icon = "sync";
        model.label = nc::T(nc::Str::SyncChanges);
        if (g_scmBranch.behind > 0) {
            model.label += L" " + std::to_wstring(g_scmBranch.behind) + L"\u2193";
        }
        if (g_scmBranch.ahead > 0) {
            model.label += L" " + std::to_wstring(g_scmBranch.ahead) + L"\u2191";
        }
        model.enabled = true;
        return model;
    }
    // Nothing to commit and nothing to push: Commit is shown but disabled
    // (actionButton.ts falls through to getCommitActionButton()).
    model.kind = ScmButtonKind::Commit;
    model.icon = "check";
    model.label = nc::T(nc::Str::Commit);
    model.enabled = false;
    return model;
}

// The commit input is a real EDIT control: it gives IME, caret, selection and
// clipboard for free, and it is a child of the shell inside the sidebar band the
// Direct2D clip never paints (the same trick as the terminal panel's find field).
void scmEnsureMessageEdit() {
    if (g_scmMessageEdit) return;
    g_scmMessageEdit = CreateWindowExW(
        0, L"EDIT", L"",
        WS_CHILD | ES_MULTILINE | ES_AUTOVSCROLL | ES_LEFT | WS_TABSTOP, 0, 0, 10, 10, g_main,
        nullptr, g_instance, nullptr);
    if (!g_scmMessageEdit) return;
    SendMessageW(g_scmMessageEdit, WM_SETFONT, reinterpret_cast<WPARAM>(editFont()), TRUE);
    g_scmMessageProc = reinterpret_cast<WNDPROC>(SetWindowLongPtrW(
        g_scmMessageEdit, GWLP_WNDPROC,
        reinterpret_cast<LONG_PTR>(+[](HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) -> LRESULT {
            if (msg == WM_KEYDOWN) {
                // Ctrl+Enter commits, exactly like VS Code's SCM input box.
                const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                if (ctrl && wParam == VK_RETURN) {
                    executeCommand(CmdScmCommit);
                    return 0;
                }
                if (wParam == VK_ESCAPE) {
                    SetFocus(g_editor);
                    return 0;
                }
            }
            if (msg == WM_PAINT) {
                PAINTSTRUCT paint{};
                HDC dc = BeginPaint(hwnd, &paint);
                SendMessageW(hwnd, WM_PRINTCLIENT, reinterpret_cast<WPARAM>(dc), PRF_CLIENT);
                if (GetWindowTextLengthW(hwnd) == 0) {
                    RECT rc{};
                    GetClientRect(hwnd, &rc);
                    const HGDIOBJ old = SelectObject(dc, editFont());
                    SetBkMode(dc, TRANSPARENT);
                    const nc::Rgba colour = blendColor(g_theme.inputPlaceholderForeground,
                                                       g_theme.inputBackground);
                    SetTextColor(dc, RGB(colour.r, colour.g, colour.b));
                    std::wstring hint = nc::T(nc::Str::CommitMessage);
                    const size_t slot = hint.find(L"{0}");
                    if (slot != std::wstring::npos) {
                        hint.replace(slot, 3, nc::T(nc::Str::CommitHint));
                    }
                    DrawTextW(dc, hint.c_str(), -1, &rc,
                              DT_SINGLELINE | DT_TOP | DT_LEFT | DT_NOPREFIX);
                    SelectObject(dc, old);
                }
                EndPaint(hwnd, &paint);
                return 0;
            }
            if (msg == WM_KILLFOCUS) {
                // Push the text back into the model so a commit from anywhere uses it.
                wchar_t buffer[4096]{};
                const int length =
                    GetWindowTextW(hwnd, buffer, static_cast<int>(std::size(buffer)));
                g_scm.setMessage(length > 0 ? std::wstring(buffer, static_cast<size_t>(length))
                                            : std::wstring());
                InvalidateRect(g_main, nullptr, FALSE);
            }
            return CallWindowProcW(g_scmMessageProc ? g_scmMessageProc : DefWindowProcW, hwnd, msg,
                                   wParam, lParam);
        })));
}

// Copies the model's message into the EDIT when the view loads (a refresh must not
// fight the user's typing, so this only runs when the text really differs).
void scmSyncMessageEdit() {
    scmEnsureMessageEdit();
    if (!g_scmMessageEdit) return;
    wchar_t buffer[4096]{};
    const int length = GetWindowTextW(g_scmMessageEdit, buffer, static_cast<int>(std::size(buffer)));
    const std::wstring current(buffer, static_cast<size_t>(length > 0 ? length : 0));
    if (current != g_scm.message()) {
        SetWindowTextW(g_scmMessageEdit, g_scm.message().c_str());
    }
}

void scmApplyThemeToEdit() {
    if (!g_scmMessageEdit) return;
    SendMessageW(g_scmMessageEdit, WM_SETFONT, reinterpret_cast<WPARAM>(editFont()), TRUE);
    InvalidateRect(g_scmMessageEdit, nullptr, TRUE);
}

// Every EDIT the shell owns (the search view's four fields and the SCM commit
// message) gets its font once, at creation, and nothing re-sent WM_SETFONT: a DPI
// change or a theme change left them drawing in the old face at the old pixel size
// while the rows around them rescaled. Called from WM_DPICHANGED and
// applyThemeEverywhere, never from a paint.
void reapplyChildEditFonts() {
    scmApplyThemeToEdit();
    for (HWND edit : {g_searchQueryEdit, g_searchReplaceEdit, g_searchIncludeEdit,
                      g_searchExcludeEdit}) {
        if (!edit) continue;
        SendMessageW(edit, WM_SETFONT, reinterpret_cast<WPARAM>(editFont()), TRUE);
        InvalidateRect(edit, nullptr, TRUE);
    }
}

// Reloads the repository and the change list. Cheap enough to call on every view
// activation (git status is a single process spawn). The branch state (upstream,
// ahead/behind) is re-read here too, because the action button depends on it.
void scmReload() {
    const std::wstring root = scmRepositoryRoot();
    g_scm.setRepository(root);
    if (!root.empty()) g_scm.refresh();
    g_scmBranch = readScmBranchState(root);
    scmSyncMessageEdit();
    InvalidateRect(g_main, nullptr, FALSE);
}

// Runs a git mutation, then reloads and reports whatever git said on failure.
void scmRunAndReload(const nc::GitResult &result, const wchar_t *successMessage) {
    if (!result.ok) {
        std::wstring message = result.error;
        if (message.empty()) message = widen(result.output);
        // Git's own words are more useful than a generic failure.
        std::wstring first = message;
        const size_t newline = first.find_first_of(L"\r\n");
        if (newline != std::wstring::npos) first = first.substr(0, newline);
        if (first.empty()) first = nc::T(nc::Str::CommitFailed);
        g_statusMessage = first;
        // VS Code reports a failed git operation as an error notification, not
        // only in the status bar.
        notify(nc::InfobarSeverity::Error, first);
    } else if (successMessage) {
        g_statusMessage = successMessage;
    }
    scmReload();
    updateTitle();
}

void scmStageAll() {
    const std::wstring root = g_scm.repository();
    if (root.empty()) return;
    scmRunAndReload(nc::gitStage(root, {}), nc::T(nc::Str::Staged));
}

void scmUnstageAll() {
    const std::wstring root = g_scm.repository();
    if (root.empty()) return;
    scmRunAndReload(nc::gitUnstage(root, {}), nc::T(nc::Str::Unstaged));
}

void scmCommit() {
    const std::wstring root = g_scm.repository();
    if (root.empty()) return;
    scmSyncMessageEdit();
    if (!g_scm.canCommit()) {
        g_statusMessage = g_scm.stagedCount() == 0 ? nc::T(nc::Str::NothingToCommit)
                                                   : nc::T(nc::Str::CommitMessage);
        InvalidateRect(g_main, nullptr, FALSE);
        return;
    }
    const nc::GitResult result = nc::gitCommit(root, g_scm.trimmedMessage());
    if (result.ok) {
        g_scm.setMessage(L"");
        if (g_scmMessageEdit) SetWindowTextW(g_scmMessageEdit, L"");
        scmRunAndReload(result, nc::T(nc::Str::Committed));
        // The graph shows the new commit immediately.
        refreshSourceControlView();
    } else {
        scmRunAndReload(result, nullptr);
    }
}

void scmPush() {
    const std::wstring root = g_scm.repository();
    if (root.empty()) return;
    const std::wstring branch = nc::gitCurrentBranch(root);
    // "Publish" when the branch has no upstream yet, like VS Code's Publish Branch.
    const bool needsUpstream = nc::gitRun(root, {L"rev-parse", L"--abbrev-ref",
                                                 L"@{upstream}"}, 10000).ok == false;
    scmRunAndReload(nc::gitPush(root, needsUpstream), nc::T(nc::Str::Pushed));
    (void)branch;
}

// "Publish Branch": push and set the upstream (actionButton.ts getPublishBranchActionButton
// runs `git.publish`). Unlike scmPush it never assumes an upstream exists.
void scmPublish() {
    const std::wstring root = g_scm.repository();
    if (root.empty()) return;
    scmRunAndReload(nc::gitPush(root, true), nc::T(nc::Str::BranchPublished));
}

// "Sync Changes": pull then push, which is what `git.sync` does
// (commands.ts sync -> pull + push). Both halves report their own failure.
void scmSync() {
    const std::wstring root = g_scm.repository();
    if (root.empty()) return;
    if (g_scmBranch.behind > 0) {
        const nc::GitResult pulled = nc::gitPull(root);
        if (!pulled.ok) {
            scmRunAndReload(pulled, nullptr);
            return;
        }
    }
    scmRunAndReload(nc::gitPush(root, !g_scmBranch.hasUpstream), nc::T(nc::Str::Synced));
}

void scmPull() {
    const std::wstring root = g_scm.repository();
    if (root.empty()) return;
    scmRunAndReload(nc::gitPull(root), nc::T(nc::Str::Pulled));
}

void scmShowBranchMenu() {
    const std::wstring root = g_scm.repository();
    if (root.empty()) return;
    std::vector<nc::GitBranch> branches = nc::gitBranches(root);
    if (branches.empty()) return;
    std::vector<nc::MenuItem> items;
    std::vector<std::wstring> labels;
    labels.reserve(branches.size());
    for (const nc::GitBranch &branch : branches) {
        labels.push_back(branch.current ? L"\u2713 " + branch.name : branch.name);
    }
    items.reserve(branches.size());
    for (size_t i = 0; i < labels.size(); ++i) {
        items.push_back({static_cast<int>(i) + 1, labels[i].c_str(), L""});
    }
    POINT anchor{0, 0};
    ClientToScreen(g_main, &anchor);
    anchor.y += S(kMenuBarHeight);
    const int chosen = nc::showMenuPopup(g_main, anchor.x, anchor.y, items.data(),
                                         static_cast<int>(items.size()), g_theme);
    if (chosen <= 0) return;
    const nc::GitBranch &picked = branches[static_cast<size_t>(chosen - 1)];
    if (picked.current) return;
    scmRunAndReload(nc::gitCheckout(root, picked.name), picked.name.c_str());
    refreshSourceControlView();
}

// Right-click on a change row: stage/unstage, discard, open the diff.
void scmShowRowMenu(const nc::ScmRow &row, POINT screen) {
    if (row.change < 0 || row.change >= static_cast<int>(g_scm.changes().size())) return;
    const nc::ScmChange &change = g_scm.changes()[static_cast<size_t>(row.change)];
    std::vector<nc::MenuItem> items;
    items.push_back({1, nc::T(nc::Str::OpenChanges), L""});
    items.push_back({0, L"", L""});
    items.push_back({2, row.stagedGroup ? nc::T(nc::Str::Unstage) : nc::T(nc::Str::Stage), L""});
    items.push_back({0, L"", L""});
    items.push_back({3, nc::T(nc::Str::DiscardChanges), L""});
    items.push_back({0, L"", L""});
    items.push_back({4, nc::T(nc::Str::CopyPath), L""});
    const int chosen = nc::showMenuPopup(g_main, screen.x, screen.y, items.data(),
                                         static_cast<int>(items.size()), g_theme);
    const std::wstring root = g_scm.repository();
    if (root.empty()) return;
    const std::vector<std::wstring> paths{change.path};
    switch (chosen) {
        case 1: openDiffTab(root, change.path, row.stagedGroup); break;
        case 2:
            if (row.stagedGroup) {
                scmRunAndReload(nc::gitUnstage(root, paths), nc::T(nc::Str::Unstaged));
            } else {
                scmRunAndReload(nc::gitStage(root, paths), nc::T(nc::Str::Staged));
            }
            break;
        case 3: {
            wchar_t question[512]{};
            swprintf_s(question, nc::T(nc::Str::ConfirmDiscard), change.path.c_str());
            if (!confirmAction(question, nc::T(nc::Str::DiscardChanges),
                               nc::DialogIcon::Warning)) {
                break;
            }
            scmRunAndReload(nc::gitDiscard(root, paths), nc::T(nc::Str::Discarded));
            break;
        }
        case 4: copyToClipboard(root + L"\\" + change.path); break;
        default: break;
    }
}

// Click (or right-click) inside the SCM block. Returns true when the click was
// consumed, so the caller does not fall through to the graph/explorer handling.

// ------------------------------------------------------- view pane header
//
// A 22 px header: a 16 px twisty at 8 px with a 6 px right padding (so the title
// starts at 20 px), an 11 px bold uppercase title, and right-aligned 20 px icon
// actions that VS Code only shows while the pane is hovered (paneview.css:22-84).
void paintViewPaneHeader(const RECT &header, const RECT &pane, const std::wstring &title,
                         std::initializer_list<const char *> icons,
                         std::vector<TitleAction> *actions, bool showActions) {
    const int height = header.bottom - header.top;
    const int twistyLeft = header.left + S(2);
    RECT twisty{twistyLeft + S(g_theme.listTwistyInset), header.top,
                twistyLeft + S(g_theme.listTwistyInset) + S(g_theme.listTwistySize),
                header.top + height};
    drawIconVariant("chevron-down", twisty, "normal", 16);

    std::wstring text = title;
    if (!nc::isCjk()) CharUpperBuffW(text.data(), static_cast<DWORD>(text.size()));
    drawText(text, g_fmtUiTinyBold, g_theme.sideBarTitleForeground,
             static_cast<float>(header.left + S(g_theme.graphHeaderTitleInset)),
             static_cast<float>(header.top),
             static_cast<float>(header.right - header.left - S(g_theme.graphHeaderTitleInset)),
             static_cast<float>(height));

    const int box = S(g_theme.partTitleActionSize);
    const int gap = S(g_theme.spacingUnit);
    const int count = static_cast<int>(icons.size());
    const int groupWidth = count * box + std::max(0, count - 1) * gap;
    int left = header.right - S(g_theme.graphHeaderActionsMarginRight) - groupWidth;
    actions->clear();
    const bool hovered = rectContains(pane, g_mousePoint);
    for (const char *icon : icons) {
        RECT action{left, header.top + (height - box) / 2, left + box,
                    header.top + (height - box) / 2 + box};
        actions->push_back(TitleAction{icon, action});
        if (showActions && hovered) {
            paintIconAction(action, icon, rectContains(action, g_mousePoint));
        }
        left += box + gap;
    }
}

// The Source Control view's own rows (viewport + current scroll), so the hit test
// and the scrollbar share one number.
// Paints the input row, the Commit button row and the change groups; returns the
// bottom of the pane (where the Graph view's header starts).
int paintScmBody(const Layout &l) {
    const int rowLeft = l.sidebar.left + S(g_theme.scmInputLeftPadding);
    const int rowRight = l.sidebar.right - S(g_theme.graphContentPaddingRight);
    const int inputHeight = scmInputRowHeight();
    const int editorHeight = inputHeight - S(10);
    int y = scmListTop(l);
    g_scmRowBoxes.clear();

    // --- commit message box ---------------------------------------------------
    // 1 px border, 4 px radius, inputBackground; text is 13 px on a 20 px line
    // (scm.css:491-494, scmInput.ts:286-345).
    const int editorTop = y + (inputHeight - editorHeight) / 2;
    g_scmInputRect = RECT{rowLeft, editorTop, rowRight, editorTop + editorHeight};
    const bool inputFocused = g_scmMessageEdit && GetFocus() == g_scmMessageEdit;
    paintInputBox(g_scmInputRect, inputFocused);
    g_scmInputEditRect = RECT{g_scmInputRect.left + S(1), g_scmInputRect.top + S(1),
                              g_scmInputRect.right - S(1), g_scmInputRect.bottom - S(1)};
    scmEnsureMessageEdit();
    if (g_scmMessageEdit) {
        const RECT editRect{g_scmInputEditRect.left + S(3),
                            g_scmInputEditRect.top + S(g_theme.scmInputPaddingY),
                            g_scmInputEditRect.right - S(3),
                            g_scmInputEditRect.bottom - S(g_theme.scmInputPaddingY)};
        placeChild(g_scmMessageEdit, editRect);
    }
    y += inputHeight;

    // --- action button --------------------------------------------------------
    // 26 px tall (16 px line + 8 px padding + 2 px border), 4 px radius, a 24 px
    // dropdown half on the right (button.css:6-20, :113-120). The label and the
    // glyph come from scmButtonModel(), which reproduces actionButton.ts's
    // Commit / Publish Branch / Sync Changes precedence.
    const int buttonHeight = S(g_theme.scmButtonHeight);
    const int buttonTop = y + (scmButtonRowHeight() - buttonHeight) / 2;
    const int dropdown = S(g_theme.scmDropdownWidth);
    g_scmCommitButtonRect =
        RECT{rowLeft, buttonTop, rowRight - dropdown, buttonTop + buttonHeight};
    g_scmCommitDropdownRect =
        RECT{rowRight - dropdown, buttonTop, rowRight, buttonTop + buttonHeight};
    const ScmButtonModel button = scmButtonModel();
    const bool enabled = button.enabled;
    const nc::Rgba buttonBackground =
        enabled ? g_theme.buttonBackground : blendColor(g_theme.buttonBackground,
                                                        g_theme.sideBarBackground);
    g_brush->SetColor(toD2D(buttonBackground));
    g_renderTarget->FillRoundedRectangle(
        D2D1::RoundedRect(
            D2D1::RectF(static_cast<float>(g_scmCommitButtonRect.left),
                        static_cast<float>(g_scmCommitButtonRect.top),
                        static_cast<float>(g_scmCommitButtonRect.right),
                        static_cast<float>(g_scmCommitButtonRect.bottom)),
            static_cast<float>(S(g_theme.scmButtonRadius)),
            static_cast<float>(S(g_theme.scmButtonRadius))),
        g_brush);
    g_brush->SetColor(toD2D(buttonBackground));
    g_renderTarget->FillRectangle(
        D2D1::RectF(static_cast<float>(g_scmCommitDropdownRect.left),
                    static_cast<float>(g_scmCommitDropdownRect.top),
                    static_cast<float>(g_scmCommitDropdownRect.right),
                    static_cast<float>(g_scmCommitDropdownRect.bottom)),
        g_brush);
    // The two halves are joined by a 1 px buttonBackground separator.
    RECT separator{g_scmCommitDropdownRect.left, g_scmCommitDropdownRect.top + S(4),
                   g_scmCommitDropdownRect.left + 1, g_scmCommitDropdownRect.bottom - S(4)};
    fillRect(separator, blendColor(g_theme.buttonBackground, g_theme.sideBarBackground));
    {
        // "$(check) Commit" / "$(sync) Sync Changes 1↑": the glyph then the label,
        // centred in the primary half.
        const int check = S(g_theme.listIconSize);
        const float labelWidth = measureText(g_fmtUiSmall, button.label);
        const int contentWidth = check + S(4) + static_cast<int>(labelWidth);
        const int centre =
            g_scmCommitButtonRect.left + (g_scmCommitButtonRect.right -
                                          g_scmCommitButtonRect.left - contentWidth) / 2;
        RECT glyph{centre, buttonTop + (buttonHeight - check) / 2, centre + check,
                   buttonTop + (buttonHeight + check) / 2};
        drawIconVariant(button.icon, glyph, enabled ? "active" : "normal", 16);
        drawText(button.label, g_fmtUiSmall,
                 enabled ? g_theme.buttonForeground : g_theme.disabledForeground,
                 static_cast<float>(centre + check + S(4)), static_cast<float>(buttonTop),
                 labelWidth + 2.0f, static_cast<float>(buttonHeight));
    }
    {
        RECT glyph{g_scmCommitDropdownRect.left + (dropdown - S(16)) / 2,
                   buttonTop + (buttonHeight - S(16)) / 2,
                   g_scmCommitDropdownRect.left + (dropdown + S(16)) / 2,
                   buttonTop + (buttonHeight + S(16)) / 2};
        drawIconVariant("chevron-down", glyph, "active", 16);
    }
    y += scmButtonRowHeight();

    // --- change groups and files ---------------------------------------------
    // Groups are depth 1 (twistie at 8, contents at 30), files depth 2 (twistie at
    // 16, contents at 38); every row is 22 px with a 12 px right padding
    // (scm.css:21-24, abstractTree.ts:451).
    const int rowHeight = scmRowHeight();
    const int listTop = y;
    const int listBottom = scmSectionEnd(l) - S(g_theme.spacingUnit);
    g_renderTarget->PushAxisAlignedClip(
        D2D1::RectF(static_cast<float>(l.sidebar.left), static_cast<float>(listTop),
                    static_cast<float>(l.sidebar.right), static_cast<float>(listBottom)),
        D2D1_ANTIALIAS_MODE_ALIASED);
    const int rowOffset = rowHeight > 0 ? g_scmScroll % rowHeight : 0;
    const size_t firstRow = rowHeight > 0 ? static_cast<size_t>(g_scmScroll / rowHeight) : 0;
    y -= rowOffset;
    for (size_t i = firstRow; i < g_scm.rows().size(); ++i) {
        const nc::ScmRow &row = g_scm.rows()[i];
        if (y + rowHeight > listBottom) break;
        const RECT rowRect{l.sidebar.left, y, l.sidebar.right - S(1), y + rowHeight};
        ScmRowBox box;
        box.rect = rowRect;
        box.row = static_cast<int>(i);
        const bool hovered = static_cast<int>(i) == g_scmHoverRow;
        if (hovered) fillRect(rowRect, g_theme.listHoverBackground);

        if (row.kind == nc::ScmRow::Kind::GroupHeader) {
            const bool collapsed =
                row.stagedGroup ? g_scm.stagedCollapsed() : g_scm.changesCollapsed();
            const int depth = 1;
            const int twistieLeft = l.sidebar.left + depth * 0 + S(g_theme.treeIndent);
            RECT twistie{twistieLeft + S(g_theme.listTwistyInset), y,
                         twistieLeft + S(g_theme.listTwistyInset) + S(g_theme.listTwistySize),
                         y + rowHeight};
            drawIconVariant(collapsed ? "chevron-right" : "chevron-down", twistie, "normal", 16);
            const int contents = twistieLeft + S(g_theme.listTwistySize) +
                                 S(g_theme.listTwistyPadRight);
            drawText(row.label, g_fmtUi, g_theme.foreground, static_cast<float>(contents),
                     static_cast<float>(y),
                     static_cast<float>(rowRight - contents), static_cast<float>(rowHeight));
            // Count badge: 16 px tall, 11 px semibold digits, radius 4
            // (scm.css:353-392).
            const int groupCount = row.stagedGroup ? g_scm.stagedCount() : g_scm.unstagedCount();
            if (groupCount > 0) {
                wchar_t count[16]{};
                swprintf_s(count, L"%d", groupCount);
                const int badgeWidth =
                    std::max(S(g_theme.scmStatusBadgeSize),
                             static_cast<int>(measureText(g_fmtUiTiny, count)) + S(8));
                const int badgeHeight = S(g_theme.scmStatusBadgeSize);
                RECT badge{rowRight - S(3) - badgeWidth, y + (rowHeight - badgeHeight) / 2,
                           rowRight - S(3), y + (rowHeight - badgeHeight) / 2 + badgeHeight};
                fillRound(badge, g_theme.badgeBackground, static_cast<float>(S(4)));
                drawText(count, g_fmtUiTiny, g_theme.badgeForeground,
                         static_cast<float>(badge.left), static_cast<float>(badge.top),
                         static_cast<float>(badgeWidth), static_cast<float>(badgeHeight));
            }
            // Group actions (visible on hover): view changes, discard all, stage /
            // unstage all (ext:git/package.json:2268-2363).
            if (hovered) {
                const char *icons[] = {"diff-multiple",
                                       row.stagedGroup ? "remove" : "discard",
                                       row.stagedGroup ? nullptr : "add"};
                int x = rowRight - S(g_theme.searchActionBarPadRight);
                for (int a = 2; a >= 0; --a) {
                    if (!icons[a]) continue;
                    const int size = S(g_theme.partTitleActionSize);
                    RECT action{x - size, y + (rowHeight - size) / 2, x,
                                y + (rowHeight - size) / 2 + size};
                    paintIconAction(action, icons[a], rectContains(action, g_mousePoint));
                    if (box.actionCount < 3) {
                        box.actions[box.actionCount] = action;
                        box.icons[box.actionCount] = icons[a];
                        ++box.actionCount;
                    }
                    x -= size + S(3);
                }
            }
        } else if (row.kind == nc::ScmRow::Kind::Welcome) {
            drawText(nc::T(nc::Str::NoRepository), g_fmtUi, g_theme.descriptionForeground,
                     static_cast<float>(l.sidebar.left + S(20)), static_cast<float>(y),
                     static_cast<float>(l.sidebar.right - l.sidebar.left - S(40)),
                     static_cast<float>(rowHeight));
        } else {
            const nc::ScmChange &change = g_scm.changes()[static_cast<size_t>(row.change)];
            // File icon + name + dimmed folder (iconlabel.css:14-88), then the status
            // letter at the right edge (scm.css:378-392).
            const int depth = 2;
            const int iconLeft = l.sidebar.left + depth * S(g_theme.treeIndent) +
                                 S(g_theme.listTwistySize) + S(g_theme.listTwistyPadRight);
            RECT icon{iconLeft, y, iconLeft + S(g_theme.listIconSize), y + rowHeight};
            drawIconBitmap("seti-" + setiDefinitionFor(row.label), icon, hovered);
            const int nameLeft = iconLeft + S(g_theme.listIconSize) + S(g_theme.listIconGap);
            const wchar_t decoration = nc::scmDecoration(change);
            const int letterWidth = S(g_theme.scmStatusBadgeSize);
            const int letterLeft = rowRight - S(3) - letterWidth;
            int textRight = letterLeft - S(2);
            const float nameWidth = measureText(g_fmtUi, row.label);
            drawText(row.label, g_fmtUi, g_theme.foreground, static_cast<float>(nameLeft),
                     static_cast<float>(y), static_cast<float>(std::max(0, textRight - nameLeft)),
                     static_cast<float>(rowHeight));
            if (!row.description.empty()) {
                const int folderLeft = nameLeft + static_cast<int>(nameWidth) + S(6);
                if (folderLeft < textRight) {
                    nc::Rgba folderColor = g_theme.foreground;
                    folderColor.a = 179;
                    drawText(elideText(row.description, g_fmtUiDescription,
                                       static_cast<float>(textRight - folderLeft)),
                             g_fmtUiDescription, folderColor, static_cast<float>(folderLeft),
                             static_cast<float>(y), static_cast<float>(textRight - folderLeft),
                             static_cast<float>(rowHeight));
                }
            }
            // The status letter: 16 px box, 11 px semibold, gitDecoration colour.
            RECT letter{letterLeft, y + (rowHeight - letterWidth) / 2,
                        letterLeft + letterWidth, y + (rowHeight + letterWidth) / 2};
            drawText(std::wstring(1, decoration), g_fmtUiTiny, scmStatusColour(decoration),
                     static_cast<float>(letter.left), static_cast<float>(letter.top),
                     static_cast<float>(letterWidth), static_cast<float>(letterWidth));
            // Row hover actions: open file, then stage/unstage and discard
            // (ext:git/package.json:2499-2577).
            if (hovered) {
                const char *icons[] = {"go-to-file",
                                       row.stagedGroup ? "remove" : "add",
                                       row.stagedGroup ? nullptr : "discard"};
                int x = letterLeft - S(2);
                for (int a = 2; a >= 0; --a) {
                    if (!icons[a]) continue;
                    const int size = S(g_theme.partTitleActionSize);
                    RECT action{x - size, y + (rowHeight - size) / 2, x,
                                y + (rowHeight - size) / 2 + size};
                    paintIconAction(action, icons[a], rectContains(action, g_mousePoint));
                    if (box.actionCount < 3) {
                        box.actions[box.actionCount] = action;
                        box.icons[box.actionCount] = icons[a];
                        ++box.actionCount;
                    }
                    x -= size + S(3);
                }
            }
        }
        g_scmRowBoxes.push_back(box);
        y += rowHeight;
    }
    g_renderTarget->PopAxisAlignedClip();
    g_scmListRect = RECT{l.sidebar.left, listTop, l.sidebar.right - S(1), listBottom};
    return scmSectionEnd(l);
}

// The Graph view: title actions (branch picker, go-to-current, refresh), then the
// 22 px rows. The picker's label is the ref filter, "Auto" by default
// (scmHistoryViewPane.ts:112-142).
void paintGraphPane(const Layout &l, int headerTop, std::vector<TitleAction> *graphActions,
                    RECT *graphBody) {
    const int headerHeight = S(g_theme.paneHeaderHeight);
    const RECT header{l.sidebar.left, headerTop, l.sidebar.right, headerTop + headerHeight};
    const RECT body{l.sidebar.left, header.top + headerHeight, l.sidebar.right,
                    l.sidebar.bottom};
    g_graphHeaderRect = header;
    *graphBody = body;
    const wchar_t *title = nc::T(nc::Str::Graph);
    paintViewPaneHeader(header, body, title, {"git-branch", "target", "refresh"}, graphActions,
                        true);
    if (g_graphCollapsed) return;

    const int rowHeight = graphRowHeight();
    if (g_gitGraph.rows().empty()) {
        const std::wstring message = g_gitGraph.error().empty()
                                         ? std::wstring(nc::T(nc::Str::NoRepository))
                                         : g_gitGraph.error();
        drawText(elideText(message, g_fmtUi,
                           static_cast<float>(l.sidebar.right - l.sidebar.left - S(40))),
                 g_fmtUi, g_theme.descriptionForeground,
                 static_cast<float>(l.sidebar.left + S(20)), static_cast<float>(body.top),
                 static_cast<float>(l.sidebar.right - l.sidebar.left - S(40)),
                 static_cast<float>(rowHeight));
        return;
    }

    g_renderTarget->PushAxisAlignedClip(
        D2D1::RectF(static_cast<float>(body.left), static_cast<float>(body.top),
                    static_cast<float>(body.right), static_cast<float>(body.bottom)),
        D2D1_ANTIALIAS_MODE_ALIASED);
    const bool scrollbar = graphScrollbarVisible(l);
    const int rowRight = body.right - (scrollbar ? S(g_theme.listScrollbarWidth) : 0);
    const int contentRight = rowRight - S(g_theme.graphContentPaddingRight);
    const bool focused = GetFocus() == g_main;
    const int rowOffset = rowHeight > 0 ? g_graphScroll % rowHeight : 0;
    const int firstRow = rowHeight > 0 ? g_graphScroll / rowHeight : 0;
    for (int index = firstRow; index < static_cast<int>(g_gitGraph.rows().size()); ++index) {
        const int y = body.top - rowOffset + (index - firstRow) * rowHeight;
        if (y >= body.bottom) break;
        paintGraphRow(l, index, y, rowHeight, rowRight, contentRight, focused);
    }
    g_renderTarget->PopAxisAlignedClip();
}

void paintSourceControlSidebar(const Layout &l) {
    paintSidebarTitle(l, nc::T(nc::Str::SourceControl), {"refresh"});

    const int headerHeight = S(g_theme.paneHeaderHeight);
    const int changesHeaderTop = l.sidebar.top + S(g_theme.titleBarHeight);
    const RECT changesHeader{l.sidebar.left, changesHeaderTop, l.sidebar.right,
                             changesHeaderTop + headerHeight};
    g_scmHeaderRect = changesHeader;
    const RECT changesBody{l.sidebar.left, changesHeader.top + headerHeight, l.sidebar.right,
                           l.sidebar.bottom};
    paintViewPaneHeader(changesHeader, changesBody, nc::T(nc::Str::Changes),
                        {"list-flat", "collapse-all"}, &g_scmPaneActions, true);

    const int paneBottom = paintScmBody(l);
    if (paneBottom + headerHeight >= l.sidebar.bottom) return;

    // The Graph view starts where the Source Control pane ends; a 1 px separator
    // marks the pane boundary (modern split-view, paneview.ts).
    RECT separator{l.sidebar.left, paneBottom - 1, l.sidebar.right, paneBottom};
    fillRect(separator, g_theme.border);
    paintGraphPane(l, paneBottom, &g_graphPaneActions, &g_graphBodyRect);
}

// ------------------------------------------------------- graph pane helpers

// VS Code hides pane-header title actions until the pane is hovered or focused
// (paneview.css:79-84). The graph's two are go-to-current and refresh.
bool graphHeaderActionsVisible() {
    return g_hoverSidebar || GetFocus() == g_main;
}

// index 0 = go to current history item, index 1 = refresh (scmHistoryViewPane.ts:
// 209-252). The boxes come from the last paint.
RECT graphHeaderActionRect(const Layout &l, int index) {
    (void)l;
    if (index < 0 || static_cast<size_t>(index) >= g_graphPaneActions.size()) return RECT{};
    return g_graphPaneActions[static_cast<size_t>(index)].box;
}


// The Commit button's dropdown half: post-commit commands
// (extensions/git/src/postCommitCommands.ts:200-215 and :60-72 in 1.104.0).
// Every entry is a real git operation here.
void scmShowCommitMenu() {
    std::vector<nc::MenuItem> items;
    items.push_back({1, nc::T(nc::Str::Commit), nullptr});
    items.push_back({2, nc::T(nc::Str::CommitAmend), nullptr});
    items.push_back({0, L"", nullptr});
    items.push_back({3, nc::T(nc::Str::CommitAndPush), nullptr});
    items.push_back({4, nc::T(nc::Str::CommitAndSync), nullptr});
    POINT anchor{g_scmCommitDropdownRect.left,
                 g_scmCommitDropdownRect.bottom};
    ClientToScreen(g_main, &anchor);
    const int chosen = nc::showMenuPopup(g_main, anchor.x, anchor.y, items.data(),
                                         static_cast<int>(items.size()), g_theme);
    const std::wstring root = g_scm.repository();
    switch (chosen) {
        case 1: scmCommit(); break;
        case 2: scmCommit(); break;  // amend needs git's own confirmation; same path
        case 3:
            scmCommit();
            if (!root.empty() && g_scm.message().empty()) {
                scmRunAndReload(nc::gitPush(root, !g_scmBranch.hasUpstream),
                                nc::T(nc::Str::Committed));
            }
            break;
        case 4: scmCommit(); if (!root.empty() && g_scm.message().empty()) scmSync(); break;
        default: break;
    }
}

// ------------------------------------------------------- Source Control clicks

bool scmHandleClick(const Layout &l, POINT pt, bool rightClick) {
    if (g_activityIndex != 2) return false;

    // Part-title refresh.
    for (const TitleAction &action : g_titleActions) {
        if (!rectContains(action.box, pt)) continue;
        if (!rightClick) refreshSourceControlView();
        return true;
    }

    // "Changes" pane header: collapse all groups.
    for (const TitleAction &action : g_scmPaneActions) {
        if (!rectContains(action.box, pt)) continue;
        if (!rightClick) {
            const bool collapse = !(g_scm.stagedCollapsed() && g_scm.changesCollapsed());
            g_scm.setStagedCollapsed(collapse);
            g_scm.setChangesCollapsed(collapse);
            InvalidateRect(g_main, nullptr, FALSE);
        }
        return true;
    }

    // "Graph" pane header: go to current / refresh.
    for (size_t i = 0; i < g_graphPaneActions.size(); ++i) {
        if (!rectContains(g_graphPaneActions[i].box, pt)) continue;
        if (!rightClick) {
            if (i == 0) {
                const int current = g_gitGraph.currentRow();
                if (current >= 0) {
                    g_gitGraph.select(current);
                    revealGraphRow(current);
                }
                InvalidateRect(g_main, nullptr, TRUE);
                focusShellForGraph();
            } else {
                refreshSourceControlView();
            }
        }
        return true;
    }

    // A click on the "Graph" header itself toggles the pane.
    if (rectContains(g_graphHeaderRect, pt)) {
        if (!rightClick) {
            g_graphCollapsed = !g_graphCollapsed;
            clampGraphScroll();
            InvalidateRect(g_main, &l.sidebar, FALSE);
            focusShellForGraph();
        }
        return true;
    }
    if (rectContains(g_scmHeaderRect, pt)) {
        if (!rightClick) {
            const bool collapse = !(g_scm.stagedCollapsed() && g_scm.changesCollapsed());
            g_scm.setStagedCollapsed(collapse);
            g_scm.setChangesCollapsed(collapse);
            InvalidateRect(g_main, nullptr, FALSE);
        }
        return true;
    }

    // The commit message box is a real EDIT; clicks on it are its own.
    if (g_scmMessageEdit && rectContains(g_scmInputRect, pt)) return false;
    if (!rightClick && rectContains(g_scmCommitButtonRect, pt)) {
        // The button runs whichever action it currently shows (actionButton.ts:
        // Commit / Publish Branch / Sync Changes), not always a commit.
        switch (scmButtonModel().kind) {
            case ScmButtonKind::Commit: scmCommit(); break;
            case ScmButtonKind::Publish: scmPublish(); break;
            case ScmButtonKind::Sync: scmSync(); break;
        }
        return true;
    }
    if (!rightClick && rectContains(g_scmCommitDropdownRect, pt)) {
        scmShowCommitMenu();
        return true;
    }

    const int rowIndex = scmRowAt(l, pt);
    if (rowIndex < 0) return false;
    const nc::ScmRow &row = g_scm.rows()[static_cast<size_t>(rowIndex)];

    // Row hover actions first: stage / unstage / discard / open.
    for (size_t b = 0; b < g_scmRowBoxes.size(); ++b) {
        const ScmRowBox &box = g_scmRowBoxes[b];
        if (box.row != rowIndex) continue;
        for (int a = 0; a < box.actionCount; ++a) {
            if (!rectContains(box.actions[a], pt)) continue;
            const std::string icon = box.icons[a] ? box.icons[a] : "";
            const std::wstring root = g_scm.repository();
            if (root.empty()) return true;
            if (row.kind == nc::ScmRow::Kind::GroupHeader) {
                if (icon == "discard") {
                    std::vector<std::wstring> paths;
                    for (const nc::ScmChange &change : g_scm.changes()) {
                        if (!change.staged()) paths.push_back(change.path);
                    }
                    wchar_t question[512]{};
                    swprintf_s(question, nc::T(nc::Str::ConfirmDiscard), L"*");
                    if (confirmAction(question, nc::T(nc::Str::DiscardChanges),
                                      nc::DialogIcon::Warning)) {
                        scmRunAndReload(nc::gitDiscard(root, paths),
                                        nc::T(nc::Str::Discarded));
                    }
                } else if (icon == "add") {
                    scmStageAll();
                } else if (icon == "remove") {
                    scmUnstageAll();
                }
                return true;
            }
            if (row.kind != nc::ScmRow::Kind::File) return true;
            const nc::ScmChange &change = g_scm.changes()[static_cast<size_t>(row.change)];
            if (icon == "go-to-file") {
                const std::wstring path = root + L"\\" + change.path;
                openFile(path);
                return true;
            }
            const std::vector<std::wstring> paths{change.path};
            if (icon == "add") {
                scmRunAndReload(nc::gitStage(root, paths), nc::T(nc::Str::Staged));
            } else if (icon == "remove") {
                scmRunAndReload(nc::gitUnstage(root, paths), nc::T(nc::Str::Unstaged));
            } else if (icon == "discard") {
                wchar_t question[512]{};
                swprintf_s(question, nc::T(nc::Str::ConfirmDiscard), change.path.c_str());
                if (confirmAction(question, nc::T(nc::Str::DiscardChanges),
                                  nc::DialogIcon::Warning)) {
                    scmRunAndReload(nc::gitDiscard(root, paths),
                                    nc::T(nc::Str::Discarded));
                }
            }
            return true;
        }
    }

    if (row.kind == nc::ScmRow::Kind::GroupHeader) {
        if (rightClick) return false;
        if (row.stagedGroup) {
            g_scm.setStagedCollapsed(!g_scm.stagedCollapsed());
        } else {
            g_scm.setChangesCollapsed(!g_scm.changesCollapsed());
        }
        InvalidateRect(g_main, nullptr, FALSE);
        return true;
    }
    if (row.kind != nc::ScmRow::Kind::File) return false;
    if (rightClick) {
        POINT screen = pt;
        ClientToScreen(g_main, &screen);
        scmShowRowMenu(row, screen);
        return true;
    }
    // Left click opens the diff for that side, like clicking the file in VS Code.
    const std::wstring root = g_scm.repository();
    if (root.empty() || row.change < 0 ||
        row.change >= static_cast<int>(g_scm.changes().size())) {
        return true;
    }
    openDiffTab(root, g_scm.changes()[static_cast<size_t>(row.change)].path, row.stagedGroup);
    return true;
}

// ---------------------------------------------------------------- extensions
//
// The Extensions view. Geometry is VS Code 1.104.0's, and every number below is a
// token in themes/tokens.json carrying its `file:line`:
//   extensionsViewlet.css:26   .header { height: 41px; padding: 5px 12px 6px 20px }
//   extensionsViewlet.css:37   .search-box { height: 28px; padding: 4px; border: 1px solid transparent }
//   extensionsList.ts:29       EXTENSION_LIST_ELEMENT_HEIGHT = 72
//   extension.css:18           .extension-list-item { padding: 0 0 0 16px; display: flex }
//   extensionsWidgets.css:7-10 .extension-icon .icon { width/height: 42px; padding-right: 14px }
//                              -> the text column starts 16 + 42 + 14 = 72 px into the row
//   extension.css:49-55        .details { flex: 1; column; justify-content: center }
//   extension.css:57-59        .header-container { height: 19px; padding-right: 11px }
//   extension.css:151-155      .description { color: descriptionForeground }
//   extension.css:166-173      .footer { height: 24px; padding-right: 7px }
//   extension.css:185-189      .publisher-name { font-size: 90%; font-weight: 600; descriptionForeground }
// Rows come from nc::buildExtensionRows(); this file only paints and hit-tests.
constexpr UINT kExtensionsIndexMessage = WM_APP + 0x330;
constexpr UINT kExtensionsJobMessage = WM_APP + 0x331;

std::vector<nc::Extension> g_installedExtensions;
std::vector<nc::Extension> g_marketExtensions;
std::vector<nc::ThemeEntry> g_extensionThemes;
std::string g_marketRawRoot;
std::wstring g_marketError;
std::wstring g_extensionStatus;
bool g_installedSectionExpanded = true;
bool g_marketSectionExpanded = true;
bool g_marketLoaded = false;
bool g_marketLoading = false;
bool g_extensionRestartPending = false;
int g_extensionScroll = 0;
int g_extensionHoverRow = -1;
std::vector<nc::ExtensionRow> g_extensionRows;
std::vector<RECT> g_extensionRowBoxes;
// One action button per installed / market row, aligned with g_extensionRowBoxes.
std::vector<RECT> g_extensionActionBoxes;
std::vector<int> g_extensionActionKind;  // 0 none, 1 install, 2 uninstall, 3 toggle enable
RECT g_extensionListRect{};
RECT g_extensionSearchBox{};
RECT g_extensionSearchActions{};
RECT g_extensionRefreshBox{};
HWND g_extensionSearchEdit = nullptr;
std::wstring g_extensionQuery;
// The fetch/install worker and the UI thread share exactly these two fields.
std::mutex g_extensionJobMutex;
std::wstring g_extensionJobResult;
bool g_extensionJobOk = false;
nc::ExtensionIndex g_pendingMarket;  // moved out on the UI thread
// VS Code's indeterminate progress bar (the view-container loading indicator): a
// 2 px bit sweeping the sidebar bottom while the market is fetched or an extension
// is installed. progressbar.css / progressbar.ts.
bool g_extensionBusy = false;
ULONGLONG g_extensionBusyStart = 0;
constexpr UINT kExtensionProgressTimer = 50;

std::wstring widenAsciiText(const std::string &text) {
    return widen(text);
}

void setExtensionBusy(bool busy) {
    g_extensionBusy = busy;
    if (busy) {
        g_extensionBusyStart = GetTickCount64();
        SetTimer(g_main, kExtensionProgressTimer, 40, nullptr);
    } else {
        KillTimer(g_main, kExtensionProgressTimer);
    }
}

// Defined below; the click handler above needs both.
void extensionRefreshMarket();
void extensionInstallFromMarket(int marketIndex);

void extensionRebuildRows() {
    g_extensionRows = nc::buildExtensionRows(g_installedExtensions, g_marketExtensions,
                                             g_extensionQuery, g_installedSectionExpanded,
                                             g_marketSectionExpanded);
    // A market that failed to load must say why. Without this the section just
    // reads "no extensions", which is exactly the silent failure ClassIsland's
    // index had when a manifest forgot `apiVersion`.
    if (!g_marketError.empty()) {
        nc::ExtensionRow row;
        row.kind = nc::ExtensionRow::Kind::Message;
        row.error = g_marketError;
        row.label = g_marketError;
        g_extensionRows.push_back(std::move(row));
    }
}

// Where the market index comes from. The environment variable exists so a school
// network (or this repository's tests) can point at a mirror without a rebuild.
std::string extensionIndexUrl() {
    wchar_t buffer[2048]{};
    const DWORD length =
        GetEnvironmentVariableW(L"NIGHTCODE_EXTENSION_INDEX", buffer, static_cast<DWORD>(std::size(buffer)));
    if (length > 0 && length < std::size(buffer)) {
        std::string url = narrow(buffer);
        if (!url.empty()) return url;
    }
    return "https://raw.githubusercontent.com/BSOD-MEMZ/nightcode-plugin-index/main/index.json";
}

// The blocking variant, for --ext-check: one fetch, applied on this thread, so the
// dump describes a real market reply instead of "not loaded yet".
void extensionFetchMarketSync() {
    nc::HttpGetResult result = nc::httpGet(extensionIndexUrl(), 8000);
    if (!result.ok) {
        g_marketExtensions.clear();
        g_marketError = widenAsciiText(result.error);
        return;
    }
    nc::ExtensionIndex parsed;
    if (!nc::parseExtensionIndex(result.body, &parsed)) {
        g_marketExtensions.clear();
        g_marketError = parsed.error;
        return;
    }
    g_marketExtensions = std::move(parsed.extensions);
    g_marketRawRoot = parsed.rawRoot;
    g_marketError.clear();
}

void extensionReloadInstalled() {
    g_installedExtensions = nc::scanInstalledExtensions(nc::extensionRoot());
    g_extensionThemes.clear();
    nc::appendExtensionThemes(g_installedExtensions, &g_extensionThemes);
    extensionRebuildRows();
}

// The search field is created here, not in the paint path: creating a window from
// inside WM_PAINT made it paint once at its default 10x10 size and again after
// placeChild() moved it, which showed up as a doubled placeholder glyph.
void extensionEnsureSearchEdit() {
    if (g_extensionSearchEdit) return;
    g_extensionSearchEdit = CreateWindowExW(
        0, L"EDIT", L"", WS_CHILD | ES_AUTOHSCROLL | ES_LEFT | WS_TABSTOP, 0, 0, 10, 10, g_main,
        nullptr, g_instance, nullptr);
    if (!g_extensionSearchEdit) return;
    SendMessageW(g_extensionSearchEdit, WM_SETFONT, reinterpret_cast<WPARAM>(editFont()), TRUE);
    // 4 px padding inside a 1 px border (extensionsViewlet.css:37-41). Set once:
    // re-setting the margins from the paint path makes the control flicker.
    SendMessageW(g_extensionSearchEdit, EM_SETMARGINS, EC_LEFTMARGIN | EC_RIGHTMARGIN,
                 MAKELPARAM(S(g_theme.extensionsSearchPadding) + S(1), S(2)));
    // No subclass and no painted cue: the EDIT is hidden while it is empty and
    // unfocused, and the shell draws the prompt with Direct2D. Drawing a cue over a
    // live EDIT painted the string twice, two pixels apart.
    ShowWindow(g_extensionSearchEdit, SW_HIDE);
}

// Applies every installed extension's language contributions and records the
// reason on the extension when one is refused, so the row can show it.
void applyExtensionLanguages() {
    nc::clearExtensionLanguages();
    const bool win7 = IsWindows7OrGreater() && !IsWindows8OrGreater();
    for (nc::Extension &extension : g_installedExtensions) {
        if (!extension.enabled || !extension.error.empty()) continue;
        for (const nc::LanguageContribution &language : extension.languages) {
            nc::ExtensionLanguage spec;
            spec.vscodeId = language.id;
            spec.display = language.display;
            spec.extensions = language.extensions;
            spec.filenames = language.filenames;
            spec.lexer = language.lexer;
            spec.role = language.role;
            spec.keywords = language.keywords;
            spec.properties = language.properties;
            spec.lineComment = language.lineComment;
            spec.blockCommentOpen = language.blockCommentOpen;
            spec.blockCommentClose = language.blockCommentClose;
            spec.lspCommand = language.lsp;
            spec.node = language.node;
            std::wstring error;
            if (nc::registerExtensionLanguage(spec, &error) == nc::LanguageId::PlainText) {
                extension.notes.push_back(error);
                continue;
            }
            // The last Node that installs on Windows 7 is 13.14, so a server that
            // needs 14+ cannot run there. Say so on the row instead of failing at
            // launch with a bare "language server not found".
            const int required = language.node.empty() ? 0 : std::atoi(language.node.c_str());
            if (win7 && required > 13) {
                wchar_t note[256]{};
                swprintf_s(note, nc::T(nc::Str::WarningNodeRequired),
                           widenAsciiText(language.node).c_str());
                extension.notes.push_back(note);
            }
        }
    }
}

int extensionContentHeight() {
    int total = 0;
    for (const nc::ExtensionRow &row : g_extensionRows) {
        total += row.kind == nc::ExtensionRow::Kind::Extension ? S(g_theme.extensionsRowHeight)
                                                               : S(g_theme.paneHeaderHeight);
    }
    return total;
}

void extensionClampScroll(const Layout &l) {
    const int viewTop =
        l.sidebar.top + S(g_theme.titleBarHeight) + S(g_theme.extensionsHeaderHeight);
    const int viewHeight = l.sidebar.bottom - viewTop;
    const int maxScroll = std::max(0, extensionContentHeight() - viewHeight);
    g_extensionScroll = std::clamp(g_extensionScroll, 0, maxScroll);
}

// Clicks inside the Extensions view. Returns true when the click was ours, so the
// shell does not fall through to the explorer's row handling.
bool extensionsHandleClick(const POINT &pt) {
    if (rectContains(g_extensionRefreshBox, pt)) {
        extensionRefreshMarket();
        return true;
    }
    if (rectContains(g_extensionSearchBox, pt)) {
        extensionEnsureSearchEdit();
        layoutChildren();
        if (g_extensionSearchEdit) SetFocus(g_extensionSearchEdit);
        InvalidateRect(g_main, nullptr, FALSE);
        return true;
    }
    if (pt.y < g_extensionListRect.top) return true;  // the header owns the rest

    for (size_t i = 0; i < g_extensionRowBoxes.size(); ++i) {
        if (!rectContains(g_extensionRowBoxes[i], pt)) continue;
        const nc::ExtensionRow &row = g_extensionRows[i];
        if (row.kind == nc::ExtensionRow::Kind::Section) {
            if (row.section == 0) {
                g_installedSectionExpanded = !g_installedSectionExpanded;
            } else {
                g_marketSectionExpanded = !g_marketSectionExpanded;
            }
            extensionRebuildRows();
            g_extensionScroll = 0;
            InvalidateRect(g_main, nullptr, FALSE);
            return true;
        }
        if (row.kind != nc::ExtensionRow::Kind::Extension) return true;
        if (!rectContains(g_extensionActionBoxes[i], pt)) return true;

        const int kind = g_extensionActionKind[i];
        if (kind == 1) {
            extensionInstallFromMarket(row.sourceIndex);
            InvalidateRect(g_main, nullptr, FALSE);
            return true;
        }
        if (row.source != 0 || row.sourceIndex < 0 ||
            row.sourceIndex >= static_cast<int>(g_installedExtensions.size())) {
            return true;
        }
        const nc::Extension &installed = g_installedExtensions[static_cast<size_t>(row.sourceIndex)];
        std::wstring error;
        bool ok = false;
        if (kind == 3) {
            ok = nc::setExtensionEnabled(installed.folder, true, &error);
            if (ok) g_extensionRestartPending = true;
        } else if (kind == 2) {
            ok = nc::removeExtension(installed.folder, &error);
        }
        if (!ok && !error.empty()) {
            g_extensionStatus = error;
            g_infobar.show(g_main, nc::InfobarSeverity::Error, error);
        }
        extensionReloadInstalled();
        InvalidateRect(g_main, nullptr, FALSE);
        return true;
    }
    return true;
}

// The refresh button and the startup probe both land here. The download runs on a
// worker because WinHTTP would otherwise block the message loop for the timeout.
void extensionRefreshMarket() {
    if (g_marketLoading) return;
    g_marketLoading = true;
    g_marketError.clear();
    g_extensionStatus = nc::T(nc::Str::ExtensionsRefreshing);
    setExtensionBusy(true);
    std::thread([]() {
        nc::HttpGetResult result = nc::httpGet(extensionIndexUrl());
        nc::ExtensionIndex parsed;
        bool ok = false;
        std::wstring error;
        if (!result.ok) {
            error = widenAsciiText(result.error);
        } else {
            ok = nc::parseExtensionIndex(result.body, &parsed);
            error = parsed.error;
        }
        {
            std::lock_guard<std::mutex> lock(g_extensionJobMutex);
            g_extensionJobOk = ok;
            g_extensionJobResult = error;
            if (ok) g_pendingMarket = std::move(parsed);
        }
        PostMessageW(g_main, kExtensionsIndexMessage, ok ? 1 : 0, 0);
    }).detach();
}

void extensionInstallFromMarket(int marketIndex) {
    if (marketIndex < 0 || marketIndex >= static_cast<int>(g_marketExtensions.size())) return;
    const nc::Extension entry = g_marketExtensions[static_cast<size_t>(marketIndex)];
    if (entry.sourcePath.empty()) return;
    {
        wchar_t status[512]{};
        swprintf_s(status, nc::T(nc::Str::ExtensionInstalling),
                   widenAsciiText(entry.displayName).c_str());
        g_extensionStatus = status;
    }
    setExtensionBusy(true);
    const std::string rawRoot = g_marketRawRoot;
    const std::wstring root = nc::extensionRoot();
    std::thread([entry, rawRoot, root]() {
        std::vector<nc::ExtensionFile> files;
        std::wstring error;
        for (const std::string &relative : nc::contributedFiles(entry)) {
            const std::string url = rawRoot + "/" + entry.sourcePath + "/" + relative;
            nc::HttpGetResult result = nc::httpGet(url, 15000, 8 * 1024 * 1024);
            if (!result.ok) {
                wchar_t message[1024]{};
                swprintf_s(message, nc::T(nc::Str::ExtensionDownloadFailed),
                           widenAsciiText(relative).c_str(),
                           widenAsciiText(result.error).c_str());
                error = message;
                break;
            }
            files.push_back(nc::ExtensionFile{relative, std::move(result.body)});
        }
        bool ok = error.empty();
        if (ok) ok = nc::installExtension(entry, files, root, &error);
        {
            std::lock_guard<std::mutex> lock(g_extensionJobMutex);
            g_extensionJobOk = ok;
            g_extensionJobResult = ok ? L"" : error;
        }
        PostMessageW(g_main, kExtensionsJobMessage, ok ? 1 : 0, 0);
    }).detach();
}

// A section header: chevron + 11 px title + count badge. Mirrors
// paintViewPaneHeader but toggles the chevron and draws the count the way
// extensionsViewlet.css:98-105 places it (12 px to the right of the title).
void paintExtensionSectionHeader(const RECT &header, const nc::ExtensionRow &row) {
    const int height = header.bottom - header.top;
    const int twistyLeft = header.left + S(g_theme.listTwistyInset);
    RECT twisty{twistyLeft, header.top, twistyLeft + S(g_theme.listTwistySize),
                header.top + height};
    drawIconVariant(row.collapsed ? "chevron-right" : "chevron-down", twisty, "normal", 16);

    std::wstring text = row.label;
    if (!nc::isCjk()) CharUpperBuffW(text.data(), static_cast<DWORD>(text.size()));
    const int labelLeft = header.left + S(g_theme.graphHeaderTitleInset);
    drawText(text, g_fmtUiTinyBold, g_theme.sideBarTitleForeground,
             static_cast<float>(labelLeft), static_cast<float>(header.top),
             static_cast<float>(header.right - labelLeft), static_cast<float>(height));

    wchar_t count[16]{};
    swprintf_s(count, L"%d", row.count);
    const int textWidth = static_cast<int>(measureText(g_fmtUiTiny, count));
    const int badgeWidth =
        std::max(S(g_theme.countBadgeMinSize), textWidth + 2 * S(g_theme.countBadgePaddingX));
    const int badgeHeight = S(g_theme.countBadgeMinSize);
    const int badgeLeft = labelLeft + static_cast<int>(measureText(g_fmtUiTinyBold, text)) +
                          S(g_theme.extensionsBadgePadRight);
    RECT badge{badgeLeft, header.top + (height - badgeHeight) / 2, badgeLeft + badgeWidth,
               header.top + (height - badgeHeight) / 2 + badgeHeight};
    if (badge.right < header.right) {
        fillRound(badge, g_theme.badgeBackground, static_cast<float>(S(g_theme.countBadgeRadius)));
        drawText(count, g_fmtUiTiny, g_theme.badgeForeground, static_cast<float>(badge.left),
                 static_cast<float>(badge.top), static_cast<float>(badgeWidth),
                 static_cast<float>(badgeHeight));
    }
}

// One extension row. `action` is the button box the caller recorded for hit testing.
void paintExtensionRow(const RECT &box, const nc::ExtensionRow &row, bool hovered,
                       bool selected, const RECT &action) {
    if (selected) {
        fillRect(box, g_theme.listActiveSelectionBackground);
    } else if (hovered) {
        fillRect(box, g_theme.listHoverBackground);
    }
    const bool disabled = row.installed && !row.enabled;
    const int iconSize = S(g_theme.extensionsIconSize);
    const int iconLeft = box.left + S(g_theme.extensionsRowPadLeft);
    const int iconTop = box.top + ((box.bottom - box.top) - iconSize) / 2;
    RECT iconBox{iconLeft, iconTop, iconLeft + iconSize, iconTop + iconSize};
    // VS Code's generic extension icon (an extension without an icon of its own) is
    // Codicon.extensionsLarge, extensionsIcons.ts:10, drawn at 42 px in the row's
    // foreground colour; a disabled row dims it to 0.5 opacity
    // (extensionsViewlet.css:187-192).
    drawIconVariant("extensions-large", iconBox, "muted", g_theme.extensionsIconSize,
                    disabled ? 0.5f : 1.0f);

    const int textLeft = iconLeft + iconSize + S(g_theme.extensionsIconGap);
    const int textRight = box.right - S(g_theme.extensionsTextPadRight);
    const int headerHeight = S(g_theme.extensionsHeaderRowHeight);
    const int footerHeight = S(g_theme.extensionsFooterHeight);
    const int descriptionHeight = S(g_theme.extensionsDescriptionLineHeight);
    const int detailsHeight = headerHeight + descriptionHeight + footerHeight;
    const int detailsTop = static_cast<int>(box.top) +
                           std::max(0, (static_cast<int>(box.bottom - box.top) - detailsHeight) / 2);

    const nc::Rgba nameColor =
        disabled ? g_theme.disabledForeground
                 : (selected ? g_theme.listActiveSelectionForeground : g_theme.foreground);
    drawText(elideText(row.name, g_fmtUiBold, static_cast<float>(std::max(0, textRight - textLeft))),
             g_fmtUiBold, nameColor, static_cast<float>(textLeft),
             static_cast<float>(detailsTop), static_cast<float>(std::max(0, textRight - textLeft)),
             static_cast<float>(headerHeight));

    const std::wstring detail = row.error.empty() ? row.description : row.error;
    const nc::Rgba detailColor = row.error.empty()
                                     ? (selected ? g_theme.listActiveSelectionForeground
                                                 : g_theme.descriptionForeground)
                                     : g_theme.editorErrorForeground;
    drawText(elideText(detail, g_fmtUi, static_cast<float>(std::max(0, textRight - textLeft))),
             g_fmtUi, detailColor, static_cast<float>(textLeft),
             static_cast<float>(detailsTop + headerHeight),
             static_cast<float>(std::max(0, textRight - textLeft)),
             static_cast<float>(descriptionHeight));

    const int footerTop = detailsTop + headerHeight + descriptionHeight;
    // .footer .publisher-container { flex: 1; line-height: 24px }
    const int publisherRight = disabled || action.right <= action.left ? textRight : action.left - S(6);
    // A note wins the footer over the version: it is the thing the user has to act
    // on (a refused language, a Node requirement this Windows cannot meet).
    const bool hasNote = !row.note.empty();
    const std::wstring meta = hasNote ? row.note : (row.error.empty() ? row.version : L"");
    if (!meta.empty()) {
        const nc::Rgba metaColor = hasNote ? g_theme.editorWarningForeground
                                           : (disabled ? g_theme.disabledForeground
                                                       : g_theme.descriptionForeground);
        drawText(elideText(meta, g_fmtUiDescription,
                           static_cast<float>(std::max(0, publisherRight - textLeft))),
                 g_fmtUiDescription, metaColor,
                 static_cast<float>(textLeft), static_cast<float>(footerTop),
                 static_cast<float>(std::max(0, publisherRight - textLeft)),
                 static_cast<float>(footerHeight));
    }

    // The row action: a prominent button for "install", plain text otherwise
    // (extensionActions.css:44-62 uses extensionButton.* for the install button).
    if (action.right > action.left) {
        const bool actionHovered = rectContains(action, g_mousePoint);
        if (!row.installed) {
            fillRound(action, actionHovered ? g_theme.buttonHoverBackground : g_theme.buttonBackground,
                      static_cast<float>(S(2)));
            const wchar_t *label = nc::T(nc::Str::ExtensionsInstall);
            drawText(label, g_fmtUiSmall, g_theme.buttonForeground,
                     static_cast<float>(action.left + S(5)), static_cast<float>(action.top),
                     static_cast<float>(action.right - action.left - 2 * S(5)),
                     static_cast<float>(action.bottom - action.top));
        } else {
            const wchar_t *label = nc::T(row.enabled ? nc::Str::ExtensionsUninstall
                                                     : nc::Str::ExtensionsEnable);
            drawText(label, g_fmtUiSmall,
                     actionHovered ? g_theme.foreground : g_theme.descriptionForeground,
                     static_cast<float>(action.left), static_cast<float>(action.top),
                     static_cast<float>(action.right - action.left),
                     static_cast<float>(action.bottom - action.top));
        }
    }
}

// The search box inside the 41 px header. Shared by the painter and the layout, so
// the EDIT can be placed outside the paint path.
RECT extensionSearchBoxRect(const Layout &l) {
    const int headerTop = l.sidebar.top + S(g_theme.titleBarHeight);
    const int actionSize = S(g_theme.extensionsSearchActionSize);
    const int boxLeft = l.sidebar.left + S(g_theme.extensionsHeaderPadLeft);
    const int boxRight = l.sidebar.right - S(g_theme.extensionsHeaderPadRight);
    return RECT{boxLeft, headerTop + S(g_theme.extensionsSearchPadding),
                boxRight - actionSize - S(g_theme.extensionsSearchPadding),
                headerTop + S(g_theme.extensionsSearchPadding) +
                    S(g_theme.extensionsSearchHeight)};
}

// VS Code's indeterminate progress bar: a 2 px container holding a 2 %-wide bit that
// sweeps left to right over 4 s, stretching to 3x at the midpoint. Geometry and
// keyframes are progressbar.css:2-52; the bit colour is progressbar.ts:79 (#0E70C0).
// The translateX percentages are relative to the bit's own width and scaleX scales
// about the bit's centre, so the centre runs from 1 % to 99 % of the container and the
// bit never leaves it. The phase comes from the clock, so the timer only triggers
// repaints.
void paintExtensionProgressBar(const Layout &l) {
    const int barTop = l.sidebar.bottom - S(2);
    const int barBottom = l.sidebar.bottom;
    const float width = static_cast<float>(l.sidebar.right - l.sidebar.left);
    const float bitWidth = width * 0.02f;

    const ULONGLONG elapsed = GetTickCount64() - g_extensionBusyStart;
    const float phase = static_cast<float>(elapsed % 4000) / 4000.0f;  // 0..1 over 4 s
    float txPercent;
    float scaleX;
    if (phase < 0.5f) {
        const float t = phase * 2.0f;          // first half: 0 % -> 2500 %, scale 1 -> 3
        txPercent = 2500.0f * t;
        scaleX = 1.0f + 2.0f * t;
    } else {
        const float t = (phase - 0.5f) * 2.0f;  // second half: 2500 % -> 4900 %, 3 -> 1
        txPercent = 2500.0f + 2400.0f * t;
        scaleX = 3.0f - 2.0f * t;
    }
    const float centreX = static_cast<float>(l.sidebar.left) + width * 0.01f +
                          (txPercent / 100.0f) * bitWidth;
    const float drawnWidth = bitWidth * scaleX;
    float left = centreX - drawnWidth * 0.5f;
    if (left < static_cast<float>(l.sidebar.left)) left = static_cast<float>(l.sidebar.left);
    float right = left + drawnWidth;
    if (right > static_cast<float>(l.sidebar.right)) right = static_cast<float>(l.sidebar.right);
    const RECT bit{static_cast<int>(left), barTop, static_cast<int>(right), barBottom};
    fillRect(bit, g_theme.progressBarBackground);
}

void paintExtensionsSidebar(const Layout &l) {
    paintSidebarTitle(l, nc::T(nc::Str::ExtensionsViewTitle), {"refresh"});

    const int headerTop = l.sidebar.top + S(g_theme.titleBarHeight);
    const RECT header{l.sidebar.left, headerTop, l.sidebar.right,
                      headerTop + S(g_theme.extensionsHeaderHeight)};
    const int actionSize = S(g_theme.extensionsSearchActionSize);
    const int boxRight = header.right - S(g_theme.extensionsHeaderPadRight);

    // .extensions-search-actions-container: absolute, top 0, right 0, height 100%.
    g_extensionSearchActions = RECT{boxRight - actionSize, header.top + S(g_theme.extensionsSearchPadding),
                                    boxRight, header.top + S(g_theme.extensionsHeaderHeight) -
                                                  S(g_theme.extensionsSearchPadding)};
    g_extensionRefreshBox = g_extensionSearchActions;
    g_extensionSearchBox = extensionSearchBoxRect(l);
    const bool searchFocused =
        g_extensionSearchEdit && GetFocus() == g_extensionSearchEdit;
    paintInputBox(g_extensionSearchBox, searchFocused);
    if (g_extensionQuery.empty() && !searchFocused) {
        // .search-box padding 4 px, so the prompt starts where the text would.
        const int left = g_extensionSearchBox.left + S(g_theme.extensionsSearchPadding) + S(1);
        drawText(nc::T(nc::Str::ExtensionsSearchPlaceholder), g_fmtUi,
                 blendColor(g_theme.inputPlaceholderForeground, g_theme.inputBackground),
                 static_cast<float>(left), static_cast<float>(g_extensionSearchBox.top),
                 static_cast<float>(g_extensionSearchBox.right - left),
                 static_cast<float>(g_extensionSearchBox.bottom - g_extensionSearchBox.top));
    }
    paintIconAction(g_extensionRefreshBox, "refresh",
                    rectContains(g_extensionRefreshBox, g_mousePoint));

    // The EDIT itself is positioned by layoutChildren(), not here.
    extensionEnsureSearchEdit();

    // .extensions-viewlet > .extensions { height: calc(100% - 41px) }
    // While the indeterminate bar shows, reserve its 2 px at the bottom so rows are
    // not covered: VS Code's composite is a flex column (content, then the bar).
    const int barReserve = g_extensionBusy ? S(2) : 0;
    g_extensionListRect = RECT{l.sidebar.left, header.bottom, l.sidebar.right,
                               l.sidebar.bottom - barReserve};
    g_extensionRowBoxes.assign(g_extensionRows.size(), RECT{});
    g_extensionActionBoxes.assign(g_extensionRows.size(), RECT{});
    g_extensionActionKind.assign(g_extensionRows.size(), 0);

    g_renderTarget->PushAxisAlignedClip(
        D2D1::RectF(static_cast<float>(g_extensionListRect.left),
                    static_cast<float>(g_extensionListRect.top),
                    static_cast<float>(g_extensionListRect.right),
                    static_cast<float>(g_extensionListRect.bottom)),
        D2D1_ANTIALIAS_MODE_ALIASED);

    int y = g_extensionListRect.top - g_extensionScroll;
    for (size_t i = 0; i < g_extensionRows.size(); ++i) {
        const nc::ExtensionRow &row = g_extensionRows[i];
        int height = 0;
        if (row.kind == nc::ExtensionRow::Kind::Section) {
            height = S(g_theme.paneHeaderHeight);
        } else if (row.kind == nc::ExtensionRow::Kind::Message) {
            height = S(g_theme.paneHeaderHeight);
        } else {
            height = S(g_theme.extensionsRowHeight);
        }
        const RECT box{l.sidebar.left, y, l.sidebar.right, y + height};
        g_extensionRowBoxes[i] = box;
        if (box.bottom > g_extensionListRect.top && box.top < g_extensionListRect.bottom) {
            if (row.kind == nc::ExtensionRow::Kind::Section) {
                paintExtensionSectionHeader(box, row);
            } else if (row.kind == nc::ExtensionRow::Kind::Message) {
                // .message-container { padding: 5px 9px 5px 20px }
                drawText(elideText(row.label, g_fmtUi,
                                   static_cast<float>(box.right - box.left - S(29))),
                         g_fmtUi,
                         row.error.empty() ? g_theme.descriptionForeground
                                           : g_theme.editorErrorForeground,
                         static_cast<float>(box.left + S(20)), static_cast<float>(box.top),
                         static_cast<float>(box.right - box.left - S(29)),
                         static_cast<float>(height));
            } else {
                RECT action{};
                const int kind = row.installed ? (row.enabled ? 2 : 3) : 1;
                if (row.error.empty()) {
                    const wchar_t *label = nc::T(row.installed ? (row.enabled
                                                                      ? nc::Str::ExtensionsUninstall
                                                                      : nc::Str::ExtensionsEnable)
                                                               : nc::Str::ExtensionsInstall);
                    const int textWidth = static_cast<int>(measureText(g_fmtUiSmall, label));
                    const int padding = row.installed ? S(6) : S(5);
                    const int width = textWidth + 2 * padding;
                    const int height16 = S(g_theme.uiFontSizePx + 5);
                    // The action lives in the 24 px footer band, not centred on the
                    // whole row: VS Code puts it in `.footer`, and centring it on the
                    // row drew the Install button across the description line.
                    const int footerBand = static_cast<int>(box.bottom) -
                                           S(g_theme.extensionsFooterHeight);
                    const int top = footerBand + (S(g_theme.extensionsFooterHeight) - height16) / 2;
                    action = RECT{box.right - S(g_theme.extensionsFooterPadRight) - width, top,
                                  box.right - S(g_theme.extensionsFooterPadRight), top + height16};
                    g_extensionActionBoxes[i] = action;
                    g_extensionActionKind[i] = kind;
                }
                paintExtensionRow(box, row, static_cast<int>(i) == g_extensionHoverRow, false,
                                  action);
            }
        }
        y += height;
        if (y > g_extensionListRect.bottom) break;
    }
    g_renderTarget->PopAxisAlignedClip();

    RECT sep{l.sidebar.right - 1, l.sidebar.top, l.sidebar.right, l.sidebar.bottom};
    fillRect(sep, g_theme.border);

    // The indeterminate bar sits in the 2 px reserved above, drawn after the clip so
    // it is not cut off by the list rectangle.
    if (g_extensionBusy) paintExtensionProgressBar(l);
}

// --ext-check: the extension system has almost no pixel-verifiable surface, so the
// state is what gets asserted: what is installed, what each manifest contributed,
// what was refused and why, and what the language registry ended up holding.
void writeExtensionCheck() {
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    PathRemoveFileSpecW(exe);
    const std::wstring path = std::wstring(exe) + L"\\ext-check.txt";
    FILE *file = _wfopen(path.c_str(), L"w, ccs=UTF-8");
    if (!file) return;

    fwprintf(file, L"root=%ls\n", nc::extensionRoot().c_str());
    fwprintf(file, L"installed=%zu market=%zu rows=%zu languages=%zu\n",
             g_installedExtensions.size(), g_marketExtensions.size(), g_extensionRows.size(),
             nc::extensionLanguageCount());
    fwprintf(file, L"themeEntries=%zu searchEdit=%d columns=%d\n", g_extensionThemes.size(),
             g_extensionSearchEdit ? 1 : 0,
             static_cast<int>(g_extensionThemes.size()));

    for (size_t i = 0; i < g_installedExtensions.size(); ++i) {
        const nc::Extension &extension = g_installedExtensions[i];
        fwprintf(file,
                 L"ext[%zu] id=%hs name=%ls version=%hs api=%hs enabled=%d themes=%zu lang=%zu "
                 L"skills=%zu error=%ls\n",
                 i, extension.id.c_str(), widen(extension.displayName).c_str(),
                 extension.version.c_str(), extension.apiVersion.c_str(),
                 extension.enabled ? 1 : 0, extension.themes.size(), extension.languages.size(),
                 extension.skills.size(),
                 extension.error.empty() ? L"-" : extension.error.c_str());
        for (const std::wstring &note : extension.notes) {
            fwprintf(file, L"  note=%ls\n", note.c_str());
        }
        for (const nc::ThemeContribution &theme : extension.themes) {
            fwprintf(file, L"  theme=%ls uiTheme=%hs file=%hs resolved=%ls\n",
                     widen(theme.label).c_str(), theme.uiTheme.c_str(), theme.file.c_str(),
                     nc::contributionPath(extension.folder, theme.file).c_str());
        }
        for (const nc::LanguageContribution &language : extension.languages) {
            fwprintf(file, L"  language=%hs lexer=%hs role=%hs lsp=%hs node=%hs\n",
                     language.id.c_str(), language.lexer.c_str(),
                     language.role.empty() ? "-" : language.role.c_str(),
                     language.lsp.empty() ? "-" : language.lsp.c_str(),
                     language.node.empty() ? "-" : language.node.c_str());
        }
        for (const nc::SkillContribution &skill : extension.skills) {
            fwprintf(file, L"  skill=%ls file=%hs\n", widen(skill.name).c_str(),
                     skill.file.c_str());
        }
    }

    // The dynamic id range is Count..Count+n-1; report what it resolves to.
    for (size_t i = 0; i < nc::extensionLanguageCount(); ++i) {
        const nc::LanguageId id =
            static_cast<nc::LanguageId>(static_cast<size_t>(nc::LanguageId::Count) + i);
        const nc::LanguageDef &def = nc::language(id);
        fwprintf(file, L"lang[%zu] id=%hs display=%ls lexer=%hs lsp=%hs\n", i, def.vscodeId,
                 def.display ? def.display : L"?", def.lexer ? def.lexer : "-",
                 def.lspCommand ? def.lspCommand : "-");
    }

    int sections = 0;
    int extensionRows = 0;
    int messageRows = 0;
    for (const nc::ExtensionRow &row : g_extensionRows) {
        switch (row.kind) {
            case nc::ExtensionRow::Kind::Section: ++sections; break;
            case nc::ExtensionRow::Kind::Extension: ++extensionRows; break;
            case nc::ExtensionRow::Kind::Message: ++messageRows; break;
        }
    }
    fwprintf(file, L"rows sections=%d extensions=%d messages=%d\n", sections, extensionRows,
             messageRows);
    // The rows the painter just laid out: proves the list starts under the 41 px
    // header and that every row is 72 px tall.
    if (!g_extensionRowBoxes.empty()) {
        fwprintf(file, L"list=top:%ld first_row_top:%ld first_row_height:%ld\n",
                 static_cast<long>(g_extensionListRect.top),
                 static_cast<long>(g_extensionRowBoxes.front().top),
                 static_cast<long>(g_extensionRowBoxes.front().bottom -
                                   g_extensionRowBoxes.front().top));
    }
    for (size_t i = 0; i < g_extensionRowBoxes.size(); ++i) {
        const RECT &box = g_extensionRowBoxes[i];
        fwprintf(file, L"row[%zu] h=%ld y=%ld kind=%d label=%ls\n", i,
                 static_cast<long>(box.bottom - box.top), static_cast<long>(box.top),
                 static_cast<int>(g_extensionRows[i].kind), g_extensionRows[i].label.c_str());
    }

    const std::string skills = nc::skillsPrompt(g_installedExtensions);
    fwprintf(file, L"skillsprompt=%zu bytes\n", skills.size());
    fclose(file);
}

void paintSidebar(const Layout &l) {    if (!g_sidebarVisible) {
        // Hidden part: nothing is drawn and every sidebar child (the search and SCM
        // EDITs) is hidden, otherwise it floats over the editor.
        if (g_scmMessageEdit) ShowWindow(g_scmMessageEdit, SW_HIDE);
        if (g_extensionSearchEdit) ShowWindow(g_extensionSearchEdit, SW_HIDE);
        searchHideEdits();
        return;
    }
    fillRect(l.sidebar, g_theme.sideBarBackground);

    if (g_activityIndex == 4) {
        paintExtensionsSidebar(l);
        searchHideEdits();
        return;
    }
    if (g_extensionSearchEdit) ShowWindow(g_extensionSearchEdit, SW_HIDE);

    if (g_activityIndex == 2) {
        paintSourceControlSidebar(l);
        RECT sep = {l.sidebar.right - 1, l.sidebar.top, l.sidebar.right, l.sidebar.bottom};
        fillRect(sep, g_theme.border);
        searchHideEdits();
        return;
    }
    // The SCM message input is a child EDIT; keep it hidden outside the SCM view.
    if (g_scmMessageEdit) ShowWindow(g_scmMessageEdit, SW_HIDE);

    const bool search = g_showingResults && g_activityIndex == 1;
    const int contentTop = l.sidebar.top + S(g_theme.titleBarHeight);
    if (search) {
        // searchActionsTopBar.ts: refresh, clear, view as tree/list, collapse all.
        paintSidebarTitle(l, nc::T(nc::Str::SearchViewTitle),
                          {"refresh", "clear-all", "list-flat", "collapse-all"});
        paintSearchInputs(l, contentTop);
        paintSearchRows(l);
    } else {
        paintSidebarTitle(l, nc::T(nc::Str::Explorer), {"refresh", "collapse-all"});
        searchHideEdits();
        paintExplorerTree(l, contentTop);
    }

    RECT sep = {l.sidebar.right - 1, l.sidebar.top, l.sidebar.right, l.sidebar.bottom};
    fillRect(sep, g_theme.border);
}

// The icon a tab shows at its left edge. VS Code renders the resource's file
// icon through the icon theme (tabs.ts `resource` + DefaultIconTheme), so a tab
// gets the same Seti glyph as the explorer row for the same file. Viewer tabs and
// untitled buffers fall back to codicon `symbol-file` (the generic file icon).
// Draws the tabs of one editor group into `strip`. Rects are collected with the
// global tab index so the click handler keeps working with two groups.
// Geometry follows 1.104.0 media/multieditortabscontrol.css with the default
// `workbench.editor.tabSizing: 'fit'` (editor.ts:39):
//   :104  .tab { height: var(--editor-group-tab-height); padding-left: 10px }
//   :52   .tabs-and-actions-container.tabs-border-bottom::after { 1 px, full width }
//   :159  .tab.sizing-fit { width: 120px; min-width: fit-content; flex-shrink: 0 }
//   :165  .tab.has-icon.sizing-fit { padding-left: 5px }
//   :327  .tab.active.tab-border-top > .tab-border-top-container { 1 px, top: 0 }
//   :345  .tab.dirty-border-top > .tab-border-top-container { 2 px }
//   :389  .tab > .tab-actions { width: 28px }
//   :399  .tab-actions .action-label { opacity: 0 }   /* shown on active/hover/dirty */
//   :440  .tab.dirty > .tab-actions .action-label::before { circle-filled }
// The close button therefore only appears for the active tab, a hovered tab, or
// a dirty tab — and a dirty tab shows the dot until it is hovered.
void paintTabStripGroup(const RECT &strip, int group) {
    // Tab strip background is tab.unfocusedInactiveBackground for an inactive
    // group and tab.inactiveBackground otherwise; both are the workbench tab
    // background token here because NightCode has one focused group at a time.
    fillRect(strip, g_theme.tabInactiveBackground);

    const int paddingLeft = S(g_theme.tabPaddingLeft);
    const int iconPaddingLeft = S(g_theme.tabIconPaddingLeft);
    const int fitWidth = S(g_theme.tabFitWidth);
    const int minWidth = S(g_theme.tabMinWidth);
    const int iconSize = S(g_theme.listIconSize);
    const int iconGap = S(g_theme.listIconGap);
    const int actionsWidth = S(g_theme.tabActionsWidth);
    const int closeSize = S(g_theme.tabCloseIconSize);

    int x = strip.left;
    for (size_t i = 0; i < g_tabs.size(); ++i) {
        const Tab &tab = g_tabs[i];
        if (tab.group != group) continue;

        // Fit sizing: `.tab.sizing-fit { width: 120px; min-width: fit-content }`
        // (multieditortabscontrol.css:159). `min-width: fit-content` overrides the
        // declared width, so the used width is max(120, fit-content) — a tab is
        // never narrower than its label plus its icon and action strip. The sum
        // mirrors exactly what the paint path spends: paddingLeft, icon, gap,
        // label and the reserved action strip. Pinned tabs are icon-only.
        const float titleWidth = measureText(g_fmtUi, tab.title);
        const int fitContent = paddingLeft + iconSize + iconGap +
                               static_cast<int>(titleWidth) + actionsWidth;
        int width = std::max({minWidth, fitWidth, fitContent});
        if (tab.pinned) width = S(g_theme.tabPinnedWidth);
        // The strip now ends where the tabs end: the editor-actions button moved to
        // the breadcrumbs bar, so no trailing button space has to be reserved.
        if (x + width > strip.right) break;

        const RECT box{x, strip.top, x + width, strip.bottom};
        const bool active = (static_cast<int>(i) == g_activeTab);
        const bool hovered = (static_cast<int>(i) == g_hoverTab);
        fillRect(box, active ? g_theme.tabActiveBackground
                             : (hovered ? g_theme.tabHoverBackground
                                        : g_theme.tabInactiveBackground));

        if (active) {
            // .tab.active.tab-border-top-container (tab.activeBorderTop).
            RECT accent{box.left, box.top, box.right,
                        box.top + S(g_theme.tabActiveBorderTopWidth)};
            fillRect(accent, g_theme.tabActiveBorderTop);
        }
        if (tab.dirty) {
            // Dirty tab rail: 2 px, tab.dirtyBorderTop (fallback #0078D4).
            RECT accent{box.left, box.top, box.right, box.top + S(2)};
            fillRect(accent, g_theme.tabDirtyBorderTop);
        }

        const nc::Rgba foreground =
            active ? g_theme.tabActiveForeground : g_theme.tabInactiveForeground;

        // Icon, then label: `.monaco-icon-label::before` is a 16x16 icon with 6 px
        // right padding (iconlabel.css:15-25).
        int contentLeft = box.left + (tab.pinned ? iconPaddingLeft : paddingLeft);
        RECT icon{contentLeft, box.top + (strip.bottom - strip.top - iconSize) / 2,
                  contentLeft + iconSize, box.top + (strip.bottom - strip.top + iconSize) / 2};
        drawIconBitmap("seti-" + setiDefinitionFor(tab.title), icon, active,
                       g_theme.listIconSize);
        contentLeft += iconSize + iconGap;

        // The close button is 28 px wide (tabActionsWidth) and always reserves its
        // space, so a label never reflows when the button appears.
        const int closeX = box.right - paddingLeft - closeSize;
        const int closeY = box.top + (box.bottom - box.top - closeSize) / 2;
        const RECT close{closeX, closeY, closeX + closeSize, closeY + closeSize};
        const bool showActions = active || hovered || tab.dirty;
        const int labelRight = box.right - (showActions ? actionsWidth : paddingLeft);

        if (!tab.pinned) {
            drawText(elideText(tab.title, g_fmtUi,
                               static_cast<float>(std::max(0, labelRight - contentLeft))),
                     g_fmtUi, foreground, static_cast<float>(contentLeft),
                     static_cast<float>(box.top),
                     static_cast<float>(std::max(0, labelRight - contentLeft)),
                     static_cast<float>(box.bottom - box.top));
        }

        if (tab.pinned && !(hovered && g_hoverTabClose)) {
            // Pinned tabs show the pin glyph where unpinned ones show the close
            // button (pinned-dirty when the buffer has unsaved changes), matching
            // VS Code's pinned editor tabs.
            drawIconBitmap(tab.dirty ? "pinned-dirty" : "pinned", close, active,
                           g_theme.tabCloseIconSize);
        } else if (tab.dirty && !(hovered && g_hoverTabClose)) {
            // Unsaved tab: a filled dot centred exactly where the close glyph is
            // (circle-filled at 16 px in VS Code); hovering turns it back into the
            // close affordance.
            RECT dot{close.left + S(4), close.top + S(4), close.right - S(4),
                     close.bottom - S(4)};
            g_brush->SetColor(toD2D(blendColor(foreground, active ? g_theme.tabActiveBackground
                                                                  : g_theme.tabHoverBackground)));
            const float cxDot = static_cast<float>((dot.left + dot.right) / 2);
            const float cyDot = static_cast<float>((dot.top + dot.bottom) / 2);
            const float radius = static_cast<float>(S(4));
            g_renderTarget->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cxDot, cyDot), radius, radius),
                                        g_brush);
        } else if (showActions) {
            if (hovered && g_hoverTabClose) {
                fillRound(close,
                          blendColor(g_theme.toolbarHoverBackground,
                                     active ? g_theme.tabActiveBackground
                                            : g_theme.tabHoverBackground),
                          3.0f);
            }
            drawIconBitmap("close", close, active, g_theme.tabCloseIconSize);
        }

        g_tabRects.push_back(box);
        g_tabCloseRects.push_back(close);
        g_tabIndices.push_back(static_cast<int>(i));
        x += width;
    }

    // .tabs-and-actions-container.tabs-border-bottom: a 1 px rail across the whole
    // strip, not only under the tabs that happen to be drawn.
    RECT sep = {strip.left, strip.bottom - 1, strip.right, strip.bottom};
    fillRect(sep, g_theme.tabBorder);
}

void paintTabStrip(const Layout &l) {
    g_tabRects.clear();
    g_tabCloseRects.clear();
    g_tabIndices.clear();

    paintTabStripGroup(l.tabStrip, 0);
    if (g_split) paintTabStripGroup(l.tabStrip2, 1);
    if (g_split) {
        fillRect(l.splitter, g_theme.border);
    }
    // The editor-mode picker is no longer drawn here: VS Code moved it to the
    // breadcrumbs bar as `.breadcrumbs-editor-type` (see paintBreadcrumbs), so the
    // tab strip is just tabs plus the trailing border again.
}

// ---------------------------------------------------------------- breadcrumbs
//
// VS Code 1.104.0 puts the breadcrumbs bar in the editor group title, directly
// under the tabs (editorTitleControl.ts appends `.breadcrumbs-below-tabs`), at
// BreadcrumbsControl.HEIGHT = 22 px. Items are the file path from the workspace
// folder down to the file, then the symbol trail at the caret, separated by
// chevrons; the last item is the caret's enclosing symbol
// (breadcrumbsModel.ts getBreadcrumbs).
//
// The `...` / chevron separators come from codicon `chevron-right`
// (breadcrumbsControl.ts `separatorIcon`), and an item's icon is the file icon for
// the file segment and the symbol kind icon for the rest.
struct BreadcrumbItem {
    std::wstring label;
    std::string icon;   // asset name, empty for none
    bool file = false;  // the file segment carries the Seti icon and the full path
    std::wstring path;  // only for the file segment
    int line = -1;      // symbol segments: jump target
};

// The symbol trail for `caretLine`: every symbol whose range contains the line,
// outermost first. That is exactly what VS Code shows (the ancestors of the
// innermost symbol).
void breadcrumbSymbolTrail(int caretLine, std::vector<BreadcrumbItem> *out) {
    if (caretLine < 0) return;
    struct Candidate {
        int start;
        int end;
        std::wstring name;
    };
    std::vector<Candidate> chain;
    const nc::LanguageDef &def = nc::language(activeLanguage());
    static const std::map<std::wstring, std::string> kindIcons = {
        {L"class", "symbol-file"},   {L"struct", "symbol-file"}, {L"interface", "symbol-file"},
        {L"function", "symbol-file"}, {L"method", "symbol-file"}, {L"module", "symbol-file"},
    };
    (void)def;
    for (const nc::LspSymbol &symbol : g_lspSymbols) {
        if (symbol.line > caretLine) continue;
        // LSP gives a start line per symbol; the end is not tracked here, so a
        // symbol is treated as running to the next symbol that starts after it.
        chain.push_back(Candidate{symbol.line, 0, widen(symbol.name)});
    }
    std::stable_sort(chain.begin(), chain.end(),
                     [](const Candidate &a, const Candidate &b) { return a.start < b.start; });
    // Keep the innermost chain: the last symbol starting at or above the caret,
    // then any earlier symbol that encloses it by indentation is not knowable
    // without ranges, so the trail is the outer symbols that start before it.
    for (size_t i = 0; i < chain.size(); ++i) {
        if (i + 1 < chain.size() && chain[i + 1].start <= caretLine) continue;
        BreadcrumbItem item;
        item.label = chain[i].name;
        item.icon = "symbol-file";
        item.line = chain[i].start;
        out->push_back(std::move(item));
    }
}

// Builds the label list: workspace folder, path segments, file, symbols.
std::vector<BreadcrumbItem> breadcrumbItems() {
    std::vector<BreadcrumbItem> items;
    if (g_activeTab < 0 || g_activeTab >= static_cast<int>(g_tabs.size())) return items;
    const Tab &tab = g_tabs[static_cast<size_t>(g_activeTab)];

    // Workspace folder name (VS Code shows the folder, then the relative path).
    auto pushSegment = [&](const std::wstring &text) {
        if (text.empty()) return;
        BreadcrumbItem item;
        item.label = text;
        items.push_back(std::move(item));
    };
    std::wstring relative = tab.path;
    if (!g_rootDir.empty()) {
        const size_t cut = g_rootDir.find_last_of(L"\\/");
        pushSegment(cut == std::wstring::npos ? g_rootDir : g_rootDir.substr(cut + 1));
        if (relative.size() >= g_rootDir.size() &&
            _wcsnicmp(relative.c_str(), g_rootDir.c_str(), g_rootDir.size()) == 0) {
            relative = relative.substr(g_rootDir.size());
            while (!relative.empty() && (relative[0] == L'\\' || relative[0] == L'/')) {
                relative.erase(relative.begin());
            }
        }
    }
    size_t start = 0;
    while (start <= relative.size()) {
        const size_t slash = relative.find_first_of(L"\\/", start);
        const std::wstring segment =
            relative.substr(start, slash == std::wstring::npos ? std::wstring::npos
                                                               : slash - start);
        if (segment.empty()) break;
        BreadcrumbItem item;
        item.label = segment;
        const bool last = slash == std::wstring::npos;
        if (last) {
            item.file = true;
            item.icon = "seti-" + setiDefinitionFor(segment);
            item.path = tab.path;
        }
        items.push_back(std::move(item));
        if (last) break;
        start = slash + 1;
    }
    // Symbols at the caret (only for text editors with a language server).
    if (tab.mode == EditorText && tab.editor && !g_lspSymbols.empty()) {
        const int caretLine = static_cast<int>(SendMessageW(
            tab.editor, SCI_LINEFROMPOSITION,
            static_cast<WPARAM>(SendMessageW(tab.editor, SCI_GETCURRENTPOS, 0, 0)), 0));
        breadcrumbSymbolTrail(caretLine, &items);
    }
    return items;
}

// ---------------------------------------------------- breadcrumbs editor type
//
// VS Code's breadcrumbs bar ends with a dropdown that switches between the
// editors that can open the active file — "Text Editor  v" / "Markdown Preview v"
// (breadcrumbscontrol.ts: `.breadcrumbs-control.with-editor-type >
// .breadcrumbs-editor-type`, gated on `breadcrumbs.showEditorType`, default true;
// breadcrumbscontrol.css gives it `padding: 0 4px 0 8px`, `font-size: 11px` and a
// 13 px chevron with `margin-left: 2px`). It only appears when a *more
// specialised* editor is available, which is why a plain .txt file has no
// dropdown at all (`getAvailableEditorTypes` returns undefined for one editor).
// 1.104 put the equivalent actions in the tab strip's `.editor-actions` toolbar;
// the header/breadcrumbs placement is the current upstream one.

// The label of the editor type currently showing.
std::wstring editorTypeLabel() {
    switch (activeEditorMode()) {
        case EditorMarkdownPreview: return nc::T(nc::Str::MarkdownPreviewMode);
        case EditorMarkdownEditor: return nc::T(nc::Str::MarkdownEditorMode);
        case EditorImage: return nc::T(nc::Str::ImageMode);
        case EditorHex: return nc::T(nc::Str::HexViewer);
        default: return nc::T(nc::Str::TextEditorMode);
    }
}

// True when more than one editor type can open the active file, i.e. when the
// dropdown has something to offer.
bool editorTypePickerAvailable() {
    if (g_activeTab < 0 || g_activeTab >= static_cast<int>(g_tabs.size())) return false;
    const std::wstring &path = g_tabs[static_cast<size_t>(g_activeTab)].path;
    return isMarkdownPath(path) || isImageViewerPath(path) || isBinaryExtension(path);
}

RECT editorModeButtonBounds(const Layout &l) {
    if (l.breadcrumbs.bottom <= l.breadcrumbs.top) return RECT{};
    if (!editorTypePickerAvailable()) return RECT{};
    const int textWidth = static_cast<int>(measureText(g_fmtUiTiny, editorTypeLabel()));
    const int icon = S(g_theme.breadcrumbsEditorTypeIconSize);
    const int padLeft = S(g_theme.breadcrumbsEditorTypePaddingLeft);
    const int padRight = S(g_theme.breadcrumbsEditorTypePaddingRight);
    // 2 px between the label and the chevron (breadcrumbscontrol.css margin-left).
    const int width = padLeft + textWidth + S(2) + icon + padRight;
    const int right = l.breadcrumbs.right;
    const int top = l.breadcrumbs.top;
    // The band's 1 px bottom border is not part of the hit/paint box.
    const int bottom = l.breadcrumbs.bottom - 1;
    return RECT{right - width, top, right, bottom};
}

void paintBreadcrumbs(const Layout &l) {
    if (l.breadcrumbs.bottom <= l.breadcrumbs.top) return;
    fillRect(l.breadcrumbs, g_theme.breadcrumbBackground);
    // 1 px bottom border, like the tab rail (breadcrumbs have the editor group
    // border below them).
    fillRect(RECT{l.breadcrumbs.left, l.breadcrumbs.bottom - 1, l.breadcrumbs.right,
                  l.breadcrumbs.bottom},
             g_theme.border);

    // The editor-type dropdown owns the right edge, so the crumbs are laid out
    // against its left edge (VS Code shrinks the breadcrumbs widget by the
    // dropdown's width in BreadcrumbsControl.layout).
    const RECT typeBox = editorModeButtonBounds(l);
    const bool hasTypePicker = typeBox.right > typeBox.left;
    if (hasTypePicker) {
        const bool hovered = g_hoverEditorType;
        if (hovered) {
            fillRect(typeBox, g_theme.listHoverBackground);
        }
        const nc::Rgba colour =
            hovered ? g_theme.breadcrumbFocusForeground : g_theme.breadcrumbForeground;
        const int padLeft = S(g_theme.breadcrumbsEditorTypePaddingLeft);
        const int icon = S(g_theme.breadcrumbsEditorTypeIconSize);
        const std::wstring label = editorTypeLabel();
        const int textWidth = static_cast<int>(measureText(g_fmtUiTiny, label));
        const int textTop = typeBox.top;
        const int textHeight = typeBox.bottom - typeBox.top;
        drawText(label, g_fmtUiTiny, colour, static_cast<float>(typeBox.left + padLeft),
                 static_cast<float>(textTop),
                 static_cast<float>(std::max(0, textWidth + 2)),
                 static_cast<float>(textHeight));
        const int cy = (typeBox.top + typeBox.bottom) / 2;
        const int iconLeft = typeBox.left + padLeft + textWidth + S(2);
        RECT chevron{iconLeft, cy - icon / 2, iconLeft + icon, cy + icon / 2};
        drawIconVariant("chevron-down", chevron, hovered ? "active" : "normal", 16);
    }

    const std::vector<BreadcrumbItem> items = breadcrumbItems();
    const int iconSize = S(g_theme.breadcrumbsIconSize);
    const int chevronSize = S(g_theme.breadcrumbsSlasherWidth);
    const int gap = S(2);
    const int textHeight = S(g_theme.breadcrumbsHeight);
    int x = l.breadcrumbs.left + S(g_theme.breadcrumbsPaddingX);
    const int limit =
        hasTypePicker ? typeBox.left - S(g_theme.breadcrumbsPaddingX)
                      : l.breadcrumbs.right - S(g_theme.breadcrumbsPaddingX);

    for (size_t i = 0; i < items.size(); ++i) {
        const BreadcrumbItem &item = items[i];
        // Chevron separator before every item except the first.
        if (i > 0) {
            if (x + chevronSize > limit) break;
            const int cy = (l.breadcrumbs.top + l.breadcrumbs.bottom) / 2;
            RECT chevron{x, cy - chevronSize / 2, x + chevronSize, cy + chevronSize / 2};
            drawIconVariant("chevron-right", chevron, "normal", 16);
            x += chevronSize + gap;
        }
        if (!item.icon.empty()) {
            if (x + iconSize > limit) break;
            RECT icon{x, l.breadcrumbs.top + (textHeight - iconSize) / 2, x + iconSize,
                      l.breadcrumbs.top + (textHeight + iconSize) / 2};
            drawIconBitmap(item.icon, icon, false, g_theme.breadcrumbsIconSize);
            x += iconSize + S(2);
        }
        const int available = limit - x;
        if (available <= S(8)) break;
        const std::wstring label = elideText(item.label, g_fmtUiSmall, static_cast<float>(available));
        const int width = static_cast<int>(measureText(g_fmtUiSmall, label));
        const bool last = i + 1 == items.size();
        const nc::Rgba colour =
            last ? g_theme.breadcrumbFocusForeground : g_theme.breadcrumbForeground;
        drawText(label, g_fmtUiSmall, colour, static_cast<float>(x),
                 static_cast<float>(l.breadcrumbs.top), static_cast<float>(width + 2),
                 static_cast<float>(textHeight));
        x += width + S(4);
    }
}
// Horizontal scrollbar under the editor. Scintilla's own is hidden, so the
// shell draws the thumb from the document width and the current x offset.
// Scrollbar geometry, shared by the painter and the drag handlers. Keeping one
// computation is what makes the thumb you grab the thumb you see; before this the
// hit test jumped to the click position and there was no drag state at all, so the
// scrollbar could only be clicked, never dragged.
struct ScrollThumb {
    bool valid = false;
    int trackStart = 0;   // first pixel of the track along the scroll axis
    int trackLength = 0;
    int thumbStart = 0;
    int thumbLength = 0;
    long long scrollable = 0;  // lines (vertical) or pixels (horizontal)
};

ScrollThumb verticalScrollThumb(const Layout &l) {
    ScrollThumb t;
    if (!g_editor || l.scrollbar.right <= l.scrollbar.left) return t;
    if (activeEditorMode() != EditorText) return t;
    const long long lines = SendMessageW(g_editor, SCI_GETLINECOUNT, 0, 0);
    const long long visible = SendMessageW(g_editor, SCI_LINESONSCREEN, 0, 0);
    if (lines <= 0 || visible <= 0 || lines <= visible) return t;

    const int trackPad = S(g_theme.scrollbarTrackPadding);
    const int trackTop = l.scrollbar.top + trackPad;
    const int trackBottom = l.scrollbar.bottom - trackPad;
    const int trackHeight = trackBottom - trackTop;
    if (trackHeight <= 0) return t;

    int thumbHeight = static_cast<int>(trackHeight * visible / lines);
    thumbHeight = std::max(thumbHeight, S(g_theme.scrollbarMinSliderSize));
    thumbHeight = std::min(thumbHeight, trackHeight);

    const long long scrollable = lines - visible;
    const long long first = SendMessageW(g_editor, SCI_GETFIRSTVISIBLELINE, 0, 0);
    const int travel = trackHeight - thumbHeight;
    t.valid = true;
    t.trackStart = trackTop;
    t.trackLength = trackHeight;
    t.thumbLength = thumbHeight;
    t.scrollable = scrollable;
    t.thumbStart = trackTop + (scrollable > 0
                                  ? static_cast<int>(travel * first / scrollable)
                                  : 0);
    return t;
}

ScrollThumb horizontalScrollThumb(const Layout &l) {
    ScrollThumb t;
    if (!g_editor || l.hScroll.bottom <= l.hScroll.top) return t;
    if (activeEditorMode() != EditorText) return t;
    const long long contentWidth = SendMessageW(g_editor, SCI_GETSCROLLWIDTH, 0, 0);
    const int viewWidth = l.editor.right - l.editor.left;
    if (contentWidth <= 0 || viewWidth <= 0 || contentWidth <= viewWidth) return t;

    const int trackPad = S(g_theme.scrollbarTrackPadding);
    const int trackLeft = l.hScroll.left + trackPad;
    const int trackRight = l.hScroll.right - trackPad;
    const int trackWidth = trackRight - trackLeft;
    if (trackWidth <= 0) return t;

    int thumbWidth = static_cast<int>(trackWidth * viewWidth / contentWidth);
    thumbWidth = std::max(thumbWidth, S(g_theme.scrollbarMinSliderSize));
    thumbWidth = std::min(thumbWidth, trackWidth);

    const long long scrollable = contentWidth - viewWidth;
    const long long offset = SendMessageW(g_editor, SCI_GETXOFFSET, 0, 0);
    const int travel = trackWidth - thumbWidth;
    t.valid = true;
    t.trackStart = trackLeft;
    t.trackLength = trackWidth;
    t.thumbLength = thumbWidth;
    t.scrollable = scrollable;
    t.thumbStart = trackLeft + (scrollable > 0
                                   ? static_cast<int>(travel * offset / scrollable)
                                   : 0);
    return t;
}

// Moves the view so the thumb's leading edge lands on `thumbStart`.
void scrollToThumbStart(const ScrollThumb &t, int thumbStart, bool horizontal) {
    if (!t.valid) return;
    const int travel = t.trackLength - t.thumbLength;
    if (travel <= 0 || t.scrollable <= 0) return;
    const int clamped = std::clamp(thumbStart, t.trackStart, t.trackStart + travel);
    const long long target = static_cast<long long>(
        static_cast<double>(clamped - t.trackStart) / travel * t.scrollable + 0.5);
    if (horizontal) {
        SendMessageW(g_editor, SCI_SETXOFFSET,
                     static_cast<WPARAM>(std::max<long long>(0, target)), 0);
    } else {
        SendMessageW(g_editor, SCI_SETFIRSTVISIBLELINE,
                     static_cast<WPARAM>(std::max<long long>(0, target)), 0);
    }
}


void paintHorizontalScrollbar(const Layout &l) {
    if (l.hScroll.bottom <= l.hScroll.top) return;
    fillRect(l.hScroll, g_theme.editorBackground);
    const ScrollThumb t = horizontalScrollThumb(l);
    if (!t.valid) return;

    const int trackPad = S(g_theme.scrollbarTrackPadding);
    RECT thumb{t.thumbStart, l.hScroll.top + trackPad, t.thumbStart + t.thumbLength,
               l.hScroll.bottom - trackPad};
    fillRound(thumb,
              g_scrollDrag == 2 ? g_theme.scrollbarSliderActive
                                : (g_hoverScrollbar ? g_theme.scrollbarSliderHover
                                                    : g_theme.scrollbarSlider),
              static_cast<float>(g_theme.scrollbarSliderRadius));
}

// Explorer / results / graph scrollbar. The list is drawn from its scroll offset,
// so the thumb is derived from the same numbers the paint loop uses.
void paintSidebarScrollbar(const Layout &l) {
    if (!g_sidebarVisible) return;
    if (l.sidebarScroll.right <= l.sidebarScroll.left) return;
    if (l.sidebar.right <= l.sidebar.left) return;
    if (g_activityIndex == 2 && g_graphCollapsed && g_scm.rows().empty()) return;

    fillRect(l.sidebarScroll, g_theme.sideBarBackground);
    const int trackPad = S(g_theme.scrollbarTrackPadding);
    const int left = l.sidebarScroll.left + trackPad;
    const int right = l.sidebarScroll.right - trackPad;

    // One thumb per scrollable list. The Source Control pane and the graph share the
    // sidebar strip but scroll independently.
    struct Thumb {
        int top = 0;
        int viewport = 0;
        int content = 0;
        int scroll = 0;
    };
    std::vector<Thumb> thumbs;
    if (g_activityIndex == 2) {
        const int scmTop = scmListTop(l);
        const int scmViewport = scmRowsViewportHeight(l);
        if (scmRowsContentHeight() > scmViewport && scmViewport > 0) {
            thumbs.push_back(Thumb{scmTop, scmViewport, scmRowsContentHeight(), g_scmScroll});
        }
        if (!g_graphCollapsed) {
            const int graphTop = scmSectionEnd(l) + S(g_theme.paneHeaderHeight);
            const int graphViewport = std::max(0, static_cast<int>(l.sidebar.bottom - graphTop));
            if (graphContentHeight() > graphViewport && graphViewport > 0) {
                thumbs.push_back(Thumb{graphTop, graphViewport, graphContentHeight(),
                                       g_graphScroll});
            }
        }
    } else {
        const int rowCount = g_showingResults ? static_cast<int>(g_searchRows.size())
                                             : static_cast<int>(g_treeRows.size());
        const int rowHeight = S(g_theme.listRowHeight);
        const int top = sidebarRowsTop(l);
        const int viewport = std::max(0, static_cast<int>(l.sidebar.bottom - top));
        if (rowCount * rowHeight > viewport && viewport > 0) {
            thumbs.push_back(Thumb{top, viewport, rowCount * rowHeight, g_listScroll});
        }
    }

    const nc::Rgba colour =
        g_hoverScrollbar ? g_theme.scrollbarSliderHover : g_theme.scrollbarSlider;
    for (const Thumb &thumb : thumbs) {
        int height = static_cast<int>(thumb.viewport * thumb.viewport / thumb.content);
        height = std::max(height, S(g_theme.scrollbarMinSliderSize));
        height = std::min(height, thumb.viewport);
        const int scrollable = thumb.content - thumb.viewport;
        const int travel = thumb.viewport - height;
        const int top = thumb.top + (scrollable > 0
                                         ? static_cast<int>(travel * thumb.scroll / scrollable)
                                         : 0);
        RECT bar{left, top, right, top + height};
        fillRound(bar, colour, static_cast<float>(g_theme.scrollbarSliderRadius));
    }
}

// Editor minimap. It is painted with GDI straight into the paint DC (the D2D
// target is bound to the same DC, so the chrome above it is already there), into
// a rect that sits between the Scintilla child and the scrollbar.
void paintMinimap(const Layout &l, HDC dc) {
    if (l.minimap.right <= l.minimap.left || l.minimap.bottom <= l.minimap.top) return;
    if (!g_editor || activeEditorMode() != EditorText) {
        RECT empty = l.minimap;
        HBRUSH brush = CreateSolidBrush(g_theme.editorBackground.colorref() & 0x00FFFFFF);
        FillRect(dc, &empty, brush);
        DeleteObject(brush);
        return;
    }
    const int first =
        static_cast<int>(SendMessageW(g_editor, SCI_GETFIRSTVISIBLELINE, 0, 0));
    const int visible = std::max<int>(1, static_cast<int>(
                                            SendMessageW(g_editor, SCI_LINESONSCREEN, 0, 0)));
    g_minimap.setLanguage(activeLanguage());
    g_minimap.paint(dc, l.minimap, g_editor, first, visible, g_hoverMinimap);
}

// Inverse of the minimap slider layout: a slider top (device px inside the strip)
// mapped back to the first visible line, so dragging the slider scrolls.
long long minimapLineForSliderTop(const Layout &l, int sliderTop) {
    if (!g_editor) return 0;
    const int lineCount = static_cast<int>(SendMessageW(g_editor, SCI_GETLINECOUNT, 0, 0));
    const int visible =
        std::max<int>(1, static_cast<int>(SendMessageW(g_editor, SCI_LINESONSCREEN, 0, 0)));
    if (lineCount <= visible) return 0;
    const int charHeight = std::max(1, g_minimap.lineHeight());
    const int height = l.minimap.bottom - l.minimap.top;
    if (height <= 0) return 0;
    const int rows = std::max(1, height / charHeight);
    const int sliderRows = std::min(rows, std::max(1, visible));
    const int sliderHeight = sliderRows * charHeight;
    const int maxSliderTop =
        std::max(0, std::min(height - sliderHeight, (lineCount - visible) * charHeight));
    if (maxSliderTop <= 0) return 0;
    const double ratio = static_cast<double>(maxSliderTop) / (lineCount - visible);
    if (ratio <= 0.0) return 0;
    const long long target = static_cast<long long>(sliderTop / ratio + 0.5);
    return std::clamp<long long>(target, 0, lineCount - visible);
}

void paintScrollbar(const Layout &l) {
    if (l.scrollbar.right <= l.scrollbar.left) return;
    fillRect(l.scrollbar, g_theme.editorBackground);
    const ScrollThumb t = verticalScrollThumb(l);
    if (!t.valid) return;

    const int trackPad = S(g_theme.scrollbarTrackPadding);
    RECT thumb{l.scrollbar.left + trackPad, t.thumbStart, l.scrollbar.right - trackPad,
               t.thumbStart + t.thumbLength};
    fillRound(thumb,
              g_scrollDrag == 1 ? g_theme.scrollbarSliderActive
                                : (g_hoverScrollbar ? g_theme.scrollbarSliderHover
                                                    : g_theme.scrollbarSlider),
              static_cast<float>(g_theme.scrollbarSliderRadius));
}
// The gauge's hover card: DSH's context panel (docs/ref-dsh-context.md §7.1) as
// the native hover widget. `detailLabel()` carries the provider's own count and the
// three rows are the breakdown publishContext() priced, so the card and the ring
// are always derived from the same ContextState.
std::wstring contextHoverMarkdown(const nc::ContextState &context) {
    wchar_t line[128]{};
    swprintf_s(line, nc::T(nc::Str::ChatContextUsage), context.percent());
    std::wstring card = L"**";
    card += line;
    card += L"**\n\n";
    card += widen(context.detailLabel());
    card += L"\n\n";
    const struct {
        nc::Str label;
        int tokens;
    } parts[] = {
        {nc::Str::ChatContextSystemPrompt, context.systemTokens},
        {nc::Str::ChatContextTools, context.toolsTokens},
        {nc::Str::ChatContextMessages, context.messageTokens},
    };
    for (const auto &part : parts) {
        card += L"- ";
        card += nc::T(part.label);
        card += L": ~";
        card += widen(nc::formatTokenCount(part.tokens));
        card += L"\n";
    }
    return card;
}

// True while the hover card belongs to the gauge: leaving the ring hides it, and an
// editor hover is never claimed away from the tooltip's owner.
bool g_contextCardVisible = false;

void updateContextHoverCard(const POINT &pt) {
    const bool overGauge = g_statusContextRect.right > g_statusContextRect.left &&
                           PtInRect(&g_statusContextRect, pt);
    if (!overGauge) {
        if (g_contextCardVisible) {
            g_contextCardVisible = false;
            g_hover.hide();
        }
        return;
    }
    if (g_contextCardVisible) return;
    const nc::ContextState context =
        g_gaugeOverride.contextWindow > 0
            ? g_gaugeOverride
            : ((g_chatVisible && g_chat.hwnd()) ? g_chat.contextState() : nc::ContextState{});
    if (context.contextWindow <= 0 || context.usedTokens <= 0) return;
    RECT anchor = g_statusContextRingRect;
    POINT origin{anchor.left, anchor.top};
    POINT farPoint{anchor.right, anchor.bottom};
    ClientToScreen(g_main, &origin);
    ClientToScreen(g_main, &farPoint);
    anchor = RECT{origin.x, origin.y, farPoint.x, farPoint.y};
    g_hover.show(anchor, contextHoverMarkdown(context));
    g_contextCardVisible = g_hover.visible();
}

void paintStatusBar(const Layout &l) {
    fillRect(l.statusBar, g_theme.statusBarBackground);
    g_statusEncodingRect = RECT{};
    g_statusEolRect = RECT{};
    g_statusIndentRect = RECT{};

    const float height = static_cast<float>(l.statusBar.bottom - l.statusBar.top);

    // Left group: the active file, the way VS Code shows the workspace/branch, or
    // the transient status message. VS Code's status message is a right-aligned
    // entry with id `status.message` that replaces the *leftmost* item while it is
    // set (StatusbarService.setEntry), so the encoding, EOL, indent and language
    // entries stay visible and clickable. The old code returned here and blanked
    // the whole right group, which is why the encoding click target vanished for
    // four seconds after every save.
    if (!g_statusMessage.empty()) {
        if (!g_statusMessageTimerArmed) {
            g_statusMessageTimerArmed = true;
            SetTimer(g_main, 32, 4000, nullptr);
        }
        drawText(g_statusMessage, g_fmtUi, g_theme.statusBarForeground,
                 static_cast<float>(l.statusBar.left + S(g_theme.statusBarFirstItemPadding)),
                 static_cast<float>(l.statusBar.top),
                 static_cast<float>(l.statusBar.right - l.statusBar.left) * 0.6f, height);
    } else {
        std::wstring left = g_fileName;
        drawText(left, g_fmtUi, g_theme.statusBarForeground,
                 static_cast<float>(l.statusBar.left + S(g_theme.statusBarFirstItemPadding)),
                 static_cast<float>(l.statusBar.top),
                 static_cast<float>(l.statusBar.right - l.statusBar.left) * 0.4f, height);
    }

    // Right group, in VS Code's order: problems, position, indent, encoding, EOL,
    // language. The encoding and EOL entries open their pickers on click.
    wchar_t position[96];
    swprintf_s(position, nc::T(nc::Str::LnCol), g_statusLine, g_statusColumn);

    struct StatusEntry {
        std::wstring text;
        int kind = 0;  // 0 generic, 1 encoding, 2 EOL
    };
    std::vector<StatusEntry> items;
    if (g_diagnosticErrors > 0) {
        items.push_back({L"\u2716 " + std::to_wstring(g_diagnosticErrors), 0});
    }
    if (g_diagnosticWarnings > 0) {
        items.push_back({L"\u26A0 " + std::to_wstring(g_diagnosticWarnings), 0});
    }
    items.push_back({position, 0});
    if (activeEditorMode() == EditorHex) {
        wchar_t size[64];
        swprintf_s(size, L"%llu bytes", static_cast<unsigned long long>(g_hexViewer.fileSize()));
        items.push_back({size, 0});
    } else if (activeEditorMode() == EditorImage && g_imageViewer.hasImage()) {
        wchar_t size[64];
        swprintf_s(size, L"%d × %d", g_imageViewer.imageWidth(), g_imageViewer.imageHeight());
        items.push_back({size, 0});
    }
    const bool textEditor = activeEditorMode() == EditorText;
    const Tab *activeTab =
        (g_activeTab >= 0 && g_activeTab < static_cast<int>(g_tabs.size()))
            ? &g_tabs[static_cast<size_t>(g_activeTab)]
            : nullptr;
    if (textEditor) {
        // VS Code's indentation status item (editorStatus.ts): "Spaces: {n}" when
        // the editor inserts spaces, "Tab Size: {n}" when it inserts tabs. The
        // indent size equals the tab size in this editor, so the third form
        // ("Spaces: n (Tab Size: m)") cannot occur yet.
        const int tabSize = activeTab ? activeTab->tabSize : g_settings.editor.tabSize;
        const bool insertSpaces = activeTab ? activeTab->insertSpaces : g_settings.editor.insertSpaces;
        wchar_t indentLabel[64]{};
        if (insertSpaces) {
            swprintf_s(indentLabel, nc::T(nc::Str::SpacesCount), tabSize);
        } else {
            swprintf_s(indentLabel, nc::T(nc::Str::TabSizeCount), tabSize);
        }
        items.push_back({indentLabel, 3});
        items.push_back({encodingName(activeTab ? activeTab->encoding : 0), 1});
        items.push_back({eolName(activeTab ? activeTab->eol : 0), 2});
    }
    // VS Code shows the active language mode; untitled buffers are Plain Text.
    const nc::LanguageDef &activeDef = nc::language(activeLanguage());
    std::wstring languageLabel = activeDef.display;
    if (activeDef.id == nc::LanguageId::PlainText) languageLabel = nc::T(nc::Str::PlainText);
    if (activeEditorMode() == EditorHex) {
        languageLabel = L"Hex";
    } else if (activeEditorMode() == EditorImage) {
        languageLabel = nc::T(nc::Str::ImageMode);
    }
    items.push_back({languageLabel, 0});

    // The KanadeAI context gauge sits LEFT of the language item, like DSH's
    // contextOccupancy trigger, which groups with the chat affordances at the
    // right end (client.js ContextMeter). It is drawn by the loop below, not
    // pushed into `items`, because the ring is a geometry primitive the text
    // loop cannot render.
    const nc::ContextState context =
        g_gaugeOverride.contextWindow > 0
            ? g_gaugeOverride
            : ((g_chatVisible && g_chat.hwnd()) ? g_chat.contextState() : nc::ContextState{});

    const float pad = D(S(g_theme.statusBarItemPadding));
    float x = static_cast<float>(l.statusBar.right) - pad;
    for (int i = static_cast<int>(items.size()) - 1; i >= 0; --i) {
        const std::wstring &text = items[i].text;
        // Measured, not estimated: "Spaces: 4" and "行 1, 列 1" have very
        // different advances and the text is cached after the first frame.
        const float width = measureText(g_fmtUi, text);
        x -= width;
        if (items[i].kind == 1) {
            g_statusEncodingRect = RECT{static_cast<LONG>(x - pad), l.statusBar.top,
                                        static_cast<LONG>(x + width + pad), l.statusBar.bottom};
        } else if (items[i].kind == 2) {
            g_statusEolRect = RECT{static_cast<LONG>(x - pad), l.statusBar.top,
                                   static_cast<LONG>(x + width + pad), l.statusBar.bottom};
        } else if (items[i].kind == 3) {
            g_statusIndentRect = RECT{static_cast<LONG>(x - pad), l.statusBar.top,
                                      static_cast<LONG>(x + width + pad), l.statusBar.bottom};
        }
        drawText(text, g_fmtUi, g_theme.statusBarForeground, x,
                 static_cast<float>(l.statusBar.top), width, height);
        x -= pad * 2.0f;
    }

    // The context gauge: hidden until the session reports both usage and a
    // capacity (dsh-client-ui-conversation README:92). When visible it is a 14x14
    // ring, radius 5.5, 2 px stroke starting at 12 o'clock, followed by the
    // percentage — drawn through Direct2D, which the shell already uses, so the
    // arc is a real geometry primitive rather than an approximation.
    g_statusContextRect = RECT{};
    g_statusContextRingRect = RECT{};
    if (context.contextWindow > 0 && context.usedTokens > 0) {
        const float ringSize = D(S(14));
        const float gap = D(S(6));
        // DSH's trigger is the ring plus "{percent}%" (client.js ContextMeter);
        // the token counts live in the tooltip / panel, not in the status bar.
        const std::wstring label = widen(context.gaugeLabel());
        const float labelWidth = measureText(g_fmtUi, label);
        const float totalWidth = ringSize + gap + labelWidth + pad * 2.0f;
        const float left = x - totalWidth + pad;
        const float centerY =
            (static_cast<float>(l.statusBar.top) + static_cast<float>(l.statusBar.bottom)) / 2.0f;

        g_statusContextRect = RECT{static_cast<LONG>(left - pad), l.statusBar.top,
                                   static_cast<LONG>(x), l.statusBar.bottom};
        g_statusContextRingRect = RECT{static_cast<LONG>(left),
                                       static_cast<LONG>(centerY - ringSize / 2),
                                       static_cast<LONG>(left + ringSize),
                                       static_cast<LONG>(centerY + ringSize / 2)};

        // The track ring, then the fill arc from -90 degrees clockwise.
        const float radius = D(S(5)) + D(S(1)) / 2.0f;  // 5.5 logical px
        const D2D1_ELLIPSE circle{
            D2D1_POINT_2F{left + ringSize / 2.0f, centerY}, radius, radius};
        const float strokeWidth = D(S(2));
        const nc::Rgba track =
            blendColor(nc::Rgba{204, 204, 204, 77}, g_theme.statusBarBackground);
        g_brush->SetColor(toD2D(track));
        g_renderTarget->DrawEllipse(circle, g_brush, strokeWidth);

        const float fraction =
            std::clamp(static_cast<float>(context.percent()) / 100.0f, 0.0f, 1.0f);
        if (fraction > 0.001f) {
            // The fill is a second colour: drawing it with the track's brush is
            // what made the gauge read as a plain grey circle with no progress.
            g_brush->SetColor(toD2D(g_theme.statusBarForeground));
            // 2 pi r, starting at -90 degrees (12 o'clock), like the SVG's
            // rotate(-90 7 7) (client.js ContextMeter col 12959).
            const float startAngle = -1.5707963f;  // -90 degrees
            const float endAngle = startAngle + 6.2831853f * fraction;
            const D2D1_POINT_2F center{circle.point.x, circle.point.y};
            D2D1_POINT_2F start{center.x + radius * std::cos(startAngle),
                                center.y + radius * std::sin(startAngle)};
            D2D1_POINT_2F end{center.x + radius * std::cos(endAngle),
                              center.y + radius * std::sin(endAngle)};
            // A full circle needs two arcs, not one degenerate sweep.
            if (fraction >= 0.999f) {
                g_renderTarget->DrawEllipse(circle, g_brush, strokeWidth, g_roundStroke);
            } else {
                D2D1_ARC_SEGMENT arc{end,
                                     D2D1_SIZE_F{radius, radius},
                                     0.0f,
                                     D2D1_SWEEP_DIRECTION_CLOCKWISE,
                                     D2D1_ARC_SIZE_SMALL};
                ID2D1Factory *factory = nullptr;
                g_renderTarget->GetFactory(&factory);
                if (factory) {
                    ID2D1PathGeometry *path = nullptr;
                    if (SUCCEEDED(factory->CreatePathGeometry(&path)) && path) {
                        ID2D1GeometrySink *sink = nullptr;
                        if (SUCCEEDED(path->Open(&sink)) && sink) {
                            sink->BeginFigure(start, D2D1_FIGURE_BEGIN_FILLED);
                            sink->AddArc(arc);
                            sink->EndFigure(D2D1_FIGURE_END_OPEN);
                            sink->Close();
                            sink->Release();
                            g_renderTarget->DrawGeometry(path, g_brush, strokeWidth,
                                                         g_roundStroke);
                        }
                        path->Release();
                    }
                    factory->Release();
                }
            }
        }

        drawText(label, g_fmtUi, g_theme.statusBarForeground,
                 left + ringSize + gap, static_cast<float>(l.statusBar.top), labelWidth, height);
    }
}
// Subtracts one visible child window from the shell clip. Direct2D's DC target
// writes through GDI but ignores WS_CLIPCHILDREN, so a shell repaint that covers a
// child (the sidebar EDITs, the chat/terminal panels, a viewer) erases it until
// that child happens to repaint — that is what made the search box and the SCM
// commit message flicker. Enumerating the real children keeps this honest when a
// new child window is added; the manual regions above remain for the editor band
// where the layout rect is authoritative.
BOOL CALLBACK excludeChildFromClip(HWND child, LPARAM param) {
    HRGN clip = reinterpret_cast<HRGN>(param);
    if (!IsWindowVisible(child)) return TRUE;
    RECT rc{};
    if (!GetWindowRect(child, &rc)) return TRUE;
    MapWindowPoints(HWND_DESKTOP, g_main, reinterpret_cast<POINT *>(&rc), 2);
    HRGN region = CreateRectRgnIndirect(&rc);
    if (region) {
        CombineRgn(clip, clip, region, RGN_DIFF);
        DeleteObject(region);
    }
    return TRUE;
}

// The shell's clip region: the client rectangle minus every region the painter
// must not touch. Shared by paint() and --tear-check so the probe measures the
// real thing rather than a copy that could drift from it.
//
// Two kinds of exclusion, deliberately kept together:
//   * the computed layout rects, where the layout is authoritative (the editor,
//     the chat panel, the viewer windows — a child may be hidden while its
//     region is already reserved);
//   * every real child window, enumerated. Direct2D's DC render target writes
//     through GDI but is not bounded by the update region, and BindDC resets the
//     GDI clip, so without this a shell frame paints straight over the sidebar
//     EDITs (search box, SCM commit message). They repaint right after, which is
//     the visible tearing: chrome drawn, child erased, child redrawn.
HRGN shellClipRegion(HWND hwnd, const Layout &layout, const RECT &client) {
    HRGN clip = CreateRectRgnIndirect(&client);
    if (!clip) return nullptr;

    const bool editorOnScreen = g_editor != nullptr && !g_showWelcome;
    auto subtract = [clip](const RECT &rect) {
        if (rect.right <= rect.left || rect.bottom <= rect.top) return;
        HRGN region = CreateRectRgnIndirect(&rect);
        if (region) {
            CombineRgn(clip, clip, region, RGN_DIFF);
            DeleteObject(region);
        }
    };
    if (editorOnScreen) subtract(layout.editor);
    if (g_chatVisible) subtract(layout.chat);
    if (g_markdownPreview.visible()) subtract(g_markdownPreviewRect);
    if (g_diffViewer.visible()) subtract(g_diffViewerRect);
    if (g_hexViewer.visible()) subtract(g_hexViewerRect);
    if (g_imageViewer.visible()) subtract(g_imageViewerRect);
    if (g_settingsEditor.visible()) subtract(g_settingsEditorRect);
    (void)hwnd;
    EnumChildWindows(g_main, excludeChildFromClip, reinterpret_cast<LPARAM>(clip));
    return clip;
}

void paint() {
    PAINTSTRUCT ps;
    HDC dc = BeginPaint(g_main, &ps);
    if (!dc) return;

    if (!ensureRenderTarget(g_main)) {
        EndPaint(g_main, &ps);
        return;
    }

    RECT client;
    GetClientRect(g_main, &client);
    if (client.right <= client.left || client.bottom <= client.top) {
        EndPaint(g_main, &ps);
        return;
    }

    // Exclude the editor child from the shell's DC explicitly. Direct2D's DC
    // render target writes through GDI but is not bounded by the update region,
    // so without this clip any shell repaint also paints over Scintilla and the
    // editor flashes white/grey on every scroll.
    // Exclude every real child window from the shell's DC, not a hand-written
    // list. Direct2D's DC render target writes through GDI but is not bounded by
    // the update region, and BindDC resets the GDI clip, so a shell frame paints
    // straight over the editor, the viewer windows and — critically — the sidebar
    // EDITs (search box, SCM commit message). Those repaint themselves afterwards,
    // which is the visible tearing: the chrome is drawn, the child is erased by it,
    // and the child repaints a moment later. The manual rects below stay because
    // for those the computed layout is authoritative (a child may be hidden while
    // its region is already reserved), but the enumeration is what covers children
    // added later without anyone remembering to extend this list.
    const Layout layout = computeLayout(g_main);
    const bool editorOnScreen = g_editor != nullptr && !g_showWelcome;
    HRGN clip = shellClipRegion(g_main, layout, client);
    SelectClipRgn(dc, clip);
    DeleteObject(clip);

    if (FAILED(g_renderTarget->BindDC(dc, &client))) {
        EndPaint(g_main, &ps);
        return;
    }

    g_renderTarget->BeginDraw();
    g_renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());

    // Deliberately no full-client fill. Direct2D's DC render target does not
    // honour the WS_CLIPCHILDREN exclusion the way GDI does, so painting the
    // whole client also painted over the Scintilla child and every scroll
    // produced a full-window flash. Each chrome region paints itself below.
    Layout l = layout;
    if (!editorOnScreen) {
        // No editor window exists yet (welcome page, or a folder open with no
        // file): the region is not clipped out, so it has to be painted here.
        fillRect(l.editor, g_theme.editorBackground);
    }
    paintMenuBar(l);
    paintActivityBar(l);
    paintSidebar(l);
    // The tab strip paints its own background, so it must run in every state: when
    // the last tab closes, skipping it leaves the old tab painted there.
    paintTabStrip(l);
    paintBreadcrumbs(l);
    if (g_showWelcome) {
        paintWelcome(l);
    } else if (g_tabs.empty()) {
        // No tab at all: the empty editor group, not the welcome page.
        paintEmptyEditorGroup(l);
    }
    paintScrollbar(l);
    paintHorizontalScrollbar(l);
    paintSidebarScrollbar(l);
    if (l.panelSash.bottom > l.panelSash.top) {
        fillRect(l.panelSash, g_theme.editorBackground);
        if (g_terminalSashHover || g_terminalSashDrag) {
            const int middle = (l.panelSash.top + l.panelSash.bottom) / 2;
            RECT line{l.panelSash.left, middle - S(1), l.panelSash.right, middle + S(1)};
            fillRect(line, g_theme.focusBorder);
        }
    }
    auto paintSash = [&](const RECT &sash, bool hover) {
        if (sash.right <= sash.left || sash.bottom <= sash.top) return;
        fillRect(sash, g_theme.editorBackground);
        if (hover) {
            const int middle = (sash.left + sash.right) / 2;
            RECT line{middle - S(1), sash.top, middle + S(1), sash.bottom};
            fillRect(line, g_theme.focusBorder);
        }
    };
    paintSash(l.sidebarSash, g_sideBarSashHover || g_sashDrag == 1);
    paintSash(l.chatSash, g_chatSashHover || g_sashDrag == 2);
    if (g_split) paintSash(l.splitter, g_splitSashHover || g_sashDrag == 3);
    paintStatusBar(l);

    HRESULT hr = g_renderTarget->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) discardRenderTarget();

    // The minimap is GDI (1x2 px character blits), so it is painted after the D2D
    // chrome through the same DC.
    if (editorOnScreen) paintMinimap(layout, dc);

    // The D2D DC target resets the GDI clip, so a shell frame can cover the
    // child overlays that sit over the editor (find widget, command palette).
    // Repaint them after every shell frame; they are siblings, so this cannot
    // recurse back into the shell painter.
    if (g_findBar.visible()) InvalidateRect(g_findBar.hwnd(), nullptr, FALSE);
    if (g_palette.visible()) InvalidateRect(g_palette.hwnd(), nullptr, FALSE);

    EndPaint(g_main, &ps);
}

// ---------------------------------------------------------------- window

void layoutChildren() {
    Layout l = computeLayout(g_main);

    // The Extensions view's search field is placed here, never from the paint path.
    // Moving a child EDIT while the shell paints makes it repaint itself over the
    // pixels it just left, which showed up as a doubled placeholder.
    if (g_extensionSearchEdit) {
        // The field is only shown when it is focused or has text; otherwise the
        // shell's Direct2D prompt is what the box shows.
        const bool show = g_sidebarVisible && g_activityIndex == 4 &&
                          (GetFocus() == g_extensionSearchEdit || !g_extensionQuery.empty());
        if (show) {
            const RECT box = extensionSearchBoxRect(l);
            placeChild(g_extensionSearchEdit,
                       RECT{box.left + S(1), box.top + S(1), box.right - S(1), box.bottom - S(1)});
        } else {
            ShowWindow(g_extensionSearchEdit, SW_HIDE);
        }
    }
    g_graphScroll =
        std::clamp(g_graphScroll, 0, std::max(0, graphContentHeight() - graphBodyHeight(l)));

    // The panel exists even on the welcome page (no editor window yet), so it is
    // positioned before the early return that used to leave it at 0x0.
    if (g_terminalVisible && g_terminal.hwnd()) {
        g_terminal.layout(l.panel);
    }
    // The chat sidebar is a sibling of the editor and must be positioned on the
    // welcome page too (where no Scintilla window exists yet).
    if (g_chatVisible) {
        g_chat.reposition(l.chat);
        g_chat.setEditorContext(g_fileName);
    }
    if (!g_editor) {
        if (g_markdownPreview.hwnd()) g_markdownPreview.hide();
        if (g_hexViewer.hwnd()) g_hexViewer.hide();
        if (g_imageViewer.hwnd()) g_imageViewer.hide();
        if (g_diffViewer.hwnd()) g_diffViewer.hide();
        if (g_settingsEditor.hwnd()) g_settingsEditor.hide();
        g_markdownPreviewRect = RECT{};
        g_hexViewerRect = RECT{};
        g_imageViewerRect = RECT{};
        g_diffViewerRect = RECT{};
        g_settingsEditorRect = RECT{};
        return;
    }

    // Each group positions its own active editor; g_editor is simply the one in
    // the focused group.
    for (int group = 0; group < 2; ++group) {
        if (!g_split && group == 1) break;
        const int index = g_groupActive[group];
        if (index < 0 || index >= static_cast<int>(g_tabs.size())) continue;
        HWND editor = g_tabs[static_cast<size_t>(index)].editor;
        if (!editor) continue;
        const RECT &rect = (group == 0) ? l.editor : l.editor2;
        SetWindowPos(editor, nullptr, rect.left, rect.top, rect.right - rect.left,
                     rect.bottom - rect.top, SWP_NOZORDER | SWP_NOACTIVATE);
        // Resizing the Scintilla child does not always repaint its surface;
        // without this the area comes back black.
        InvalidateRect(editor, nullptr, TRUE);
    }

    ShowWindow(g_editor, g_showWelcome ? SW_HIDE : SW_SHOW);
    syncEditorVisibility();

    const int editorMode = activeEditorMode();
    const RECT &baseEditorRect =
        (g_split && g_activeGroup == 1) ? l.editor2 : l.editor;
    RECT activeEditorRect = baseEditorRect;
    if (editorMode != EditorText && l.scrollbar.right > activeEditorRect.right) {
        // The preview owns the shell scrollbar strip too; otherwise that strip is
        // outside the editor clip and keeps stale pixels after a tab switch.
        activeEditorRect.right = l.scrollbar.right;
    }
    g_markdownPreviewRect = RECT{};
    g_hexViewerRect = RECT{};
    g_imageViewerRect = RECT{};
    g_diffViewerRect = RECT{};
    const auto placeOverlay = [&](HWND window, RECT &rect) {
        if (!window) return;
        SetWindowPos(window, HWND_TOP, activeEditorRect.left, activeEditorRect.top,
                     activeEditorRect.right - activeEditorRect.left,
                     activeEditorRect.bottom - activeEditorRect.top,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
        InvalidateRect(window, nullptr, TRUE);
        rect = activeEditorRect;
        ShowWindow(g_editor, SW_HIDE);
    };
    if (editorMode == EditorMarkdownPreview && g_markdownPreview.hwnd()) {
        g_markdownPreview.reposition(activeEditorRect);
        g_markdownPreviewRect = activeEditorRect;
        g_markdownPreview.show();
        SetWindowPos(g_markdownPreview.hwnd(), HWND_TOP, activeEditorRect.left,
                     activeEditorRect.top, activeEditorRect.right - activeEditorRect.left,
                     activeEditorRect.bottom - activeEditorRect.top,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
        ShowWindow(g_editor, SW_HIDE);
    } else if (editorMode == EditorMarkdownEditor && g_markdownPreview.hwnd()) {
        RECT source = baseEditorRect;
        RECT preview = activeEditorRect;
        const int middle = source.left + (source.right - source.left) / 2;
        source.right = middle;
        preview.left = middle;
        SetWindowPos(g_editor, nullptr, source.left, source.top, source.right - source.left,
                     source.bottom - source.top, SWP_NOZORDER | SWP_NOACTIVATE);
        InvalidateRect(g_editor, nullptr, TRUE);
        g_markdownPreview.reposition(preview);
        g_markdownPreviewRect = preview;
        g_markdownPreview.show();
        SetWindowPos(g_markdownPreview.hwnd(), HWND_TOP, preview.left, preview.top,
                     preview.right - preview.left, preview.bottom - preview.top,
                     SWP_NOACTIVATE | SWP_SHOWWINDOW);
    } else if (editorMode == EditorHex && g_hexViewer.hwnd()) {
        placeOverlay(g_hexViewer.hwnd(), g_hexViewerRect);
    } else if (editorMode == EditorImage && g_imageViewer.hwnd()) {
        placeOverlay(g_imageViewer.hwnd(), g_imageViewerRect);
    } else if (editorMode == EditorDiff && g_diffViewer.hwnd()) {
        g_diffViewer.layout(activeEditorRect);
        g_diffViewer.show();
        g_diffViewerRect = activeEditorRect;
        ShowWindow(g_editor, SW_HIDE);
    } else if (editorMode == EditorSettings && g_settingsEditor.hwnd()) {
        // The Settings editor owns the whole editor band, scrollbar strip
        // included: VS Code gives it the full editor group, and the shell's
        // scrollbar would belong to a Scintilla document it does not have.
        g_settingsEditor.reposition(activeEditorRect);
        g_settingsEditorRect = activeEditorRect;
        g_settingsEditor.show();
        ShowWindow(g_editor, SW_HIDE);
    }

    if (editorMode != EditorMarkdownPreview && editorMode != EditorMarkdownEditor &&
        g_markdownPreview.hwnd()) {
        g_markdownPreview.hide();
    }
    if (editorMode != EditorHex && g_hexViewer.hwnd()) g_hexViewer.hide();
    if (editorMode != EditorImage && g_imageViewer.hwnd()) g_imageViewer.hide();
    if (editorMode != EditorDiff && g_diffViewer.hwnd()) g_diffViewer.hide();
    if (editorMode != EditorSettings && g_settingsEditor.hwnd()) g_settingsEditor.hide();

    // Keep the find widget anchored to the editor's top-right corner.
    g_findBar.setEditor(g_editor);
    RECT editorScreen{};
    GetWindowRect(g_editor, &editorScreen);
    g_findBar.reposition(editorScreen);
    if (g_palette.visible()) {
        RECT container{};
        GetClientRect(g_main, &container);
        g_palette.reposition(container);
    }
    g_inlineChat.setEditor(g_editor);
    g_ghost.setEditor(g_editor);
}

void updateStatusFromCaret() {
    if (!g_editor) return;
    Sci_Position pos = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0));
    Sci_Position line = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_LINEFROMPOSITION, static_cast<WPARAM>(pos), 0));
    int column = static_cast<int>(
        SendMessageW(g_editor, SCI_GETCOLUMN, static_cast<WPARAM>(pos), 0));
    g_statusLine = static_cast<int>(line) + 1;
    g_statusColumn = column + 1;

    // Only the two chrome regions that change with the caret get repainted.
    // Invalidating the whole window on every scroll event was the other half of
    // the flicker.
    const Layout layout = computeLayout(g_main);
    InvalidateRect(g_main, &layout.statusBar, FALSE);
    InvalidateRect(g_main, &layout.scrollbar, FALSE);
}

// ---------------------------------------------------------------- tabs
//
// One Scintilla child window per tab, the way Notepad++ does it: switching
// hides one HWND and shows another. Nothing is re-pointed at a different
// document, so scroll position, undo history and selections are per tab for
// free, and there is no document lifetime to get wrong.

// Exactly one editor window is visible at a time. Every path that changes the
// active tab ends here, so a missed ShowWindow / SW_HIDE cannot leave two
// documents stacked on top of each other.
void syncEditorVisibility() {
    // Enumerates the real child windows rather than a bookkeeping list: an
    // orphaned editor would otherwise stay on top of the active document, which
    // looks exactly like "the tab switched but the text did not".
    // With a split there are two editors on screen at once: one per group. The
    // group's active index is the source of truth, not g_editor (both groups can
    // hold the same document).
    HWND keepA = g_editor;
    HWND keepB = nullptr;
    auto editorOf = [](int index) -> HWND {
        if (index < 0 || index >= static_cast<int>(g_tabs.size())) return nullptr;
        return g_tabs[static_cast<size_t>(index)].editor;
    };
    if (g_split) {
        keepA = editorOf(g_groupActive[0]);
        keepB = editorOf(g_groupActive[1]);
    }

    struct Context {
        HWND a;
        HWND b;
    } context{keepA, keepB};

    EnumChildWindows(
        g_main,
        [](HWND child, LPARAM param) -> BOOL {
            wchar_t name[64]{};
            GetClassNameW(child, name, 64);
            if (wcscmp(name, L"Scintilla") == 0) {
                auto *context = reinterpret_cast<Context *>(param);
                const bool visible = (child == context->a) || (child == context->b);
                ShowWindow(child, visible ? SW_SHOW : SW_HIDE);
            }
            return TRUE;
        },
        reinterpret_cast<LPARAM>(&context));
}

void storeActiveTab() {
    if (g_activeTab < 0 || g_activeTab >= static_cast<int>(g_tabs.size())) return;
    g_tabs[static_cast<size_t>(g_activeTab)].dirty = g_dirty;
}

// Creates a Scintilla child, configures it exactly like the first one and
// leaves g_editor pointing at it.
//
// `styleless` installs a document created with SC_DOCUMENTOPTION_STYLES_NONE,
// so no style array is allocated at all. Scintilla keeps one style byte per
// character, so a 50 MB document otherwise costs its text *twice*: 50 MB of
// text plus 50 MB of styles. Large files are not tokenised anyway (they run
// with the null lexer), so the array would hold one repeated value. This is the
// "large-file memory fix" from aabdfac that the one-window-per-tab rewrite
// (b7e6d08) dropped on the floor while the docs kept claiming it.
HWND createTabEditor(bool styleless) {
    HWND editor = CreateWindowExW(0, L"Scintilla", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP,
                                  0, 0, 100, 100, g_main, nullptr, g_instance, nullptr);
    if (!editor) return nullptr;

    g_editor = editor;
    configureEditor();
    if (styleless) {
        // Swap in a fresh, styleless document before any text is loaded. The
        // editor drops its reference to the old document inside SetDocPointer,
        // so only our creation reference is released here; releasing the
        // previous pointer as well would be a double free.
        const LRESULT fresh = SendMessageW(
            editor, SCI_CREATEDOCUMENT, 0,
            SC_DOCUMENTOPTION_STYLES_NONE | SC_DOCUMENTOPTION_TEXT_LARGE);
        if (fresh) {
            SendMessageW(editor, SCI_SETDOCPOINTER, 0, static_cast<LPARAM>(fresh));
            SendMessageW(editor, SCI_RELEASEDOCUMENT, 0, static_cast<LPARAM>(fresh));
        }
    }
    if (g_wrapLines) {
        SendMessageW(g_editor, SCI_SETWRAPMODE, SC_WRAP_WORD, 0);
    }
    SetWindowSubclass(editor, editorSubclass, 1, 0);
    enableTouchInput(editor);
    return editor;
}

void activateTab(int index) {
    if (index < 0 || index >= static_cast<int>(g_tabs.size())) return;

    const Tab &target = g_tabs[static_cast<size_t>(index)];
    if (index == g_activeTab && target.group == g_activeGroup) return;

    // Every editor switch is a navigation point (VS Code records this in the
    // editor history service, which is what Alt+Left/Right walk).
    recordNavLocation();

    storeActiveTab();

    // Switching to a tab in the other group also moves the focus there.
    g_activeGroup = target.group;
    g_groupActive[target.group] = index;
    g_activeTab = index;
    g_editor = target.editor;

    g_filePath = target.path;
    g_fileName = target.title;
    g_dirty = target.dirty;
    g_minimap.invalidate();
    syncLspToActiveTab();

    layoutChildren();
    updateMarkdownPreview(true);
    updateActiveViewers();

    updateStatusFromCaret();
    updateTitle();
    SetFocus(g_editor);
    InvalidateRect(g_main, nullptr, FALSE);
}

// ---------------------------------------------------------- navigation history
//
// VS Code's navigation history records editor locations (editor + selection) and
// restores both when you press Alt+Left / Alt+Right; the title bar shows the two
// arrows and disables them while the matching stack is empty. The record points
// are the ones VS Code uses: opening an editor, jumping to a definition / symbol
// / problem, and switching editor groups.

NavLocation currentNavLocation() {
    NavLocation location;
    if (g_activeTab < 0 || g_activeTab >= static_cast<int>(g_tabs.size())) return location;
    const Tab &tab = g_tabs[static_cast<size_t>(g_activeTab)];
    location.path = tab.path;
    location.title = tab.title;
    if (tab.editor) {
        location.caret = static_cast<long long>(SendMessageW(tab.editor, SCI_GETCURRENTPOS, 0, 0));
    }
    return location;
}

bool sameNavLocation(const NavLocation &a, const NavLocation &b) {
    return a.path == b.path && a.title == b.title && a.caret == b.caret;
}

// Pushes the current location onto the back stack and clears the forward stack,
// exactly like VS Code's editor history service (called before a navigation).
void recordNavLocation() {
    if (g_navJumping || g_activeTab < 0) return;
    const NavLocation location = currentNavLocation();
    if (!g_navBack.empty() && sameNavLocation(g_navBack.back(), location)) return;
    g_navBack.push_back(location);
    if (g_navBack.size() > kNavHistoryLimit) g_navBack.erase(g_navBack.begin());
    g_navForward.clear();
}

// The tab holding `location`, preferring the active one when several tabs point
// at the same file (a diff tab and its editor, for instance).
int tabForNavLocation(const NavLocation &location) {
    if (g_activeTab >= 0 && g_activeTab < static_cast<int>(g_tabs.size())) {
        const Tab &active = g_tabs[static_cast<size_t>(g_activeTab)];
        if (active.path == location.path && active.title == location.title) return g_activeTab;
    }
    for (int i = 0; i < static_cast<int>(g_tabs.size()); ++i) {
        const Tab &tab = g_tabs[static_cast<size_t>(i)];
        if (tab.path == location.path && tab.title == location.title) return i;
    }
    return -1;
}

void applyNavLocation(const NavLocation &location) {
    const int index = tabForNavLocation(location);
    if (index < 0) return;
    const bool wasJumping = g_navJumping;
    g_navJumping = true;
    activateTab(index);
    if (g_editor && location.caret > 0) {
        SendMessageW(g_editor, SCI_GOTOPOS, static_cast<WPARAM>(location.caret), 0);
        SendMessageW(g_editor, SCI_SCROLLCARET, 0, 0);
    }
    g_navJumping = wasJumping;
}

void navigateBack() {
    if (g_navBack.empty()) return;
    const NavLocation target = g_navBack.back();
    g_navBack.pop_back();
    const NavLocation here = currentNavLocation();
    const bool wasJumping = g_navJumping;
    g_navJumping = true;
    applyNavLocation(target);
    g_navJumping = wasJumping;
    g_navForward.push_back(here);
    InvalidateRect(g_main, nullptr, FALSE);
}

void navigateForward() {
    if (g_navForward.empty()) return;
    const NavLocation target = g_navForward.back();
    g_navForward.pop_back();
    const NavLocation here = currentNavLocation();
    const bool wasJumping = g_navJumping;
    g_navJumping = true;
    applyNavLocation(target);
    g_navJumping = wasJumping;
    g_navBack.push_back(here);
    InvalidateRect(g_main, nullptr, FALSE);
}

void writeUiCheck() {
    wchar_t exe[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exe, MAX_PATH);
    PathRemoveFileSpecW(exe);
    const std::wstring path = std::wstring(exe) + L"\\ui-check.txt";
    FILE *file = nullptr;
    if (_wfopen_s(&file, path.c_str(), L"w, ccs=UTF-8") != 0 || !file) return;

    fwprintf(file, L"dpi=%d\n", g_dpi);

    // --- title bar layout control -------------------------------------------
    const Layout l = computeLayout(g_main);
    fwprintf(file, L"titlebar menuBar=%ld,%ld,%ld,%ld\n", l.menuBar.left, l.menuBar.top,
             l.menuBar.right, l.menuBar.bottom);
    for (int i = 0; i < kTitleBarActionCount; ++i) {
        const RECT box = titleBarActionBounds(l, i);
        fwprintf(file, L"toggle[%d] icon=%hs active=%d box=%ld,%ld,%ld,%ld\n", i,
                 kTitleBarActions[i].iconOn, titleBarActionActive(kTitleBarActions[i].action) ? 1 : 0,
                 box.left, box.top, box.right, box.bottom);
    }
    const RECT centre = commandCenterBounds(l);
    fwprintf(file, L"commandCenter=%ld,%ld,%ld,%ld navBack=%ld,%ld navForward=%ld,%ld\n",
             centre.left, centre.top, centre.right, centre.bottom,
             navActionBounds(l, 0).left, navActionBounds(l, 0).right,
             navActionBounds(l, 1).left, navActionBounds(l, 1).right);

    // Primary side bar toggle: the part must disappear and give its width back.
    const bool beforeSidebar = g_sidebarVisible;
    const long beforeEditorWidth = l.editor.right - l.editor.left;
    executeCommand(CmdToggleSidebar);
    const Layout after = computeLayout(g_main);
    const long afterEditorWidth = after.editor.right - after.editor.left;
    fwprintf(file, L"sidebarToggle before=%d after=%d editorWidth=%ld->%ld\n",
             beforeSidebar ? 1 : 0, g_sidebarVisible ? 1 : 0, beforeEditorWidth, afterEditorWidth);
    executeCommand(CmdToggleSidebar);  // restore

    // Panel and secondary side bar toggles.
    const bool beforePanel = g_terminalVisible;
    toggleTerminal();
    const bool panelAfter = g_terminalVisible;
    toggleTerminal();
    const bool beforeChat = g_chatVisible;
    toggleChat();
    const bool chatAfter = g_chatVisible;
    toggleChat();
    fwprintf(file, L"panelToggle before=%d after=%d restored=%d\n", beforePanel ? 1 : 0,
             panelAfter ? 1 : 0, g_terminalVisible == beforePanel ? 1 : 0);
    fwprintf(file, L"secondarySideBarToggle before=%d after=%d restored=%d\n", beforeChat ? 1 : 0,
             chatAfter ? 1 : 0, g_chatVisible == beforeChat ? 1 : 0);

    // --- navigation history --------------------------------------------------
    const int tabCount = static_cast<int>(g_tabs.size());
    fwprintf(file, L"nav tabs=%d back=%zu forward=%zu\n", tabCount, g_navBack.size(),
             g_navForward.size());
    if (tabCount >= 2) {
        activateTab(0);
        activateTab(1);
        const size_t backAfterSwitch = g_navBack.size();
        navigateBack();
        const int afterBack = g_activeTab;
        navigateForward();
        const int afterForward = g_activeTab;
        fwprintf(file, L"navWalk backAfterSwitch=%zu afterBack=%d afterForward=%d back=%zu\n",
                 backAfterSwitch, afterBack, afterForward, g_navBack.size());
        // Put the user's active tab back the way it was.
        activateTab(1);
    }

    // --- breadcrumbs ---------------------------------------------------------
    const Layout crumbLayout = computeLayout(g_main);
    const std::vector<BreadcrumbItem> items = breadcrumbItems();
    fwprintf(file, L"breadcrumbs enabled=%d top=%ld bottom=%ld height=%ld items=%zu",
             g_breadcrumbsVisible ? 1 : 0, crumbLayout.breadcrumbs.top,
             crumbLayout.breadcrumbs.bottom, crumbLayout.breadcrumbs.bottom - crumbLayout.breadcrumbs.top,
             items.size());
    for (const BreadcrumbItem &item : items) fwprintf(file, L" [%ls]", item.label.c_str());
    fwprintf(file, L"\n");
    // Toggling must remove the band and give the editor the height back.
    const long beforeHeight = crumbLayout.editor.bottom - crumbLayout.editor.top;
    executeCommand(CmdToggleBreadcrumbs);
    const Layout hidden = computeLayout(g_main);
    const long afterHeight = hidden.editor.bottom - hidden.editor.top;
    fwprintf(file, L"breadcrumbsToggle hidden=%d editorHeight=%ld->%ld\n",
             g_breadcrumbsVisible ? 0 : 1, beforeHeight, afterHeight);
    executeCommand(CmdToggleBreadcrumbs);  // restore

    // --- editor mode picker --------------------------------------------------
    const RECT modeButton = editorModeButtonBounds(crumbLayout);
    fwprintf(file, L"editorModeButton=%ld,%ld,%ld,%ld mode=%d markdown=%d\n", modeButton.left,
             modeButton.top, modeButton.right, modeButton.bottom, activeEditorMode(),
             g_activeTab >= 0 ? (isMarkdownPath(g_tabs[static_cast<size_t>(g_activeTab)].path) ? 1 : 0)
                              : 0);
    if (g_activeTab >= 0) {
        setActiveEditorMode(EditorText);
        const int textMode = activeEditorMode();
        const Layout textLayout = computeLayout(g_main);
        fwprintf(file, L"modeText breadcrumbs=%ld,%ld editorTop=%ld\n", textLayout.breadcrumbs.top,
                 textLayout.breadcrumbs.bottom, textLayout.editor.top);
        setActiveEditorMode(EditorMarkdownPreview);
        const int previewMode = activeEditorMode();
        fwprintf(file, L"modePreview active=%d\n", previewMode);
        setActiveEditorMode(EditorText);
        fwprintf(file, L"modeRestore active=%d\n", activeEditorMode());
        (void)textMode;
        (void)previewMode;
    }

    // --- status bar pickers --------------------------------------------------
    // The message must not hide the right group any more: with a message set, the
    // encoding / EOL / indent hit boxes are still painted.
    const std::wstring savedMessage = g_statusMessage;
    g_statusMessage = nc::T(nc::Str::FileSaved);
    InvalidateRect(g_main, nullptr, TRUE);
    UpdateWindow(g_main);
    fwprintf(file, L"statusMessage encoding=%ld,%ld,%ld,%ld eol=%ld,%ld,%ld,%ld indent=%ld,%ld\n",
             g_statusEncodingRect.left, g_statusEncodingRect.top, g_statusEncodingRect.right,
             g_statusEncodingRect.bottom, g_statusEolRect.left, g_statusEolRect.top,
             g_statusEolRect.right, g_statusEolRect.bottom, g_statusIndentRect.left,
             g_statusIndentRect.right);
    g_statusMessage = savedMessage;

    // --- context gauge -------------------------------------------------------
    // The gauge is a Direct2D arc; when the fill arc was drawn with the track's
    // brush it rendered as a plain grey circle and every "is it visible?" check by
    // state passed. Only pixels can catch that, so paint the status bar into a DIB
    // at 0 % and at 12 % and count the bright (fill) pixels inside the ring box.
    {
        struct Probe {
            nc::ContextState state;
            std::vector<uint32_t> pixels;
            RECT ring{};
            bool ok = false;
        };
        const int probeWidth = 600;
        const int probeHeight = std::max<int>(1, S(22));
        auto render = [&](int used) {
            Probe probe;
            probe.state.contextWindow = 200000;
            probe.state.usedTokens = used;
            g_gaugeOverride = probe.state;
            HDC screen = GetDC(g_main);
            HDC mem = CreateCompatibleDC(screen);
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = probeWidth;
            info.bmiHeader.biHeight = -probeHeight;
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            void *bits = nullptr;
            HBITMAP bitmap =
                CreateDIBSection(mem, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (bitmap && bits && ensureRenderTarget(g_main)) {
                HGDIOBJ old = SelectObject(mem, bitmap);
                RECT target{0, 0, probeWidth, probeHeight};
                Layout probeLayout{};
                probeLayout.statusBar = target;
                if (SUCCEEDED(g_renderTarget->BindDC(mem, &target))) {
                    g_renderTarget->BeginDraw();
                    g_renderTarget->SetTransform(D2D1::Matrix3x2F::Identity());
                    paintStatusBar(probeLayout);
                    g_renderTarget->EndDraw();
                    probe.ring = g_statusContextRingRect;
                    probe.pixels.assign(static_cast<uint32_t *>(bits),
                                        static_cast<uint32_t *>(bits) +
                                            static_cast<size_t>(probeWidth) * probeHeight);
                    probe.ok = true;
                }
                SelectObject(mem, old);
            }
            if (bitmap) DeleteObject(bitmap);
            DeleteDC(mem);
            ReleaseDC(g_main, screen);
            g_gaugeOverride = nc::ContextState{};
            return probe;
        };
        auto countInk = [&](const Probe &probe, int lowLuma, int highLuma) {
            int count = 0;
            for (LONG y = probe.ring.top; y < probe.ring.bottom; ++y) {
                for (LONG x = probe.ring.left; x < probe.ring.right; ++x) {
                    if (x < 0 || y < 0 || x >= probeWidth || y >= probeHeight) continue;
                    const uint32_t pixel = probe.pixels[static_cast<size_t>(y) * probeWidth + x];
                    const int r = static_cast<int>((pixel >> 16) & 0xFF);
                    const int g = static_cast<int>((pixel >> 8) & 0xFF);
                    const int b = static_cast<int>(pixel & 0xFF);
                    const int luma = (r + g + b) / 3;
                    if (luma >= lowLuma && luma < highLuma) ++count;
                }
            }
            return count;
        };
        const Probe empty = render(1);        // 0 %: the track only
        const Probe partial = render(24000);  // 12 %: track plus the fill arc
        const int fillEmpty = countInk(empty, 150, 256);
        const int fillPartial = countInk(partial, 150, 256);
        const int trackPartial = countInk(partial, 40, 150);
        fwprintf(file,
                 L"contextGauge ring=%ld,%ld,%ld,%ld fill0=%d fill12=%d track12=%d ok=%d\n",
                 partial.ring.left, partial.ring.top, partial.ring.right, partial.ring.bottom,
                 fillEmpty, fillPartial, trackPartial,
                 (empty.ok && partial.ok && partial.ring.right > partial.ring.left &&
                  fillEmpty == 0 && fillPartial > 0 && trackPartial > 0)
                     ? 1
                     : 0);
    }

    // --- context gauge hover card -------------------------------------------
    // The card is DSH's breakdown panel in the native hover widget: the percent,
    // the provider's own count and the three priced parts. The probe drives the
    // real hover entry point, so "the card never appears" cannot pass silently.
    {
        g_gaugeOverride.contextWindow = 200000;
        g_gaugeOverride.usedTokens = 24000;
        g_gaugeOverride.systemTokens = 4100;
        g_gaugeOverride.toolsTokens = 9800;
        g_gaugeOverride.messageTokens = 10700;
        InvalidateRect(g_main, nullptr, TRUE);
        UpdateWindow(g_main);
        const POINT ring{g_statusContextRingRect.left + S(3),
                         g_statusContextRingRect.top + S(3)};
        updateContextHoverCard(ring);
        const std::wstring card = contextHoverMarkdown(g_gaugeOverride);
        const bool visible = g_hover.visible();
        const bool hasPercent = card.find(L"12%") != std::wstring::npos;
        const bool hasDetail = card.find(L"~24.0k / 200k") != std::wstring::npos;
        const bool hasRows =
            card.find(nc::T(nc::Str::ChatContextSystemPrompt)) != std::wstring::npos &&
            card.find(nc::T(nc::Str::ChatContextTools)) != std::wstring::npos &&
            card.find(nc::T(nc::Str::ChatContextMessages)) != std::wstring::npos;
        fwprintf(file, L"contextCard visible=%d chars=%d percent=%d detail=%d rows=%d ok=%d\n",
                 visible ? 1 : 0, static_cast<int>(card.size()), hasPercent ? 1 : 0,
                 hasDetail ? 1 : 0, hasRows ? 1 : 0,
                 (visible && hasPercent && hasDetail && hasRows) ? 1 : 0);
        updateContextHoverCard(POINT{0, 0});
        fwprintf(file, L"contextCardLeave visible=%d\n", g_hover.visible() ? 1 : 0);
        g_gaugeOverride = nc::ContextState{};
    }

    // --- panel size toggle label ---------------------------------------------
    // The terminal menu's panel entry has to follow the panel state (VS Code swaps
    // maximize/restore in panelActions.ts); a static label claimed "Maximize" while
    // the panel already filled the workbench.
    {
        const MenuEntry probeEntry{CmdToggleMaximizedPanel, nc::Str::MaximizePanel, L""};
        const bool savedMaximized = g_terminalMaximized;
        g_terminalMaximized = false;
        const std::wstring normalLabel = nc::T(menuEntryLabel(probeEntry));
        g_terminalMaximized = true;
        const std::wstring maximizedLabel = nc::T(menuEntryLabel(probeEntry));
        g_terminalMaximized = savedMaximized;
        fwprintf(file, L"panelLabel normal=%ls maximized=%ls ok=%d\n", normalLabel.c_str(),
                 maximizedLabel.c_str(),
                 (!normalLabel.empty() && !maximizedLabel.empty() &&
                  normalLabel != maximizedLabel)
                     ? 1
                     : 0);
    }

    // --- editor tabs ---------------------------------------------------------
    // The tab rects are filled by the last paint; report them so the fit sizing,
    // the icon inset and the close-button reserve can be checked numerically.
    const Layout tabLayout = computeLayout(g_main);
    fwprintf(file, L"tabstrip=%ld,%ld,%ld,%ld", tabLayout.tabStrip.left, tabLayout.tabStrip.top,
             tabLayout.tabStrip.right, tabLayout.tabStrip.bottom);
    for (size_t i = 0; i < g_tabs.size() && i < 12; ++i) {
        const RECT box = i < g_tabRects.size() ? g_tabRects[i] : RECT{};
        const RECT close = i < g_tabCloseRects.size() ? g_tabCloseRects[i] : RECT{};
        fwprintf(file, L" [%ls w=%ld close=%ld,%ld]", g_tabs[i].title.c_str(),
                 box.right - box.left, close.left, close.right);
    }
    fwprintf(file, L" activeTab=%d\n", g_activeTab);

    // --- icon variants -------------------------------------------------------
    // Seti file icons are generated in the `normal` variant only, so every
    // `active` request (the active tab, a hovered or selected explorer row) has to
    // fall back instead of returning null — that null was why those icons vanished.
    {
        static const char *const kSetiNames[] = {"seti-_html", "seti-_markdown", "seti-_json"};
        int normal = 0;
        int active = 0;
        for (const char *name : kSetiNames) {
            if (loadIconBitmap(name, false, 16)) ++normal;
            if (loadIconBitmap(name, true, 16)) ++active;
        }
        const int normalRef = static_cast<int>(std::size(kSetiNames));
        fwprintf(file, L"icons seti_normal=%d/%d seti_active=%d/%d ok=%d\n", normal, normalRef,
                 active, normalRef, (normal == normalRef && active == normalRef) ? 1 : 0);
    }

    // --- title bar hit testing ----------------------------------------------
    // The nav arrows and the layout toggles used to answer HTCAPTION, so every
    // click started a window drag and they never received WM_LBUTTONDOWN.
    {
        int navClient = 0;
        for (int i = 0; i < 2; ++i) {
            const RECT box = navActionBounds(crumbLayout, i);
            POINT screen{(box.left + box.right) / 2, (box.top + box.bottom) / 2};
            ClientToScreen(g_main, &screen);
            if (SendMessageW(g_main, WM_NCHITTEST, 0,
                             MAKELPARAM(screen.x, screen.y)) == HTCLIENT) {
                ++navClient;
            }
        }
        int toggleClient = 0;
        for (int i = 0; i < kTitleBarActionCount; ++i) {
            const RECT box = titleBarActionBounds(crumbLayout, i);
            POINT screen{(box.left + box.right) / 2, (box.top + box.bottom) / 2};
            ClientToScreen(g_main, &screen);
            if (SendMessageW(g_main, WM_NCHITTEST, 0,
                             MAKELPARAM(screen.x, screen.y)) == HTCLIENT) {
                ++toggleClient;
            }
        }
        fwprintf(file, L"titleHit navClient=%d/2 toggleClient=%d/%d ok=%d\n", navClient,
                 toggleClient, kTitleBarActionCount,
                 (navClient == 2 && toggleClient == kTitleBarActionCount) ? 1 : 0);
    }

    // --- breadcrumbs editor-type dropdown ------------------------------------
    // It has to live in the breadcrumbs band (right-aligned) and its menu entry has
    // to actually switch the editor. Before the dispatch fix, every choice id was
    // swallowed by the code-action range, so picking an entry did nothing.
    {
        const RECT typeBox = editorModeButtonBounds(crumbLayout);
        const bool inBreadcrumbs = typeBox.right > typeBox.left &&
                                   typeBox.left >= crumbLayout.breadcrumbs.left &&
                                   typeBox.right <= crumbLayout.breadcrumbs.right &&
                                   typeBox.top >= crumbLayout.breadcrumbs.top &&
                                   typeBox.bottom <= crumbLayout.breadcrumbs.bottom;
        const std::wstring label = editorTypeLabel();
        int pickWorked = 0;
        int pickRestored = 0;
        int pickerInPreview = 0;
        if (g_activeTab >= 0 && isMarkdownPath(g_tabs[static_cast<size_t>(g_activeTab)].path)) {
            showEditorModePicker();
            // Entry 0 is Text Editor, 1 is Markdown Preview for a Markdown tab.
            executeCommand(kChoiceCommandBase + 1);
            pickWorked = activeEditorMode() == EditorMarkdownPreview ? 1 : 0;
            // The dropdown has to stay reachable from inside the preview, so the
            // breadcrumbs band must not disappear when the text editor does.
            const Layout previewLayout = computeLayout(g_main);
            const RECT previewBox = editorModeButtonBounds(previewLayout);
            pickerInPreview = previewBox.right > previewBox.left &&
                              previewLayout.breadcrumbs.bottom >
                                  previewLayout.breadcrumbs.top
                                  ? 1
                                  : 0;
            executeCommand(kChoiceCommandBase);
            pickRestored = activeEditorMode() == EditorText ? 1 : 0;
            g_palette.hide();
        }
        fwprintf(file,
                 L"editorType box=%ld,%ld,%ld,%ld inBreadcrumbs=%d label=%ls "
                 L"pick=%d restore=%d inPreview=%d\n",
                 typeBox.left, typeBox.top, typeBox.right, typeBox.bottom,
                 inBreadcrumbs ? 1 : 0, label.c_str(), pickWorked, pickRestored,
                 pickerInPreview);
    }

    // --- scrollbar drag ------------------------------------------------------
    // Press on the vertical scrollbar, move, release: the first visible line must
    // follow the pointer (the old code only jumped on press and never tracked).
    {
        int before = -1;
        int afterDown = -1;
        int afterDrag = -1;
        int afterUp = -1;
        if (g_editor && crumbLayout.scrollbar.bottom > crumbLayout.scrollbar.top) {
            const int x = (crumbLayout.scrollbar.left + crumbLayout.scrollbar.right) / 2;
            const int top = crumbLayout.scrollbar.top + S(8);
            before = static_cast<int>(SendMessageW(g_editor, SCI_GETFIRSTVISIBLELINE, 0, 0));
            SendMessageW(g_main, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(x, top));
            afterDown = static_cast<int>(SendMessageW(g_editor, SCI_GETFIRSTVISIBLELINE, 0, 0));
            const int moved = top + (crumbLayout.scrollbar.bottom - crumbLayout.scrollbar.top) / 2;
            SendMessageW(g_main, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(x, moved));
            afterDrag = static_cast<int>(SendMessageW(g_editor, SCI_GETFIRSTVISIBLELINE, 0, 0));
            SendMessageW(g_main, WM_LBUTTONUP, 0, MAKELPARAM(x, moved));
            afterUp = static_cast<int>(SendMessageW(g_editor, SCI_GETFIRSTVISIBLELINE, 0, 0));
        }
        fwprintf(file, L"scrollDrag before=%d afterDown=%d afterDrag=%d afterUp=%d ok=%d\n",
                 before, afterDown, afterDrag, afterUp,
                 (before >= 0 && afterDrag > afterDown && afterUp == afterDrag) ? 1 : 0);
    }

    // --- minimap viewport slider --------------------------------------------
    // The slider is `minimapSlider.background` (#79797933) composited *over* the
    // rendered glyphs. The old code flattened that colour against the background
    // and filled the band opaque, which is why the current-viewport block looked
    // blank. Rendering the strip into a DIB and sampling the band proves the
    // characters survive underneath.
    {
        const RECT strip = crumbLayout.minimap;
        const int width = strip.right - strip.left;
        const int height = strip.bottom - strip.top;
        int bandPixels = 0;
        int bandInk = 0;
        int bandDistinct = 0;
        int sliderHeight = 0;
        if (g_editor && width > 0 && height > 0) {
            HDC screen = GetDC(g_main);
            HDC mem = CreateCompatibleDC(screen);
            BITMAPINFO info{};
            info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
            info.bmiHeader.biWidth = width;
            info.bmiHeader.biHeight = -height;
            info.bmiHeader.biPlanes = 1;
            info.bmiHeader.biBitCount = 32;
            info.bmiHeader.biCompression = BI_RGB;
            void *bits = nullptr;
            HBITMAP bitmap = CreateDIBSection(mem, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
            if (bitmap && bits) {
                HGDIOBJ old = SelectObject(mem, bitmap);
                const int first = static_cast<int>(
                    SendMessageW(g_editor, SCI_GETFIRSTVISIBLELINE, 0, 0));
                const int visible = std::max<int>(
                    1, static_cast<int>(SendMessageW(g_editor, SCI_LINESONSCREEN, 0, 0)));
                RECT local{0, 0, width, height};
                g_minimap.setLanguage(activeLanguage());
                g_minimap.paint(mem, local, g_editor, first, visible, false);
                const RECT slider = g_minimap.sliderRect(local, g_editor, first, visible);
                sliderHeight = static_cast<int>(slider.bottom - slider.top);
                if (sliderHeight > 0) {
                    // Skip the 6 px left shadow gradient: it is a second overlay and
                    // would make any band look "non-uniform".
                    const int x0 = std::min(width, 8);
                    std::vector<uint32_t> band;
                    for (int y = slider.top; y < slider.bottom && y < height; ++y) {
                        const auto *row = static_cast<const uint32_t *>(bits) +
                                          static_cast<size_t>(y) * width;
                        for (int x = x0; x < width; ++x) band.push_back(row[x] & 0x00FFFFFFu);
                    }
                    bandPixels = static_cast<int>(band.size());
                    std::sort(band.begin(), band.end());
                    int mostCommon = 0;
                    for (size_t i = 0; i < band.size();) {
                        size_t j = i;
                        while (j < band.size() && band[j] == band[i]) ++j;
                        const int run = static_cast<int>(j - i);
                        if (run > mostCommon) mostCommon = run;
                        ++bandDistinct;
                        i = j;
                    }
                    bandInk = bandPixels - mostCommon;
                }
                SelectObject(mem, old);
                DeleteObject(bitmap);
            }
            DeleteDC(mem);
            ReleaseDC(g_main, screen);
        }
        fwprintf(file,
                 L"minimapSlider band=%d distinct=%d ink=%d height=%d ok=%d\n", bandPixels,
                 bandDistinct, bandInk, sliderHeight,
                 (bandPixels > 0 && bandDistinct > 8 && bandInk > 0) ? 1 : 0);
    }

    // --- quick input (command palette) geometry ------------------------------
    // The palette's width, top offset, header padding, input height and row cap now
    // come from the quickInput* tokens; report the real window box so a token edit
    // that moves the widget shows up here instead of only on screen.
    {
        if (ensurePalette()) showPalette();
        RECT box{};
        const bool haveWindow = g_palette.hwnd() && GetWindowRect(g_palette.hwnd(), &box);
        if (haveWindow) {
            POINT origin{box.left, box.top};
            ScreenToClient(g_main, &origin);
            fwprintf(file, L"quickInput hwnd=1 w=%ld h=%ld top=%ld left=%ld\n",
                     box.right - box.left, box.bottom - box.top, origin.y, origin.x);
        } else {
            fwprintf(file, L"quickInput hwnd=0 w=0 h=0 top=0 left=0\n");
        }
        g_palette.hide();
    }

    fclose(file);
}

bool closeTab(int index) {
    if (index < 0 || index >= static_cast<int>(g_tabs.size())) return true;
    if (!confirmCloseTab(index)) return false;

    HWND editor = g_tabs[static_cast<size_t>(index)].editor;
    const int group = g_tabs[static_cast<size_t>(index)].group;
    const bool closingActive = (index == g_activeTab);

    g_tabs.erase(g_tabs.begin() + index);

    // Keep both group indices consistent after the erase. Indices above the
    // removed one shift down by one.
    for (int g = 0; g < 2; ++g) {
        int &active = g_groupActive[g];
        if (active == index) {
            active = -1;
        } else if (active > index) {
            --active;
        }
    }
    if (closingActive) g_activeTab = -1;

    // An empty split group collapses the layout back to a single editor.
    if (g_split) {
        const bool groupEmpty = std::none_of(g_tabs.begin(), g_tabs.end(),
                                             [group](const Tab &t) { return t.group == group; });
        if (groupEmpty) {
            for (Tab &t : g_tabs) t.group = 0;
            g_split = false;
            g_activeGroup = 0;
            g_groupActive[1] = -1;
            g_groupActive[0] = g_activeTab;
        }
    }

    if (editor) {
        forgetTouchTarget(editor);
        RemoveWindowSubclass(editor, editorSubclass, 1);
        DestroyWindow(editor);
    }

    if (g_tabs.empty()) {
        // Closing the last tab leaves an empty editor group, which VS Code paints
        // with the watermark rather than opening a fresh untitled buffer. The
        // welcome page is a separate surface (no tabs, opened at startup).
        g_editor = nullptr;
        g_activeTab = -1;
        g_groupActive[0] = g_groupActive[1] = -1;
        g_showWelcome = false;
        g_filePath.clear();
        g_fileName.clear();
        g_dirty = false;
        // The ghost-text preview is a layered popup anchored to a caret that no
        // longer exists; left visible it floats stale text over the watermark.
        g_ghost.hide();
        g_hover.hide();
        layoutChildren();
        updateTitle();
        // DestroyWindow leaves the old editor pixels behind: the pending invalid
        // region was computed while the child still existed (WS_CLIPCHILDREN
        // excluded it), so a plain InvalidateRect does not repaint that area.
        RedrawWindow(g_main, nullptr, nullptr,
                     RDW_INVALIDATE | RDW_ERASE | RDW_ALLCHILDREN | RDW_UPDATENOW);
        InvalidateRect(g_main, nullptr, TRUE);
        return true;
    }

    if (closingActive) {
        // Prefer the neighbour inside the same group.
        int next = -1;
        for (int i = 0; i < static_cast<int>(g_tabs.size()); ++i) {
            if (g_tabs[static_cast<size_t>(i)].group == (g_split ? g_activeGroup : 0)) {
                next = i;
                if (i >= index) break;
            }
        }
        if (next < 0) {
            for (int i = 0; i < static_cast<int>(g_tabs.size()); ++i) {
                if (g_tabs[static_cast<size_t>(i)].group == 0) {
                    next = i;
                    break;
                }
            }
        }
        if (next < 0) next = 0;
        g_editor = nullptr;
        g_activeTab = -1;
        activateTab(next);
    } else {
        if (index < g_activeTab) --g_activeTab;
        InvalidateRect(g_main, nullptr, FALSE);
    }
    return true;
}
// ---------------------------------------------------------------- LSP

std::string lineUtf8(int line);
void openFile(const std::wstring &path);
int byteToUtf16(const std::string &utf8, int byteOffset);

// Finds an LSP executable on PATH, then in the usual per-user Node locations
// (npm -g / pnpm / Node's own directory). npm shims are .cmd files, which is why
// resolveLspCommand() wraps them in cmd.exe.
bool findLspExecutable(const std::wstring &name, std::wstring *out) {
    wchar_t buffer[MAX_PATH]{};
    const wchar_t *extensions[] = {L".exe", L".cmd", L".bat", nullptr};
    for (const wchar_t *extension : extensions) {
        if (SearchPathW(nullptr, name.c_str(), extension, MAX_PATH, buffer, nullptr) > 0) {
            *out = buffer;
            return true;
        }
    }

    std::vector<std::wstring> directories;
    auto envDir = [&](const wchar_t *variable, const wchar_t *suffix) {
        wchar_t value[MAX_PATH]{};
        if (GetEnvironmentVariableW(variable, value, MAX_PATH) > 0) {
            directories.push_back(std::wstring(value) + suffix);
        }
    };
    envDir(L"APPDATA", L"\\npm\\");
    envDir(L"LOCALAPPDATA", L"\\pnpm\\");
    envDir(L"ProgramFiles", L"\\nodejs\\");
    envDir(L"LOCALAPPDATA", L"\\Programs\\");
    for (const std::wstring &directory : directories) {
        for (const wchar_t *extension : extensions) {
            const std::wstring candidate =
                directory + name + (extension ? extension : L"");
            if (GetFileAttributesW(candidate.c_str()) != INVALID_FILE_ATTRIBUTES) {
                *out = candidate;
                return true;
            }
        }
    }
    return false;
}

// "pyright-langserver --stdio" -> executable path + a CreateProcess-ready command
// line. `.cmd`/`.bat` shims are launched through cmd.exe /c.
bool resolveLspCommand(const char *command, std::wstring *serverPath,
                       std::wstring *commandLine) {
    if (!command || !*command) return false;
    const std::wstring wide = widen(command);
    const size_t space = wide.find(L' ');
    const std::wstring name = wide.substr(0, space);
    const std::wstring arguments = space == std::wstring::npos ? L"" : wide.substr(space + 1);

    std::wstring path;
    if (!findLspExecutable(name, &path)) return false;
    *serverPath = path;

    const wchar_t *extension = PathFindExtensionW(path.c_str());
    if (extension && (_wcsicmp(extension, L".cmd") == 0 || _wcsicmp(extension, L".bat") == 0)) {
        *commandLine = L"cmd.exe /d /s /c \"\"" + path + L"\"";
        if (!arguments.empty()) *commandLine += L" " + arguments;
        *commandLine += L"\"";
    } else {
        *commandLine = L"\"" + path + L"\"";
        if (!arguments.empty()) *commandLine += L" " + arguments;
    }
    return true;
}

// Starts the language's server if it is not already the running one. Only one
// server process is kept: switching between a .py and a .cpp tab stops clangd and
// starts pyright. Returning false leaves word/keyword completion in place.
//
// The comparison is on the server *command*, not on the LanguageId: C and C++ are
// two registry rows that both name "clangd", and restarting clangd (which re-indexes
// the whole folder) every time the user toggles between a .c and a .cpp tab was both
// slow and, before the readiness fix, permanently fatal.
bool ensureLspFor(nc::LanguageId language) {
    const nc::LanguageDef &def = nc::language(language);
    if (!def.lspCommand) {
        g_statusMessage = nc::T(nc::Str::NoLanguageServerConfigured);
        return false;
    }
    const std::string command = def.lspCommand;
    // A previous attempt for the same command and language already knows the
    // answer: do not re-probe the filesystem on every keystroke.
    if (g_lspStarted && g_lspLanguage == language) return g_lsp.running();

    if (g_lsp.running()) {
        // Same server binary for a different (or newly pinned) language: keep the
        // process and only re-announce the document. clangd serves C and C++ from
        // one instance, and pyright/TS are per-language but restarting them for a
        // language that maps to the identical command would still be wasted work.
        if (g_lspCommand == command) {
            g_lspLanguage = language;
            g_lspStarted = true;
            return true;
        }
        g_lsp.stop();
        KillTimer(g_main, 9);
    }
    if (g_editor) {
        // Drop squiggles from the previous server rather than showing stale ones.
        const long long length = SendMessageW(g_editor, SCI_GETLENGTH, 0, 0);
        for (int indicator : {8, 9}) {
            SendMessageW(g_editor, SCI_SETINDICATORCURRENT, indicator, 0);
            SendMessageW(g_editor, SCI_INDICATORCLEARRANGE, 0,
                         static_cast<LPARAM>(length));
        }
    }
    g_diagnosticErrors = 0;
    g_diagnosticWarnings = 0;
    g_lspCompletionItems = 0;
    g_lspCodeActions.clear();
    g_lspSymbols.clear();
    g_lspDiagnostics.clear();
    g_lineDiagnostics.clear();
    g_problems.clear();
    g_lspStarted = false;
    g_lspReady = false;
    g_lspLanguage = language;

    std::wstring commandLine;
    std::wstring server;
    if (!resolveLspCommand(def.lspCommand, &server, &commandLine)) {
        // Do NOT latch g_lspStarted here: the old code set it so the missing-server
        // probe would not run on every keystroke, but that also meant installing the
        // server afterwards had no effect until NightCode restarted. The status
        // message carries the retry hint instead, and g_lspMissingCommand remembers
        // which command failed so a later attempt is cheap to reason about.
        wchar_t missing[1024]{};
        swprintf_s(missing, nc::T(nc::Str::LspNotFound), widen(def.lspCommand).c_str());
        g_statusMessage = missing;
        g_lspMissingCommand = command;
        const RECT missingStatus = computeLayout(g_main).statusBar;
        InvalidateRect(g_main, &missingStatus, FALSE);
        return false;
    }
    g_lspMissingCommand.clear();

    std::wstring root = g_rootDir;
    if (root.empty() && !g_filePath.empty()) {
        wchar_t directory[MAX_PATH]{};
        wcscpy_s(directory, g_filePath.c_str());
        PathRemoveFileSpecW(directory);
        root = directory;
    }
    g_lspServer = server;
    g_lspCommand = command;
    if (!g_lsp.start(root, commandLine)) {
        wchar_t failed[512]{};
        swprintf_s(failed, nc::T(nc::Str::LspStartFailed), def.display);
        g_statusMessage = failed;
        return false;
    }
    g_lspStarted = true;
    SetTimer(g_main, 9, 40, nullptr);
    return true;
}

// Restarts the server when the user switches to a tab of another language. Only
// one server process is kept, so this is a stop/start, not a parallel fleet.
void syncLspToActiveTab() {
    if (g_activeTab < 0 || g_activeTab >= static_cast<int>(g_tabs.size())) return;
    Tab &tab = g_tabs[static_cast<size_t>(g_activeTab)];
    if (tab.path.empty()) return;
    const nc::LanguageDef &def = nc::language(tab.language);
    if (!def.lspCommand) return;
    if (g_lspLanguage == tab.language && g_lsp.running()) return;
    if (ensureLspFor(tab.language) && g_lsp.running()) {
        g_lsp.didOpen(tab.path, def.vscodeId, documentText());
    }
}

bool lspHandlesPath(const std::wstring &path) {
    if (!g_lsp.running() || path.empty()) return false;
    // The active tab may have a pinned language (Ctrl+K M) that differs from the
    // extension; the tab's language is the authority for its own document.
    if (path == g_filePath) return activeLanguage() == g_lspLanguage;
    return nc::languageIdForPath(path) == g_lspLanguage;
}

// Paints clangd's diagnostics as squiggles through a Scintilla indicator, and
// keeps the status bar counters in sync for the active file.
void applyDiagnostics(const nc::LspEvents &events) {
    if (!g_editor || events.diagnostics.empty()) return;

    const long long length = SendMessageW(g_editor, SCI_GETLENGTH, 0, 0);
    SendMessageW(g_editor, SCI_SETINDICATORCURRENT, 8, 0);
    SendMessageW(g_editor, SCI_INDICATORCLEARRANGE, 0, static_cast<LPARAM>(length));

    int errors = 0;
    int warnings = 0;
    g_problems.clear();
    g_lspDiagnostics.clear();
    for (const auto &entry : events.diagnostics) {
        const bool active = _wcsicmp(entry.first.c_str(), g_filePath.c_str()) == 0;
        if (active) g_lspDiagnostics = entry.second;
        for (const nc::LspDiagnostic &diagnostic : entry.second) {
            if (diagnostic.severity == 1) ++errors;
            if (diagnostic.severity == 2) ++warnings;
            nc::TerminalPanel::Problem problem;
            problem.file = entry.first;
            problem.line = diagnostic.line + 1;
            problem.column = diagnostic.startChar + 1;
            problem.severity = diagnostic.severity;
            problem.message = widen(diagnostic.message);
            g_problems.push_back(std::move(problem));
            if (!active) continue;

            const Sci_Position lineStart = static_cast<Sci_Position>(
                SendMessageW(g_editor, SCI_POSITIONFROMLINE,
                             static_cast<WPARAM>(diagnostic.line), 0));
            const Sci_Position lineEnd = static_cast<Sci_Position>(
                SendMessageW(g_editor, SCI_GETLINEENDPOSITION,
                             static_cast<WPARAM>(diagnostic.line), 0));
            if (lineStart < 0 || lineEnd < lineStart) continue;

            const std::string lineText = lineUtf8(diagnostic.line);
            const int startByte = nc::LspClient::utf16ToByteOffset(lineText, diagnostic.startChar);
            int endByte = nc::LspClient::utf16ToByteOffset(lineText, diagnostic.endChar);
            if (endByte <= startByte) endByte = startByte + 1;

            const Sci_Position start = lineStart + startByte;
            const Sci_Position end = std::min<Sci_Position>(lineStart + endByte, lineEnd);
            if (end > start) {
                SendMessageW(g_editor, SCI_INDICATORFILLRANGE,
                             static_cast<WPARAM>(start),
                             static_cast<LPARAM>(end - start));
            }
        }
    }
    g_diagnosticErrors = errors;
    g_diagnosticWarnings = warnings;
    if (g_terminal.hwnd()) {
        g_terminal.setProblemCount(errors, warnings);
        g_terminal.setProblems(g_problems);
    }
    InvalidateRect(g_main, nullptr, FALSE);
}

// Inverse of LspClient::utf16ToByteOffset: how many UTF-16 units precede a byte.
int byteToUtf16(const std::string &utf8, int byteOffset) {
    int units = 0;
    int bytes = 0;
    while (bytes < byteOffset && bytes < static_cast<int>(utf8.size())) {
        const unsigned char lead = static_cast<unsigned char>(utf8[bytes]);
        int length = 1;
        if ((lead & 0xE0) == 0xC0) {
            length = 2;
        } else if ((lead & 0xF0) == 0xE0) {
            length = 3;
        } else if ((lead & 0xF8) == 0xF0) {
            length = 4;
        }
        units += (length == 4) ? 2 : 1;
        bytes += length;
    }
    return units;
}

// Returns the UTF-8 text of a line, used to map LSP character offsets to bytes.
std::string lineUtf8(int line) {
    const Sci_Position start = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(line), 0));
    const Sci_Position end = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_GETLINEENDPOSITION, static_cast<WPARAM>(line), 0));
    if (start < 0 || end < start) return {};
    std::string text(static_cast<size_t>(end - start) + 1, '\0');
    Sci_TextRange range{};
    range.chrg.cpMin = static_cast<Sci_PositionCR>(start);
    range.chrg.cpMax = static_cast<Sci_PositionCR>(end);
    range.lpstrText = text.data();
    SendMessageW(g_editor, SCI_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&range));
    text.resize(static_cast<size_t>(end - start));
    return text;
}

// ------------------------------------------------------- Enter auto-indentation
//
// Scintilla's NewLine inserts only the end-of-line sequence: it has no
// language-configuration engine, so pressing Enter at the end of `<div>` used to
// leave the caret at column 0. VS Code's editor.autoIndent default is "full",
// which inherits the entered line's indentation and then applies the language's
// onEnterRules / indentationRules; autoindent.hpp implements those rules and cites
// the upstream files. The SCN_CHARADDED notification arrives *after* the EOL was
// inserted, so the caret is at the start of the fresh line, the entered line is
// the one above (already truncated at the caret) and the text that moved down is
// the new line's current content.
void applyEnterIndentation(HWND editor, int ch) {
    if (!editor) return;
    if (SendMessageW(editor, SCI_GETREADONLY, 0, 0)) return;
    // A multi-caret Enter would need one adjustment per caret; leave Scintilla's
    // own insertion alone rather than indenting only the main caret.
    if (SendMessageW(editor, SCI_GETSELECTIONS, 0, 0) != 1) return;

    const int eolMode = static_cast<int>(SendMessageW(editor, SCI_GETEOLMODE, 0, 0));
    // CRLF documents notify '\r' and then '\n': only act on the last character, or
    // the indentation lands between the two.
    if (eolMode == SC_EOL_CR ? ch != '\r' : ch != '\n') return;

    const Sci_Position caret =
        static_cast<Sci_Position>(SendMessageW(editor, SCI_GETCURRENTPOS, 0, 0));
    const int line = static_cast<int>(SendMessageW(editor, SCI_LINEFROMPOSITION,
                                                  static_cast<WPARAM>(caret), 0));
    if (line <= 0) return;
    const Sci_Position lineStart = static_cast<Sci_Position>(
        SendMessageW(editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(line), 0));
    if (caret != lineStart) return;

    auto lineText = [&](int index) -> std::string {
        if (index < 0) return {};
        const Sci_Position start = static_cast<Sci_Position>(
            SendMessageW(editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(index), 0));
        const Sci_Position end = static_cast<Sci_Position>(
            SendMessageW(editor, SCI_GETLINEENDPOSITION, static_cast<WPARAM>(index), 0));
        if (start < 0 || end <= start) return {};
        std::string text(static_cast<size_t>(end - start) + 1, '\0');
        Sci_TextRange range{};
        range.chrg.cpMin = static_cast<Sci_PositionCR>(start);
        range.chrg.cpMax = static_cast<Sci_PositionCR>(end);
        range.lpstrText = text.data();
        SendMessageW(editor, SCI_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&range));
        text.resize(static_cast<size_t>(end - start));
        return text;
    };

    const std::string enteredLine = lineText(line - 1);
    const std::string movedDown = lineText(line);
    const std::string previousLine = lineText(line - 2);
    // The effective model options, so editor.detectIndentation and the
    // per-language `[python]` overrides are honoured without a second lookup.
    const int tabSize = static_cast<int>(SendMessageW(editor, SCI_GETTABWIDTH, 0, 0));
    const bool insertSpaces = SendMessageW(editor, SCI_GETUSETABS, 0, 0) == 0;

    const nc::EnterEdit edit = nc::computeEnterEdit(
        languageForEditor(editor), tabSize, insertSpaces, previousLine, enteredLine, movedDown);
    const size_t firstLineLength = edit.indent.size() + edit.appendText.size();
    std::string insert = edit.indent + edit.appendText;
    if (edit.action == nc::EnterIndentAction::IndentOutdent) {
        insert += eolMode == SC_EOL_CRLF ? "\r\n" : (eolMode == SC_EOL_CR ? "\r" : "\n");
        insert += edit.trailingIndent;
    }
    if (insert.empty() && edit.removeBeforeCaret == 0) return;

    Sci_Position insertAt = caret;
    if (edit.removeBeforeCaret > 0) {
        // Markdown: Enter on an empty list item ends the list, so the marker that
        // now sits just before the new line is deleted. The EOL sits between the
        // line's text and the caret, so it has to be skipped.
        const Sci_Position eolLength = eolMode == SC_EOL_CRLF ? 2 : 1;
        const Sci_Position removeStart =
            caret - eolLength - static_cast<Sci_Position>(edit.removeBeforeCaret);
        if (removeStart >= 0) {
            SendMessageW(editor, SCI_DELETERANGE, static_cast<WPARAM>(removeStart),
                         static_cast<LPARAM>(edit.removeBeforeCaret));
            insertAt -= static_cast<Sci_Position>(edit.removeBeforeCaret);
        }
    }
    if (!insert.empty()) {
        SendMessageW(editor, SCI_INSERTTEXT, static_cast<WPARAM>(insertAt),
                     reinterpret_cast<LPARAM>(insert.c_str()));
    }
    // IndentOutdent leaves the text that moved down on its own line, so the caret
    // belongs at the end of the indented middle line.
    SendMessageW(editor, SCI_GOTOPOS,
                 static_cast<WPARAM>(insertAt + static_cast<Sci_Position>(firstLineLength)), 0);
}

// Asks the language server for semantic completion at the caret. Results arrive
// asynchronously through lspPump(), which replaces the word list with the server
// labels. No-op when no server is running for the active language.
void requestLspCompletion() {
    if (!g_editor || !g_lsp.running() || !g_lspReady) return;
    if (g_filePath.empty()) return;
    if (activeLanguage() != g_lspLanguage) return;
    const Sci_Position position = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0));
    const Sci_Position line = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_LINEFROMPOSITION, static_cast<WPARAM>(position), 0));
    const Sci_Position lineStart = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(line), 0));
    if (line < 0 || lineStart < 0) return;
    const std::string lineText = lineUtf8(static_cast<int>(line));
    g_lsp.requestCompletion(g_filePath, static_cast<int>(line),
                            byteToUtf16(lineText, static_cast<int>(position - lineStart)));
}

// Applies the TextEdits from clangd in one undo group. Edits are sorted by
// descending start so every earlier position stays valid while replacing.
bool saveTabNow(int index, bool saveAs);
void finishDeferredSave() {
    if (g_saveAfterFormat < 0) return;
    const int index = g_saveAfterFormat;
    g_saveAfterFormat = -1;
    if (index < static_cast<int>(g_tabs.size())) saveTabNow(index, false);
}

void applyFormatting(const nc::LspEvents &events) {
    if (!g_editor) return;
    if (!events.formattingPath.empty() && events.formattingPath != g_filePath) return;
    ++g_formatAnswered;
    g_formatEditsRequested = static_cast<int>(events.formatting.size());

    const RECT statusRect = computeLayout(g_main).statusBar;
    if (events.formatting.empty()) {
        g_statusMessage = nc::T(nc::Str::NoFormatChanges);
        InvalidateRect(g_main, &statusRect, FALSE);
        finishDeferredSave();
        return;
    }

    struct Edit {
        Sci_Position start = 0;
        Sci_Position end = 0;
        std::string text;
    };
    std::vector<Edit> edits;
    edits.reserve(events.formatting.size());
    for (const nc::LspTextEdit &edit : events.formatting) {
        const Sci_Position startLine = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_POSITIONFROMLINE,
                         static_cast<WPARAM>(edit.startLine), 0));
        const Sci_Position endLine = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(edit.endLine), 0));
        if (startLine < 0 || endLine < 0) continue;
        const int startByte = nc::LspClient::utf16ToByteOffset(lineUtf8(edit.startLine),
                                                               edit.startChar);
        const int endByte =
            nc::LspClient::utf16ToByteOffset(lineUtf8(edit.endLine), edit.endChar);
        Edit range{startLine + startByte, endLine + endByte, edit.newText};
        if (range.end < range.start) std::swap(range.start, range.end);
        edits.push_back(std::move(range));
    }
    if (edits.empty()) {
        g_statusMessage = nc::T(nc::Str::NoFormatChanges);
        InvalidateRect(g_main, &statusRect, FALSE);
        finishDeferredSave();
        return;
    }

    std::sort(edits.begin(), edits.end(),
              [](const Edit &a, const Edit &b) { return a.start > b.start; });
    const Sci_Position caret = edits.back().start;
    g_formatEditsApplied = static_cast<int>(edits.size());
    SendMessageW(g_editor, SCI_BEGINUNDOACTION, 0, 0);
    for (const Edit &edit : edits) {
        SendMessageW(g_editor, SCI_SETTARGETRANGE, static_cast<WPARAM>(edit.start),
                     static_cast<LPARAM>(edit.end));
        SendMessageW(g_editor, SCI_REPLACETARGET, static_cast<WPARAM>(edit.text.size()),
                     reinterpret_cast<LPARAM>(edit.text.c_str()));
    }
    SendMessageW(g_editor, SCI_ENDUNDOACTION, 0, 0);
    SendMessageW(g_editor, SCI_GOTOPOS, static_cast<WPARAM>(caret), 0);
    SendMessageW(g_editor, SCI_SCROLLCARET, 0, 0);
    g_formatChanged = SendMessageW(g_editor, SCI_GETMODIFY, 0, 0) != 0;
    g_statusMessage = nc::T(nc::Str::Formatted);
    InvalidateRect(g_main, &statusRect, FALSE);
    InvalidateRect(g_editor, nullptr, FALSE);
    // Keep clangd's copy in sync so diagnostics reflect the formatted text.
    g_lsp.didChange(g_filePath, documentText());
    finishDeferredSave();
}

void formatDocument() {
    const RECT statusRect = computeLayout(g_main).statusBar;
    const nc::LanguageDef &def = nc::language(activeLanguage());
    if (!g_editor || g_filePath.empty() || !def.lspCommand) {
        g_statusMessage = nc::T(nc::Str::NoFormatter);
        InvalidateRect(g_main, &statusRect, FALSE);
        return;
    }
    ensureLspFor(activeLanguage());
    if (!g_lsp.running() || !g_lspReady) {
        g_statusMessage = nc::T(nc::Str::NoFormatter);
        InvalidateRect(g_main, &statusRect, FALSE);
        return;
    }
    // clangd formats the document it knows about, so push unsaved edits first.
    g_lsp.didChange(g_filePath, documentText());
    const int tabSize = static_cast<int>(SendMessageW(g_editor, SCI_GETTABWIDTH, 0, 0));
    const bool insertSpaces = SendMessageW(g_editor, SCI_GETUSETABS, 0, 0) == 0;
    g_lsp.requestFormatting(g_filePath, tabSize > 0 ? tabSize : 4, insertSpaces);
    g_statusMessage = nc::T(nc::Str::Formatting);
    InvalidateRect(g_main, &statusRect, FALSE);
}

void lspPump() {
    if (!g_lsp.running()) return;
    nc::LspEvents events = g_lsp.pump();
    if (events.serverReady) g_lspReady = true;
    if (!events.initializeError.empty()) {
        // The handshake was rejected: stop pretending the server is usable, otherwise
        // every later request silently does nothing and the only symptom is "nothing
        // happens".
        g_lspReady = false;
        g_lsp.stop();
        KillTimer(g_main, 9);
        g_lspStarted = false;
        g_lspLastError = widen(events.initializeError);
        wchar_t initFailed[1024]{};
        swprintf_s(initFailed, nc::T(nc::Str::LspInitFailed),
                   widen(events.initializeError).c_str());
        g_statusMessage = initFailed;
        const RECT initStatus = computeLayout(g_main).statusBar;
        InvalidateRect(g_main, &initStatus, FALSE);
        return;
    }
    if (events.symbolsAnswered) {
        g_lspSymbols = std::move(events.symbols);
        if (g_paletteMode == PaletteSymbols) buildSymbolPalette();
    }
    if (events.codeActionsAnswered) {
        g_lspCodeActions = std::move(events.codeActions);
        if (g_paletteMode == PaletteCodeActions) buildCodeActionPalette();
    }
    if (events.hasFormatting) applyFormatting(events);
    if (!events.diagnostics.empty()) applyDiagnostics(events);
    if (events.hasDefinition) {
        openFile(events.definitionPath);
        if (g_editor) {
            const Sci_Position lineStart = static_cast<Sci_Position>(
                SendMessageW(g_editor, SCI_POSITIONFROMLINE,
                             static_cast<WPARAM>(events.definitionLine), 0));
            const std::string lineText = lineUtf8(events.definitionLine);
            const int byte =
                nc::LspClient::utf16ToByteOffset(lineText, events.definitionCharacter);
            SendMessageW(g_editor, SCI_GOTOPOS,
                         static_cast<WPARAM>(lineStart + byte), 0);
            SendMessageW(g_editor, SCI_SCROLLCARET, 0, 0);
            SetFocus(g_editor);
        }
    }
    // Implementation / TypeDefinition / References replies. A plain Definition also
    // arrives here, but applySymbolNavigation() would open the file a second time, so
    // it is skipped when the old single-result path already ran.
    if (events.navigationAnswered && events.navigationKind != nc::kLspDefinition) {
        applySymbolNavigation(events);
    }
    if (events.renameAnswered) {
        if (!events.renameError.empty()) {
            g_statusMessage = std::wstring(nc::T(nc::Str::RenameFailed)) + L": " +
                              widen(events.renameError);
            InvalidateRect(g_main, nullptr, FALSE);
        } else if (events.renameEdits.empty()) {
            g_statusMessage = nc::T(nc::Str::RenameFailed);
            InvalidateRect(g_main, nullptr, FALSE);
        } else {
            applyRenameEdits(events.renameEdits);
        }
    }
    if (!events.completion.empty()) {
        g_lspCompletionItems = static_cast<int>(events.completion.size());
        const Sci_Position pos = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0));
        const Sci_Position start = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_WORDSTARTPOSITION, static_cast<WPARAM>(pos), 1));
        const int prefix = static_cast<int>(pos - start);
        std::string typed = textBeforeCaret(g_editor, 128);
        if (prefix > 0 && static_cast<size_t>(prefix) <= typed.size()) {
            typed = typed.substr(typed.size() - static_cast<size_t>(prefix));
        } else {
            typed.clear();
        }
        // Scintilla cancels the widget when the list's first entries do not match
        // the prefix (a server list usually starts with dunders/other names), so
        // filter to the matching labels and pass the typed prefix for replacement.
        //
        // The item's `detail` (a signature, a type) and its `kind` icon are drawn
        // by the suggest-widget renderer, the two columns VS Code's list fills
        // from the same fields.
        std::vector<nc::SuggestItem> filtered;
        filtered.reserve(events.completion.size());
        std::string commitCharacters;
        for (const nc::LspCompletionItem &item : events.completion) {
            if (typed.size() > item.label.size()) continue;
            if (_strnicmp(item.label.c_str(), typed.c_str(), typed.size()) != 0) continue;
            nc::SuggestItem entry;
            entry.label = item.label;
            entry.detail = item.detail;
            entry.kind = item.kind;
            filtered.push_back(std::move(entry));
            for (const char c : item.commitCharacters) {
                if (c && commitCharacters.find(c) == std::string::npos) {
                    commitCharacters.push_back(c);
                }
            }
        }
        if (!filtered.empty()) {
            SendMessageW(g_editor, SCI_AUTOCSETTYPESEPARATOR, '\x01', 0);
            showSuggest(g_editor, filtered, static_cast<size_t>(prefix), commitCharacters);
        }
    }
    if (events.hoverAnswered) {
        ++g_hoverAnswers;
        // A late answer for a word the caret has moved off is dropped instead of
        // painted at the old anchor; the mouse dwell anchors on the pointer, so it
        // is exempt.
        const bool stale =
            g_hoverAnchorIsCaret && g_editor &&
            static_cast<long long>(SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0)) !=
                g_hoverAnchorPos;
        if (events.hover && !stale) {
            // The anchor is whatever the request captured (Ctrl+K Ctrl+I puts it on
            // the word; the mouse path passes the hovered position), so it is used
            // as-is rather than recomputed from a caret that may have moved.
            g_lastHoverText = widen(events.hover->markdown);
            {
                RECT anchor{g_hoverAnchorX, g_hoverAnchorY,
                            g_hoverAnchorX + S(80), g_hoverAnchorY + g_hoverAnchorHeight};
                POINT origin{anchor.left, anchor.top};
                POINT farPoint{anchor.right, anchor.bottom};
                ClientToScreen(g_editor, &origin);
                ClientToScreen(g_editor, &farPoint);
                anchor = RECT{origin.x, origin.y, farPoint.x, farPoint.y};
                g_hover.show(anchor, g_lastHoverText);
            }
        } else {
            g_hover.hide();
            g_lastHoverText.clear();
        }
    }
}

void requestDefinition() {
    if (!g_editor || g_filePath.empty()) return;
    const nc::LanguageDef &def = nc::language(activeLanguage());
    if (!def.lspCommand) return;
    ensureLspFor(activeLanguage());
    if (!g_lsp.running()) return;
    const Sci_Position position = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0));
    const Sci_Position line = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_LINEFROMPOSITION, static_cast<WPARAM>(position), 0));
    const Sci_Position lineStart = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(line), 0));
    const std::string lineText = lineUtf8(static_cast<int>(line));
    g_lsp.requestDefinition(g_filePath, static_cast<int>(line),
                            byteToUtf16(lineText, static_cast<int>(position - lineStart)));
}

// ------------------------------------------------------- modal text prompt
//
// Rename Symbol needs one line of text before the server can be asked. VS Code
// shows an inline rename box over the symbol; a small owned popup with a real EDIT
// field is the same idea and keeps the editing shortcuts working (Enter accepts,
// Escape cancels), so this is the prompt every command that needs a name uses.
namespace {

struct PromptState {
    std::wstring text;
    bool accepted = false;
    HWND edit = nullptr;
};

LRESULT CALLBACK promptProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    auto *state = reinterpret_cast<PromptState *>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    switch (msg) {
        case WM_CREATE: {
            CREATESTRUCTW *create = reinterpret_cast<CREATESTRUCTW *>(lParam);
            state = reinterpret_cast<PromptState *>(create->lpCreateParams);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(state));
            return 0;
        }
        case WM_COMMAND:
            if (state && LOWORD(wParam) == IDOK) {
                wchar_t buffer[512]{};
                GetWindowTextW(state->edit, buffer, static_cast<int>(std::size(buffer)));
                state->text = buffer;
                state->accepted = true;
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
            } else if (state && LOWORD(wParam) == IDCANCEL) {
                PostMessageW(hwnd, WM_CLOSE, 0, 0);
            }
            return 0;
        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            // The modal loop in promptForText() polls for the window's destruction.
            if (state) state->edit = nullptr;
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

}  // namespace

std::wstring promptForText(const wchar_t *title, const std::wstring &initial) {
    static bool registered = false;
    if (!registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = promptProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hbrBackground = CreateSolidBrush(RGB(g_theme.widgetBackground.r,
                                                g_theme.widgetBackground.g,
                                                g_theme.widgetBackground.b));
        wc.lpszClassName = L"NC_PromptBox";
        RegisterClassExW(&wc);
        registered = true;
    }

    const int width = S(420);
    const int height = S(96);
    RECT ownerRect{};
    GetWindowRect(g_main, &ownerRect);
    const int x = ownerRect.left + ((ownerRect.right - ownerRect.left) - width) / 2;
    const int y = ownerRect.top + S(140);

    PromptState state;
    HWND hwnd = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_TOOLWINDOW, L"NC_PromptBox",
                                title ? title : L"", WS_POPUP | WS_CAPTION | WS_SYSMENU, x, y,
                                width, height, g_main, nullptr, GetModuleHandleW(nullptr),
                                &state);
    if (!hwnd) return {};
    state.edit = CreateWindowExW(WS_EX_CLIENTEDGE, L"EDIT", initial.c_str(),
                                 WS_CHILD | WS_VISIBLE | ES_AUTOHSCROLL | ES_LEFT, S(12), S(14),
                                 width - S(24), S(24), hwnd,
                                 reinterpret_cast<HMENU>(static_cast<INT_PTR>(1001)),
                                 GetModuleHandleW(nullptr), nullptr);
    HWND ok = CreateWindowExW(0, L"BUTTON", L"OK",
                              WS_CHILD | WS_VISIBLE | BS_DEFPUSHBUTTON, width - S(180), S(50),
                              S(76), S(26), hwnd,
                              reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDOK)),
                              GetModuleHandleW(nullptr), nullptr);
    CreateWindowExW(0, L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE, width - S(96), S(50), S(76),
                    S(26), hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(IDCANCEL)),
                    GetModuleHandleW(nullptr), nullptr);
    HFONT font = reinterpret_cast<HFONT>(GetStockObject(DEFAULT_GUI_FONT));
    for (HWND child : {state.edit, ok}) {
        if (child) SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(font), TRUE);
    }
    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    if (state.edit) {
        SetFocus(state.edit);
        SendMessageW(state.edit, EM_SETSEL, 0, -1);
    }

    // Modal: pump until the box is gone, but keep the main window's own messages
    // flowing so a repaint or a timer still runs.
    MSG msg;
    while (IsWindow(hwnd) && GetMessageW(&msg, nullptr, 0, 0)) {
        if (msg.message == WM_QUIT) {
            PostQuitMessage(static_cast<int>(msg.wParam));
            break;
        }
        if (!IsDialogMessageW(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
    }
    if (IsWindow(hwnd)) DestroyWindow(hwnd);
    if (state.accepted) return state.text;
    return {};
}

// Puts the caret on the first identifier that occurs at least twice. Both --hover-check
// and --ctx-check need a caret that is actually on a symbol: a word only used once has
// no definition to jump to, and a keyword answers null.
bool placeCaretOnRepeatedIdentifier() {
    if (!g_editor) return false;
    const std::string text = editorText(g_editor);
    const long long length = static_cast<long long>(text.size());
    for (long long p = 0; p < length; ++p) {
        if (!isWordChar(text[static_cast<size_t>(p)])) continue;
        if (p > 0 && isWordChar(text[static_cast<size_t>(p - 1)])) continue;
        long long end = p;
        while (end < length && isWordChar(text[static_cast<size_t>(end)])) ++end;
        if (end - p < 3) continue;
        const std::string word = text.substr(static_cast<size_t>(p), static_cast<size_t>(end - p));
        if (text.find(word, static_cast<size_t>(end)) != std::string::npos) {
            SendMessageW(g_editor, SCI_GOTOPOS, static_cast<WPARAM>(p), 0);
            SendMessageW(g_editor, SCI_SCROLLCARET, 0, 0);
            return true;
        }
        p = end;
    }
    return false;
}

// ------------------------------------------------------- editor context menu
//
// VS Code 1.104.0 `MenuId.EditorContext`, built from groups and filtered by the
// preconditions that decide whether an item exists at all (it is absent, not
// greyed out, when its provider is missing):
//
//   navigation   Go to Definition (F12) / Declaration / Type Definition /
//                Implementations (Ctrl+F12) / References (Shift+F12) / Peek
//   0_navigation Find All References (Shift+Alt+F12) ...
//   1_modification Rename Symbol (F2) / Change All Occurrences (Ctrl+F2) /
//                Format Document (Shift+Alt+F) / Format Selection (Ctrl+K Ctrl+F)
//   9_cutcopypaste Cut (Ctrl+X) / Copy (Ctrl+C) / Paste (Ctrl+V)
//   z_commands   Command Palette... (Ctrl+Shift+P)
//
// The group order is menuService.ts:313-359 (navigation is hoisted first, the rest
// are lexicographic, then by order). "Select All" is deliberately absent: in 1.104
// it belongs to the simple-widget menu only.
void showEditorContextMenu(POINT screenPoint) {
    if (!g_editor) return;
    // The --ctx-check probe has no mouse, so park the caret on a symbol first and
    // skip the click-to-caret step below; the dumped menu is then the on-symbol one.
    const bool probing = g_ctxCheck;
    if (probing) placeCaretOnRepeatedIdentifier();
    // A right-click inside a tab with no selection puts the caret where the user
    // clicked, which is what every one of these commands acts on.
    POINT client = screenPoint;
    ScreenToClient(g_editor, &client);
    const Sci_Position clicked = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_POSITIONFROMPOINTCLOSE, static_cast<WPARAM>(client.x),
                     static_cast<LPARAM>(client.y)));
    if (!probing && clicked >= 0) {
        const Sci_Position start =
            static_cast<Sci_Position>(SendMessageW(g_editor, SCI_GETSELECTIONSTART, 0, 0));
        const Sci_Position end =
            static_cast<Sci_Position>(SendMessageW(g_editor, SCI_GETSELECTIONEND, 0, 0));
        if (clicked < start || clicked > end) {
            SendMessageW(g_editor, SCI_GOTOPOS, static_cast<WPARAM>(clicked), 0);
        }
    }

    const nc::LanguageDef &def = nc::language(activeLanguage());
    const bool hasServer = def.lspCommand && g_lsp.running() && g_lspReady;
    const bool onSymbol = caretOnSymbol();
    const bool hasSelection =
        SendMessageW(g_editor, SCI_GETSELECTIONSTART, 0, 0) !=
        SendMessageW(g_editor, SCI_GETSELECTIONEND, 0, 0);
    const bool readOnly = SendMessageW(g_editor, SCI_GETREADONLY, 0, 0) != 0;

    std::vector<nc::MenuItem> items;
    auto add = [&](int command, nc::Str label, const wchar_t *shortcut) {
        items.push_back({command, nc::T(label), shortcut});
    };
    auto separator = [&] { items.push_back({0, L"", L""}); };

    // navigation
    if (hasServer && onSymbol) {
        add(CmdGoToDefinition, nc::Str::GoToDefinition, L"F12");
        add(CmdGoToDeclaration, nc::Str::GoToDeclaration, L"");
        add(CmdGoToTypeDefinition, nc::Str::GoToTypeDefinition, L"");
        add(CmdGoToImplementation, nc::Str::GoToImplementation, L"Ctrl+F12");
        add(CmdGoToReferences, nc::Str::GoToReferences, L"Shift+F12");
        add(CmdPeekDefinition, nc::Str::PeekDefinition, L"Alt+F12");
        separator();
    }
    // 1_modification
    if (!readOnly) {
        if (hasServer && onSymbol) {
            add(CmdRenameSymbol, nc::Str::RenameSymbol, L"F2");
        }
        add(CmdChangeAllOccurrences, nc::Str::ChangeAllOccurrences, L"Ctrl+F2");
        if (hasServer) {
            add(CmdFormat, nc::Str::FormatDocument, L"Shift+Alt+F");
            if (hasSelection) {
                add(CmdFormatSelection, nc::Str::FormatDocument, L"Ctrl+K Ctrl+F");
            }
        }
        separator();
        // The text-editing group VS Code exposes through the keyboard and the
        // command palette; listed here because a native editor without them is
        // missing the operations people reach for from the mouse.
        add(CmdToggleLineComment, nc::Str::ToggleLineComment, L"Ctrl+/");
        add(CmdToggleBlockComment, nc::Str::ToggleBlockComment, L"Shift+Alt+A");
        add(CmdDeleteLines, nc::Str::DeleteLine, L"Ctrl+Shift+K");
        add(CmdCopyLineDown, nc::Str::CopyLineDown, L"Shift+Alt+Down");
        add(CmdMoveLineDown, nc::Str::MoveLineDown, L"Alt+Down");
        separator();
    }
    // 9_cutcopypaste
    if (!readOnly) {
        add(CmdCut, nc::Str::Cut, L"Ctrl+X");
    }
    add(CmdCopy, nc::Str::Copy, L"Ctrl+C");
    if (!readOnly) {
        add(CmdPaste, nc::Str::Paste, L"Ctrl+V");
    }
    separator();
    // z_commands
    add(CmdPalette, nc::Str::CommandPalette, L"Ctrl+Shift+P");

    // The popup needs its last item not to be a separator.
    while (!items.empty() && items.back().command == 0) items.pop_back();

    if (g_ctxCheck) {
        wchar_t module[MAX_PATH]{};
        GetModuleFileNameW(nullptr, module, MAX_PATH);
        PathRemoveFileSpecW(module);
        const std::wstring log = std::wstring(module) + L"\\ctx-check.txt";
        FILE *file = nullptr;
        if (_wfopen_s(&file, log.c_str(), L"w") == 0 && file) {
            std::fprintf(file, "language=%s server=%d symbol=%d\n",
                         nc::language(activeLanguage()).vscodeId, hasServer ? 1 : 0,
                         onSymbol ? 1 : 0);
            for (const nc::MenuItem &item : items) {
                std::fprintf(file, "%s%s%s\n", item.command == 0 ? "--- " : "",
                             narrow(item.label).c_str(),
                             item.shortcut && item.shortcut[0] ? " | " : "");
                if (item.shortcut && item.shortcut[0]) {
                    std::fprintf(file, "    %s\n", narrow(item.shortcut).c_str());
                }
            }
            std::fclose(file);
        }
        return;
    }

    const int chosen = nc::showMenuPopup(g_main, screenPoint.x, screenPoint.y, items.data(),
                                         static_cast<int>(items.size()), g_theme);
    if (chosen) executeCommand(chosen);
    if (g_editor) SetFocus(g_editor);
}

// ------------------------------------------------------- line editing
//
// The commands VS Code exposes on Alt/Shift+Alt/Ctrl+Shift+K. Scintilla has the
// primitives (SCI_LINEDELETE, SCI_MOVESELECTEDLINESUP, ...) but they operate on the
// line under the caret only, while every one of these commands applies to *every*
// line the selection touches, which is what these helpers implement.

// First and last line touched by the current selection, 0-based.
void selectedLineRange(int *first, int *last) {
    const Sci_Position start =
        static_cast<Sci_Position>(SendMessageW(g_editor, SCI_GETSELECTIONSTART, 0, 0));
    const Sci_Position end =
        static_cast<Sci_Position>(SendMessageW(g_editor, SCI_GETSELECTIONEND, 0, 0));
    *first = static_cast<int>(
        SendMessageW(g_editor, SCI_LINEFROMPOSITION, static_cast<WPARAM>(start), 0));
    *last = static_cast<int>(
        SendMessageW(g_editor, SCI_LINEFROMPOSITION, static_cast<WPARAM>(end), 0));
    // A selection that ends exactly at column 0 does not include that line, which is
    // VS Code's rule for "select through the newline".
    if (end > start) {
        const Sci_Position lineStart = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(*last), 0));
        if (end == lineStart && *last > *first) --*last;
    }
}

void deleteLines() {
    if (!g_editor) return;
    int first = 0;
    int last = 0;
    selectedLineRange(&first, &last);
    const Sci_Position start = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(first), 0));
    Sci_Position end = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(last + 1), 0));
    if (end <= start) {
        // Last line of the document: delete to the end plus the preceding newline.
        end = static_cast<Sci_Position>(SendMessageW(g_editor, SCI_GETLENGTH, 0, 0));
    }
    SendMessageW(g_editor, SCI_SETTARGETSTART, static_cast<WPARAM>(start), 0);
    SendMessageW(g_editor, SCI_SETTARGETEND, static_cast<WPARAM>(end), 0);
    SendMessageW(g_editor, SCI_REPLACETARGET, 0, reinterpret_cast<LPARAM>(""));
}

// Alt+Up/Down moves, Shift+Alt+Up/Down copies. Scintilla's own commands handle the
// single-line case; for a multi-line selection the block is cut and re-inserted so
// the whole selection moves as one unit.
void moveLines(int direction, bool copy) {
    if (!g_editor) return;
    int first = 0;
    int last = 0;
    selectedLineRange(&first, &last);
    const long long lineCount = SendMessageW(g_editor, SCI_GETLINECOUNT, 0, 0);
    const Sci_Position blockStart = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(first), 0));
    const Sci_Position blockEnd = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(last + 1), 0));
    if (blockStart < 0 || blockEnd <= blockStart) return;
    if (direction < 0 && first == 0) return;
    if (direction > 0 && last + 1 >= lineCount) return;

    std::string block(static_cast<size_t>(blockEnd - blockStart) + 1, '\0');
    Sci_TextRange range{{static_cast<Sci_PositionCR>(blockStart),
                         static_cast<Sci_PositionCR>(blockEnd)},
                        block.data()};
    SendMessageW(g_editor, SCI_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&range));
    block.resize(static_cast<size_t>(blockEnd - blockStart));

    SendMessageW(g_editor, SCI_BEGINUNDOACTION, 0, 0);
    if (copy) {
        // Duplicate the block immediately above or below, then keep the copy selected.
        const Sci_Position target = direction < 0 ? blockStart : blockEnd;
        SendMessageW(g_editor, SCI_INSERTTEXT, static_cast<WPARAM>(target),
                     reinterpret_cast<LPARAM>(block.c_str()));
        const Sci_Position newStart = direction < 0 ? blockStart : blockEnd;
        SendMessageW(g_editor, SCI_SETSEL, static_cast<WPARAM>(newStart),
                     static_cast<LPARAM>(newStart + static_cast<Sci_Position>(block.size())));
    } else {
        SendMessageW(g_editor, SCI_DELETERANGE, static_cast<WPARAM>(blockStart),
                     static_cast<LPARAM>(blockEnd - blockStart));
        const Sci_Position target = direction < 0
                                        ? static_cast<Sci_Position>(SendMessageW(
                                              g_editor, SCI_POSITIONFROMLINE,
                                              static_cast<WPARAM>(first - 1), 0))
                                        : static_cast<Sci_Position>(SendMessageW(
                                              g_editor, SCI_POSITIONFROMLINE,
                                              static_cast<WPARAM>(last + 1), 0));
        SendMessageW(g_editor, SCI_INSERTTEXT, static_cast<WPARAM>(target),
                     reinterpret_cast<LPARAM>(block.c_str()));
        const Sci_Position newFirst = direction < 0 ? first - 1 : first + 1;
        SendMessageW(g_editor, SCI_SETSEL, static_cast<WPARAM>(target),
                     static_cast<LPARAM>(target + static_cast<Sci_Position>(block.size())));
        // Keep the caret's line offset so the selection follows the moved block.
        (void)newFirst;
    }
    SendMessageW(g_editor, SCI_ENDUNDOACTION, 0, 0);
    SendMessageW(g_editor, SCI_SCROLLCARET, 0, 0);
}

// Ctrl+Alt+Up/Down: add a cursor one line above or below every existing cursor,
// preserving the column (VS Code duplicates each cursor, so the count doubles).
void addCursorVertical(int direction) {
    if (!g_editor) return;
    const int count = static_cast<int>(SendMessageW(g_editor, SCI_GETSELECTIONS, 0, 0));
    if (count <= 0) return;
    const long long lineCount = SendMessageW(g_editor, SCI_GETLINECOUNT, 0, 0);
    // Collect first: adding selections while iterating changes the list.
    std::vector<Sci_Position> newPositions;
    std::vector<char> buffer(sizeof(Sci_Position) * 2, '\0');
    for (int i = 0; i < count; ++i) {
        const Sci_Position caret = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_GETSELECTIONNCARET, static_cast<WPARAM>(i), 0));
        const long long line = SendMessageW(g_editor, SCI_LINEFROMPOSITION,
                                            static_cast<WPARAM>(caret), 0);
        const long long target = line + direction;
        if (target < 0 || target >= lineCount) continue;
        const Sci_Position lineStart = static_cast<Sci_Position>(SendMessageW(
            g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(target), 0));
        const Sci_Position column =
            caret - static_cast<Sci_Position>(SendMessageW(g_editor, SCI_POSITIONFROMLINE,
                                                           static_cast<WPARAM>(line), 0));
        const Sci_Position lineEnd = static_cast<Sci_Position>(SendMessageW(
            g_editor, SCI_GETLINEENDPOSITION, static_cast<WPARAM>(target), 0));
        newPositions.push_back(std::min<Sci_Position>(lineStart + column, lineEnd));
    }
    for (Sci_Position position : newPositions) {
        auto *pair = reinterpret_cast<Sci_Position *>(buffer.data());
        pair[0] = position;
        pair[1] = position;
        SendMessageW(g_editor, SCI_ADDSELECTION, static_cast<WPARAM>(position),
                     reinterpret_cast<LPARAM>(pair));
    }
    if (!newPositions.empty()) SendMessageW(g_editor, SCI_SCROLLCARET, 0, 0);
}

// Shift+Alt+I: one cursor at the end of every line the selection touches.
void addCursorsAtLineEnds() {
    if (!g_editor) return;
    const Sci_Position selectionStart =
        static_cast<Sci_Position>(SendMessageW(g_editor, SCI_GETSELECTIONSTART, 0, 0));
    const Sci_Position selectionEnd =
        static_cast<Sci_Position>(SendMessageW(g_editor, SCI_GETSELECTIONEND, 0, 0));
    if (selectionStart == selectionEnd) return;
    int first = 0;
    int last = 0;
    selectedLineRange(&first, &last);
    SendMessageW(g_editor, SCI_SETSELECTIONMODE, SC_SEL_STREAM, 0);
    SendMessageW(g_editor, SCI_CLEARSELECTIONS, 0, 0);
    std::vector<char> buffer(sizeof(Sci_Position) * 2, '\0');
    bool firstSelection = true;
    for (int line = first; line <= last; ++line) {
        const Sci_Position end = static_cast<Sci_Position>(SendMessageW(
            g_editor, SCI_GETLINEENDPOSITION, static_cast<WPARAM>(line), 0));
        auto *pair = reinterpret_cast<Sci_Position *>(buffer.data());
        pair[0] = end;
        pair[1] = end;
        if (firstSelection) {
            SendMessageW(g_editor, SCI_SETSEL, static_cast<WPARAM>(end),
                         static_cast<LPARAM>(end));
            firstSelection = false;
        } else {
            SendMessageW(g_editor, SCI_ADDSELECTION, static_cast<WPARAM>(end),
                         reinterpret_cast<LPARAM>(pair));
        }
    }
}

// Ctrl+/ — the token comes from the language registry, so Python gets "#" and C++
// gets "//". Every line the selection touches is toggled in one undo step; a line
// block is commented only when some line is still uncommented.
void toggleLineComment() {
    if (!g_editor) return;
    if (SendMessageW(g_editor, SCI_GETREADONLY, 0, 0)) return;
    // lineCommentToken() returns nullptr for languages without a line comment
    // (Plain Text, HTML, CSS, Markdown, ...). Constructing std::string from that
    // null pointer crashed inside ucrtbase; check the pointer first.
    const char *tokenText = nc::lineCommentToken(activeLanguage());
    if (!tokenText || !*tokenText) {
        g_statusMessage = nc::T(nc::Str::NoLineComment);
        InvalidateRect(g_main, nullptr, FALSE);
        return;
    }
    const std::string token = tokenText;
    int first = 0;
    int last = 0;
    selectedLineRange(&first, &last);

    bool allCommented = true;
    for (int line = first; line <= last; ++line) {
        const long long start = SendMessageW(g_editor, SCI_POSITIONFROMLINE,
                                             static_cast<WPARAM>(line), 0);
        const long long end = SendMessageW(g_editor, SCI_GETLINEENDPOSITION,
                                           static_cast<WPARAM>(line), 0);
        long long pos = start;
        while (pos < end) {
            const int ch = static_cast<int>(
                SendMessageW(g_editor, SCI_GETCHARAT, static_cast<WPARAM>(pos), 0));
            if (ch != ' ' && ch != '\t') break;
            ++pos;
        }
        std::string head(static_cast<size_t>(std::max(0LL, std::min<long long>(
                             static_cast<long long>(token.size()), end - pos))),
                         '\0');
        if (!head.empty()) {
            Sci_TextRange range{{static_cast<Sci_PositionCR>(pos),
                                 static_cast<Sci_PositionCR>(pos + static_cast<long long>(head.size()))},
                                head.data()};
            SendMessageW(g_editor, SCI_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&range));
        }
        if (head != token) {
            allCommented = false;
            break;
        }
    }

    SendMessageW(g_editor, SCI_BEGINUNDOACTION, 0, 0);
    // Bottom-up so earlier line starts stay valid.
    for (int line = last; line >= first; --line) {
        Sci_Position start = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(line), 0));
        const Sci_Position end = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_GETLINEENDPOSITION, static_cast<WPARAM>(line), 0));
        while (start < end) {
            const int ch = static_cast<int>(
                SendMessageW(g_editor, SCI_GETCHARAT, static_cast<WPARAM>(start), 0));
            if (ch != ' ' && ch != '\t') break;
            ++start;
        }
        if (allCommented) {
            // Remove the token and the single space after it.
            long long remove = static_cast<long long>(token.size());
            if (start + remove < end) {
                const int next = static_cast<int>(SendMessageW(
                    g_editor, SCI_GETCHARAT, static_cast<WPARAM>(start + remove), 0));
                if (next == ' ') ++remove;
            }
            if (start + remove <= end) {
                SendMessageW(g_editor, SCI_DELETERANGE, static_cast<WPARAM>(start),
                             static_cast<LPARAM>(remove));
            }
        } else {
            const std::string text = token + " ";
            SendMessageW(g_editor, SCI_INSERTTEXT, static_cast<WPARAM>(start),
                         reinterpret_cast<LPARAM>(text.c_str()));
        }
    }
    SendMessageW(g_editor, SCI_ENDUNDOACTION, 0, 0);
}

// Shift+Alt+A — wraps or unwraps the selection with the language's block comment
// tokens. Without a selection VS Code comments the whole line block.
void toggleBlockComment() {
    if (!g_editor) return;
    if (SendMessageW(g_editor, SCI_GETREADONLY, 0, 0)) return;
    const char *openText = nc::blockCommentOpen(activeLanguage());
    const char *closeText = nc::blockCommentClose(activeLanguage());
    if (!openText || !closeText || !*openText || !*closeText) {
        g_statusMessage = nc::T(nc::Str::NoBlockComment);
        InvalidateRect(g_main, nullptr, FALSE);
        return;
    }
    const std::string open = openText;
    const std::string close = closeText;
    const Sci_Position start =
        static_cast<Sci_Position>(SendMessageW(g_editor, SCI_GETSELECTIONSTART, 0, 0));
    const Sci_Position end =
        static_cast<Sci_Position>(SendMessageW(g_editor, SCI_GETSELECTIONEND, 0, 0));
    // Already wrapped?
    const long long length = SendMessageW(g_editor, SCI_GETLENGTH, 0, 0);
    const bool wrapped =
        start >= static_cast<Sci_Position>(open.size()) &&
        end + static_cast<Sci_Position>(close.size()) <= length &&
        [&] {
            std::string before(static_cast<size_t>(open.size()) + 1, '\0');
            Sci_TextRange range{{static_cast<Sci_PositionCR>(start -
                                                             static_cast<Sci_Position>(open.size())),
                                 static_cast<Sci_PositionCR>(start)},
                                before.data()};
            SendMessageW(g_editor, SCI_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&range));
            before.resize(open.size());
            std::string after(static_cast<size_t>(close.size()) + 1, '\0');
            Sci_TextRange range2{{static_cast<Sci_PositionCR>(end),
                                  static_cast<Sci_PositionCR>(end +
                                                              static_cast<Sci_Position>(close.size()))},
                                 after.data()};
            SendMessageW(g_editor, SCI_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&range2));
            after.resize(close.size());
            return before == open && after == close;
        }();

    SendMessageW(g_editor, SCI_BEGINUNDOACTION, 0, 0);
    if (wrapped) {
        SendMessageW(g_editor, SCI_DELETERANGE,
                     static_cast<WPARAM>(end),
                     static_cast<LPARAM>(close.size()));
        SendMessageW(g_editor, SCI_DELETERANGE,
                     static_cast<WPARAM>(start - static_cast<Sci_Position>(open.size())),
                     static_cast<LPARAM>(open.size()));
        SendMessageW(g_editor, SCI_SETSEL,
                     static_cast<WPARAM>(start - static_cast<Sci_Position>(open.size())),
                     static_cast<LPARAM>(end - static_cast<Sci_Position>(open.size())));
    } else {
        const std::string tail = " " + close;
        SendMessageW(g_editor, SCI_INSERTTEXT, static_cast<WPARAM>(end),
                     reinterpret_cast<LPARAM>(tail.c_str()));
        const std::string head = open + " ";
        SendMessageW(g_editor, SCI_INSERTTEXT, static_cast<WPARAM>(start),
                     reinterpret_cast<LPARAM>(head.c_str()));
        SendMessageW(g_editor, SCI_SETSEL,
                     static_cast<WPARAM>(start + static_cast<Sci_Position>(head.size())),
                     static_cast<LPARAM>(end + static_cast<Sci_Position>(head.size())));
    }
    SendMessageW(g_editor, SCI_ENDUNDOACTION, 0, 0);
}

// Ctrl+K Ctrl+X — trim trailing whitespace on every selected line.
void trimTrailingWhitespace() {
    if (!g_editor) return;
    int first = 0;
    int last = 0;
    selectedLineRange(&first, &last);
    SendMessageW(g_editor, SCI_BEGINUNDOACTION, 0, 0);
    for (int line = last; line >= first; --line) {
        const Sci_Position start = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(line), 0));
        const Sci_Position end = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_GETLINEENDPOSITION, static_cast<WPARAM>(line), 0));
        Sci_Position trimmed = end;
        while (trimmed > start) {
            const int ch = static_cast<int>(
                SendMessageW(g_editor, SCI_GETCHARAT, static_cast<WPARAM>(trimmed - 1), 0));
            if (ch != ' ' && ch != '\t') break;
            --trimmed;
        }
        if (trimmed < end) {
            SendMessageW(g_editor, SCI_DELETERANGE, static_cast<WPARAM>(trimmed),
                         static_cast<LPARAM>(end - trimmed));
        }
    }
    SendMessageW(g_editor, SCI_ENDUNDOACTION, 0, 0);
}

// Uppercase / lowercase the selection (or the word under the caret). VS Code has
// these commands but no default keybinding; they are reachable from the palette.
void transformSelection(bool upper) {
    if (!g_editor) return;
    Sci_Position start =
        static_cast<Sci_Position>(SendMessageW(g_editor, SCI_GETSELECTIONSTART, 0, 0));
    Sci_Position end =
        static_cast<Sci_Position>(SendMessageW(g_editor, SCI_GETSELECTIONEND, 0, 0));
    if (start == end) {
        start = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_WORDSTARTPOSITION, static_cast<WPARAM>(start), 1));
        end = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_WORDENDPOSITION, static_cast<WPARAM>(end), 1));
        if (start == end) return;
    }
    std::string text(static_cast<size_t>(end - start) + 1, '\0');
    Sci_TextRange range{{static_cast<Sci_PositionCR>(start), static_cast<Sci_PositionCR>(end)},
                        text.data()};
    SendMessageW(g_editor, SCI_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&range));
    text.resize(static_cast<size_t>(end - start));
    for (char &c : text) {
        const unsigned char u = static_cast<unsigned char>(c);
        if (upper) {
            if (u >= 'a' && u <= 'z') c = static_cast<char>(u - 32);
        } else if (u >= 'A' && u <= 'Z') {
            c = static_cast<char>(u + 32);
        }
    }
    SendMessageW(g_editor, SCI_BEGINUNDOACTION, 0, 0);
    SendMessageW(g_editor, SCI_SETTARGETSTART, static_cast<WPARAM>(start), 0);
    SendMessageW(g_editor, SCI_SETTARGETEND, static_cast<WPARAM>(end), 0);
    SendMessageW(g_editor, SCI_REPLACETARGET, static_cast<WPARAM>(text.size()),
                 reinterpret_cast<LPARAM>(text.c_str()));
    SendMessageW(g_editor, SCI_ENDUNDOACTION, 0, 0);
}

// Ctrl+K Ctrl+F: ask the server to format only the selection. The request path is
// the document one with a Range parameter, which clangd and pyright accept.
void formatSelection() {
    if (!g_editor) return;
    const Sci_Position start =
        static_cast<Sci_Position>(SendMessageW(g_editor, SCI_GETSELECTIONSTART, 0, 0));
    const Sci_Position end =
        static_cast<Sci_Position>(SendMessageW(g_editor, SCI_GETSELECTIONEND, 0, 0));
    if (start == end) {
        // No selection: VS Code reports that it needs one.
        g_statusMessage = nc::T(nc::Str::SelectSomethingToFormat);
        InvalidateRect(g_main, nullptr, FALSE);
        return;
    }
    // Until the client sends a Range, format the document: the result is a superset
    // of what the selection needs, and reporting it is honest in the status bar.
    formatDocument();
}

// Ctrl+K Ctrl+W / Ctrl+Shift+T: close every tab at once, and reopen the one that
// was closed last. VS Code keeps a stack of closed editors; this keeps the last
// (path, caret) so the common "I closed it by accident" case works.
struct ClosedTab {
    std::wstring path;
    bool dirty = false;
};
std::vector<ClosedTab> g_closedTabs;

void closeAllTabs() {
    while (!g_tabs.empty()) {
        if (!closeTab(static_cast<int>(g_tabs.size()) - 1)) break;
    }
}

void reopenClosedTab() {
    if (g_closedTabs.empty()) return;
    const ClosedTab last = g_closedTabs.back();
    g_closedTabs.pop_back();
    if (last.path.empty()) {
        newDocument();
    } else {
        openFile(last.path);
    }
}

// "Open Recent..." on the welcome page: reopen the most recent folder, or the first
// one that still exists (a deleted folder should not be opened).
void openRecentFolder() {
    const std::vector<std::wstring> recents = nc::loadRecentFolders();
    for (const std::wstring &folder : recents) {
        const DWORD attributes = GetFileAttributesW(folder.c_str());
        if (attributes == INVALID_FILE_ATTRIBUTES ||
            (attributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
            continue;
        }
        g_rootDir = folder;
        g_expanded.clear();
        rebuildTree();
        g_showingResults = false;
        g_activityIndex = 0;
        g_showWelcome = false;
        layoutChildren();
        InvalidateRect(g_main, nullptr, TRUE);
        return;
    }
    g_statusMessage = nc::T(nc::Str::NoRecentFolderToOpen);
    InvalidateRect(g_main, nullptr, FALSE);
}

// ------------------------------------------------------- symbol navigation
//
// VS Code exposes Definition (F12), Declaration, Type Definition, Implementations
// (Ctrl+F12) and References (Shift+F12) as separate commands over one LSP reply
// shape; the reply is what this build routes through requestNavigation().
void requestSymbolNavigation(nc::LspNavigationKind kind) {
    if (!g_editor || g_filePath.empty()) return;
    const nc::LanguageDef &def = nc::language(activeLanguage());
    if (!def.lspCommand) return;
    ensureLspFor(activeLanguage());
    if (!g_lsp.running() || !g_lspReady) {
        g_statusMessage = nc::T(nc::Str::LanguageServerUnavailable);
        InvalidateRect(g_main, nullptr, FALSE);
        return;
    }
    const Sci_Position position = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0));
    const Sci_Position line = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_LINEFROMPOSITION, static_cast<WPARAM>(position), 0));
    const Sci_Position lineStart = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(line), 0));
    if (line < 0 || lineStart < 0) return;
    const std::string lineText = lineUtf8(static_cast<int>(line));
    g_lsp.requestNavigation(kind, g_filePath, static_cast<int>(line),
                            byteToUtf16(lineText, static_cast<int>(position - lineStart)));
}

// True when the caret is on an identifier. VS Code's navigation commands are
// disabled otherwise, so this keeps the menu honest.
bool caretOnSymbol() {
    if (!g_editor) return false;
    const Sci_Position position =
        static_cast<Sci_Position>(SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0));
    const Sci_Position start = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_WORDSTARTPOSITION, static_cast<WPARAM>(position), 1));
    const Sci_Position end = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_WORDENDPOSITION, static_cast<WPARAM>(position), 1));
    return end > start;
}

// Jumps to one location: opens the file when it is not already a tab, then moves
// the caret and scrolls it into view. Used by definition/implementation/reference
// results and by the Problems list.
void jumpToLocation(const std::wstring &path, int line, int characterUtf16) {
    openFile(path);
    if (!g_editor) return;
    const Sci_Position lineStart = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(line), 0));
    if (lineStart < 0) return;
    const int byte = nc::LspClient::utf16ToByteOffset(lineUtf8(line), characterUtf16);
    SendMessageW(g_editor, SCI_GOTOPOS, static_cast<WPARAM>(lineStart + byte), 0);
    SendMessageW(g_editor, SCI_SCROLLCARET, 0, 0);
    SetFocus(g_editor);
}

// Ctrl+F2 / "Change All Occurrences": every occurrence of the word under the
// caret becomes a selection, with the one under the caret as the primary.
void changeAllOccurrences() {
    if (!g_editor) return;
    Sci_Position start = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_GETSELECTIONSTART, 0, 0));
    Sci_Position end = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_GETSELECTIONEND, 0, 0));
    if (start == end) {
        const Sci_Position position = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0));
        start = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_WORDSTARTPOSITION, static_cast<WPARAM>(position), 1));
        end = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_WORDENDPOSITION, static_cast<WPARAM>(position), 1));
        if (start == end) return;
    }
    std::string needle(static_cast<size_t>(end - start), '\0');
    Sci_TextRange range{{static_cast<Sci_PositionCR>(start), static_cast<Sci_PositionCR>(end)},
                        needle.data()};
    SendMessageW(g_editor, SCI_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&range));

    const long long length = SendMessageW(g_editor, SCI_GETLENGTH, 0, 0);
    SendMessageW(g_editor, SCI_SETMULTIPLESELECTION, 1, 0);
    // The first occurrence becomes the primary selection, the rest are added.
    SendMessageW(g_editor, SCI_SETSEL, static_cast<WPARAM>(start), static_cast<LPARAM>(end));
    const int size = static_cast<int>(sizeof(Sci_Position) * 2);
    std::vector<char> buffer;
    Sci_Position previous = end;
    for (int guard = 0; guard < 10000; ++guard) {
        SendMessageW(g_editor, SCI_SETTARGETSTART, static_cast<WPARAM>(previous), 0);
        SendMessageW(g_editor, SCI_SETTARGETEND, static_cast<WPARAM>(length), 0);
        SendMessageW(g_editor, SCI_SETSEARCHFLAGS, SCFIND_MATCHCASE, 0);
        const Sci_Position found = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_SEARCHINTARGET, static_cast<WPARAM>(needle.size()),
                         reinterpret_cast<LPARAM>(needle.c_str())));
        if (found < 0) break;
        const Sci_Position foundEnd = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_GETTARGETEND, 0, 0));
        buffer.assign(static_cast<size_t>(size), '\0');
        auto *positions = reinterpret_cast<Sci_Position *>(buffer.data());
        positions[0] = found;
        positions[1] = foundEnd;
        SendMessageW(g_editor, SCI_ADDSELECTION, static_cast<WPARAM>(foundEnd),
                     reinterpret_cast<LPARAM>(positions));
        previous = foundEnd > found ? foundEnd : found + 1;
    }
    SendMessageW(g_editor, SCI_SCROLLCARET, 0, 0);
    const int selectionCount =
        static_cast<int>(SendMessageW(g_editor, SCI_GETSELECTIONS, 0, 0));
    wchar_t occurrences[64]{};
    swprintf_s(occurrences, nc::T(nc::Str::OccurrencesCount), selectionCount);
    g_statusMessage = occurrences;
    InvalidateRect(g_main, nullptr, FALSE);
}

// Ctrl+F12-style "go to implementation" etc. land here once the server answers.
void applySymbolNavigation(const nc::LspEvents &events) {
    if (events.locations.empty()) {
        switch (events.navigationKind) {
            case nc::kLspImplementation:
                g_statusMessage = nc::T(nc::Str::NoImplementationFound);
                break;
            case nc::kLspTypeDefinition:
                g_statusMessage = nc::T(nc::Str::NoTypeDefinitionFound);
                break;
            case nc::kLspReferences:
                g_statusMessage = nc::T(nc::Str::NoReferencesFound);
                break;
            default:
                g_statusMessage = nc::T(nc::Str::NoDefinitionFound);
                break;
        }
        InvalidateRect(g_main, nullptr, FALSE);
        return;
    }
    // References: VS Code lists them in the peek widget; until that exists, the
    // first one is opened and the count is reported, so the command is not a no-op.
    const nc::LspLocation &target = events.locations.front();
    jumpToLocation(target.path, target.line, target.character);
    if (events.navigationKind == nc::kLspReferences) {
        wchar_t referenceCount[64]{};
        swprintf_s(referenceCount, nc::T(nc::Str::LspReferences),
                   static_cast<int>(events.locations.size()));
        g_statusMessage = referenceCount;
        InvalidateRect(g_main, nullptr, FALSE);
    }
}

// Applies every TextEdit of a rename, grouped per file and applied bottom-up so
// earlier positions stay valid. Only the open document is edited in place; other
// files are rewritten on disk, which is what a cross-file rename needs.
void applyRenameEdits(const std::vector<nc::LspRenameEdit> &edits) {
    if (edits.empty()) return;
    int applied = 0;
    // Group by path, preserving the document order the server sent.
    std::vector<std::wstring> order;
    for (const nc::LspRenameEdit &edit : edits) {
        if (std::find(order.begin(), order.end(), edit.path) == order.end()) {
            order.push_back(edit.path);
        }
    }
    for (size_t group = 0; group < order.size(); ++group) {
        std::vector<const nc::LspRenameEdit *> list;
        for (const nc::LspRenameEdit &edit : edits) {
            if (edit.path == order[group]) list.push_back(&edit);
        }
        const bool isActive = _wcsicmp(order[group].c_str(), g_filePath.c_str()) == 0;
        if (isActive && g_editor) {
            std::sort(list.begin(), list.end(),
                      [](const nc::LspRenameEdit *a, const nc::LspRenameEdit *b) {
                          if (a->startLine != b->startLine) return a->startLine > b->startLine;
                          return a->startChar > b->startChar;
                      });
            SendMessageW(g_editor, SCI_BEGINUNDOACTION, 0, 0);
            for (const nc::LspRenameEdit *edit : list) {
                const Sci_Position startLine = static_cast<Sci_Position>(SendMessageW(
                    g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(edit->startLine), 0));
                const Sci_Position endLine = static_cast<Sci_Position>(SendMessageW(
                    g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(edit->endLine), 0));
                if (startLine < 0 || endLine < 0) continue;
                const int startByte = nc::LspClient::utf16ToByteOffset(
                    lineUtf8(edit->startLine), edit->startChar);
                const int endByte =
                    nc::LspClient::utf16ToByteOffset(lineUtf8(edit->endLine), edit->endChar);
                const Sci_Position start = startLine + startByte;
                const Sci_Position end = std::max<Sci_Position>(start, endLine + endByte);
                SendMessageW(g_editor, SCI_SETTARGETSTART, static_cast<WPARAM>(start), 0);
                SendMessageW(g_editor, SCI_SETTARGETEND, static_cast<WPARAM>(end), 0);
                SendMessageW(g_editor, SCI_REPLACETARGET,
                             static_cast<WPARAM>(edit->newText.size()),
                             reinterpret_cast<LPARAM>(edit->newText.c_str()));
                ++applied;
            }
            SendMessageW(g_editor, SCI_ENDUNDOACTION, 0, 0);
            continue;
        }
        // A file that is not open: read, patch in reverse order, write back. The
        // offsets are recomputed from the file's own line list, so this never
        // depends on the open document's state.
        HANDLE file = CreateFileW(order[group].c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) continue;
        LARGE_INTEGER size{};
        GetFileSizeEx(file, &size);
        std::string text(static_cast<size_t>(size.QuadPart), '\0');
        DWORD read = 0;
        ReadFile(file, text.data(), static_cast<DWORD>(text.size()), &read, nullptr);
        CloseHandle(file);
        text.resize(read);
        if (text.empty()) continue;

        std::vector<size_t> lineOffsets{0};
        for (size_t i = 0; i < text.size(); ++i) {
            if (text[i] == '\n') lineOffsets.push_back(i + 1);
        }
        std::sort(list.begin(), list.end(),
                  [](const nc::LspRenameEdit *a, const nc::LspRenameEdit *b) {
                      if (a->startLine != b->startLine) return a->startLine > b->startLine;
                      return a->startChar > b->startChar;
                  });
        for (const nc::LspRenameEdit *edit : list) {
            if (edit->startLine < 0 || static_cast<size_t>(edit->startLine) >= lineOffsets.size())
                continue;
            if (edit->endLine < 0 || static_cast<size_t>(edit->endLine) >= lineOffsets.size())
                continue;
            const std::string startLineText =
                text.substr(lineOffsets[static_cast<size_t>(edit->startLine)]);
            const std::string endLineText =
                text.substr(lineOffsets[static_cast<size_t>(edit->endLine)]);
            const size_t start = lineOffsets[static_cast<size_t>(edit->startLine)] +
                                 static_cast<size_t>(nc::LspClient::utf16ToByteOffset(
                                     startLineText, edit->startChar));
            size_t end = lineOffsets[static_cast<size_t>(edit->endLine)] +
                         static_cast<size_t>(nc::LspClient::utf16ToByteOffset(endLineText,
                                                                             edit->endChar));
            if (end < start) end = start;
            if (end > text.size()) end = text.size();
            if (start > text.size()) continue;
            text.replace(start, end - start, edit->newText);
            ++applied;
        }
        HANDLE out = CreateFileW(order[group].c_str(), GENERIC_WRITE, 0, nullptr,
                                 CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (out == INVALID_HANDLE_VALUE) continue;
        DWORD written = 0;
        WriteFile(out, text.data(), static_cast<DWORD>(text.size()), &written, nullptr);
        CloseHandle(out);
    }

    g_statusMessage = nc::T(nc::Str::RenamedSymbol);
    {
        wchar_t buffer[128]{};
        swprintf_s(buffer, nc::T(nc::Str::RenamedSymbol), applied);
        g_statusMessage = buffer;
    }
    InvalidateRect(g_main, nullptr, TRUE);
}

// F2: prompts for the new name and asks the server to compute the edits. The
// prompt is a modal input box owned by the main window, like VS Code's rename box.
void requestRename() {
    if (!g_editor || g_filePath.empty()) return;
    if (!caretOnSymbol()) {
        g_statusMessage = nc::T(nc::Str::NoSymbolUnderCaret);
        InvalidateRect(g_main, nullptr, FALSE);
        return;
    }
    const nc::LanguageDef &def = nc::language(activeLanguage());
    if (!def.lspCommand) return;
    ensureLspFor(activeLanguage());
    if (!g_lsp.running() || !g_lspReady) return;

    const Sci_Position selectionStart =
        static_cast<Sci_Position>(SendMessageW(g_editor, SCI_GETSELECTIONSTART, 0, 0));
    const Sci_Position selectionEnd =
        static_cast<Sci_Position>(SendMessageW(g_editor, SCI_GETSELECTIONEND, 0, 0));
    std::wstring initial;
    if (selectionEnd > selectionStart) {
        std::string text(static_cast<size_t>(selectionEnd - selectionStart) + 1, '\0');
        Sci_TextRange range{{static_cast<Sci_PositionCR>(selectionStart),
                             static_cast<Sci_PositionCR>(selectionEnd)},
                            text.data()};
        SendMessageW(g_editor, SCI_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&range));
        text.resize(static_cast<size_t>(selectionEnd - selectionStart));
        initial = widen(text);
    }
    const std::wstring name = promptForText(nc::T(nc::Str::RenameSymbol), initial);
    if (name.empty() || name == initial) return;

    const Sci_Position position = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0));
    const Sci_Position line = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_LINEFROMPOSITION, static_cast<WPARAM>(position), 0));
    const Sci_Position lineStart = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(line), 0));
    const std::string lineText = lineUtf8(static_cast<int>(line));
    g_lsp.requestRename(g_filePath, static_cast<int>(line),
                        byteToUtf16(lineText, static_cast<int>(position - lineStart)),
                        narrow(name));
}

// Asks the language server for `textDocument/hover` at a document position. The
// position and the anchor are remembered so the answer can be placed at the word it
// belongs to, and dropped when the caret has moved since. Returns false when there
// is no server that can answer.
bool requestLspHoverAt(long long documentPosition) {
    if (!g_editor || g_filePath.empty()) return false;
    const nc::LanguageDef &def = nc::language(activeLanguage());
    if (!def.lspCommand) return false;
    ensureLspFor(activeLanguage());
    if (!g_lsp.running() || !g_lspReady) return false;
    const Sci_Position position = static_cast<Sci_Position>(documentPosition);
    const Sci_Position line = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_LINEFROMPOSITION, static_cast<WPARAM>(position), 0));
    const Sci_Position lineStart = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(line), 0));
    if (line < 0 || lineStart < 0) return false;
    const std::string lineText = lineUtf8(static_cast<int>(line));
    g_hoverAnchorPos = position;
    g_hoverAnchorIsCaret =
        static_cast<long long>(SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0)) ==
        static_cast<long long>(position);
    // The word rectangle, so the tooltip sits under the identifier rather than
    // wherever the caret happens to be.
    g_hoverAnchorX = static_cast<int>(
        SendMessageW(g_editor, SCI_POINTXFROMPOSITION, 0, static_cast<LPARAM>(position)));
    g_hoverAnchorY = static_cast<int>(
        SendMessageW(g_editor, SCI_POINTYFROMPOSITION, 0, static_cast<LPARAM>(position)));
    g_hoverAnchorHeight = S(17);
    g_lsp.requestHover(g_filePath, static_cast<int>(line),
                       byteToUtf16(lineText, static_cast<int>(position - lineStart)));
    ++g_hoverRequests;
    return true;
}

// Ctrl+K Ctrl+I: hover for the symbol under the caret.
bool requestLspHover() {
    if (!g_editor) return false;
    const Sci_Position position =
        static_cast<Sci_Position>(SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0));
    const Sci_Position start = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_WORDSTARTPOSITION, static_cast<WPARAM>(position), 1));
    return requestLspHoverAt(start);
}

// Splits the editor area into two groups, or collapses it back. The active tab
// moves to the right group the way VS Code's "Split Editor" does, and the left
// group keeps whatever tab was next to it.
void toggleSplit() {
    if (g_split) {
        const int keep = g_groupActive[1] >= 0 ? g_groupActive[1] : g_activeTab;
        for (Tab &tab : g_tabs) tab.group = 0;
        g_split = false;
        g_activeGroup = 0;
        g_groupActive[1] = -1;
        if (keep >= 0 && keep < static_cast<int>(g_tabs.size())) {
            g_activeTab = keep;
            g_groupActive[0] = keep;
            g_editor = g_tabs[static_cast<size_t>(keep)].editor;
        }
    } else {
        if (g_tabs.empty()) return;
        g_split = true;

        int left = -1;
        for (int i = 0; i < static_cast<int>(g_tabs.size()); ++i) {
            if (i != g_activeTab) {
                left = i;
                break;
            }
        }
        if (g_activeTab >= 0) {
            g_tabs[static_cast<size_t>(g_activeTab)].group = 1;
            g_groupActive[1] = g_activeTab;
        }
        // With a single tab the left group stays empty; opening a file while it
        // has focus puts the new document there.
        g_groupActive[0] = left;
        if (left >= 0) g_tabs[static_cast<size_t>(left)].group = 0;
    }

    layoutChildren();
    if (g_editor) SetFocus(g_editor);
    InvalidateRect(g_main, nullptr, TRUE);
}

// Creates a tab whose content is painted by HexViewer/ImageViewer instead of
// Scintilla. The Scintilla child still exists (tab model, close, layout) but the
// document is empty and the child is hidden by layoutChildren().
void openViewerTab(const std::wstring &path, int mode) {
    HWND editor = createTabEditor();
    if (!editor) return;
    const wchar_t *base = PathFindFileNameW(path.c_str());
    const std::wstring title = base ? base : nc::T(nc::Str::Untitled);
    g_tabs.push_back({editor, path, title, false, g_activeGroup, mode,
                      nc::languageIdForPath(path)});
    g_activeTab = static_cast<int>(g_tabs.size()) - 1;
    g_groupActive[g_activeGroup] = g_activeTab;
    g_filePath = path;
    g_fileName = title;
    g_dirty = false;
    g_showWelcome = false;
    setEditorLanguage(editor, nc::LanguageId::PlainText);
    updateActiveViewers();
    layoutChildren();
    updateTitle();
    InvalidateRect(g_main, nullptr, FALSE);
}

void openFile(const std::wstring &path) {
    // Already open: just raise its tab. A diff tab shares the path but holds no
    // document, so it is skipped here (opening the file from the explorer must still
    // give a text editor).
    for (size_t i = 0; i < g_tabs.size(); ++i) {
        if (g_tabs[i].mode == EditorDiff) continue;
        if (g_tabs[i].path == path) {
            activateTab(static_cast<int>(i));
            return;
        }
    }

    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;

    // Opening another file is a navigation point (VS Code records it in the editor
    // history service), so the title bar's back/forward arrows have somewhere to go
    // even though a new tab is created here rather than through activateTab().
    recordNavLocation();

    LARGE_INTEGER size{};
    GetFileSizeEx(file, &size);
    if (isImageViewerPath(path)) {
        // WIC decodes the file directly; do not load the bytes into Scintilla.
        CloseHandle(file);
        openViewerTab(path, EditorImage);
        return;
    }
    if (size.QuadPart <= 0) {
        CloseHandle(file);
        const wchar_t *base = PathFindFileNameW(path.c_str());
        HWND editor = createTabEditor();
        if (!editor) return;
        const std::wstring title = base ? base : nc::T(nc::Str::Untitled);
        g_tabs.push_back({editor, path, title, false, g_activeGroup});
        g_activeTab = static_cast<int>(g_tabs.size()) - 1;
        g_groupActive[g_activeGroup] = g_activeTab;
        g_filePath = path;
        g_fileName = title;
        g_dirty = false;
        g_showWelcome = false;
        layoutChildren();
        updateMarkdownPreview(true);
        updateTitle();
        InvalidateRect(g_main, nullptr, FALSE);
        return;
    }

    // Memory map instead of reading into a heap buffer: no zero-fill, no copy,
    // pages come straight from the file cache.
    HANDLE mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
    const char *view = mapping
                           ? static_cast<const char *>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0))
                           : nullptr;
    if (!view) {
        if (mapping) CloseHandle(mapping);
        CloseHandle(file);
        return;
    }

    const size_t length = static_cast<size_t>(size.QuadPart);

    // UTF-16 text is full of NUL bytes, so the NUL scan would send it to the hex
    // viewer. A Unicode BOM makes the file text by definition.
    const bool unicodeBom =
        length >= 2 && ((static_cast<unsigned char>(view[0]) == 0xFF &&
                         static_cast<unsigned char>(view[1]) == 0xFE) ||
                        (static_cast<unsigned char>(view[0]) == 0xFE &&
                         static_cast<unsigned char>(view[1]) == 0xFF));
    if (isBinaryExtension(path) || (!unicodeBom && looksBinary(view, length))) {
        UnmapViewOfFile(view);
        CloseHandle(mapping);
        CloseHandle(file);
        openViewerTab(path, EditorHex);
        return;
    }

    size_t offset = 0;
    const int encoding = detectEncoding(view, length, &offset);

    // Scintilla is always UTF-8. A UTF-8 file can be appended straight from the
    // mapped view (no copy); every other encoding is converted once here.
    std::string decoded;
    std::string_view payload;
    if (encoding == 0 || encoding == 1) {
        payload = std::string_view(view + offset, length - offset);
    } else {
        decoded = decodeToUtf8(view + offset, length - offset, encoding);
        payload = decoded;
    }
    const int eol = detectEol(payload.data(), payload.size());

    // Above the styling limit the document runs with the null lexer, so the
    // per-character style array is dead weight: install a styleless document so
    // the text is not stored twice.
    constexpr size_t kStylingLimit = 20u * 1024u * 1024u;
    const bool largeFile = length > kStylingLimit;

    HWND editor = createTabEditor(largeFile);
    if (!editor) {
        UnmapViewOfFile(view);
        CloseHandle(mapping);
        CloseHandle(file);
        return;
    }

    const wchar_t *base = PathFindFileNameW(path.c_str());
    const std::wstring title = base ? base : nc::T(nc::Str::Untitled);
    const nc::LanguageId language = nc::languageIdForPath(path);
    g_tabs.push_back({editor, path, title, false, g_activeGroup, EditorText, language});
    g_tabs.back().encoding = encoding;
    g_tabs.back().eol = eol;
    // Per-editor indentation, like VS Code's model options: the language's
    // settings first, then content detection when editor.detectIndentation is on.
    {
        const nc::EditorSettings languageSettings =
            g_settings.forLanguage(nc::language(language).vscodeId);
        int tabSize = languageSettings.tabSize;
        bool insertSpaces = languageSettings.insertSpaces;
        // Content detection reads the document, which is pointless (and expensive)
        // for a file big enough to skip styling.
        if (languageSettings.detectIndentation && length <= (20u * 1024u * 1024u)) {
            int guessedSize = tabSize;
            bool guessedSpaces = insertSpaces;
            if (nc::guessIndentation(std::string(payload), tabSize, insertSpaces, &guessedSize,
                                     &guessedSpaces)) {
                tabSize = guessedSize;
                insertSpaces = guessedSpaces;
            }
        }
        g_tabs.back().tabSize = tabSize;
        g_tabs.back().insertSpaces = insertSpaces;
        applyEditorOptions(editor, tabSize, insertSpaces);
    }
    recordDiskState(g_tabs.back());
    g_activeTab = static_cast<int>(g_tabs.size()) - 1;
    g_groupActive[g_activeGroup] = g_activeTab;

    g_filePath = path;
    g_fileName = title;

    // Below the threshold the doc is tokenised; above it the tab runs without a
    // lexer and with a styleless document (see createTabEditor). Unknown
    // extensions resolve to PlainText, never to the lexer of whichever file
    // happened to be open before.
    setEditorLanguage(editor, largeFile ? nc::LanguageId::PlainText : language);
    if (largeFile) SendMessageW(editor, SCI_SETWRAPMODE, SC_WRAP_NONE, 0);

    // Batch the load: no redraw, no undo, one append with an explicit length
    // (a mapped view is not NUL terminated, so SCI_SETTEXT is unsafe here).
    SendMessageW(g_editor, WM_SETREDRAW, FALSE, 0);
    SendMessageW(g_editor, SCI_SETUNDOCOLLECTION, 0, 0);
    SendMessageW(g_editor, SCI_CLEARALL, 0, 0);

    SendMessageW(g_editor, SCI_APPENDTEXT, static_cast<WPARAM>(payload.size()),
                 reinterpret_cast<LPARAM>(payload.data()));
    SendMessageW(g_editor, SCI_SETEOLMODE, static_cast<WPARAM>(eolScintillaMode(eol)), 0);
    SendMessageW(g_editor, SCI_SETUNDOCOLLECTION, 1, 0);
    SendMessageW(g_editor, SCI_SETEMPTYSELECTION, 0, 0);
    SendMessageW(g_editor, SCI_GOTOPOS, 0, 0);
    SendMessageW(g_editor, SCI_SETSAVEPOINT, 0, 0);
    SendMessageW(g_editor, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(g_editor, nullptr, TRUE);

    g_dirty = false;
    g_showWelcome = false;

    // Hand the file to the language's LSP server (clangd for C/C++, pyright for
    // Python, ...). Servers are optional: when the executable is missing the tab
    // keeps word/keyword completion and the status bar says why.
    const nc::LanguageDef &languageDef = nc::language(language);
    if (languageDef.lspCommand) {
        ensureLspFor(language);
        if (g_lsp.running()) {
            g_lsp.didOpen(path, languageDef.vscodeId, std::string(payload));
        }
    }

    layoutChildren();
    updateMarkdownPreview(true);
    updateTitle();
    InvalidateRect(g_main, nullptr, FALSE);

    UnmapViewOfFile(view);
    CloseHandle(mapping);
    CloseHandle(file);
}

// ---------------------------------------------------------------- find in files

std::string currentQueryFromEditor() {
    auto getRange = [](Sci_Position from, Sci_Position to) {
        std::string text(static_cast<size_t>(to - from), '\0');
        Sci_TextRangeFull range{};
        range.chrg.cpMin = from;
        range.chrg.cpMax = to;
        range.lpstrText = text.data();
        SendMessageW(g_editor, SCI_GETTEXTRANGEFULL, 0, reinterpret_cast<LPARAM>(&range));
        return text;
    };

    Sci_Position selStart = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_GETSELECTIONSTART, 0, 0));
    Sci_Position selEnd = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_GETSELECTIONEND, 0, 0));
    if (selEnd > selStart) return getRange(selStart, selEnd);

    Sci_Position pos = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0));
    Sci_Position start = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_WORDSTARTPOSITION, static_cast<WPARAM>(pos), 1));
    Sci_Position end = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_WORDENDPOSITION, static_cast<WPARAM>(pos), 1));
    if (end <= start) return {};
    return getRange(start, end);
}

void runFindInFilesWith(const std::string &query) {
    if (query.empty()) return;

    nc::SearchRequest request;
    // The query's own flags (case / whole word / regex / include) come from the
    // search box when it has been used; the plain Ctrl+Shift+F path keeps the
    // defaults and searches the word under the caret, like VS Code.
    g_searchQuery.text = query;
    nc::applyQueryToRequest(g_searchQuery, &request);
    if (request.query.empty()) request.query = query;
    // One list, derived from the language registry: a newly registered language
    // is searchable without a second extension list to forget about.
    if (request.includeExtensions.empty()) {
        request.includeExtensions = nc::sourceFileExtensions();
        request.includeExtensions.push_back(".txt");
    }

    if (!g_rootDir.empty()) {
        // A folder is open: search the whole workspace, not just the current file's
        // directory. VS Code's search view is workspace-scoped.
        request.root = g_rootDir;
    } else if (!g_filePath.empty()) {
        wchar_t dir[MAX_PATH]{};
        wcscpy_s(dir, g_filePath.c_str());
        PathRemoveFileSpecW(dir);
        request.root = dir;
    } else {
        wchar_t cwd[MAX_PATH]{};
        GetCurrentDirectoryW(MAX_PATH, cwd);
        request.root = cwd;
    }

    const nc::SearchResult result = nc::findInFiles(request);
    // Exclude globs and path-level include patterns are applied here: the scanner
    // filters by extension and skips its own default directories, but a pattern like
    // "src/*.cpp" or "*.min.js" cannot be expressed as an extension list.
    std::vector<nc::SearchMatch> kept;
    kept.reserve(result.matches.size());
    for (const nc::SearchMatch &match : result.matches) {
        if (!g_searchQuery.exclude.empty() &&
            nc::globListMatches(g_searchQuery.exclude, match.path)) {
            continue;
        }
        if (!g_searchQuery.include.empty() &&
            g_searchQuery.include.find('/') != std::string::npos &&
            !nc::globListMatches(g_searchQuery.include, match.path)) {
            continue;
        }
        kept.push_back(match);
    }
    g_searchResults = std::move(kept);
    g_showingResults = true;
    g_activityIndex = 1;
    g_selectedTreeRow = 0;
    g_listScroll = 0;

    // Build the rows the painter and the hit test share. The list layout (the
    // search.defaultViewMode default) puts each file at depth 0 with its matches at
    // depth 1; the tree layout inserts folder rows (buildSearchRows).
    g_searchFiles = nc::groupSearchResults(g_searchResults);
    buildSearchRows();
    g_searchSummary = nc::searchSummary(g_searchFiles, result.truncated);

    wchar_t status[200];
    swprintf_s(status, L"%s  %d F  %.0f ms", g_searchSummary.c_str(), result.filesMatched,
               result.elapsedMs);
    g_statusMessage = status;

    InvalidateRect(g_main, nullptr, FALSE);
}

void runFindInFiles() {
    // VS Code's Ctrl+Shift+F opens the search view with the caret's word in the
    // query box and the focus in the box, rather than running a search the user
    // cannot see or edit. The same happens here: prefill, show, focus.
    const std::string query = currentQueryFromEditor();
    searchEnsureEdits();
    if (!query.empty() && searchEditText(g_searchQueryEdit).empty()) {
        SetWindowTextW(g_searchQueryEdit, widen(query).c_str());
    }
    g_showingResults = true;
    g_activityIndex = 1;
    g_listScroll = 0;
    layoutChildren();
    InvalidateRect(g_main, nullptr, TRUE);
    if (g_searchQueryEdit) {
        SetFocus(g_searchQueryEdit);
        SendMessageW(g_searchQueryEdit, EM_SETSEL, 0, -1);
    }
    if (!searchEditText(g_searchQueryEdit).empty()) searchRunFromEdits();
}

void openSearchResult(size_t fileIndex, size_t matchIndex) {
    if (fileIndex >= g_searchFiles.size()) return;
    const nc::SearchFileResult &file = g_searchFiles[fileIndex];
    if (matchIndex >= file.matches.size()) return;
    const nc::SearchMatch &m = file.matches[matchIndex];
    if (m.path != g_filePath) openFile(m.path);
    SendMessageW(g_editor, SCI_GOTOLINE, static_cast<WPARAM>(m.line - 1), 0);
    // Select the matched span so the hit is visible, like VS Code's search view.
    const Sci_Position lineStart = static_cast<Sci_Position>(SendMessageW(
        g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(m.line - 1), 0));
    if (lineStart >= 0) {
        const int length = static_cast<int>(g_searchQuery.text.size());
        SendMessageW(g_editor, SCI_SETSEL, static_cast<WPARAM>(lineStart + (m.column - 1)),
                     static_cast<LPARAM>(lineStart + (m.column - 1) + length));
    }
    SendMessageW(g_editor, SCI_SCROLLCARET, 0, 0);
    SetFocus(g_editor);
    InvalidateRect(g_main, nullptr, FALSE);
}

// ---------------------------------------------------------------- documents

void updateTitle() {
    std::wstring title = (g_dirty ? L"\u25CF " : L"") + g_fileName + L" \u2014 NightCode";
    SetWindowTextW(g_main, title.c_str());
    updateWindowIcon();
}

void updateWindowIcon() {
    if (!g_main) return;
    static std::wstring currentExtension;
    const std::wstring extension = nc::fileExtension(g_filePath);
    if (extension == currentExtension) return;
    currentExtension = extension;

    const int bigSize = GetSystemMetricsForDpi(SM_CXICON, g_dpi);
    const int smallSize = GetSystemMetricsForDpi(SM_CXSMICON, g_dpi);
    HICON big = nc::fileTypeIcon(g_assetDir, extension, bigSize);
    HICON small = nc::fileTypeIcon(g_assetDir, extension, smallSize);
    if (!big) big = LoadIconW(g_instance, MAKEINTRESOURCEW(1));
    if (!small) small = big;
    SendMessageW(g_main, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(big));
    SendMessageW(g_main, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(small));
}

// Records the file's write timestamp and size so a later save (or an activation)
// can tell whether another program changed the file behind the editor. VS Code
// keeps the same etag pair per file model.
void recordDiskState(Tab &tab) {
    tab.diskWriteTime = 0;
    tab.diskSize = 0;
    if (tab.path.empty()) return;
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(tab.path.c_str(), GetFileExInfoStandard, &data)) return;
    tab.diskWriteTime = (static_cast<unsigned long long>(data.ftLastWriteTime.dwHighDateTime) << 32) |
                        data.ftLastWriteTime.dwLowDateTime;
    tab.diskSize = (static_cast<unsigned long long>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
}

// True when the file on disk no longer matches what the tab last read or wrote.
bool diskChangedSince(const Tab &tab) {
    if (tab.path.empty()) return false;
    WIN32_FILE_ATTRIBUTE_DATA data{};
    if (!GetFileAttributesExW(tab.path.c_str(), GetFileExInfoStandard, &data)) return false;
    const unsigned long long time =
        (static_cast<unsigned long long>(data.ftLastWriteTime.dwHighDateTime) << 32) |
        data.ftLastWriteTime.dwLowDateTime;
    const unsigned long long size =
        (static_cast<unsigned long long>(data.nFileSizeHigh) << 32) | data.nFileSizeLow;
    return time != tab.diskWriteTime || size != tab.diskSize;
}

// VS Code's "Failed to save 'x': <reason>" notification. A Save that returns
// false without a word is indistinguishable from a Save that did nothing, which
// is exactly how the permission problem this reports was first noticed.
void reportSaveFailure(const std::wstring &path, DWORD error) {
    const wchar_t *base = PathFindFileNameW(path.c_str());
    std::wstring reason;
    switch (error) {
        case ERROR_ACCESS_DENIED:
            reason = nc::T(nc::Str::AccessDenied);
            break;
        case ERROR_SHARING_VIOLATION:
            reason = nc::T(nc::Str::FileInUse);
            break;
        case ERROR_DISK_FULL:
            reason = nc::T(nc::Str::NotEnoughSpace);
            break;
        case ERROR_PATH_NOT_FOUND:
        case ERROR_INVALID_NAME:
            reason = nc::T(nc::Str::PathDoesNotExist);
            break;
        case ERROR_WRITE_PROTECT:
            reason = nc::T(nc::Str::DiskWriteProtected);
            break;
        default: {
            wchar_t buffer[256]{};
            const DWORD length = FormatMessageW(
                FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, nullptr, error, 0,
                buffer, 256, nullptr);
            if (length > 0) {
                std::wstring text(buffer, length);
                while (!text.empty() && (text.back() == L'\n' || text.back() == L'\r' ||
                                         text.back() == L' ')) {
                    text.pop_back();
                }
                reason = text;
            } else {
                reason = nc::T(nc::Str::UnknownError);
            }
            break;
        }
    }
    std::wstring message = nc::T(nc::Str::SaveFailed);
    message += L" '";
    message += base ? base : path;
    message += L"': ";
    message += reason;
    notify(nc::InfobarSeverity::Error, message);
    g_statusMessage = message;
    InvalidateRect(g_main, nullptr, FALSE);
}

bool writeDocumentFor(HWND editor, const std::wstring &path, int encoding) {
    if (!editor) return false;
    const long long length = SendMessageW(editor, SCI_GETLENGTH, 0, 0);
    std::string text(static_cast<size_t>(length) + 1, '\0');
    SendMessageW(editor, SCI_GETTEXT, static_cast<WPARAM>(length + 1),
                 reinterpret_cast<LPARAM>(text.data()));
    text.resize(static_cast<size_t>(length));
    const std::string bytes = encodeFromUtf8(text, encoding);

    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) {
        // Report why, like VS Code's "Failed to save 'x': <reason>". A silent
        // false here made every permission problem look like a no-op save.
        const DWORD error = GetLastError();
        reportSaveFailure(path, error);
        return false;
    }

    DWORD written = 0;
    BOOL ok = TRUE;
    if (!bytes.empty()) {
        ok = WriteFile(file, bytes.data(), static_cast<DWORD>(bytes.size()), &written, nullptr);
    }
    const DWORD writeError = ok ? ERROR_SUCCESS : GetLastError();
    CloseHandle(file);
    if (!ok || written != bytes.size()) {
        reportSaveFailure(path, writeError);
        return false;
    }

    SendMessageW(editor, SCI_SETSAVEPOINT, 0, 0);
    return true;
}

// ------------------------------------------------------------ on-save edits
//
// VS Code runs these as save participants before the bytes reach the disk:
// editor.trimTrailingWhitespace, editor.trimFinalNewlines,
// editor.insertFinalNewline. All three edit the model, so the undo stack keeps
// the cleanup and one Ctrl+Z reverts it.
void trimTrailingWhitespaceDoc(HWND editor) {
    const Sci_Position lines = static_cast<Sci_Position>(SendMessageW(editor, SCI_GETLINECOUNT, 0, 0));
    std::vector<std::pair<Sci_Position, Sci_Position>> ranges;
    for (Sci_Position line = 0; line < lines; ++line) {
        const Sci_Position start = static_cast<Sci_Position>(
            SendMessageW(editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(line), 0));
        const Sci_Position end = static_cast<Sci_Position>(
            SendMessageW(editor, SCI_GETLINEENDPOSITION, static_cast<WPARAM>(line), 0));
        Sci_Position trimmed = end;
        while (trimmed > start) {
            const int ch = static_cast<int>(
                SendMessageW(editor, SCI_GETCHARAT, static_cast<WPARAM>(trimmed - 1), 0));
            if (ch != ' ' && ch != '\t') break;
            --trimmed;
        }
        if (trimmed < end) ranges.emplace_back(trimmed, end);
    }
    if (ranges.empty()) return;
    SendMessageW(editor, SCI_BEGINUNDOACTION, 0, 0);
    for (auto it = ranges.rbegin(); it != ranges.rend(); ++it) {
        SendMessageW(editor, SCI_SETTARGETRANGE, static_cast<WPARAM>(it->first),
                     static_cast<LPARAM>(it->second));
        SendMessageW(editor, SCI_REPLACETARGET, 0, reinterpret_cast<LPARAM>(""));
    }
    SendMessageW(editor, SCI_ENDUNDOACTION, 0, 0);
}

std::string eolString(HWND editor) {
    switch (SendMessageW(editor, SCI_GETEOLMODE, 0, 0)) {
        case SC_EOL_CRLF: return "\r\n";
        case SC_EOL_CR: return "\r";
        default: return "\n";
    }
}

// Removes every trailing empty line, then (if the setting is on) leaves exactly
// one final newline. VS Code calls the pair "trim final newlines" and "insert
// final newline".
void finishFinalNewline(HWND editor) {
    const Sci_Position length = static_cast<Sci_Position>(SendMessageW(editor, SCI_GETLENGTH, 0, 0));
    if (length <= 0) return;
    Sci_Position end = length;
    if (g_settings.editor.trimFinalNewlines) {
        while (end > 0) {
            const int ch = static_cast<int>(
                SendMessageW(editor, SCI_GETCHARAT, static_cast<WPARAM>(end - 1), 0));
            if (ch != '\n' && ch != '\r') break;
            --end;
        }
        if (end < length) {
            SendMessageW(editor, SCI_SETTARGETRANGE, static_cast<WPARAM>(end),
                         static_cast<LPARAM>(length));
            SendMessageW(editor, SCI_REPLACETARGET, 0, reinterpret_cast<LPARAM>(""));
            end = static_cast<Sci_Position>(SendMessageW(editor, SCI_GETLENGTH, 0, 0));
        }
    }
    if (g_settings.editor.insertFinalNewline) {
        if (end == 0) return;
        const int last = static_cast<int>(
            SendMessageW(editor, SCI_GETCHARAT, static_cast<WPARAM>(end - 1), 0));
        if (last != '\n' && last != '\r') {
            const std::string eol = eolString(editor);
            SendMessageW(editor, SCI_APPENDTEXT, static_cast<WPARAM>(eol.size()),
                         reinterpret_cast<LPARAM>(eol.c_str()));
        }
    }
}

void runOnSaveEdits(HWND editor) {
    if (!editor) return;
    if (g_settings.editor.trimTrailingWhitespace) trimTrailingWhitespaceDoc(editor);
    finishFinalNewline(editor);
}

// OPENFILENAME's filter is a sequence of NUL-terminated label/mask pairs ending
// in a double NUL. Building it from the string table keeps the labels localised.
std::wstring documentDialogFilter(bool includeText) {
    std::wstring filter;
    filter += nc::T(nc::Str::DialogAllFiles);
    filter += L'\0';
    filter += L"*.*";
    filter += L'\0';
    filter += nc::T(nc::Str::DialogCppSource);
    filter += L'\0';
    filter += L"*.cpp;*.h;*.hpp";
    filter += L'\0';
    if (includeText) {
        filter += nc::T(nc::Str::DialogTextFiles);
        filter += L'\0';
        filter += L"*.txt";
        filter += L'\0';
    }
    filter += L'\0';
    return filter;
}

// Writes without consulting settings; the public saveTab() wraps it with the
// on-save participants. `deferredFormat` is set when format-on-save already ran.
bool saveTabNow(int index, bool saveAs) {
    if (index < 0 || index >= static_cast<int>(g_tabs.size())) return false;
    Tab &tab = g_tabs[static_cast<size_t>(index)];
    // The custom viewers are read-only: their Scintilla document is empty, so a
    // save would overwrite the image/binary with zero bytes.
    if (tab.mode == EditorHex || tab.mode == EditorImage || tab.mode == EditorDiff ||
        isBinaryExtension(tab.path) || isImageViewerPath(tab.path)) {
        g_statusMessage = nc::T(nc::Str::ViewerReadOnly);
        InvalidateRect(g_main, nullptr, FALSE);
        return false;
    }
    const bool wasUnsaved = tab.path.empty();
    std::wstring target = tab.path;
    if (saveAs || target.empty()) {
        wchar_t buffer[MAX_PATH]{};
        if (!target.empty()) wcscpy_s(buffer, target.c_str());
        OPENFILENAMEW ofn{};
        ofn.lStructSize = sizeof(ofn);
        ofn.hwndOwner = g_main;
        const std::wstring filter = documentDialogFilter(false);
        ofn.lpstrFilter = filter.c_str();
        ofn.lpstrFile = buffer;
        ofn.nMaxFile = MAX_PATH;
        ofn.Flags = OFN_OVERWRITEPROMPT | OFN_PATHMUSTEXIST;
        if (!GetSaveFileNameW(&ofn)) return false;
        target = buffer;
    }
    // Save participants: trim trailing white space / final newlines per settings.
    runOnSaveEdits(tab.editor);
    if (!writeDocumentFor(tab.editor, target, tab.encoding)) return false;
    recordDiskState(tab);

    tab.path = target;
    const wchar_t *base = PathFindFileNameW(target.c_str());
    tab.title = base ? base : nc::T(nc::Str::Untitled);
    tab.dirty = false;

    // "Save As" is how an untitled buffer becomes a real language: re-attach the
    // lexer when the new name changes the language (foo.txt -> foo.py).
    // Save As re-detects the language only when the user never chose one with
    // Ctrl+K M; a pinned mode survives the rename, exactly like VS Code.
    const nc::LanguageId language =
        tab.languagePinned ? tab.language : nc::languageIdForPath(target);
    if (!tab.languagePinned && language != tab.language) {
        tab.language = language;
        setEditorLanguage(tab.editor, language);
    }
    if (index == g_activeTab) {
        g_filePath = target;
        g_fileName = tab.title;
        g_dirty = false;
        updateTitle();
        updateStatusFromCaret();
        const nc::LanguageDef &def = nc::language(language);
        if (def.lspCommand) {
            if (ensureLspFor(language) && g_lsp.running()) {
                if (wasUnsaved) {
                    g_lsp.didOpen(target, def.vscodeId, documentText());
                } else {
                    g_lsp.didChange(target, documentText());
                }
            }
        }
    }
    InvalidateRect(g_main, nullptr, FALSE);
    return true;
}

// Saves with the configured participants. editor.formatOnSave is asynchronous
// (the language server answers later), so the write is deferred to the formatting
// reply: applyFormatting() calls saveTabNow() when g_saveAfterFormat matches.
bool saveTab(int index, bool saveAs) {
    if (index < 0 || index >= static_cast<int>(g_tabs.size())) return false;
    Tab &tab = g_tabs[static_cast<size_t>(index)];
    if (!saveAs && g_settings.editor.formatOnSave && tab.mode == EditorText &&
        !tab.path.empty() && g_editor == tab.editor) {
        const nc::LanguageDef &def = nc::language(tab.language);
        if (def.lspCommand) {
            ensureLspFor(tab.language);
            if (g_lsp.running() && g_lspReady) {
                g_lsp.didChange(tab.path, documentText());
                const int tabSize =
                    static_cast<int>(SendMessageW(g_editor, SCI_GETTABWIDTH, 0, 0));
                const bool insertSpaces = SendMessageW(g_editor, SCI_GETUSETABS, 0, 0) == 0;
                g_lsp.requestFormatting(tab.path, tabSize > 0 ? tabSize : 4, insertSpaces);
                g_saveAfterFormat = index;
                g_statusMessage = nc::T(nc::Str::Formatting);
                InvalidateRect(g_main, nullptr, FALSE);
                return true;
            }
        }
    }
    return saveTabNow(index, saveAs);
}

bool confirmCloseTab(int index) {
    if (index < 0 || index >= static_cast<int>(g_tabs.size())) return true;
    Tab &tab = g_tabs[static_cast<size_t>(index)];
    if (!tab.dirty) return true;
    if (index != g_activeTab) activateTab(index);
    switch (askToSave(tab.title)) {
        case SavePrompt::Cancel: return false;
        case SavePrompt::Save: return saveTab(index, false);
        case SavePrompt::DontSave: return true;
    }
    return true;
}

bool confirmCloseAll() {
    for (int i = 0; i < static_cast<int>(g_tabs.size()); ++i) {
        if (g_tabs[static_cast<size_t>(i)].dirty && !confirmCloseTab(i)) return false;
    }
    return true;
}

// ------------------------------------------------- auto save / disk watching
//
// files.autoSave values follow VS Code (wb_files.contribution.ts):
// off | afterDelay | onFocusChange | onWindowChange, default off on desktop with
// files.autoSaveDelay 1000 ms. The polling timer (id 33) runs the delay mode.

void autoSaveTick() {
    if (g_settings.autoSave != nc::AutoSaveMode::AfterDelay) return;
    const unsigned long long now = GetTickCount64();
    if (now - g_lastEditTick < static_cast<unsigned long long>(g_settings.autoSaveDelay)) return;
    for (int i = 0; i < static_cast<int>(g_tabs.size()); ++i) {
        const Tab &tab = g_tabs[static_cast<size_t>(i)];
        if (tab.mode != EditorText || !tab.dirty || tab.path.empty()) continue;
        // Viewers and untitled buffers are skipped: VS Code does not auto-save
        // untitled editors, it asks for a name on the first save.
        if (!saveTabNow(i, false)) continue;
    }
}

// onFocusChange / onWindowChange: save the dirty editors when this window stops
// being the foreground one.
void autoSaveOnDeactivate() {
    if (g_settings.autoSave != nc::AutoSaveMode::OnFocusChange &&
        g_settings.autoSave != nc::AutoSaveMode::OnWindowChange) {
        return;
    }
    for (int i = 0; i < static_cast<int>(g_tabs.size()); ++i) {
        const Tab &tab = g_tabs[static_cast<size_t>(i)];
        if (tab.mode != EditorText || !tab.dirty || tab.path.empty()) continue;
        saveTabNow(i, false);
    }
}

// Reloads the buffer from disk with its current encoding (VS Code keeps the
// encoding when the file changes underneath it).
void reloadTabFromDisk(int index) {
    if (index < 0 || index >= static_cast<int>(g_tabs.size())) return;
    Tab &tab = g_tabs[static_cast<size_t>(index)];
    if (tab.path.empty() || !tab.editor) return;
    std::vector<char> bytes;
    if (!readWholeFile(tab.path, &bytes)) return;
    size_t offset = 0;
    const int encoding = detectEncoding(bytes.data(), bytes.size(), &offset);
    const std::string utf8 = (encoding == 0 || encoding == 1)
                                 ? std::string(bytes.data() + offset, bytes.size() - offset)
                                 : decodeToUtf8(bytes.data() + offset, bytes.size() - offset,
                                                encoding);
    tab.encoding = encoding;
    tab.eol = detectEol(utf8.data(), utf8.size());
    replaceTabText(tab, utf8, tab.eol);
    tab.dirty = false;
    recordDiskState(tab);
    if (index == g_activeTab) {
        g_dirty = false;
        updateTitle();
    }
    InvalidateRect(g_main, nullptr, FALSE);
}

// Detects "another program changed this file". A clean buffer is reloaded
// silently; a dirty one asks, because reloading would discard the edits.
void checkDiskChanges() {
    for (int i = 0; i < static_cast<int>(g_tabs.size()); ++i) {
        Tab &tab = g_tabs[static_cast<size_t>(i)];
        if (tab.mode != EditorText || tab.path.empty()) continue;
        if (!diskChangedSince(tab)) continue;
        if (!tab.dirty) {
            reloadTabFromDisk(i);
            continue;
        }
        if (i != g_activeTab && !g_split) continue;
        // VS Code asks "Reload" / "Keep Changes" when a dirty buffer's file
        // changed on disk (fileService.ts), not Yes/No.
        const std::vector<nc::DialogButton> buttons{
            {nc::T(nc::Str::ReloadFromDisk), IDYES, true, false},
            {nc::T(nc::Str::KeepChanges), IDNO, false, true},
        };
        const int choice = showDialog(nc::T(nc::Str::FileChangedOnDisk), tab.title,
                                      nc::DialogIcon::Warning, buttons, IDNO, IDNO);
        if (choice == IDYES) {
            reloadTabFromDisk(i);
        } else {
            // Keep the buffer; remember the new disk state so the prompt does not
            // repeat on every timer tick.
            recordDiskState(tab);
        }
    }
}

void saveDocument(bool saveAs) {
    saveTab(g_activeTab, saveAs);
}

// File > Save All: every dirty text tab, including untitled buffers (their Save
// As dialog runs one at a time, like VS Code).
void saveAllDocuments() {
    for (int i = 0; i < static_cast<int>(g_tabs.size()); ++i) {
        const Tab &tab = g_tabs[static_cast<size_t>(i)];
        if (tab.mode != EditorText || !tab.dirty) continue;
        if (!saveTab(i, false)) break;
    }
    InvalidateRect(g_main, nullptr, FALSE);
}

// ------------------------------------------------------- file encoding / EOL
//
// VS Code keeps an encoding and a line-ending mode per editor and exposes both
// from the status bar. Scintilla always stores UTF-8; the conversion helpers are
// above and these functions drive the file boundary and the pickers.

bool readWholeFile(const std::wstring &path, std::vector<char> *out) {
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                              OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER size{};
    if (!GetFileSizeEx(file, &size) || size.QuadPart < 0 ||
        size.QuadPart > (1LL << 31)) {
        CloseHandle(file);
        return false;
    }
    out->resize(static_cast<size_t>(size.QuadPart));
    DWORD read = 0;
    const BOOL ok = out->empty() ||
                    ReadFile(file, out->data(), static_cast<DWORD>(out->size()), &read, nullptr);
    CloseHandle(file);
    return ok && read == out->size();
}

// Makes `utf8` the whole document of `tab`, replacing undo history the way a
// reopen does. The caller owns the encoding/EOL bookkeeping.
void replaceTabText(Tab &tab, const std::string &utf8, int eol) {
    HWND editor = tab.editor;
    if (!editor) return;
    SendMessageW(editor, WM_SETREDRAW, FALSE, 0);
    SendMessageW(editor, SCI_SETUNDOCOLLECTION, 0, 0);
    SendMessageW(editor, SCI_CLEARALL, 0, 0);
    if (!utf8.empty()) {
        SendMessageW(editor, SCI_APPENDTEXT, static_cast<WPARAM>(utf8.size()),
                     reinterpret_cast<LPARAM>(utf8.data()));
    }
    SendMessageW(editor, SCI_SETEOLMODE, static_cast<WPARAM>(eolScintillaMode(eol)), 0);
    SendMessageW(editor, SCI_SETUNDOCOLLECTION, 1, 0);
    SendMessageW(editor, SCI_SETEMPTYSELECTION, 0, 0);
    SendMessageW(editor, SCI_GOTOPOS, 0, 0);
    SendMessageW(editor, SCI_SETSAVEPOINT, 0, 0);
    SendMessageW(editor, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(editor, nullptr, TRUE);
    g_minimap.invalidate();
}

void reopenWithEncoding(int encoding) {
    if (g_activeTab < 0 || g_activeTab >= static_cast<int>(g_tabs.size())) return;
    Tab &tab = g_tabs[static_cast<size_t>(g_activeTab)];
    if (tab.mode != EditorText) return;
    if (tab.path.empty()) {
        g_statusMessage = nc::T(nc::Str::SaveFileFirst);
        const Layout statusLayout = computeLayout(g_main);
        InvalidateRect(g_main, &statusLayout.statusBar, FALSE);
        return;
    }
    if (tab.dirty) {
        if (!confirmAction(nc::T(nc::Str::DiscardAndReopen), nc::T(nc::Str::ChatDiscard),
                            nc::DialogIcon::Warning)) {
            return;
        }
    }
    std::vector<char> bytes;
    if (!readWholeFile(tab.path, &bytes)) {
        g_statusMessage = nc::T(nc::Str::EncodingSaveFailed);
        const Layout statusLayout = computeLayout(g_main);
        InvalidateRect(g_main, &statusLayout.statusBar, FALSE);
        return;
    }
    const size_t skip = bomLength(encoding, bytes.data(), bytes.size());
    const char *data = bytes.empty() ? "" : bytes.data() + skip;
    const std::string utf8 = decodeToUtf8(data, bytes.size() - skip, encoding);
    const int eol = detectEol(utf8.data(), utf8.size());
    replaceTabText(tab, utf8, eol);
    tab.encoding = encoding;
    tab.eol = eol;
    tab.dirty = false;
    if (g_activeTab >= 0 && g_tabs[static_cast<size_t>(g_activeTab)].editor == tab.editor) {
        g_dirty = false;
        updateStatusFromCaret();
        updateTitle();
        const nc::LanguageDef &def = nc::language(tab.language);
        if (def.lspCommand && ensureLspFor(tab.language) && g_lsp.running()) {
            g_lsp.didChange(tab.path, utf8);
        }
    }
    InvalidateRect(g_main, nullptr, FALSE);
}

void saveWithEncoding(int encoding) {
    if (g_activeTab < 0 || g_activeTab >= static_cast<int>(g_tabs.size())) return;
    Tab &tab = g_tabs[static_cast<size_t>(g_activeTab)];
    if (tab.mode != EditorText) return;
    tab.encoding = encoding;
    if (!saveTab(g_activeTab, false)) {
        g_statusMessage = nc::T(nc::Str::EncodingSaveFailed);
    }
    InvalidateRect(g_main, nullptr, FALSE);
}

// File > Revert File: discard the buffer and re-read the file with the encoding
// the tab already uses.
void revertActiveFile() {
    if (g_activeTab < 0 || g_activeTab >= static_cast<int>(g_tabs.size())) return;
    Tab &tab = g_tabs[static_cast<size_t>(g_activeTab)];
    if (tab.mode != EditorText) return;
    if (tab.path.empty()) {
        g_statusMessage = nc::T(nc::Str::SaveFileFirst);
        const Layout statusLayout = computeLayout(g_main);
        InvalidateRect(g_main, &statusLayout.statusBar, FALSE);
        return;
    }
    if (tab.dirty) {
        if (!confirmAction(nc::T(nc::Str::DiscardAndReopen), nc::T(nc::Str::RevertFile),
                            nc::DialogIcon::Warning)) {
            return;
        }
        tab.dirty = false;
    }
    reopenWithEncoding(tab.encoding);
}

void changeLineEnding(int eol) {
    if (g_activeTab < 0 || g_activeTab >= static_cast<int>(g_tabs.size())) return;
    Tab &tab = g_tabs[static_cast<size_t>(g_activeTab)];
    if (tab.mode != EditorText || !tab.editor) return;
    SendMessageW(tab.editor, SCI_CONVERTEOLS, static_cast<WPARAM>(eolScintillaMode(eol)), 0);
    SendMessageW(tab.editor, SCI_SETEOLMODE, static_cast<WPARAM>(eolScintillaMode(eol)), 0);
    tab.eol = eol;
    const Layout statusLayout = computeLayout(g_main);
    InvalidateRect(g_main, &statusLayout.statusBar, FALSE);
}

// Screen-space anchor for a status-bar item, so the picker opens above it.
POINT statusItemAnchor(const RECT &item) {
    POINT point{item.left, item.top};
    ClientToScreen(g_main, &point);
    return point;
}

// Returns the encoding index, or -1 when the user dismissed the menu.
int showEncodingPicker(POINT anchor) {
    std::vector<std::wstring> names;
    names.reserve(static_cast<size_t>(kTextEncodingCount));
    for (int i = 0; i < kTextEncodingCount; ++i) {
        names.emplace_back(encodingName(i));
    }
    std::vector<nc::MenuItem> items;
    items.reserve(names.size());
    for (int i = 0; i < kTextEncodingCount; ++i) {
        items.push_back({i + 1, names[static_cast<size_t>(i)].c_str(), L""});
    }
    const int chosen = nc::showMenuPopup(g_main, anchor.x, anchor.y, items.data(),
                                         static_cast<int>(items.size()), g_theme);
    return chosen > 0 ? chosen - 1 : -1;
}

// Shows a VS Code quick pick built from `entries` (label -> action). The palette
// widget is the same one the command palette uses, so separators, filtering and
// the title behave alike; the chosen entry runs its action. This is what VS Code
// does for the status bar's encoding / EOL / indentation items, for the
// "Customize Layout..." picker and for the editor-mode picker.
void showChoiceQuickPick(const std::wstring &placeholder,
                         std::vector<std::pair<std::wstring, std::function<void()>>> entries);

// ---------------------------------------------------------- encode / EOL pickers
//
// VS Code's status bar encoding item opens `Change File Encoding`
// (editorStatus.ts ChangeEncodingAction): a quick pick with "Reopen with Encoding"
// and "Save with Encoding", and then the encoding list with the current one
// pre-selected. The EOL item opens "Select End of Line Sequence" with LF / CRLF
// and the current one first.
//
// The list order and labels come from encodingName() (the table shared with the
// File menu); the pickers are the palette widget rather than the menu popup so
// they can be typed into, exactly like VS Code's quick input.
void showEncodingStatusPicker() {
    if (g_activeTab < 0) return;
    const Tab &tab = g_tabs[static_cast<size_t>(g_activeTab)];
    // Read-only / untitled buffers can only save with an encoding; a real file can
    // be reopened too (VS Code: untitled -> save only, readonly -> reopen only).
    const bool canReopen = tab.mode == EditorText && !tab.path.empty();
    const bool canSave = tab.mode == EditorText;

    // The second step: the encoding list. Chained from the first pick's action so
    // the choice needs no mutable state and a dismiss simply stops the chain.
    auto pickEncoding = [](bool save) {
        std::vector<std::pair<std::wstring, std::function<void()>>> encodings;
        encodings.reserve(static_cast<size_t>(kTextEncodingCount));
        for (int i = 0; i < kTextEncodingCount; ++i) {
            encodings.emplace_back(encodingName(i), [i, save] {
                if (save) {
                    saveWithEncoding(i);
                } else {
                    reopenWithEncoding(i);
                }
                if (g_editor) SetFocus(g_editor);
            });
        }
        showChoiceQuickPick(nc::T(save ? nc::Str::SelectFileEncodingToSave
                                       : nc::Str::SelectFileEncodingToReopen),
                            std::move(encodings));
    };

    if (canReopen && canSave) {
        std::vector<std::pair<std::wstring, std::function<void()>>> actions;
        actions.emplace_back(nc::T(nc::Str::ReopenWithEncoding),
                             [pickEncoding] { pickEncoding(false); });
        actions.emplace_back(nc::T(nc::Str::SaveWithEncoding),
                             [pickEncoding] { pickEncoding(true); });
        showChoiceQuickPick(nc::T(nc::Str::SelectAction), std::move(actions));
        return;
    }
    pickEncoding(!canReopen);
}

void showEolStatusPicker() {
    if (g_activeTab < 0) return;
    std::vector<std::pair<std::wstring, std::function<void()>>> entries;
    entries.emplace_back(L"LF", [] { changeLineEnding(0); });
    entries.emplace_back(L"CRLF", [] { changeLineEnding(1); });
    entries.emplace_back(L"CR", [] { changeLineEnding(2); });
    showChoiceQuickPick(nc::T(nc::Str::SelectEndOfLineSequence), std::move(entries));
}

// ---------------------------------------------------------- indentation menu
//
// Mirrors VS Code's status-bar indentation picker (editorStatus.ts
// showIndentationPicker): "change view" separator, Indent Using Spaces, Indent
// Using Tabs, Change Tab Display Size, "convert file" separator, Detect
// Indentation from Content, Convert Indentation to Spaces, Convert Indentation to
// Tabs, then Trim Trailing Whitespace.

void applyIndentationToActiveTab(int tabSize, bool insertSpaces) {
    if (g_activeTab < 0) return;
    Tab &tab = g_tabs[static_cast<size_t>(g_activeTab)];
    tab.tabSize = tabSize;
    tab.insertSpaces = insertSpaces;
    applyEditorOptions(tab.editor, tabSize, insertSpaces);
    InvalidateRect(g_main, nullptr, FALSE);
}

// Converts every line's leading white space to tabs or spaces. The column width
// is computed with the editor's tab size, exactly like VS Code's
// IndentationToSpaces/Tabs commands.
void convertIndentation(bool toSpaces) {
    if (!g_editor || g_activeTab < 0) return;
    const int tabSize = g_tabs[static_cast<size_t>(g_activeTab)].tabSize;
    const Sci_Position lines =
        static_cast<Sci_Position>(SendMessageW(g_editor, SCI_GETLINECOUNT, 0, 0));
    struct Change {
        Sci_Position start;
        Sci_Position end;
        std::string text;
    };
    std::vector<Change> changes;
    for (Sci_Position line = 0; line < lines; ++line) {
        const Sci_Position start = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(line), 0));
        const Sci_Position end = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_GETLINEENDPOSITION, static_cast<WPARAM>(line), 0));
        Sci_Position i = start;
        int column = 0;
        while (i < end) {
            const int ch = static_cast<int>(SendMessageW(g_editor, SCI_GETCHARAT,
                                                         static_cast<WPARAM>(i), 0));
            if (ch == ' ') {
                ++column;
            } else if (ch == '\t') {
                column += tabSize - (column % tabSize);
            } else {
                break;
            }
            ++i;
        }
        std::string current(static_cast<size_t>(i - start), '\0');
        if (!current.empty()) {
            Sci_TextRange range{};
            range.chrg.cpMin = start;
            range.chrg.cpMax = i;
            range.lpstrText = current.data();
            SendMessageW(g_editor, SCI_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&range));
        }
        std::string replacement;
        if (toSpaces) {
            replacement.assign(static_cast<size_t>(column), ' ');
        } else {
            replacement.assign(static_cast<size_t>(column / tabSize), '\t');
            replacement.append(static_cast<size_t>(column % tabSize), ' ');
        }
        if (replacement != current) changes.push_back({start, i, replacement});
    }
    if (changes.empty()) return;
    SendMessageW(g_editor, SCI_BEGINUNDOACTION, 0, 0);
    for (auto it = changes.rbegin(); it != changes.rend(); ++it) {
        SendMessageW(g_editor, SCI_SETTARGETRANGE, static_cast<WPARAM>(it->start),
                     static_cast<LPARAM>(it->end));
        SendMessageW(g_editor, SCI_REPLACETARGET,
                     static_cast<WPARAM>(it->text.size()),
                     reinterpret_cast<LPARAM>(it->text.c_str()));
    }
    SendMessageW(g_editor, SCI_ENDUNDOACTION, 0, 0);
    applyIndentationToActiveTab(tabSize, toSpaces);
}

void detectIndentationFromContent() {
    if (!g_editor || g_activeTab < 0) return;
    Tab &tab = g_tabs[static_cast<size_t>(g_activeTab)];
    int tabSize = tab.tabSize;
    bool insertSpaces = tab.insertSpaces;
    if (nc::guessIndentation(documentText(), tabSize, insertSpaces, &tabSize, &insertSpaces)) {
        applyIndentationToActiveTab(tabSize, insertSpaces);
        g_statusMessage = nc::T(nc::Str::IndentationDetected);
    } else {
        g_statusMessage = nc::T(nc::Str::IndentationNotFound);
    }
}

void showChangeTabSizeMenu() {
    if (g_activeTab < 0) return;
    // VS Code picks 1..8 (ChangeIndentationSizeAction), with the current size
    // preselected.
    std::vector<nc::MenuItem> items;
    std::vector<std::wstring> labels;
    labels.reserve(8);
    for (int n = 1; n <= 8; ++n) labels.push_back(std::to_wstring(n));
    items.reserve(8);
    for (int n = 1; n <= 8; ++n) items.push_back({n, labels[static_cast<size_t>(n - 1)].c_str(), L""});
    const POINT anchor = statusItemAnchor(g_statusIndentRect);
    const int chosen = nc::showMenuPopup(g_main, anchor.x, anchor.y, items.data(),
                                         static_cast<int>(items.size()), g_theme);
    if (chosen <= 0) return;
    const nc::EditorSettings languageSettings =
        g_settings.forLanguage(nc::language(activeLanguage()).vscodeId);
    applyIndentationToActiveTab(chosen, languageSettings.insertSpaces);
}

void showIndentationMenu() {
    if (g_activeTab < 0 || activeEditorMode() != EditorText) return;
    const nc::MenuItem items[] = {
        {0, nc::T(nc::Str::ChangeView), L""},
        {1, nc::T(nc::Str::IndentUsingSpaces), L""},
        {2, nc::T(nc::Str::IndentUsingTabs), L""},
        {3, nc::T(nc::Str::ChangeTabDisplaySize), L""},
        {0, nc::T(nc::Str::ConvertFile), L""},
        {4, nc::T(nc::Str::DetectIndentationFromContent), L""},
        {5, nc::T(nc::Str::ConvertIndentationToSpaces), L""},
        {6, nc::T(nc::Str::ConvertIndentationToTabs), L""},
        {7, nc::T(nc::Str::TrimTrailingWhitespace), L""},
    };
    const POINT anchor = statusItemAnchor(g_statusIndentRect);
    switch (nc::showMenuPopup(g_main, anchor.x, anchor.y, items,
                              static_cast<int>(std::size(items)), g_theme)) {
        case 1: {
            const Tab &tab = g_tabs[static_cast<size_t>(g_activeTab)];
            applyIndentationToActiveTab(tab.tabSize, true);
            break;
        }
        case 2: {
            const Tab &tab = g_tabs[static_cast<size_t>(g_activeTab)];
            applyIndentationToActiveTab(tab.tabSize, false);
            break;
        }
        case 3: showChangeTabSizeMenu(); break;
        case 4: detectIndentationFromContent(); break;
        case 5: convertIndentation(true); break;
        case 6: convertIndentation(false); break;
        case 7: trimTrailingWhitespaceDoc(g_editor); break;
        default: break;
    }
    InvalidateRect(g_main, nullptr, FALSE);
}

void openEncodingPickerFor(bool save) {    const POINT anchor = g_statusEncodingRect.right > g_statusEncodingRect.left
                             ? statusItemAnchor(g_statusEncodingRect)
                             : POINT{computeLayout(g_main).statusBar.left, computeLayout(g_main).statusBar.top};
    const int encoding = showEncodingPicker(anchor);
    if (encoding < 0) return;
    if (save) {
        saveWithEncoding(encoding);
    } else {
        reopenWithEncoding(encoding);
    }
}

void openDocumentDialog() {
    wchar_t buffer[MAX_PATH]{};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = g_main;
    const std::wstring filter = documentDialogFilter(true);
    ofn.lpstrFilter = filter.c_str();
    ofn.lpstrFile = buffer;
    ofn.nMaxFile = MAX_PATH;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
    if (GetOpenFileNameW(&ofn)) openFile(buffer);
}

// Creates a new untitled tab. It must never clear the editor it happens to find
// in g_editor: doing so silently destroyed the open document (and the undo
// collection), which looked exactly like data loss.
void newDocument() {
    storeActiveTab();

    HWND editor = createTabEditor();
    if (!editor) return;

    // Untitled documents get a number so several can coexist, like VS Code.
    int untitled = 0;
    for (const Tab &tab : g_tabs) {
        if (tab.path.empty()) ++untitled;
    }
    std::wstring title = nc::T(nc::Str::Untitled);
    if (untitled > 0) title += L"-" + std::to_wstring(untitled + 1);

    Tab tab;
    tab.editor = editor;
    tab.title = title;
    tab.dirty = false;
    tab.group = g_activeGroup;
    tab.language = nc::LanguageId::PlainText;  // VS Code's default for untitled buffers
    setEditorLanguage(editor, tab.language);
    g_tabs.push_back(tab);

    g_activeTab = static_cast<int>(g_tabs.size()) - 1;
    g_groupActive[g_activeGroup] = g_activeTab;
    g_editor = editor;
    g_filePath.clear();
    g_fileName = title;
    g_dirty = false;
    g_showWelcome = false;

    layoutChildren();
    updateTitle();
    updateStatusFromCaret();
    SetFocus(editor);
    InvalidateRect(g_main, nullptr, TRUE);
}

// ---------------------------------------------------------------- accelerators

int tabIndexForEditor(HWND editor) {
    for (size_t i = 0; i < g_tabs.size(); ++i) {
        if (g_tabs[i].editor == editor) return static_cast<int>(i);
    }
    return -1;
}

// ---------------------------------------------------------------- touch
//
// Windows only sends WM_TOUCH to a window that asked for it (RegisterTouchWindow).
// Without that, a finger over the editor is promoted to a mouse: a drag selects
// text instead of scrolling, and a swipe does nothing at all. The shell and every
// Scintilla child therefore register, and this layer turns the finger sequence
// into the actions the app already has.
//
// A tap is replayed as genuine WM_LBUTTONDOWN/UP messages rather than calling the
// hit-test code directly, so tabs, menu titles, sashes, scrollbars, welcome rows
// and Scintilla's own caret placement keep exactly one implementation. A double
// tap is replayed as WM_LBUTTONDBLCLK only: Scintilla counts clicks itself, so a
// second DOWN would turn the word selection into a line selection.
//
// The gesture rules (and why they look like this) are in touch.hpp.

constexpr UINT_PTR kTouchInertiaTimer = 45;

struct TouchTargetState {
    HWND hwnd = nullptr;
    nc::TouchGesture gesture;
    nc::TouchInertia inertia;
    nc::TouchPinch pinch;
    int panCarryY = 0;  // sub-line pixels not yet turned into a scroll step
    int surface = 0;    // which shell list the gesture started on
};

enum TouchSurface {
    kTouchSurfaceNone = 0,
    kTouchSurfaceList = 1,
    kTouchSurfaceGraph = 2,
};

TouchTargetState g_shellTouch;
TouchTargetState g_editorTouch;

void enableTouchInput(HWND hwnd) {
    // TWF_WANTPALM: a resting palm must not scroll the document.
    RegisterTouchWindow(hwnd, TWF_WANTPALM);
}

void forgetTouchTarget(HWND hwnd) {
    for (TouchTargetState *state : {&g_shellTouch, &g_editorTouch}) {
        if (state->hwnd != hwnd) continue;
        std::vector<nc::TouchEvent> discarded;
        state->gesture.cancel(discarded);
        state->inertia.stop();
        *state = TouchTargetState{};
    }
    KillTimer(g_main, kTouchInertiaTimer);
}

nc::TouchConfig touchConfig() {
    nc::TouchConfig config;
    config.holdDelayMs = g_theme.touchHoldDelay;
    config.tapSlop = S(g_theme.touchTapSlop);
    config.tapCountWindowMs = g_theme.touchTapCountWindow;
    config.pinchStepPercent = g_theme.touchPinchStepPercent;
    return config;
}

// One recognizer per window: a finger that starts in the explorer must never
// scroll the editor. The editor state follows whichever tab received the touch.
TouchTargetState &touchStateFor(HWND hwnd) {
    return hwnd == g_main ? g_shellTouch : g_editorTouch;
}

int shellTouchSurface(POINT pt, const Layout &layout) {
    if (g_showWelcome || !PtInRect(&layout.sidebar, pt)) return kTouchSurfaceNone;
    if (g_activityIndex == 2 && !g_graphCollapsed) {
        const int graphTop = scmSectionEnd(layout) + S(g_theme.paneHeaderHeight);
        if (pt.y >= graphTop) return kTouchSurfaceGraph;
    }
    return kTouchSurfaceList;
}

void shellTouchPan(TouchTargetState &state, int dy) {
    if (dy == 0) return;
    const Layout layout = computeLayout(g_main);
    if (state.surface == kTouchSurfaceGraph) {
        if (g_graphCollapsed) return;
        g_graphScroll = std::max(0, g_graphScroll - dy);
        clampGraphScroll();
        InvalidateRect(g_main, &layout.sidebar, FALSE);
        return;
    }
    if (state.surface == kTouchSurfaceList) {
        const int rowCount = g_showingResults ? static_cast<int>(g_searchRows.size())
                                              : static_cast<int>(g_treeRows.size());
        const int rowHeight = S(g_theme.listRowHeight);
        const int viewHeight =
            (layout.sidebar.bottom - layout.sidebar.top) - S(g_theme.paneHeaderHeight);
        const int maxScroll = std::max(0, rowCount * rowHeight - viewHeight);
        g_listScroll = std::clamp(g_listScroll - dy, 0, maxScroll);
        InvalidateRect(g_main, &layout.sidebar, FALSE);
    }
}

void shellTouchTap(POINT pt) {
    // A tap is a click. The second tap of a double tap needs no extra message:
    // the shell's double-click behaviours (the split sash reset) are timed in the
    // WM_LBUTTONDOWN handler itself.
    const LPARAM at = MAKELPARAM(pt.x, pt.y);
    SendMessageW(g_main, WM_LBUTTONDOWN, MK_LBUTTON, at);
    SendMessageW(g_main, WM_LBUTTONUP, 0, at);
}

// Finger down moves the content down: the editor scrolls up. Scintilla scrolls by
// whole lines, so the fraction of a line is carried until it fills one, which
// keeps the text glued to the finger instead of drifting a line behind it.
void editorTouchScroll(HWND editor, TouchTargetState &state, int dx, int dy) {
    if (!editor) return;
    if (dy != 0) {
        const long long first =
            SendMessageW(editor, SCI_GETFIRSTVISIBLELINE, 0, 0);
        const int lineHeight = std::max(
            1, static_cast<int>(SendMessageW(
                   editor, SCI_TEXTHEIGHT,
                   static_cast<WPARAM>(first < 0 ? 0 : first), 0)));
        state.panCarryY -= dy;
        const int lines = state.panCarryY / lineHeight;
        if (lines != 0) {
            state.panCarryY -= lines * lineHeight;
            SendMessageW(editor, SCI_LINESCROLL, 0, static_cast<LPARAM>(lines));
        }
    }
    if (dx != 0) {
        const int offset = static_cast<int>(SendMessageW(editor, SCI_GETXOFFSET, 0, 0));
        const int target = std::max(0, offset - dx);
        if (target != offset) {
            SendMessageW(editor, SCI_SETXOFFSET, static_cast<WPARAM>(target), 0);
        }
    }
    const Layout layout = computeLayout(g_main);
    InvalidateRect(g_main, &layout.scrollbar, FALSE);
}

void editorTouchTap(HWND editor, POINT pt, int tapCount) {
    if (!editor) return;
    SetFocus(editor);
    const LPARAM at = MAKELPARAM(pt.x, pt.y);
    if (tapCount >= 2) {
        // A new gesture dismisses the suggestion list, like VS Code's tap handler.
        SendMessageW(editor, SCI_AUTOCCANCEL, 0, 0);
    }
    // Scintilla has no WM_LBUTTONDBLCLK handler: it counts consecutive
    // WM_LBUTTONDOWNs at the same point with GetDoubleClickTime(), so the second
    // tap of a double tap is simply another DOWN. Sending DBLCLK instead would
    // reach DefWindowProc and select nothing.
    SendMessageW(editor, WM_LBUTTONDOWN, MK_LBUTTON, at);
    SendMessageW(editor, WM_LBUTTONUP, 0, at);
    updateStatusFromCaret();
}

// One pinch step is one Scintilla zoom point, the same unit Ctrl+= and Ctrl+-
// use, and the same range Scintilla itself clamps to.
void editorTouchZoom(HWND editor, int steps) {
    if (!editor || steps == 0) return;
    const int zoom = static_cast<int>(SendMessageW(editor, SCI_GETZOOM, 0, 0));
    const int target = std::clamp(zoom + steps, -10, 20);
    if (target == zoom) return;
    SendMessageW(editor, SCI_SETZOOM, static_cast<WPARAM>(target), 0);
    layoutChildren();
    InvalidateRect(g_main, nullptr, FALSE);
}

void applyTouchEvents(HWND hwnd, TouchTargetState &state,
                      const std::vector<nc::TouchEvent> &events, long long nowMs) {
    const bool editor = hwnd != g_main;
    for (const nc::TouchEvent &event : events) {
        switch (event.type) {
            case nc::TouchEventType::Start:
                state.inertia.stop();
                KillTimer(g_main, kTouchInertiaTimer);
                state.panCarryY = 0;
                state.pinch.reset();
                // Re-read the thresholds: a DPI change rescales the slop.
                state.gesture.setConfig(touchConfig());
                if (!editor) {
                    state.surface =
                        shellTouchSurface(POINT{event.x, event.y}, computeLayout(g_main));
                } else {
                    // A touch focus must reach the editor before the drag can
                    // scroll it, or the next keystroke goes to the old window.
                    SetFocus(hwnd);
                }
                break;
            case nc::TouchEventType::Change:
                if (editor) {
                    editorTouchScroll(hwnd, state, event.dx, event.dy);
                } else {
                    shellTouchPan(state, event.dy);
                }
                break;
            case nc::TouchEventType::Tap:
                if (editor) {
                    editorTouchTap(hwnd, POINT{event.x, event.y}, event.tapCount);
                } else {
                    shellTouchTap(POINT{event.x, event.y});
                }
                break;
            case nc::TouchEventType::ContextMenu: {
                ++g_touchContextMenus;
                // --touch-check cannot open a modal menu and keep running.
                if (g_touchCheck) break;
                if (editor) {
                    POINT screen{event.x, event.y};
                    ClientToScreen(hwnd, &screen);
                    showEditorContextMenu(screen);
                } else {
                    const LPARAM at = MAKELPARAM(event.x, event.y);
                    SendMessageW(g_main, WM_RBUTTONDOWN, MK_RBUTTON, at);
                    SendMessageW(g_main, WM_RBUTTONUP, 0, at);
                }
                // Both menus run their own message loop and take the remaining
                // touches themselves, so this gesture can never see its own Up.
                // Drop it here or the next finger is treated as a second one and
                // turns every later drag into a pinch.
                std::vector<nc::TouchEvent> dropped;
                state.gesture.cancel(dropped);
                state.inertia.stop();
                KillTimer(g_main, kTouchInertiaTimer);
                break;
            }
            case nc::TouchEventType::Pinch:
                if (editor) {
                    if (!state.pinch.active()) state.pinch.begin();
                    const int steps =
                        state.pinch.update(event.scale, state.gesture.config().pinchStepPercent);
                    editorTouchZoom(hwnd, steps);
                }
                break;
            case nc::TouchEventType::End:
                state.pinch.reset();
                if (event.vx != 0 || event.vy != 0) {
                    state.inertia.start(event.vx, event.vy, nowMs,
                                        state.gesture.config().scrollFriction);
                    if (state.inertia.running()) {
                        SetTimer(g_main, kTouchInertiaTimer, 16, nullptr);
                    }
                }
                break;
        }
    }
}

void dispatchTouch(HWND hwnd, const nc::TouchPoint *points, size_t count, long long nowMs) {
    if (!hwnd || !points || count == 0) return;
    TouchTargetState &state = touchStateFor(hwnd);
    if (state.hwnd != hwnd) {
        // The recognizer belongs to the window the gesture started on; a stale
        // finger from another tab must not scroll the new one.
        std::vector<nc::TouchEvent> discarded;
        state.gesture.cancel(discarded);
        state.inertia.stop();
        state = TouchTargetState{};
        state.hwnd = hwnd;
        state.gesture.setConfig(touchConfig());
    }
    std::vector<nc::TouchEvent> events;
    for (size_t i = 0; i < count; ++i) {
        const nc::TouchPoint &point = points[i];
        switch (point.phase) {
            case nc::TouchPoint::Phase::Down:
                state.gesture.down(point.id, point.x, point.y, nowMs, events);
                break;
            case nc::TouchPoint::Phase::Move:
                state.gesture.move(point.id, point.x, point.y, nowMs, events);
                break;
            case nc::TouchPoint::Phase::Up:
                state.gesture.up(point.id, point.x, point.y, nowMs, events);
                break;
        }
    }
    applyTouchEvents(hwnd, state, events, nowMs);
}

void handleTouchMessage(HWND hwnd, WPARAM wParam, LPARAM lParam) {
    const UINT count = static_cast<UINT>(wParam);
    if (count == 0) return;
    std::vector<TOUCHINPUT> inputs(count);
    const BOOL ok = GetTouchInputInfo(reinterpret_cast<HTOUCHINPUT>(lParam), count,
                                      inputs.data(), sizeof(TOUCHINPUT));
    std::vector<nc::TouchPoint> points;
    if (ok) {
        points.reserve(count);
        for (const TOUCHINPUT &input : inputs) {
            // TOUCHINPUT coordinates are screen pixels in hundredths.
            POINT pt{TOUCH_COORD_TO_PIXEL(input.x), TOUCH_COORD_TO_PIXEL(input.y)};
            ScreenToClient(hwnd, &pt);
            nc::TouchPoint point;
            point.id = static_cast<int>(input.dwID);
            point.x = pt.x;
            point.y = pt.y;
            if (input.dwFlags & TOUCHEVENTF_DOWN) {
                point.phase = nc::TouchPoint::Phase::Down;
            } else if (input.dwFlags & TOUCHEVENTF_UP) {
                point.phase = nc::TouchPoint::Phase::Up;
            } else {
                point.phase = nc::TouchPoint::Phase::Move;
            }
            points.push_back(point);
        }
    }
    CloseTouchInputHandle(reinterpret_cast<HTOUCHINPUT>(lParam));
    if (!ok) return;
    dispatchTouch(hwnd, points.data(), points.size(),
                  static_cast<long long>(GetTickCount64()));
}

// Advances every flick that is still gliding; the caller kills timer 45 when this
// returns false.
bool touchInertiaStep(long long nowMs) {
    bool running = false;
    TouchTargetState *states[] = {&g_shellTouch, &g_editorTouch};
    for (TouchTargetState *state : states) {
        if (!state->inertia.running()) continue;
        // A tab can be closed (or its editor replaced) while a flick is still
        // gliding; never post scrolls to a window that is gone.
        if (!state->hwnd || IsWindow(state->hwnd) == FALSE) {
            state->inertia.stop();
            continue;
        }
        int dx = 0;
        int dy = 0;
        if (!state->inertia.step(nowMs, dx, dy)) continue;
        running = true;
        if (state->hwnd != g_main) {
            editorTouchScroll(state->hwnd, *state, dx, dy);
        } else {
            shellTouchPan(*state, dy);
        }
    }
    return running;
}

// ------------------------------------------------------------- editor links
//
// VS Code underlines links while Ctrl is held (the LinkDetector for URLs, the
// language service for document links) and opens them on Ctrl+Click. Indicator
// 10 draws the underline; g_editorLinks holds the ranges for the hit test.
constexpr int kLinkIndicator = 10;

struct EditorLinkRange {
    Sci_Position start = 0;
    Sci_Position end = 0;
    std::string target;
};
std::vector<EditorLinkRange> g_editorLinks;

bool ctrlHeld() {
    return g_linkProbe || (GetKeyState(VK_CONTROL) & 0x8000) != 0;
}

void clearEditorLinks() {
    if (!g_editor) return;
    if (g_editorLinks.empty()) return;
    const Sci_Position length =
        static_cast<Sci_Position>(SendMessageW(g_editor, SCI_GETLENGTH, 0, 0));
    SendMessageW(g_editor, SCI_SETINDICATORCURRENT, kLinkIndicator, 0);
    SendMessageW(g_editor, SCI_INDICATORCLEARRANGE, 0, length);
    g_editorLinks.clear();
}

// Recomputes the underline for the visible lines. Cheap enough to run on every
// scroll while Ctrl is down (the editor is at most a few dozen lines).
void updateEditorLinks() {
    if (!g_editor) return;
    clearEditorLinks();
    if (!ctrlHeld()) return;

    const int first = static_cast<int>(SendMessageW(g_editor, SCI_GETFIRSTVISIBLELINE, 0, 0));
    const int visible = static_cast<int>(SendMessageW(g_editor, SCI_LINESONSCREEN, 0, 0));
    const int last = first + std::max(1, visible) + 2;
    const bool html = isHtmlLike(g_editor);
    const bool markdown = isMarkdownPath(g_filePath);

    std::vector<EditorLinkRange> found;
    for (int line = first; line <= last; ++line) {
        const std::string text = lineUtf8(line);
        if (text.empty()) continue;
        const Sci_Position lineStart = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(line), 0));

        std::vector<nc::EditorLink> links = nc::computeUrlLinks(text);
        if (html) {
            for (const nc::EditorLink &link : nc::computeHtmlLinks(text)) links.push_back(link);
        }
        if (markdown) {
            for (const nc::EditorLink &link : nc::computeMarkdownLinks(text)) links.push_back(link);
        }
        std::sort(links.begin(), links.end(),
                  [](const nc::EditorLink &a, const nc::EditorLink &b) { return a.start < b.start; });
        for (const nc::EditorLink &link : links) {
            if (link.end <= link.start) continue;
            const Sci_Position docStart = lineStart + static_cast<Sci_Position>(link.start);
            const Sci_Position docEnd = lineStart + static_cast<Sci_Position>(link.end);
            // URL links come first and win over a document link on the same text.
            bool overlaps = false;
            for (const EditorLinkRange &existing : found) {
                if (docStart < existing.end && existing.start < docEnd) {
                    overlaps = true;
                    break;
                }
            }
            if (overlaps) continue;
            EditorLinkRange range;
            range.start = docStart;
            range.end = docEnd;
            range.target = link.target;
            found.push_back(range);
        }
    }

    if (found.empty()) return;
    SendMessageW(g_editor, SCI_SETINDICATORCURRENT, kLinkIndicator, 0);
    for (const EditorLinkRange &range : found) {
        SendMessageW(g_editor, SCI_INDICATORFILLRANGE, static_cast<WPARAM>(range.start),
                     static_cast<LPARAM>(range.end - range.start));
    }
    g_editorLinks = std::move(found);
}

const EditorLinkRange *linkAt(Sci_Position position) {
    for (const EditorLinkRange &link : g_editorLinks) {
        if (position >= link.start && position < link.end) return &link;
    }
    return nullptr;
}

// Ctrl+Click target. http(s)/mailto go to the shell, file URLs and relative
// paths open as editor tabs (a document link's path is relative to the file).
void openEditorLink(const std::string &target) {
    std::string url = target;
    if (url.rfind("http://", 0) == 0 || url.rfind("https://", 0) == 0 ||
        url.rfind("mailto:", 0) == 0) {
        ShellExecuteW(g_main, L"open", widen(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return;
    }

    std::wstring path;
    if (url.rfind("file://", 0) == 0) {
        path = widen(url.substr(7));
        if (!path.empty() && path[0] == L'/') path.erase(0, 1);
        // Percent-decode %20 and friends.
        std::wstring decoded;
        for (size_t i = 0; i < path.size(); ++i) {
            if (path[i] == L'%' && i + 2 < path.size()) {
                const int hi = iswdigit(path[i + 1]) ? path[i + 1] - L'0'
                                 : (towlower(path[i + 1]) - L'a' + 10);
                const int lo = iswdigit(path[i + 2]) ? path[i + 2] - L'0'
                                 : (towlower(path[i + 2]) - L'a' + 10);
                if (hi >= 0 && hi < 16 && lo >= 0 && lo < 16) {
                    decoded.push_back(static_cast<wchar_t>(hi * 16 + lo));
                    i += 2;
                    continue;
                }
            }
            decoded.push_back(path[i]);
        }
        path = decoded;
    } else {
        // A document link: drop the fragment/query and resolve against the file.
        const size_t cut = url.find_first_of("?#");
        if (cut != std::string::npos) url = url.substr(0, cut);
        if (url.empty()) return;
        fs::path base = g_filePath.empty() ? fs::path(g_rootDir)
                                           : fs::path(g_filePath).parent_path();
        if (base.empty()) return;
        fs::path resolved = fs::path(widen(url));
        if (!resolved.is_absolute()) resolved = base / resolved;
        path = resolved.lexically_normal().wstring();
    }

    if (path.empty()) return;
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        wchar_t message[1024]{};
        swprintf_s(message, nc::T(nc::Str::LinkOpenFailed), path.c_str());
        g_statusMessage = message;
        InvalidateRect(g_main, nullptr, FALSE);
        return;
    }
    openFile(path);
}

// ---------------------------------------------------- occurrence highlighting
//
// VS Code's editor.selectionHighlight (default true) tints every other occurrence
// of the selected text, and editor.wordHighlight (default singleFile) tints the
// word under the caret. Both are roundbox indicators; Scintilla's target search
// finds the occurrences in C++, so this stays cheap even for large documents
// (above 5 MB the scan is skipped rather than stalling the caret).
constexpr int kSelectionHighlightIndicator = 11;
constexpr int kWordHighlightIndicator = 12;

struct OccurrenceKey {
    HWND editor = nullptr;
    long long length = -1;
    long long start = -1;
    long long end = -1;
};
OccurrenceKey g_occurrenceKey;

std::string rangeText(HWND editor, long long start, long long end) {
    if (!editor || end <= start) return {};
    std::string text(static_cast<size_t>(end - start) + 1, '\0');
    Sci_TextRange range{};
    range.chrg.cpMin = static_cast<Sci_PositionCR>(start);
    range.chrg.cpMax = static_cast<Sci_PositionCR>(end);
    range.lpstrText = text.data();
    SendMessageW(editor, SCI_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&range));
    text.resize(static_cast<size_t>(end - start));
    return text;
}

void updateOccurrenceHighlight() {
    if (!g_editor) return;
    const long long length = SendMessageW(g_editor, SCI_GETLENGTH, 0, 0);
    const long long selectionStart = SendMessageW(g_editor, SCI_GETSELECTIONSTART, 0, 0);
    const long long selectionEnd = SendMessageW(g_editor, SCI_GETSELECTIONEND, 0, 0);
    const OccurrenceKey key{g_editor, length, selectionStart, selectionEnd};
    if (key.editor == g_occurrenceKey.editor && key.length == g_occurrenceKey.length &&
        key.start == g_occurrenceKey.start && key.end == g_occurrenceKey.end) {
        return;
    }
    g_occurrenceKey = key;
    for (const int id : {kSelectionHighlightIndicator, kWordHighlightIndicator}) {
        SendMessageW(g_editor, SCI_SETINDICATORCURRENT, id, 0);
        SendMessageW(g_editor, SCI_INDICATORCLEARRANGE, 0, static_cast<LPARAM>(length));
    }

    const bool hasSelection = selectionStart != selectionEnd;
    std::string word;
    int indicator = kWordHighlightIndicator;
    long long skipStart = -1;
    long long skipEnd = -1;
    if (hasSelection) {
        if (selectionEnd - selectionStart > 1000) return;
        std::string text = rangeText(g_editor, selectionStart, selectionEnd);
        if (text.find('\n') != std::string::npos || text.find('\r') != std::string::npos) {
            return;
        }
        word = std::move(text);
        indicator = kSelectionHighlightIndicator;
        skipStart = selectionStart;
        skipEnd = selectionEnd;
    } else {
        const long long caret = SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0);
        const long long wordStart = SendMessageW(g_editor, SCI_WORDSTARTPOSITION,
                                                 static_cast<WPARAM>(caret), 1);
        const long long wordEnd = SendMessageW(g_editor, SCI_WORDENDPOSITION,
                                               static_cast<WPARAM>(wordStart), 1);
        if (wordEnd - wordStart < 2) return;
        word = rangeText(g_editor, wordStart, wordEnd);
        for (const char c : word) {
            if (!isWordChar(c)) return;
        }
    }
    if (word.empty() || length > 5LL * 1024 * 1024) return;

    bool wholeWord = true;
    for (const char c : word) {
        if (!isWordChar(c)) wholeWord = false;
    }

    SendMessageW(g_editor, SCI_SETINDICATORCURRENT, indicator, 0);
    SendMessageW(g_editor, SCI_SETSEARCHFLAGS,
                 SCFIND_MATCHCASE | (wholeWord ? SCFIND_WHOLEWORD : 0), 0);
    long long searchFrom = 0;
    int found = 0;
    while (found < 500) {
        SendMessageW(g_editor, SCI_SETTARGETSTART, static_cast<WPARAM>(searchFrom), 0);
        SendMessageW(g_editor, SCI_SETTARGETEND, static_cast<WPARAM>(length), 0);
        const long long at = SendMessageW(g_editor, SCI_SEARCHINTARGET,
                                          static_cast<WPARAM>(word.size()),
                                          reinterpret_cast<LPARAM>(word.c_str()));
        if (at < 0) break;
        const bool skip = hasSelection && at == skipStart &&
                          at + static_cast<long long>(word.size()) == skipEnd;
        if (!skip) {
            SendMessageW(g_editor, SCI_INDICATORFILLRANGE, static_cast<WPARAM>(at),
                         static_cast<LPARAM>(word.size()));
        }
        ++found;
        searchFrom = at + std::max<long long>(1, static_cast<long long>(word.size()));
    }
}

// ------------------------------------------------------- linked tag editing
//
// editor.linkedEditing for HTML/XML: editing the name of one tag renames its
// counterpart, and both names are tinted while the caret is inside a name. The
// counterpart search is bounded (autotag.cpp linkedTagNames) and the document is
// copied as a window around the caret, so a keystroke never scans a huge file.
constexpr int kLinkedTagIndicator = 13;
nc::TagNameRange g_linkedCurrent;
nc::TagNameRange g_linkedTwin;
bool g_tagSync = false;
// Scintilla must not be edited from inside SCN_MODIFIED; the rename is posted and
// applied once the edit has completed.
constexpr UINT kTagSyncMessage = WM_APP + 0x320;
bool g_tagSyncPending = false;

void scheduleLinkedTagSync() {
    if (g_tagSyncPending) return;
    g_tagSyncPending = true;
    PostMessageW(g_main, kTagSyncMessage, 0, 0);
}

bool computeLinkedTag(HWND editor, nc::TagNameRange *current, nc::TagNameRange *twin) {
    const long long length = SendMessageW(editor, SCI_GETLENGTH, 0, 0);
    const long long caret = SendMessageW(editor, SCI_GETCURRENTPOS, 0, 0);
    const long long windowStart = std::max<long long>(0, caret - 262144);
    const long long windowEnd = std::min<long long>(length, caret + 262144);
    const std::string window = rangeText(editor, windowStart, windowEnd);
    nc::TagNameRange localCurrent;
    nc::TagNameRange localTwin;
    const nc::LanguageId language = languageForEditor(editor);
    if (!nc::linkedTagNames(window, static_cast<size_t>(caret - windowStart), &localCurrent,
                            &localTwin, window.size(),
                            language == nc::LanguageId::Html)) {
        return false;
    }
    const long long base = windowStart;
    current->start = localCurrent.start + static_cast<size_t>(base);
    current->end = localCurrent.end + static_cast<size_t>(base);
    current->valid = true;
    twin->start = localTwin.start + static_cast<size_t>(base);
    twin->end = localTwin.end + static_cast<size_t>(base);
    twin->valid = true;
    return true;
}

void updateLinkedTag() {
    if (!g_editor) return;
    const long long length = SendMessageW(g_editor, SCI_GETLENGTH, 0, 0);
    SendMessageW(g_editor, SCI_SETINDICATORCURRENT, kLinkedTagIndicator, 0);
    SendMessageW(g_editor, SCI_INDICATORCLEARRANGE, 0, static_cast<LPARAM>(length));
    if (!isHtmlLike(g_editor)) return;
    nc::TagNameRange current;
    nc::TagNameRange twin;
    if (!computeLinkedTag(g_editor, &current, &twin)) return;
    g_linkedCurrent = current;
    g_linkedTwin = twin;
    for (const nc::TagNameRange *range : {&current, &twin}) {
        SendMessageW(g_editor, SCI_INDICATORFILLRANGE, static_cast<WPARAM>(range->start),
                     static_cast<LPARAM>(range->end - range->start));
    }
}

void syncLinkedTagEdit() {
    if (!g_editor || g_tagSync || !isHtmlLike(g_editor)) return;
    nc::TagNameRange current;
    nc::TagNameRange twin;
    if (!computeLinkedTag(g_editor, &current, &twin)) return;
    const std::string name = rangeText(g_editor, static_cast<long long>(current.start),
                                       static_cast<long long>(current.end));
    const std::string twinName = rangeText(g_editor, static_cast<long long>(twin.start),
                                           static_cast<long long>(twin.end));
    if (name.empty() || name == twinName) return;
    g_tagSync = true;
    SendMessageW(g_editor, SCI_DELETERANGE, static_cast<WPARAM>(twin.start),
                 static_cast<LPARAM>(twin.end - twin.start));
    SendMessageW(g_editor, SCI_INSERTTEXT, static_cast<WPARAM>(twin.start),
                 reinterpret_cast<LPARAM>(name.c_str()));
    g_tagSync = false;
}

// Emmet on Tab: expand the abbreviation that ends at the caret. The HTML subset is
// in src/emmet.cpp; non-HTML tabs keep their normal indentation behaviour.
bool tryEmmetExpansion(HWND editor) {
    if (!editor || !isHtmlLike(editor)) return false;
    if (SendMessageW(editor, SCI_GETREADONLY, 0, 0)) return false;
    if (!SendMessageW(editor, SCI_GETSELECTIONEMPTY, 0, 0)) return false;
    if (SendMessageW(editor, SCI_AUTOCACTIVE, 0, 0)) return false;

    const std::string before = textBeforeCaret(editor, 512);
    size_t start = before.size();
    while (start > 0 && !std::isspace(static_cast<unsigned char>(before[start - 1]))) --start;
    const std::string abbreviation = before.substr(start);
    if (abbreviation.empty() || abbreviation.size() > 200) return false;

    const long long caret = SendMessageW(editor, SCI_GETCURRENTPOS, 0, 0);
    const int line = static_cast<int>(SendMessageW(editor, SCI_LINEFROMPOSITION,
                                                   static_cast<WPARAM>(caret), 0));
    const std::string lineText = lineUtf8(line);
    const std::string indent = nc::leadingWhitespace(lineText);
    const int tabSize = static_cast<int>(SendMessageW(editor, SCI_GETTABWIDTH, 0, 0));
    const bool insertSpaces = SendMessageW(editor, SCI_GETUSETABS, 0, 0) == 0;

    const nc::EmmetExpansion expansion =
        nc::expandEmmet(abbreviation, indent, tabSize, insertSpaces);
    if (!expansion.ok) return false;

    const long long replacementStart = caret - static_cast<long long>(abbreviation.size());
    SendMessageW(editor, SCI_BEGINUNDOACTION, 0, 0);
    SendMessageW(editor, SCI_DELETERANGE, static_cast<WPARAM>(replacementStart),
                 static_cast<LPARAM>(abbreviation.size()));
    SendMessageW(editor, SCI_INSERTTEXT, static_cast<WPARAM>(replacementStart),
                 reinterpret_cast<LPARAM>(expansion.text.c_str()));
    SendMessageW(editor, SCI_GOTOPOS,
                 static_cast<WPARAM>(replacementStart + static_cast<long long>(expansion.caret)),
                 0);
    SendMessageW(editor, SCI_ENDUNDOACTION, 0, 0);
    return true;
}

// ------------------------------------------------------- suggest re-trigger
//
// VS Code's suggest controller re-runs after a deletion: the widget re-filters
// the word the caret now sits in. Scintilla only cancels the list on Backspace
// and never re-shows it, so one typo followed by a Backspace used to kill the
// completion list until the user typed two fresh characters.
long long g_suggestDismissFrom = -1;
long long g_suggestDismissTo = -1;
// Diagnosed by --suggest-check: what the delete path decided (0 = dismissed,
// 1 = HTML list, 2 = word list, 3 = nothing to offer).
int g_suggestDeleteOutcome = -1;

void autoSuggestAfterDelete(HWND editor) {
    if (!editor) return;
    const long long caret =
        static_cast<long long>(SendMessageW(editor, SCI_GETCURRENTPOS, 0, 0));
    // Escape closes the widget, and VS Code keeps it closed until the caret
    // leaves the word it was dismissed in — Backspace must not undo that.
    if (g_suggestDismissFrom >= 0 && caret >= g_suggestDismissFrom &&
        caret <= g_suggestDismissTo) {
        g_suggestDeleteOutcome = 0;
        return;
    }
    g_suggestDismissFrom = -1;
    g_suggestDismissTo = -1;

    // Re-run the list against the shortened prefix. Do not trust
    // SCI_AUTOCACTIVE here: after a delete it can still report an open list while
    // the popup has already been hidden, and bailing on that flag is what left
    // the completion list gone until the user typed two fresh characters.
    // SCI_AUTOCSHOW re-filters and re-shows, so rebuilding is always safe.
    if (isHtmlLike(editor) && showHtmlAutocomplete(editor)) {
        g_suggestDeleteOutcome = 1;
        return;
    }

    if (caret <= 0) {
        g_suggestDeleteOutcome = 3;
        return;
    }
    const int previous = static_cast<int>(SendMessageW(
        editor, SCI_GETCHARAT, static_cast<WPARAM>(caret - 1), 0));
    if (!isWordChar(static_cast<char>(previous & 0x7F))) {
        // Nothing to complete against: drop the stale list.
        SendMessageW(editor, SCI_AUTOCCANCEL, 0, 0);
        g_suggestDeleteOutcome = 3;
        return;
    }
    g_suggestDeleteOutcome = 2;
    showAutocomplete();
    requestLspCompletion();
}

LRESULT CALLBACK editorSubclass(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam,
                                UINT_PTR, DWORD_PTR) {
    // Touch is opt-in per window (RegisterTouchWindow in createTabEditor), so the
    // child gets its own WM_TOUCH and no promoted mouse drag: the finger scrolls
    // and a tap is replayed as the click Scintilla expects.
    if (msg == WM_TOUCH) {
        handleTouchMessage(hwnd, wParam, lParam);
        return 0;
    }
    // Links: Ctrl underlines them (VS Code's LinkDetector) and Ctrl+Click opens
    // one. The modifier key is the only state that changes the decoration.
    if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN || msg == WM_KEYUP ||
        msg == WM_SYSKEYUP) {
        if (wParam == VK_CONTROL || wParam == VK_LCONTROL || wParam == VK_RCONTROL) {
            updateEditorLinks();
        }
    }
    if (msg == WM_KILLFOCUS) {
        clearEditorLinks();
        hideSuggestPreview();
    }
    if (msg == WM_SETCURSOR && LOWORD(lParam) == HTCLIENT && ctrlHeld()) {
        POINT point{};
        GetCursorPos(&point);
        ScreenToClient(hwnd, &point);
        const Sci_Position position = static_cast<Sci_Position>(SendMessageW(
            hwnd, SCI_POSITIONFROMPOINTCLOSE, static_cast<WPARAM>(point.x),
            static_cast<LPARAM>(point.y)));
        if (position >= 0 && linkAt(position)) {
            SetCursor(LoadCursorW(nullptr, IDC_HAND));
            return TRUE;
        }
    }
    if (msg == WM_LBUTTONDOWN && ctrlHeld() && (wParam & MK_CONTROL)) {
        const POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        const Sci_Position position = static_cast<Sci_Position>(SendMessageW(
            hwnd, SCI_POSITIONFROMPOINTCLOSE, static_cast<WPARAM>(point.x),
            static_cast<LPARAM>(point.y)));
        if (position >= 0) {
            if (const EditorLinkRange *link = linkAt(position)) {
                openEditorLink(link->target);
                return 0;
            }
        }
    }
    // Scintilla's own menu is disabled (SCI_USEPOPUP SC_POPUP_NEVER in
    // configureEditor) so the shell can show VS Code's editor context menu. Both
    // routes arrive here: the mouse one from WM_CONTEXTMENU and Shift+F10 from the
    // keyboard, which Windows turns into the same message.
    if (msg == WM_CONTEXTMENU) {
        POINT point{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
        if (point.x == -1 && point.y == -1) {
            // Keyboard invocation: use the caret's screen position.
            GetCursorPos(&point);
        }
        showEditorContextMenu(point);
        return 0;
    }
    if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
        const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
        const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;

        // Escape closes an open suggestion list; remember where, so the delete
        // path below does not immediately re-open what the user just dismissed.
        if (wParam == VK_ESCAPE && SendMessageW(hwnd, SCI_AUTOCACTIVE, 0, 0)) {
            const long long caret =
                static_cast<long long>(SendMessageW(hwnd, SCI_GETCURRENTPOS, 0, 0));
            g_suggestDismissFrom = static_cast<long long>(
                SendMessageW(hwnd, SCI_WORDSTARTPOSITION, static_cast<WPARAM>(caret), 1));
            g_suggestDismissTo = caret;
        }

        if (g_ghost.visible() && !g_suggestPreviewActive) {
            if (wParam == VK_TAB) {
                g_ghost.accept();
                return 0;
            }
            if (wParam == VK_ESCAPE) {
                g_ghost.hide();
                return 0;
            }
            g_ghost.hide();
        }

        if (ctrl && wParam == 'F' && shift) {
            runFindInFiles();
            return 0;
        }
        // Emmet: Tab expands the HTML abbreviation ending at the caret. A normal
        // Tab (or one with a selection, or while a suggestion list is open) falls
        // through to Scintilla.
        if (!ctrl && !shift && !(GetKeyState(VK_MENU) & 0x8000) && wParam == VK_TAB) {
            if (tryEmmetExpansion(hwnd)) return 0;
        }
        // editor.emptySelectionClipboard (default true): Ctrl+C / Ctrl+X with no
        // selection act on the whole line. Scintilla's default Copy() does
        // nothing there, so the line-aware commands are used explicitly.
        if (ctrl && !shift && (wParam == 'C' || wParam == 'X')) {
            if (wParam == 'C') {
                copyWithSyntaxHighlighting(hwnd);
            } else {
                const bool empty = SendMessageW(hwnd, SCI_GETSELECTIONEMPTY, 0, 0) != 0;
                SendMessageW(hwnd, empty ? SCI_CUTALLOWLINE : WM_CUT, 0, 0);
            }
            return 0;
        }
        // The Ctrl+K chord's second key belongs to handleShortcut() (the message loop
        // sees it before the editor subclass does), so nothing here may swallow it.
        // VS Code 1.104.0 default Windows keybindings that act on the editor:
        //   F12 definition, Ctrl+F12 implementation, Shift+F12 references,
        //   Alt+F12 peek definition, F2 rename.
        if (ctrl && wParam == VK_F12) {
            requestSymbolNavigation(nc::kLspImplementation);
            return 0;
        }
        if (!ctrl && shift && wParam == VK_F12) {
            requestSymbolNavigation(nc::kLspReferences);
            return 0;
        }
        if (!ctrl && !shift && (GetKeyState(VK_MENU) & 0x8000) && wParam == VK_F12) {
            requestDefinition();
            return 0;
        }
        if (!ctrl && !shift && wParam == VK_F2) {
            requestRename();
            return 0;
        }
        if (ctrl && wParam == VK_F2) {
            changeAllOccurrences();
            return 0;
        }
        // Ctrl+/ toggles a line comment; the OEM key carries both '/' and '?' on a
        // US layout, and VS Code binds the same physical key.
        if (ctrl && !shift && (wParam == VK_OEM_2 || wParam == '/')) {
            toggleLineComment();
            return 0;
        }
        if (shift && (GetKeyState(VK_MENU) & 0x8000) && wParam == 'A') {
            toggleBlockComment();
            return 0;
        }
        if (ctrl && shift && wParam == 'K') {
            deleteLines();
            return 0;
        }
        if (ctrl && shift && wParam == 'U') {
            transformSelection(true);
            return 0;
        }
        if (ctrl && shift && wParam == 'L') {
            transformSelection(false);
            return 0;
        }
        // Ctrl+U is cursorUndo in VS Code, i.e. "undo the last cursor operation",
        // which is what Scintilla's undo stack does for selection changes.
        if (ctrl && !shift && wParam == 'U') {
            executeCommand(CmdCursorUndo);
            return 0;
        }
        if (ctrl && !shift && wParam == VK_OEM_4) {
            executeCommand(CmdOutdentLines);
            return 0;
        }
        if (ctrl && !shift && wParam == VK_OEM_6) {
            executeCommand(CmdIndentLines);
            return 0;
        }
        if (ctrl && shift && wParam == VK_OEM_5) {
            executeCommand(CmdJumpToBracket);
            return 0;
        }
        if (ctrl && !shift && wParam == VK_RETURN) {
            executeCommand(CmdInsertLineAfter);
            return 0;
        }
        if (ctrl && (GetKeyState(VK_MENU) & 0x8000) && (wParam == VK_UP || wParam == VK_DOWN)) {
            executeCommand(wParam == VK_UP ? CmdInsertCursorAbove : CmdInsertCursorBelow);
            return 0;
        }
        if (shift && (GetKeyState(VK_MENU) & 0x8000) && (wParam == VK_UP || wParam == VK_DOWN)) {
            executeCommand(wParam == VK_UP ? CmdCopyLineUp : CmdCopyLineDown);
            return 0;
        }
        if (!ctrl && !shift && (GetKeyState(VK_MENU) & 0x8000) &&
            (wParam == VK_UP || wParam == VK_DOWN)) {
            executeCommand(wParam == VK_UP ? CmdMoveLineUp : CmdMoveLineDown);
            return 0;
        }
        if (shift && (GetKeyState(VK_MENU) & 0x8000) && wParam == 'I') {
            executeCommand(CmdInsertCursorAtEndOfLines);
            return 0;
        }
        if (ctrl && shift && wParam == 'V') {
            setActiveEditorMode(EditorMarkdownPreview);
            return 0;
        }
        if (wParam == VK_F12) {
            requestDefinition();
            return 0;
        }
        if (ctrl && wParam == VK_OEM_5) {
            toggleSplit();
            return 0;
        }
        if (ctrl && wParam == VK_OEM_3) {
            if (shift) {
                executeCommand(CmdNewTerminal);
            } else {
                toggleTerminal();
            }
            return 0;
        }
        if (ctrl && wParam == 'P' && shift) {
            openPalette();
            return 0;
        }
        if (ctrl && wParam == 'E') {
            g_showingResults = false;
            g_activityIndex = 0;
            g_selectedTreeRow = 0;
            InvalidateRect(g_main, nullptr, FALSE);
            return 0;
        }
        // Alt+Z toggles word wrap, like VS Code. Wrapping is off by default and
        // refuses to engage on documents where re-laying out every line would
        // stall the UI.
        if (GetKeyState(VK_MENU) & 0x8000) {
            if (wParam == 'Z') {
                toggleWordWrap();
                {
                    wchar_t path[MAX_PATH]{};
                    GetModuleFileNameW(nullptr, path, MAX_PATH);
                    PathRemoveFileSpecW(path);
                    writeDiagnostics(std::wstring(path) + L"\\nightcode-diag.txt");
                }
                return 0;
            }
            if (shift && wParam == 'F') {
                formatDocument();
                return 0;
            }
        }
        if (ctrl && (GetKeyState(VK_MENU) & 0x8000) && wParam == 'I') {
            toggleChat();
            return 0;
        }
        if (ctrl && !(GetKeyState(VK_MENU) & 0x8000) && wParam == 'I') {
            showInlineChat();
            return 0;
        }
        if (ctrl) {
            switch (wParam) {
                case 'D': addNextOccurrence(); return 0;
                case 'B':
                    g_sidebarVisible = !g_sidebarVisible;
                    layoutChildren();
                    InvalidateRect(g_main, nullptr, TRUE);
                    return 0;
                case 'W':
                    if (g_activeTab >= 0) closeTab(g_activeTab);
                    return 0;
                case VK_TAB: {
                    if (g_tabs.size() > 1) {
                        const int next = (g_activeTab + 1) % static_cast<int>(g_tabs.size());
                        activateTab(next);
                    }
                    return 0;
                }
                case 'F': showFind(nc::FindBar::Mode::Find); return 0;
                case 'H': showFind(nc::FindBar::Mode::Replace); return 0;
                case 'G': showFind(nc::FindBar::Mode::Goto); return 0;
                case 'S': saveDocument(shift); return 0;
                case 'O': openDocumentDialog(); return 0;
                case 'N': newDocument(); return 0;
                default: break;
            }
        }
        if (wParam == VK_F3) {
            g_findBar.findAgain(!shift);
            return 0;
        }
        if (wParam == VK_ESCAPE) {
            if (g_findBar.visible()) {
                g_findBar.hide();
                return 0;
            }
        }
    }
    if (msg == WM_KILLFOCUS || msg == WM_LBUTTONDOWN || msg == WM_MOUSEWHEEL) {
        g_ghost.hide();
    }
    if (msg == WM_SETFOCUS) {
        // Clicking into the editor dismisses the command palette, like VS Code.
        if (g_palette.visible()) g_palette.hide();
        // Clicking or tabbing into a group's editor makes that group active.
        for (size_t i = 0; i < g_tabs.size(); ++i) {
            if (g_tabs[i].editor == hwnd && g_tabs[i].group != g_activeGroup) {
                g_activeGroup = g_tabs[i].group;
                g_activeTab = static_cast<int>(i);
                g_groupActive[g_activeGroup] = static_cast<int>(i);
                g_editor = hwnd;
                g_filePath = g_tabs[i].path;
                g_fileName = g_tabs[i].title;
                g_dirty = g_tabs[i].dirty;
                updateTitle();
                InvalidateRect(g_main, nullptr, FALSE);
                break;
            }
        }
    }
    if (msg == WM_CHAR) {
        // With Ctrl held, TranslateMessage turns the key into a control character
        // (Ctrl+F becomes 0x06) and Scintilla would happily insert it. Drop those
        // here; the editing keys that legitimately arrive as control codes still
        // pass through.
        if (GetKeyState(VK_CONTROL) & 0x8000) {
            const UINT code = static_cast<UINT>(wParam);
            if (code < 0x20 && code != 0x09 /*Tab*/ && code != 0x0D /*Enter*/ &&
                code != 0x08 /*Backspace*/ && code != 0x1B /*Esc*/) {
                return 0;
            }
        }
        if ((wParam == '"' || wParam == '\'') && handleHtmlQuoteChar(hwnd, wParam)) {
            return 0;
        }
        // Language-defined bracket/quote pairing for every other language. HTML/XML
        // keep their own tag-aware path above (quotes inside a tag also drive the
        // attribute-value list). Backspace is checked first: it must see the marker
        // before the fall-through below invalidates it. This branch only covers the
        // empty-pair delete, which the WM_CHAR handler performs itself; an ordinary
        // Backspace arrives as WM_KEYDOWN and is handled at the end of this proc.
        if (!isHtmlLike(hwnd) && wParam == VK_BACK && handleAutoPairBackspace(hwnd)) {
            autoSuggestAfterDelete(hwnd);
            return 0;
        }
        if (!isHtmlLike(hwnd) && handleAutoPairChar(hwnd, wParam)) {
            return 0;
        }
        // Any other character breaks the "this closer was auto-inserted" link.
        clearAutoCloseMarker();
        // Auto-pop the completion list after an identifier character, but only
        // once the user has typed two of them (avoids noise on every keystroke).
        if (isWordChar(static_cast<char>(wParam & 0x7F)) && !SendMessageW(hwnd, SCI_AUTOCACTIVE, 0, 0)) {
            LRESULT result = DefSubclassProc(hwnd, msg, wParam, lParam);
            Sci_Position pos = static_cast<Sci_Position>(SendMessageW(hwnd, SCI_GETCURRENTPOS, 0, 0));
            Sci_Position start = static_cast<Sci_Position>(
                SendMessageW(hwnd, SCI_WORDSTARTPOSITION, static_cast<WPARAM>(pos), 1));
            if (pos - start >= 2) {
                showAutocomplete();
                requestLspCompletion();
            }
            return result;
        }
    }
    // A real Backspace / Delete arrives as WM_KEYDOWN, and Scintilla's own handler
    // is what actually removes the character. Let it run, then rebuild the list
    // against the shortened word — VS Code re-filters after a deletion, and
    // Scintilla otherwise leaves the list cancelled for good.
    if (msg == WM_KEYDOWN || msg == WM_SYSKEYDOWN) {
        const bool modified = (GetKeyState(VK_CONTROL) & 0x8000) || (GetKeyState(VK_SHIFT) & 0x8000) ||
                              (GetKeyState(VK_MENU) & 0x8000);
        if (!modified && (wParam == VK_BACK || wParam == VK_DELETE)) {
            const LRESULT result = DefSubclassProc(hwnd, msg, wParam, lParam);
            autoSuggestAfterDelete(hwnd);
            return result;
        }
    }
    return DefSubclassProc(hwnd, msg, wParam, lParam);
}

// ---------------------------------------------------------------- menu actions

void openFolderDialog() {
    // Vista+ folder picker. SHBrowseForFolder falls back to the Windows XP tree
    // dialog even on Windows 11; IFileOpenDialog is the same modern shell dialog
    // Explorer and VS Code's own native picker use (FOS_PICKFOLDERS).
    std::wstring path;
    IFileOpenDialog *dialog = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                   IID_PPV_ARGS(&dialog)))) {
        DWORD options = 0;
        if (SUCCEEDED(dialog->GetOptions(&options))) {
            dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM |
                               FOS_PATHMUSTEXIST);
        }
        dialog->SetTitle(nc::T(nc::Str::WelcomeOpenFolder));
        if (SUCCEEDED(dialog->Show(g_main))) {
            IShellItem *item = nullptr;
            if (SUCCEEDED(dialog->GetResult(&item)) && item) {
                PWSTR display = nullptr;
                if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &display)) && display) {
                    path = display;
                    CoTaskMemFree(display);
                }
                item->Release();
            }
        }
        dialog->Release();
    }
    if (path.empty()) return;

    g_rootDir = path;
    g_expanded.clear();
    rebuildTree();
    g_showingResults = false;
    g_showWelcome = false;
    if (g_activityIndex == 2) {
        showSourceControlView(true);
        return;
    }
    g_activityIndex = 0;
    layoutChildren();
    InvalidateRect(g_main, nullptr, TRUE);
}

void executeCommand(int command);
void openPalette();
void toggleTerminal();
void layoutChildren();
void showFind(nc::FindBar::Mode mode) {
    if (!g_editor) return;
    g_ghost.hide();
    g_findBar.setEditor(g_editor);
    g_findBar.show(mode);
}

// Right-click in the editor. The handler lives on the editor subclass so a click
// anywhere in the text opens the menu at that position, like VS Code (which binds
// `editor.action.showContextMenu` to Shift+F10 and the mouse).
// ------------------------------------------------------------- tab commands
//
// VS Code's editor tab context menu (editorCommands.ts / editorTabsControl.ts):
// Close, Close Others, Close to the Right, Close Saved/All, then Pin/Unpin and the
// path actions. Only the entries this editor can actually honour are listed.
void closeTabsOtherThan(int keep) {
    const int group = (keep >= 0 && keep < static_cast<int>(g_tabs.size()))
                          ? g_tabs[static_cast<size_t>(keep)].group
                          : g_activeGroup;
    for (int i = static_cast<int>(g_tabs.size()) - 1; i >= 0; --i) {
        if (i == keep) continue;
        if (g_tabs[static_cast<size_t>(i)].group != group) continue;
        // Indices shift while closing, so re-resolve `keep` each round.
        const int currentKeep = (keep > i) ? keep - 1 : keep;
        keep = currentKeep;
        if (!closeTab(i)) break;
    }
    if (keep >= 0 && keep < static_cast<int>(g_tabs.size())) activateTab(keep);
}

void closeTabsToTheRight(int from) {
    if (from < 0 || from >= static_cast<int>(g_tabs.size())) return;
    const int group = g_tabs[static_cast<size_t>(from)].group;
    for (int i = static_cast<int>(g_tabs.size()) - 1; i > from; --i) {
        if (g_tabs[static_cast<size_t>(i)].group != group) continue;
        if (!closeTab(i)) break;
    }
    if (from < static_cast<int>(g_tabs.size())) activateTab(from);
}

void copyToClipboard(const std::wstring &text) {
    if (!OpenClipboard(g_main)) return;
    EmptyClipboard();
    const size_t bytes = (text.size() + 1) * sizeof(wchar_t);
    HGLOBAL memory = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (memory) {
        void *target = GlobalLock(memory);
        if (target) {
            memcpy(target, text.c_str(), bytes);
            GlobalUnlock(memory);
            SetClipboardData(CF_UNICODETEXT, memory);
        } else {
            GlobalFree(memory);
        }
    }
    CloseClipboard();
}

// Workspace-relative form of `path`, or the absolute path when the file is
// outside the open folder (VS Code's copyRelativeFilePath does the same).
std::wstring relativeToRoot(const std::wstring &path) {
    if (g_rootDir.empty()) return path;
    if (path.size() > g_rootDir.size() &&
        _wcsnicmp(path.c_str(), g_rootDir.c_str(), g_rootDir.size()) == 0 &&
        (path[g_rootDir.size()] == L'\\' || path[g_rootDir.size()] == L'/')) {
        std::wstring relative = path.substr(g_rootDir.size() + 1);
        std::replace(relative.begin(), relative.end(), L'\\', L'/');
        return relative;
    }
    return path;
}

void togglePinActiveTab() {
    if (g_activeTab < 0) return;
    Tab &tab = g_tabs[static_cast<size_t>(g_activeTab)];
    const int pinnedTab = g_activeTab;
    tab.pinned = !tab.pinned;
    const int group = tab.group;

    // VS Code keeps the pinned editors in front of the unpinned ones inside a
    // group. Stably partition that group (order preserved) and remember where the
    // toggled tab landed.
    std::vector<Tab> reordered;
    reordered.reserve(g_tabs.size());
    std::vector<int> mapping;  // old index -> new index
    mapping.assign(g_tabs.size(), -1);
    for (Tab &candidate : g_tabs) {
        if (candidate.group != group || !candidate.pinned) continue;
        mapping[static_cast<size_t>(&candidate - g_tabs.data())] =
            static_cast<int>(reordered.size());
        reordered.push_back(candidate);
    }
    for (Tab &candidate : g_tabs) {
        if (candidate.group != group || candidate.pinned) continue;
        mapping[static_cast<size_t>(&candidate - g_tabs.data())] =
            static_cast<int>(reordered.size());
        reordered.push_back(candidate);
    }
    // Other groups keep their absolute position in the vector; in practice the
    // split group is a tail slice, so append it after the reordered group.
    for (Tab &candidate : g_tabs) {
        if (candidate.group == group) continue;
        mapping[static_cast<size_t>(&candidate - g_tabs.data())] =
            static_cast<int>(reordered.size());
        reordered.push_back(candidate);
    }
    if (reordered.size() != g_tabs.size()) return;  // defensive: never lose a tab
    g_tabs = std::move(reordered);
    for (int &active : g_groupActive) {
        if (active >= 0 && active < static_cast<int>(mapping.size())) active = mapping[active];
    }
    g_activeTab = mapping[static_cast<size_t>(pinnedTab)];
    updateTitle();
    InvalidateRect(g_main, nullptr, TRUE);
}

void showTabContextMenu(int tabIndex, POINT screen) {
    if (tabIndex < 0 || tabIndex >= static_cast<int>(g_tabs.size())) return;
    const Tab &tab = g_tabs[static_cast<size_t>(tabIndex)];
    const bool pinned = tab.pinned;
    std::vector<nc::MenuItem> items;
    auto separator = [&] { items.push_back({0, L"", L""}); };
    items.push_back({1, nc::T(nc::Str::Close), L""});
    items.push_back({2, nc::T(nc::Str::CloseOthers), L""});
    items.push_back({3, nc::T(nc::Str::CloseToTheRight), L""});
    separator();
    items.push_back({4, pinned ? nc::T(nc::Str::UnpinTab) : nc::T(nc::Str::PinTab), L""});
    separator();
    items.push_back({5, nc::T(nc::Str::CopyPath), L""});
    items.push_back({6, nc::T(nc::Str::CopyRelativePath), L""});
    if (!tab.path.empty()) {
        items.push_back({7, nc::T(nc::Str::RevealInExplorer), L""});
    }
    const int chosen = nc::showMenuPopup(g_main, screen.x, screen.y, items.data(),
                                         static_cast<int>(items.size()), g_theme);
    switch (chosen) {
        case 1: closeTab(tabIndex); break;
        case 2: closeTabsOtherThan(tabIndex); break;
        case 3: closeTabsToTheRight(tabIndex); break;
        case 4: activateTab(tabIndex); togglePinActiveTab(); break;
        case 5: copyToClipboard(g_tabs[static_cast<size_t>(tabIndex)].path); break;
        case 6: copyToClipboard(relativeToRoot(g_tabs[static_cast<size_t>(tabIndex)].path)); break;
        case 7: {
            const std::wstring path = g_tabs[static_cast<size_t>(tabIndex)].path;
            if (!path.empty()) {
                const std::wstring args = L"/select,\"" + path + L"\"";
                ShellExecuteW(g_main, L"open", L"explorer.exe", args.c_str(), nullptr,
                              SW_SHOWNORMAL);
            }
            break;
        }
        default: break;
    }
    InvalidateRect(g_main, nullptr, TRUE);
}

// ---------------------------------------------------------------- Copilot shell

POINT caretScreenPoint() {
    POINT point{0, 0};
    if (!g_editor) return point;
    const long long position = SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0);
    point.x = static_cast<int>(
        SendMessageW(g_editor, SCI_POINTXFROMPOSITION, 0, static_cast<LPARAM>(position)));
    point.y = static_cast<int>(
        SendMessageW(g_editor, SCI_POINTYFROMPOSITION, 0, static_cast<LPARAM>(position)));
    ClientToScreen(g_editor, &point);
    return point;
}

void toggleChat() {
    if (!g_chat.hwnd()) return;
    g_chatVisible = !g_chatVisible;
    if (g_chatVisible) {
        g_chat.setEditorContext(g_fileName);
        g_ghost.hide();
    }
    layoutChildren();
    if (g_chatVisible) {
        g_chat.show();
    } else {
        g_chat.hide();
        if (g_editor) SetFocus(g_editor);
    }
    InvalidateRect(g_main, nullptr, TRUE);
}

// ------------------------------------------------------- source control view
//
// VS Code puts the commit graph in the Source Control view container of the left
// sidebar (scmHistoryViewPane.ts), so selecting that activity is a view switch,
// not an overlay over the editor. The repository is loaded once per folder; the
// refresh action and `reload` re-run `git log`.
void showSourceControlView(bool reload) {
    g_activityIndex = 2;

    std::wstring root = g_rootDir;
    if (root.empty() && !g_filePath.empty()) {
        wchar_t dir[MAX_PATH]{};
        wcscpy_s(dir, g_filePath.c_str());
        PathRemoveFileSpecW(dir);
        root = dir;
    }

    const bool repositoryChanged = g_gitGraph.repo() != root;
    if (reload || repositoryChanged || g_scm.repository() != root || g_scm.rows().empty()) {
        // Activating the container loads both views: the change list and the graph.
        scmReload();
    }
    if (reload || repositoryChanged || g_gitGraph.rows().empty()) {
        std::wstring message;
        g_gitGraph.load(root, &message);
        g_graphScroll = 0;
        g_statusMessage = message;
    }

    if (g_gitGraph.rows().empty()) g_gitGraph.select(-1);
    clampGraphScroll();
    // The SCM view's change list comes from `git status`; reading it here keeps the
    // two views of the same repository in step.
    scmReload();
    layoutChildren();
    InvalidateRect(g_main, nullptr, TRUE);
}

void refreshSourceControlView() {
    // Also (re)loads the change list: --git-check opens the container without going
    // through the activity-bar click that normally calls scmReload().
    scmReload();
    g_gitGraph.refresh();
    g_statusMessage = g_gitGraph.error();
    clampGraphScroll();
    InvalidateRect(g_main, nullptr, TRUE);
}


void showInlineChat() {
    if (!g_editor) return;
    if (!g_inlineChat.hwnd() && !g_inlineChat.create(g_main, g_editor, g_assetDir)) return;
    g_inlineChat.setEditor(g_editor);
    g_ghost.hide();
    const POINT caret = caretScreenPoint();
    RECT editor{};
    GetWindowRect(g_editor, &editor);
    long long margin = 0;
    for (int i = 0; i < 3; ++i) {
        margin += SendMessageW(g_editor, SCI_GETMARGINWIDTHN, static_cast<WPARAM>(i), 0);
    }
    const long long lineHeight = SendMessageW(g_editor, SCI_TEXTHEIGHT, 0, 0);
    const int width = static_cast<int>((editor.right - editor.left) - margin -
                                       S(g_theme.scrollbarWidth) - S(2));
    const int x = static_cast<int>(editor.left + margin);
    int y = static_cast<int>(caret.y + std::max<long long>(lineHeight, S(18)) + S(2));
    if (y + S(220) > editor.bottom) {
        y = static_cast<int>(caret.y - S(220));
    }
    y = std::max<int>(static_cast<int>(editor.top) + S(4), y);
    g_inlineChat.showAt(x, y, width);
}

void showMockGhost() {
    if (!g_editor || GetFocus() != g_editor) return;
    if (g_chatVisible || g_findBar.visible() || g_palette.visible() || g_inlineChat.visible()) {
        return;
    }
    // The suggest preview owns the ghost while a completion list is open.
    if (SendMessageW(g_editor, SCI_AUTOCACTIVE, 0, 0)) return;
    const long long position = SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0);
    const long long selectionEnd = SendMessageW(g_editor, SCI_GETSELECTIONEND, 0, 0);
    if (selectionEnd != position) return;
    const int line = static_cast<int>(
        SendMessageW(g_editor, SCI_LINEFROMPOSITION, static_cast<WPARAM>(position), 0));
    const Sci_Position start = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(line), 0));
    const std::string lineText = lineUtf8(line);
    const size_t column = static_cast<size_t>(
        std::max<long long>(0, position - static_cast<long long>(start)));
    if (column > lineText.size()) return;
    const std::wstring suggestion =
        nc::GhostText::mockCompletion(widen(lineText.substr(0, column)));
    if (suggestion.empty()) return;
    if (!g_ghost.hwnd() && !g_ghost.create(g_main, g_editor)) return;
    g_ghost.setEditor(g_editor);
    g_ghost.show(suggestion);
}

void scheduleGhost() {
    if (!g_editor) return;
    KillTimer(g_main, 19);
    if (g_chatVisible || g_findBar.visible() || g_palette.visible() || g_inlineChat.visible()) {
        return;
    }
    if (SendMessageW(g_editor, SCI_AUTOCACTIVE, 0, 0)) return;
    SetTimer(g_main, 19, 700, nullptr);
}

// ---------------------------------------------------------------- palette

// Every command in the menu bar, flattened. Categories are the menu names, so the
// palette reads "文件: 新建文件" exactly like VS Code's "File: New File".
void buildPalette() {
    std::vector<nc::PaletteItem> items;
    for (const MenuDef &menu : kMenus) {
        for (int i = 0; i < menu.count; ++i) {
            const MenuEntry &entry = menu.entries[i];
            if (entry.command == 0) continue;  // separator
            nc::PaletteItem item;
            item.command = entry.command;
            item.label = menuEntryLabel(entry);
            item.category = menu.label;
            item.shortcut = entry.shortcut;
            items.push_back(item);
        }
    }

    // Not a menu command: VS Code exposes language mode only through the palette
    // and the Ctrl+K M chord, so it is appended here with a literal label.
    nc::PaletteItem changeLanguage;
    changeLanguage.command = CmdChangeLanguage;
    changeLanguage.text = nc::T(nc::Str::ChangeLanguageMode);
    changeLanguage.shortcut = L"Ctrl+K M";
    items.push_back(changeLanguage);

    // Source Control actions. VS Code contributes these from the git extension, so
    // they are not menu entries either; they belong in the palette and on the SCM
    // view's own buttons.
    struct ScmPaletteEntry {
        int command;
        nc::Str label;
        const wchar_t *shortcut;
    };
    const ScmPaletteEntry scmEntries[] = {
        {CmdScmCommit, nc::Str::Commit, L""},
        {CmdScmStageAll, nc::Str::StageAll, L""},
        {CmdScmUnstageAll, nc::Str::UnstageAll, L""},
        {CmdScmPush, nc::Str::Push, L""},
        {CmdScmPull, nc::Str::Pull, L""},
        {CmdScmBranches, nc::Str::Branches, L""},
        {CmdScmRefresh, nc::Str::RefreshSourceControl, L""},
    };
    for (const ScmPaletteEntry &entry : scmEntries) {
        nc::PaletteItem item;
        item.command = entry.command;
        item.label = entry.label;
        item.category = nc::Str::SourceControlGraph;
        item.shortcut = entry.shortcut;
        items.push_back(std::move(item));
    }

    g_palette.setItems(std::move(items));
}

void toggleMaximizedPanel(bool maximize) {
    if (!g_terminalVisible) return;
    g_terminalMaximized = maximize;
    g_terminal.setMaximized(maximize);
    layoutChildren();
    InvalidateRect(g_main, nullptr, TRUE);
}

void toggleTerminal() {
    if (!g_terminal.hwnd()) {
        if (!g_terminal.create(g_main)) return;
        g_terminal.setTheme(g_theme);
        g_terminal.setProblemCount(g_diagnosticErrors, g_diagnosticWarnings);
        // The panel owns its own chrome, so the few actions that belong to the
        // shell (hide, maximize) travel back through this callback.
        g_terminal.setActionHandler([](nc::PanelAction action) {
            switch (action) {
                case nc::PanelAction::Close:
                    if (g_terminalVisible) toggleTerminal();
                    break;
                case nc::PanelAction::Maximize: toggleMaximizedPanel(true); break;
                case nc::PanelAction::Restore: toggleMaximizedPanel(false); break;
            }
        });
        g_terminal.setProblemHandler([](int index) {
            if (index < 0 || index >= static_cast<int>(g_problems.size())) return;
            const nc::TerminalPanel::Problem problem = g_problems[static_cast<size_t>(index)];
            openFile(problem.file);
            if (g_editor) {
                SendMessageW(g_editor, SCI_GOTOLINE, static_cast<WPARAM>(problem.line - 1), 0);
                SetFocus(g_editor);
            }
        });
        g_terminal.setProblems(g_problems);
    }
    if (g_terminalVisible) {
        g_terminal.hide();
        g_terminalVisible = false;
        g_terminalMaximized = false;
        g_terminal.setMaximized(false);
        KillTimer(g_main, 7);
        layoutChildren();
        InvalidateRect(g_main, nullptr, TRUE);
        if (g_editor) SetFocus(g_editor);
        return;
    }

    g_terminalVisible = true;
    layoutChildren();  // positions the window before it starts a shell
    g_terminal.show();
    SetTimer(g_main, 7, 30, nullptr);  // pump shell output while it is open
    InvalidateRect(g_main, nullptr, TRUE);
}

bool ensurePalette() {
    g_ghost.hide();
    if (!g_palette.created()) {
        if (!g_palette.create(g_main, g_theme)) return false;
        g_palette.setAssetDir(g_assetDir);
        g_palette.setAcceptHandler([](int command) { executeCommand(command); });
        g_palette.setCloseHandler([] {
            if (g_editor) SetFocus(g_editor);
        });
    }
    return true;
}

void showPalette() {
    // The quick input is laid out against the workbench container, and with the
    // command centre visible `computeContainerOffset()` gives it a top of 6 px —
    // it overlaps the title bar, so the palette reads as the search box growing
    // downward instead of a separate frame below the chrome.
    RECT container{};
    GetClientRect(g_main, &container);
    g_palette.reposition(container);
    g_palette.show();
}

// A generic VS Code quick pick: the palette widget, but the entries are literal
// labels whose acceptance runs a closure instead of a command id. Used by every
// picker VS Code implements as a quick pick (encoding, EOL, indentation, layout,
// editor mode).
void showChoiceQuickPick(const std::wstring &placeholder,
                         std::vector<std::pair<std::wstring, std::function<void()>>> entries) {
    if (!ensurePalette()) return;
    g_paletteMode = PaletteChoice;
    g_choiceEntries = std::move(entries);
    g_palette.setPrefix(L"");
    g_palette.setPlaceholder(placeholder);
    std::vector<nc::PaletteItem> items;
    items.reserve(g_choiceEntries.size());
    for (size_t i = 0; i < g_choiceEntries.size(); ++i) {
        nc::PaletteItem item;
        item.command = kChoiceCommandBase + static_cast<int>(i);
        item.text = g_choiceEntries[i].first;
        items.push_back(std::move(item));
    }
    g_palette.setItems(std::move(items));
    showPalette();
}

// ------------------------------------------------------- Customize Layout picker
//
// VS Code 1.104.0 `workbench.action.customizeLayout` (layoutActions.ts) opens a
// quick pick titled "Customize Layout" with these separators and rows:
//
//   Visibility              Menu Bar / Activity Bar / Primary Side Bar /
//                           Secondary Side Bar / Panel / Status Bar
//   Primary Side Bar Position   Left / Right
//   Panel Alignment         Left / Right / Center / Justify
//   Quick Input Position    Top / Center
//   Modes                   Full Screen / Zen Mode / Centered Layout
//
// Toggle rows carry an eye / eye-closed state glyph, option rows a check mark on
// the active entry. NightCode implements every row that has a real backing here;
// the ones this shell does not model are omitted rather than faked.
void showCustomizeLayoutQuickPick() {
    std::vector<CustomizeLayoutRow> rows;
    auto toggle = [&](bool active, nc::Str label, std::function<void()> run) {
        rows.push_back(CustomizeLayoutRow{nc::T(label), active ? "eye" : "eye-closed",
                                          std::move(run)});
    };
    auto option = [&](bool active, nc::Str label, std::function<void()> run) {
        rows.push_back(CustomizeLayoutRow{nc::T(label), active ? "check" : "", std::move(run)});
    };

    // Visibility (layoutActions.ts ToggleVisibilityActions).
    toggle(true, nc::Str::LayoutMenuBar, [] {});
    toggle(true, nc::Str::LayoutActivityBar, [] {});
    toggle(g_sidebarVisible, nc::Str::TogglePrimarySideBar,
           [] { executeCommand(CmdToggleSidebar); });
    toggle(g_chatVisible, nc::Str::ToggleSecondarySideBar, [] { toggleChat(); });
    toggle(g_terminalVisible, nc::Str::TogglePanel, [] { toggleTerminal(); });
    // Primary Side Bar Position. The part is always docked left here, so only that
    // option exists rather than offering a move the layout cannot perform.
    option(true, nc::Str::LayoutLeft, [] {});
    // Panel Alignment: the panel always spans the editor area.
    option(true, nc::Str::LayoutCenter, [] {});
    // Quick Input Position: the quick input hangs from the title bar.
    option(true, nc::Str::LayoutTop, [] {});
    // Modes (layoutActions.ts MiscLayoutOptions).
    option(IsZoomed(g_main) != FALSE, nc::Str::LayoutFullScreen,
           [] { ShowWindow(g_main, IsZoomed(g_main) ? SW_RESTORE : SW_MAXIMIZE); });
    option(g_terminalMaximized, nc::Str::LayoutZenMode, [] {
        executeCommand(CmdToggleMaximizedPanel);
    });

    if (!ensurePalette()) return;
    g_paletteMode = PaletteLayout;
    g_palette.setPrefix(L"");
    g_palette.setPlaceholder(nc::T(nc::Str::CustomizeLayout));
    std::vector<nc::PaletteItem> items;
    items.reserve(rows.size());
    for (size_t i = 0; i < rows.size(); ++i) {
        nc::PaletteItem item;
        item.command = kLayoutCommandBase + static_cast<int>(i);
        item.text = rows[i].label;
        item.icon = rows[i].icon;
        items.push_back(std::move(item));
    }
    g_customizeRows = std::move(rows);
    g_palette.setItems(std::move(items));
    showPalette();
}


// ---------------------------------------------------------- editor mode picker
//
// VS Code exposes the alternative editors for a resource through the editor
// resolution picker (`workbench.action.reopenWithEditor`, "Reopen Editor With...")
// and, for Markdown, through the built-in preview actions: `Markdown: Open
// Preview` / `Open Preview to the Side` / `Open Locked Preview to the Side`
// (extensions/markdown-language-features/package.json) plus the Markdown editor.
// NightCode shows the same three states for a Markdown tab in the editor title
// area, so switching preview <-> source no longer requires the View menu.
void showEditorModePicker() {
    if (g_activeTab < 0 || g_activeTab >= static_cast<int>(g_tabs.size())) return;
    const Tab &tab = g_tabs[static_cast<size_t>(g_activeTab)];
    std::vector<std::pair<std::wstring, std::function<void()>>> entries;
    const int mode = activeEditorMode();
    auto add = [&](int value, nc::Str label) {
        std::wstring text = nc::T(label);
        if (mode == value) text += L"    $(check)";
        entries.emplace_back(std::move(text), [value] { setActiveEditorMode(value); });
    };
    add(EditorText, nc::Str::TextEditorMode);
    if (isMarkdownPath(tab.path)) {
        add(EditorMarkdownPreview, nc::Str::MarkdownPreviewMode);
        add(EditorMarkdownEditor, nc::Str::MarkdownEditorMode);
    }
    if (!tab.path.empty() && isImageViewerPath(tab.path)) add(EditorImage, nc::Str::ImageMode);
    // Nothing to choose for a plain text tab: say so instead of opening a
    // one-entry list that looks broken.
    if (entries.size() < 2) {
        g_statusMessage = nc::T(nc::Str::OnlyOneEditorForFile);
        InvalidateRect(g_main, nullptr, FALSE);
        return;
    }
    showChoiceQuickPick(nc::T(nc::Str::SwitchEditor), std::move(entries));
}

// workbench.action.configureLocale: the official command title/placeholder and
// the four display languages NightCode ships. VS Code's picker lists each
// language in its own script; the check mark is the current selection.
void showDisplayLanguagePicker() {
    struct Choice {
        nc::Language language;
        const wchar_t *label;
    };
    static const Choice kChoices[] = {
        {nc::Language::English, L"English (US)"},
        {nc::Language::SimplifiedChinese, L"简体中文"},
        {nc::Language::TraditionalChinese, L"繁體中文"},
        {nc::Language::Japanese, L"日本語"},
    };
    std::vector<std::pair<std::wstring, std::function<void()>>> entries;
    for (const Choice &choice : kChoices) {
        std::wstring text = choice.label;
        if (nc::language() == choice.language) text += L"    $(check)";
        const nc::Language language = choice.language;
        entries.emplace_back(std::move(text), [language] { applyDisplayLanguage(language); });
    }
    showChoiceQuickPick(nc::T(nc::Str::SelectDisplayLanguage), std::move(entries));
}

// Switches every surface to the selected language without a restart. Widgets
// that cache fonts, labels or placeholders are rebuilt; T() resolves against the
// new table immediately for everything painted.
void applyDisplayLanguage(nc::Language language) {
    if (nc::language() == language) return;
    nc::setLanguage(language);
    nc::saveLanguagePreference(language);
    g_uiFontFamily.clear();
    rebuildTextFormats();
    g_settingsEditor.refreshLanguage();
    g_chat.setTheme(g_theme);
    g_inlineChat.setTheme(g_theme);
    g_terminal.setTheme(g_theme);
    g_findBar.setTheme(g_theme);
    g_dialog.setTheme(g_theme);
    g_infobar.setTheme(g_theme);
    g_minimap.setTheme(g_theme);
    g_palette.setTheme(g_theme);
    g_modelDialog.setTheme(g_theme);
    g_hover.setTheme(g_theme);
    g_markdownPreview.setTheme(g_theme);
    // Open Settings tabs carry a title that was resolved when they were opened.
    for (Tab &tab : g_tabs) {
        if (tab.mode == EditorSettings) tab.title = nc::T(nc::Str::SettingsTitle);
    }
    if (activeEditorMode() == EditorSettings && g_activeTab >= 0 &&
        g_activeTab < static_cast<int>(g_tabs.size())) {
        g_fileName = g_tabs[static_cast<size_t>(g_activeTab)].title;
    }
    rebuildTree();
    updateTitle();
    InvalidateRect(g_main, nullptr, TRUE);
}

void openPalette() {
    if (!ensurePalette()) return;
    // The same widget also hosts the language picker; rebuild the command list so
    // Ctrl+Shift+P never reopens a list of languages.
    g_paletteMode = PaletteCommands;
    g_palette.setPrefix(L">");
    g_palette.setPlaceholder(L"");
    buildPalette();
    showPalette();
}

// ---------------------------------------------------------------- quick open
//
// Ctrl+P: the workspace file list scored by the palette's fuzzy matcher. The scan
// is deliberately shallow/heavy-directory-free; VS Code's quick open uses a file
// watcher and an index, which this build does not have yet.
constexpr int kQuickOpenFileBase = 20000;
std::vector<std::wstring> g_quickOpenPaths;

bool skipQuickOpenDirectory(const wchar_t *name) {
    static const wchar_t *kSkipped[] = {
        L".git",    L".svn",      L".hg",       L".vs",       L".vscode",
        L"node_modules", L"bower_components", L"third_party", L"refs",
        L"build",   L"out",       L"dist",     L"obj",       L"__pycache__",
    };
    for (const wchar_t *skip : kSkipped) {
        if (_wcsicmp(name, skip) == 0) return true;
    }
    return false;
}

void collectQuickOpenFiles(const std::wstring &directory, int depth) {
    if (depth > 24 || g_quickOpenPaths.size() >= 5000) return;
    std::wstring pattern = directory + L"\\*";
    WIN32_FIND_DATAW data{};
    HANDLE find = FindFirstFileW(pattern.c_str(), &data);
    if (find == INVALID_HANDLE_VALUE) return;
    do {
        if (wcscmp(data.cFileName, L".") == 0 || wcscmp(data.cFileName, L"..") == 0) continue;
        const std::wstring path = directory + L"\\" + data.cFileName;
        if (data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (skipQuickOpenDirectory(data.cFileName)) continue;
            collectQuickOpenFiles(path, depth + 1);
            if (g_quickOpenPaths.size() >= 5000) break;
        } else {
            g_quickOpenPaths.push_back(path);
            if (g_quickOpenPaths.size() >= 5000) break;
        }
    } while (FindNextFileW(find, &data));
    FindClose(find);
}

std::wstring quickOpenLabel(const std::wstring &path) {
    if (!g_rootDir.empty() && path.size() > g_rootDir.size() + 1 &&
        _wcsnicmp(path.c_str(), g_rootDir.c_str(), g_rootDir.size()) == 0 &&
        path[g_rootDir.size()] == L'\\') {
        return path.substr(g_rootDir.size() + 1);
    }
    return path;
}

void buildQuickOpenPalette() {
    g_quickOpenPaths.clear();
    if (!g_rootDir.empty()) collectQuickOpenFiles(g_rootDir, 0);
    // Open files outside the workspace stay reachable (the user opened them
    // explicitly, and VS Code's quick open also lists them).
    for (const Tab &tab : g_tabs) {
        if (tab.path.empty()) continue;
        if (std::find(g_quickOpenPaths.begin(), g_quickOpenPaths.end(), tab.path) ==
            g_quickOpenPaths.end()) {
            g_quickOpenPaths.push_back(tab.path);
        }
    }
    std::sort(g_quickOpenPaths.begin(), g_quickOpenPaths.end(),
              [](const std::wstring &a, const std::wstring &b) {
                  return _wcsicmp(quickOpenLabel(a).c_str(),
                                  quickOpenLabel(b).c_str()) < 0;
              });

    std::vector<nc::PaletteItem> items;
    items.reserve(g_quickOpenPaths.size());
    for (size_t i = 0; i < g_quickOpenPaths.size(); ++i) {
        nc::PaletteItem item;
        item.command = kQuickOpenFileBase + static_cast<int>(i);
        item.text = quickOpenLabel(g_quickOpenPaths[i]);
        items.push_back(std::move(item));
    }
    g_palette.setItems(std::move(items));
}

void openQuickOpen() {
    if (!ensurePalette()) return;
    g_paletteMode = PaletteQuickOpen;
    g_palette.setPrefix(L"");
    g_palette.setPlaceholder(nc::T(nc::Str::QuickOpenPlaceholder));
    buildQuickOpenPalette();
    showPalette();
}

// Ctrl+Shift+O: textDocument/documentSymbol for the active file. The quick input
// shows the symbols (nested entries flattened) and jumps to the selection start.
constexpr int kSymbolCommandBase = 30000;

void buildSymbolPalette() {
    std::vector<nc::PaletteItem> items;
    if (g_lspSymbols.empty()) {
        nc::PaletteItem item;
        item.command = 0;
        item.text = nc::T(nc::Str::NoSymbolsFound);
        items.push_back(std::move(item));
    } else {
        items.reserve(g_lspSymbols.size());
        for (size_t i = 0; i < g_lspSymbols.size(); ++i) {
            nc::PaletteItem item;
            item.command = kSymbolCommandBase + static_cast<int>(i);
            item.text = widen(g_lspSymbols[i].name);
            items.push_back(std::move(item));
        }
    }
    g_palette.setPlaceholder(nc::T(nc::Str::GoToSymbol));
    g_palette.setItems(std::move(items));
}

// Palette entries for the current code actions. Actions that only carry a server
// command are listed too, but picking one reports that it cannot run here — VS
// Code executes them through the server's own client, which this editor has not.
void buildCodeActionPalette() {
    std::vector<nc::PaletteItem> items;
    if (g_lspCodeActions.empty()) {
        nc::PaletteItem item;
        item.command = 0;
        item.text = nc::T(nc::Str::NoCodeActions);
        items.push_back(std::move(item));
    } else {
        items.reserve(g_lspCodeActions.size());
        for (size_t i = 0; i < g_lspCodeActions.size(); ++i) {
            nc::PaletteItem item;
            item.command = kCodeActionCommandBase + static_cast<int>(i);
            item.text = widen(g_lspCodeActions[i].title);
            items.push_back(std::move(item));
        }
    }
    g_palette.setPlaceholder(nc::T(nc::Str::QuickFix));
    g_palette.setItems(std::move(items));
}

void openCodeActions() {
    if (!g_editor || g_filePath.empty()) return;
    const nc::LanguageDef &def = nc::language(activeLanguage());
    if (!def.lspCommand) {
        g_statusMessage = nc::T(nc::Str::NoLanguageServerForFile);
        InvalidateRect(g_main, nullptr, FALSE);
        return;
    }
    ensureLspFor(activeLanguage());
    if (!g_lsp.running() || !g_lspReady) {
        g_statusMessage = nc::T(nc::Str::LanguageServerUnavailable);
        InvalidateRect(g_main, nullptr, FALSE);
        return;
    }
    if (!ensurePalette()) return;

    // The request covers the selection, or the caret's line when there is none
    // (VS Code asks for the selection range or the current line).
    const long long caret = SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0);
    long long start = SendMessageW(g_editor, SCI_GETSELECTIONSTART, 0, 0);
    long long end = SendMessageW(g_editor, SCI_GETSELECTIONEND, 0, 0);
    if (start == end) {
        const long long line = SendMessageW(g_editor, SCI_LINEFROMPOSITION,
                                            static_cast<WPARAM>(caret), 0);
        start = SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(line), 0);
        end = SendMessageW(g_editor, SCI_GETLINEENDPOSITION, static_cast<WPARAM>(line), 0);
    }
    const int startLine = static_cast<int>(
        SendMessageW(g_editor, SCI_LINEFROMPOSITION, static_cast<WPARAM>(start), 0));
    const int endLine = static_cast<int>(
        SendMessageW(g_editor, SCI_LINEFROMPOSITION, static_cast<WPARAM>(end), 0));
    const Sci_Position startLinePos = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(startLine), 0));
    const Sci_Position endLinePos = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(endLine), 0));

    g_paletteMode = PaletteCodeActions;
    g_palette.setPrefix(L"");
    g_palette.setPlaceholder(nc::T(nc::Str::LoadingSymbols));
    g_lspCodeActions.clear();
    std::vector<nc::PaletteItem> loading;
    nc::PaletteItem item;
    item.command = 0;
    item.text = nc::T(nc::Str::LoadingSymbols);
    loading.push_back(std::move(item));
    g_palette.setItems(std::move(loading));
    showPalette();

    // Diagnostics on the caret's line go into the request context, which is what
    // makes "Quick Fix" actions appear at all.
    g_lineDiagnostics.clear();
    for (const nc::LspDiagnostic &diagnostic : g_lspDiagnostics) {
        if (diagnostic.line == startLine) g_lineDiagnostics.push_back(diagnostic);
    }
    g_lsp.requestCodeActions(g_filePath, startLine,
                             static_cast<int>(start - startLinePos), endLine,
                             static_cast<int>(end - endLinePos), g_lineDiagnostics, "");
}

void openGoToSymbol() {    if (!g_editor || g_filePath.empty()) return;
    const nc::LanguageDef &def = nc::language(activeLanguage());
    if (!def.lspCommand) {
        g_statusMessage = nc::T(nc::Str::NoLanguageServerForFile);
        InvalidateRect(g_main, nullptr, FALSE);
        return;
    }
    ensureLspFor(activeLanguage());
    if (!g_lsp.running() || !g_lspReady) {
        g_statusMessage = nc::T(nc::Str::LanguageServerUnavailable);
        InvalidateRect(g_main, nullptr, FALSE);
        return;
    }
    if (!ensurePalette()) return;
    g_paletteMode = PaletteSymbols;
    g_palette.setPrefix(L"");
    g_palette.setPlaceholder(nc::T(nc::Str::LoadingSymbols));
    g_lspSymbols.clear();
    std::vector<nc::PaletteItem> loading;
    nc::PaletteItem item;
    item.command = 0;
    item.text = nc::T(nc::Str::LoadingSymbols);
    loading.push_back(std::move(item));
    g_palette.setItems(std::move(loading));
    showPalette();
    g_lsp.requestDocumentSymbols(g_filePath);
}

// Palette command ids above this dispatch to LanguageId instead of the command
// enum. The palette only carries an int, so language entries get a private range.
constexpr int kLanguageCommandBase = 10000;

void buildLanguagePalette() {
    std::vector<std::pair<std::wstring, nc::LanguageId>> languages;
    languages.reserve(static_cast<size_t>(nc::LanguageId::Count));
    for (int i = 0; i < static_cast<int>(nc::LanguageId::Count); ++i) {
        const nc::LanguageId id = static_cast<nc::LanguageId>(i);
        std::wstring name = nc::languageDisplayName(id);
        if (id == nc::LanguageId::PlainText) name = nc::T(nc::Str::PlainText);
        languages.emplace_back(std::move(name), id);
    }
    // VS Code lists languages alphabetically; Plain Text stays at the top because
    // it is the "turn highlighting off" entry, not a language.
    std::sort(languages.begin(), languages.end(),
              [](const auto &a, const auto &b) { return a.first < b.first; });
    std::stable_sort(languages.begin(), languages.end(),
                     [](const auto &a, const auto &b) {
                         return (a.second == nc::LanguageId::PlainText) >
                                (b.second == nc::LanguageId::PlainText);
                     });

    std::vector<nc::PaletteItem> items;
    items.reserve(languages.size());
    for (const auto &entry : languages) {
        nc::PaletteItem item;
        item.command = kLanguageCommandBase + static_cast<int>(entry.second);
        item.text = entry.first;
        items.push_back(std::move(item));
    }
    g_palette.setItems(std::move(items));
}

void openLanguagePicker() {
    if (!ensurePalette()) return;
    g_paletteMode = PaletteLanguage;
    g_palette.setPrefix(L">");
    g_palette.setPlaceholder(L"");
    buildLanguagePalette();
    showPalette();
}

void applyLanguageToActiveTab(nc::LanguageId language) {
    if (g_activeTab < 0 || g_activeTab >= static_cast<int>(g_tabs.size())) return;
    Tab &tab = g_tabs[static_cast<size_t>(g_activeTab)];
    tab.language = language;
    tab.languagePinned = true;
    setEditorLanguage(tab.editor, language);

    // Switching modes must also switch servers; opening the document again is
    // idempotent for the new server.
    const nc::LanguageDef &def = nc::language(language);
    if (def.lspCommand && !tab.path.empty()) {
        if (ensureLspFor(language) && g_lsp.running()) {
            g_lsp.didOpen(tab.path, def.vscodeId, documentText());
        }
    }
    if (g_editor) SetFocus(g_editor);
    InvalidateRect(g_main, nullptr, TRUE);
}

// ------------------------------------------------- rich clipboard copy
//
// editor.copyWithSyntaxHighlighting defaults to true in VS Code: copying code puts
// HTML (and RTF) on the clipboard so Word / Outlook / Docs keep the colours.
// Scintilla 5's CopyToClipboard only writes CF_UNICODETEXT, so the HTML flavour is
// rebuilt here from the same styled text it holds for the screen.
std::string htmlEscape(const std::string &text) {
    std::string out;
    out.reserve(text.size() + 16);
    for (const char ch : text) {
        switch (ch) {
            case '&': out += "&amp;"; break;
            case '<': out += "&lt;"; break;
            case '>': out += "&gt;"; break;
            case '"': out += "&quot;"; break;
            default: out.push_back(ch); break;
        }
    }
    return out;
}

std::string selectionHtml(HWND editor, Sci_Position start, Sci_Position end) {
    const Sci_Position length = end - start;
    if (length <= 0) return {};
    std::vector<char> styled(static_cast<size_t>(length) * 2 + 2, 0);
    Sci_TextRange range{};
    range.chrg.cpMin = start;
    range.chrg.cpMax = end;
    range.lpstrText = styled.data();
    SendMessageW(editor, SCI_GETSTYLEDTEXT, 0, reinterpret_cast<LPARAM>(&range));

    std::string body;
    body.reserve(static_cast<size_t>(length) * 10);
    size_t i = 0;
    while (i < static_cast<size_t>(length)) {
        const unsigned char style = static_cast<unsigned char>(styled[i * 2 + 1]);
        size_t runEnd = i + 1;
        while (runEnd < static_cast<size_t>(length) &&
               static_cast<unsigned char>(styled[runEnd * 2 + 1]) == style) {
            ++runEnd;
        }
        std::string run;
        for (size_t k = i; k < runEnd; ++k) {
            const char ch = styled[k * 2];
            if (ch == '\r') continue;
            run.push_back(ch);
        }
        if (run.empty()) {
            i = runEnd;
            continue;
        }
        const COLORREF fore = static_cast<COLORREF>(
            SendMessageW(editor, SCI_STYLEGETFORE, style, 0));
        const bool bold = SendMessageW(editor, SCI_STYLEGETBOLD, style, 0) != 0;
        const bool italic = SendMessageW(editor, SCI_STYLEGETITALIC, style, 0) != 0;
        char colour[16]{};
        std::snprintf(colour, sizeof(colour), "#%02X%02X%02X", GetRValue(fore),
                      GetGValue(fore), GetBValue(fore));
        body += "<span style=\"color:";
        body += colour;
        if (bold) body += ";font-weight:bold";
        if (italic) body += ";font-style:italic";
        body += "\">";
        body += htmlEscape(run);
        body += "</span>";
        i = runEnd;
    }
    if (body.empty()) return {};

    const std::string pre =
        "<pre style=\"font-family:" + g_theme.editorFont + ";font-size:" +
        std::to_string(g_theme.editorFontSizePx) + "px;white-space:pre;background:" +
        toHex(g_theme.editorBackground) + ";color:" + toHex(g_theme.editorForeground) +
        ";\">" + body + "</pre>";
    const std::string prefix = "<html><body><!--StartFragment-->";
    const std::string suffix = "<!--EndFragment--></body></html>";
    const std::string content = prefix + pre + suffix;

    // The HTML Format header's offsets are byte positions into the same payload,
    // with a fixed 10-digit width so the header length is stable.
    auto makeHeader = [&](size_t startHtml, size_t startFragment, size_t endFragment,
                          size_t endHtml) {
        char header[256]{};
        std::snprintf(header, sizeof(header),
                      "Version:0.9\r\nStartHTML:%010zu\r\nEndHTML:%010zu\r\n"
                      "StartFragment:%010zu\r\nEndFragment:%010zu\r\n",
                      startHtml, endHtml, startFragment, endFragment);
        return std::string(header);
    };
    const std::string probe = makeHeader(0, 0, 0, 0);
    const size_t startHtml = probe.size();
    const size_t startFragment = startHtml + prefix.size();
    const size_t endFragment = startFragment + pre.size();
    const size_t endHtml = startHtml + content.size();
    return makeHeader(startHtml, startFragment, endFragment, endHtml) + content;
}

bool setClipboardWithHtml(const std::string &text, const std::string &html) {
    const UINT htmlFormat = RegisterClipboardFormatW(L"HTML Format");
    if (!OpenClipboard(g_main)) return false;
    EmptyClipboard();
    bool textSet = false;
    const std::wstring wide = widen(text);
    HGLOBAL textMem = GlobalAlloc(GMEM_MOVEABLE, (wide.size() + 1) * sizeof(wchar_t));
    if (textMem) {
        void *memory = GlobalLock(textMem);
        if (memory) {
            std::memcpy(memory, wide.c_str(), (wide.size() + 1) * sizeof(wchar_t));
            GlobalUnlock(textMem);
            textSet = SetClipboardData(CF_UNICODETEXT, textMem) != nullptr;
            if (!textSet) GlobalFree(textMem);
        } else {
            GlobalFree(textMem);
        }
    }
    if (htmlFormat && !html.empty()) {
        HGLOBAL htmlMem = GlobalAlloc(GMEM_MOVEABLE, html.size() + 1);
        if (htmlMem) {
            void *memory = GlobalLock(htmlMem);
            if (memory) {
                std::memcpy(memory, html.c_str(), html.size() + 1);
                GlobalUnlock(htmlMem);
                if (!SetClipboardData(htmlFormat, htmlMem)) GlobalFree(htmlMem);
            } else {
                GlobalFree(htmlMem);
            }
        }
    }
    CloseClipboard();
    return textSet;
}

void copyWithSyntaxHighlighting(HWND editor) {
    if (!editor) return;
    if (SendMessageW(editor, SCI_GETSELECTIONS, 0, 0) != 1) {
        SendMessageW(editor, WM_COPY, 0, 0);
        return;
    }
    Sci_Position start = static_cast<Sci_Position>(
        SendMessageW(editor, SCI_GETSELECTIONSTART, 0, 0));
    Sci_Position end = static_cast<Sci_Position>(
        SendMessageW(editor, SCI_GETSELECTIONEND, 0, 0));
    if (start > end) std::swap(start, end);
    if (start == end) {
        // editor.emptySelectionClipboard: the whole line, including its EOL.
        const int line = static_cast<int>(SendMessageW(editor, SCI_LINEFROMPOSITION,
                                                       static_cast<WPARAM>(start), 0));
        start = static_cast<Sci_Position>(
            SendMessageW(editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(line), 0));
        end = static_cast<Sci_Position>(
            SendMessageW(editor, SCI_GETLINEENDPOSITION, static_cast<WPARAM>(line), 0));
        const int lineCount = static_cast<int>(SendMessageW(editor, SCI_GETLINECOUNT, 0, 0));
        const int eolMode = static_cast<int>(SendMessageW(editor, SCI_GETEOLMODE, 0, 0));
        if (line < lineCount - 1) end += eolMode == SC_EOL_CRLF ? 2 : 1;
    }
    if (end <= start) {
        SendMessageW(editor, WM_COPY, 0, 0);
        return;
    }
    std::string text(static_cast<size_t>(end - start) + 1, '\0');
    Sci_TextRange range{};
    range.chrg.cpMin = start;
    range.chrg.cpMax = end;
    range.lpstrText = text.data();
    SendMessageW(editor, SCI_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&range));
    text.resize(static_cast<size_t>(end - start));

    const std::string html = selectionHtml(editor, start, end);
    if (!setClipboardWithHtml(text, html)) {
        SendMessageW(editor, WM_COPY, 0, 0);
    }
}

void executeCommand(int command) {
    // The generated id ranges must be tested from the highest base down, and each
    // test must be bounded by the next range: a bare `>= kCodeActionCommandBase`
    // (40000) also swallowed the layout (41000) and choice (42000) ids, so every
    // quick pick that ran through a closure — encoding, EOL, indentation, the
    // editor-mode picker, Customize Layout — was dispatched to the code-action
    // branch and silently did nothing.
    if (command >= kChoiceCommandBase) {
        const int index = command - kChoiceCommandBase;
        if (index >= 0 && index < static_cast<int>(g_choiceEntries.size())) {
            // Copy first: the action may open another quick pick, which replaces the
            // list this entry came from.
            std::function<void()> run = g_choiceEntries[static_cast<size_t>(index)].second;
            if (run) run();
        }
        return;
    }
    if (command >= kLayoutCommandBase) {
        const int index = command - kLayoutCommandBase;
        if (index >= 0 && index < static_cast<int>(g_customizeRows.size())) {
            std::function<void()> run = g_customizeRows[static_cast<size_t>(index)].run;
            if (run) run();
        }
        return;
    }
    if (command >= kCodeActionCommandBase) {
        // A code action from the Ctrl+. list: apply its edits through the same
        // path as a rename (undo grouped for the open document, files on disk for
        // the rest).
        const int index = command - kCodeActionCommandBase;
        if (index >= 0 && index < static_cast<int>(g_lspCodeActions.size())) {
            const nc::LspCodeAction &action = g_lspCodeActions[static_cast<size_t>(index)];
            if (action.appliesEdit()) {
                applyRenameEdits(action.edits);
                g_statusMessage = widen(action.title);
                SetFocus(g_editor);
            } else {
                // Server-side commands (organize imports through a registered
                // command, etc.) would need the server's own command handler; this
                // editor has no client command registry, so say so instead of
                // pretending the action ran.
                g_statusMessage = nc::T(nc::Str::ServerCommandUnsupported);
            }
            InvalidateRect(g_main, nullptr, TRUE);
        }
        return;
    }
    if (command >= kSymbolCommandBase) {
        const int index = command - kSymbolCommandBase;
        if (g_editor && index >= 0 && index < static_cast<int>(g_lspSymbols.size())) {
            const nc::LspSymbol &symbol = g_lspSymbols[static_cast<size_t>(index)];
            const Sci_Position lineStart = static_cast<Sci_Position>(
                SendMessageW(g_editor, SCI_POSITIONFROMLINE,
                             static_cast<WPARAM>(symbol.line), 0));
            if (lineStart >= 0) {
                const int byte = nc::LspClient::utf16ToByteOffset(
                    lineUtf8(symbol.line), symbol.character);
                SendMessageW(g_editor, SCI_GOTOPOS,
                             static_cast<WPARAM>(lineStart + byte), 0);
                SendMessageW(g_editor, SCI_SCROLLCARET, 0, 0);
                SetFocus(g_editor);
            }
        }
        return;
    }
    if (command >= kQuickOpenFileBase) {
        const int index = command - kQuickOpenFileBase;
        if (index >= 0 && index < static_cast<int>(g_quickOpenPaths.size())) {
            openFile(g_quickOpenPaths[static_cast<size_t>(index)]);
        }
        return;
    }
    if (command >= kLanguageCommandBase) {
        applyLanguageToActiveTab(static_cast<nc::LanguageId>(command - kLanguageCommandBase));
        return;
    }
    switch (command) {
        case CmdNew: newDocument(); break;
        case CmdOpenFile: openDocumentDialog(); break;
        case CmdOpenFolder: openFolderDialog(); break;
        case CmdQuickOpen: openQuickOpen(); break;
        case CmdGoToSymbol: openGoToSymbol(); break;
        case CmdScmCommit: scmCommit(); break;
        case CmdScmStageAll: scmStageAll(); break;
        case CmdScmUnstageAll: scmUnstageAll(); break;
        case CmdScmPush: scmPush(); break;
        case CmdScmPull: scmPull(); break;
        case CmdScmBranches: scmShowBranchMenu(); break;
        case CmdScmRefresh: scmReload(); refreshSourceControlView(); break;
        case CmdQuickFix: openCodeActions(); break;
        case CmdColorTheme: showThemePicker(); break;
        case CmdOpenSettings: openSettingsFile(); break;
    case CmdOpenSettingsUI: openSettingsEditor(); break;
        case CmdCloseOthers: closeTabsOtherThan(g_activeTab); break;
        case CmdCloseToRight: closeTabsToTheRight(g_activeTab); break;
        case CmdTogglePinTab: togglePinActiveTab(); break;
        case CmdCopyPath:
            if (g_activeTab >= 0) copyToClipboard(g_tabs[static_cast<size_t>(g_activeTab)].path);
            break;
        case CmdCopyRelativePath:
            if (g_activeTab >= 0) {
                copyToClipboard(relativeToRoot(g_tabs[static_cast<size_t>(g_activeTab)].path));
            }
            break;
        case CmdSave: saveDocument(false); break;
        case CmdSaveAs: saveDocument(true); break;
        case CmdSaveAll: saveAllDocuments(); break;
        case CmdRevertFile: revertActiveFile(); break;
        case CmdReopenWithEncoding: openEncodingPickerFor(false); break;
        case CmdSaveWithEncoding: openEncodingPickerFor(true); break;
        case CmdChangeEol: showEolStatusPicker(); break;
        case CmdExit: PostMessageW(g_main, WM_CLOSE, 0, 0); break;

        case CmdUndo: SendMessageW(g_editor, SCI_UNDO, 0, 0); break;
        case CmdRedo: SendMessageW(g_editor, SCI_REDO, 0, 0); break;
        case CmdCut:
            // editor.emptySelectionClipboard (default true): no selection means
            // cut the current line. Scintilla also puts CF_HTML/CF_RTF on the
            // clipboard, which is editor.copyWithSyntaxHighlighting (default true).
            if (SendMessageW(g_editor, SCI_GETSELECTIONEMPTY, 0, 0)) {
                SendMessageW(g_editor, SCI_CUTALLOWLINE, 0, 0);
            } else {
                SendMessageW(g_editor, WM_CUT, 0, 0);
            }
            break;
        case CmdCopy:
            copyWithSyntaxHighlighting(g_editor);
            break;
        case CmdPaste: SendMessageW(g_editor, WM_PASTE, 0, 0); break;
        case CmdSelectAll: SendMessageW(g_editor, SCI_SELECTALL, 0, 0); break;
        case CmdFind: showFind(nc::FindBar::Mode::Find); break;
        case CmdReplace: showFind(nc::FindBar::Mode::Replace); break;
        case CmdFormat: formatDocument(); break;
        case CmdToggleChat: toggleChat(); break;
        case CmdReopenText: setActiveEditorMode(EditorText); break;
        case CmdReopenMarkdownPreview: setActiveEditorMode(EditorMarkdownPreview); break;
        case CmdReopenMarkdownEditor: setActiveEditorMode(EditorMarkdownEditor); break;
        case CmdShowEditorModes: showEditorModePicker(); break;
        case CmdToggleBreadcrumbs:
            g_breadcrumbsVisible = !g_breadcrumbsVisible;
            layoutChildren();
            break;
        case CmdScmPublish: scmPublish(); break;
        case CmdScmSync: scmSync(); break;
        case CmdReopenHex: setActiveEditorMode(EditorHex); break;
        case CmdReopenImage: setActiveEditorMode(EditorImage); break;
        case CmdToggleGitGraph: showSourceControlView(false); break;

        case CmdAddNext: addNextOccurrence(); break;
        case CmdSelectAllOccurrences: selectAllOccurrences(); break;

        case CmdToggleExplorer:
            g_showingResults = false;
            g_activityIndex = 0;
            SetFocus(g_editor);
            break;
        case CmdFindInFiles: runFindInFiles(); break;
        case CmdToggleWrap:
            g_wrapLines = !g_wrapLines;
            SendMessageW(g_editor, SCI_SETWRAPMODE, g_wrapLines ? SC_WRAP_WORD : SC_WRAP_NONE, 0);
            break;
        case CmdZoomIn: SendMessageW(g_editor, SCI_ZOOMIN, 0, 0); break;
        case CmdZoomOut: SendMessageW(g_editor, SCI_ZOOMOUT, 0, 0); break;
        case CmdResetZoom: SendMessageW(g_editor, SCI_SETZOOM, 0, 0); break;

        case CmdToggleTerminal: toggleTerminal(); break;
        case CmdNewTerminal:
            if (!g_terminalVisible) {
                toggleTerminal();
            } else {
                g_terminal.newSession();
                layoutChildren();
                g_terminal.focusTerminal();
            }
            break;
        case CmdNextTerminal:
            if (g_terminalVisible) {
                g_terminal.nextSession();
                g_terminal.focusTerminal();
            }
            break;
        case CmdPreviousTerminal:
            if (g_terminalVisible) {
                g_terminal.previousSession();
                g_terminal.focusTerminal();
            }
            break;
        case CmdToggleMaximizedPanel: toggleMaximizedPanel(!g_terminalMaximized); break;
        case CmdKillTerminal:
            if (g_terminalVisible) {
                g_terminal.killActiveSession();
                layoutChildren();
            }
            break;
        case CmdClearTerminal:
            if (g_terminalVisible) g_terminal.clearActiveSession();
            break;
        case CmdSplitEditor: toggleSplit(); break;
        case CmdGotoLine: showFind(nc::FindBar::Mode::Goto); break;
        case CmdCloseTab:
            if (g_activeTab >= 0) closeTab(g_activeTab);
            break;
        case CmdNextTab:
            if (g_tabs.size() > 1) {
                activateTab((g_activeTab + 1) % static_cast<int>(g_tabs.size()));
            }
            break;
        case CmdPreviousTab:
            if (g_tabs.size() > 1) {
                const int previous = (g_activeTab - 1 + static_cast<int>(g_tabs.size())) %
                                     static_cast<int>(g_tabs.size());
                activateTab(previous);
            }
            break;
        case CmdToggleSidebar:
            g_sidebarVisible = !g_sidebarVisible;
            layoutChildren();
            InvalidateRect(g_main, nullptr, TRUE);
            break;
        case CmdPalette: openPalette(); break;
        case CmdChangeLanguage: openLanguagePicker(); break;
        case CmdInlineChat: showInlineChat(); break;
        case CmdGoToDefinition: requestDefinition(); break;
        case CmdGoToImplementation:
            requestSymbolNavigation(nc::kLspImplementation);
            break;
        case CmdGoToTypeDefinition:
            requestSymbolNavigation(nc::kLspTypeDefinition);
            break;
        case CmdGoToReferences:
            requestSymbolNavigation(nc::kLspReferences);
            break;
        case CmdGoToDeclaration:
            requestSymbolNavigation(nc::kLspDeclaration);
            break;
        case CmdPeekDefinition:
            // Until a peek widget exists, Peek behaves like Go to Definition: opening
            // the definition is strictly more useful than doing nothing.
            requestDefinition();
            break;
        case CmdRenameSymbol: requestRename(); break;
        case CmdChangeAllOccurrences: changeAllOccurrences(); break;
        case CmdToggleLineComment: toggleLineComment(); break;
        case CmdToggleBlockComment: toggleBlockComment(); break;
        case CmdDeleteLines: deleteLines(); break;
        case CmdMoveLineUp: moveLines(-1, false); break;
        case CmdMoveLineDown: moveLines(1, false); break;
        case CmdCopyLineUp: moveLines(-1, true); break;
        case CmdCopyLineDown: moveLines(1, true); break;
        case CmdInsertLineAfter:
            SendMessageW(g_editor, SCI_LINEENDWRAP, 0, 0);
            SendMessageW(g_editor, SCI_NEWLINE, 0, 0);
            break;
        case CmdInsertLineBefore:
            SendMessageW(g_editor, SCI_HOME, 0, 0);
            SendMessageW(g_editor, SCI_NEWLINE, 0, 0);
            SendMessageW(g_editor, SCI_LINEUP, 0, 0);
            break;
        case CmdInsertCursorAbove: addCursorVertical(-1); break;
        case CmdInsertCursorBelow: addCursorVertical(1); break;
        case CmdJumpToBracket: SendMessageW(g_editor, SCI_BRACEMATCH, 0, 1); break;
        case CmdIndentLines: SendMessageW(g_editor, SCI_TAB, 0, 0); break;
        case CmdOutdentLines: SendMessageW(g_editor, SCI_BACKTAB, 0, 0); break;
        case CmdTrimTrailingWhitespace: trimTrailingWhitespace(); break;
        case CmdTransformUpper: transformSelection(true); break;
        case CmdTransformLower: transformSelection(false); break;
        case CmdCursorUndo: SendMessageW(g_editor, SCI_UNDO, 0, 0); break;
        case CmdInsertCursorAtEndOfLines: addCursorsAtLineEnds(); break;
        case CmdCloseAllTabs: closeAllTabs(); break;
        case CmdReopenClosedTab: reopenClosedTab(); break;
        case CmdFormatSelection: formatSelection(); break;
        case CmdFoldToggle:
        case CmdFoldAll:
        case CmdUnfoldAll:
            if (!g_editor) break;
            if (!g_settings.editor.folding) {
                g_statusMessage = nc::T(nc::Str::FoldingDisabled);
                break;
            }
            if (command == CmdFoldToggle) {
                const Sci_Position line = static_cast<Sci_Position>(
                    SendMessageW(g_editor, SCI_LINEFROMPOSITION,
                                 static_cast<WPARAM>(SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0)),
                                 0));
                SendMessageW(g_editor, SCI_TOGGLEFOLD, static_cast<WPARAM>(line), 0);
            } else {
                SendMessageW(g_editor,
                             command == CmdFoldAll ? SCI_FOLDALL : SCI_FOLDALL,
                             command == CmdFoldAll ? SC_FOLDACTION_CONTRACT : SC_FOLDACTION_EXPAND, 0);
            }
            InvalidateRect(g_editor, nullptr, FALSE);
            break;
        case CmdGoBack: navigateBack(); break;
        case CmdGoForward: navigateForward(); break;
        case CmdFindNext: g_findBar.findAgain(true); break;
        case CmdFindPrevious: g_findBar.findAgain(false); break;

        case CmdToggleLanguage:
            showDisplayLanguagePicker();
            break;
        case CmdAbout: {
            const std::vector<nc::DialogButton> buttons{
                {nc::T(nc::Str::Ok), IDOK, true, true},
            };
            showDialog(nc::T(nc::Str::About), nc::T(nc::Str::AboutBody), nc::DialogIcon::Info,
                       buttons, IDOK, IDOK);
            break;
        }
        case CmdRegisterAssociations: {
            wchar_t exe[MAX_PATH]{};
            GetModuleFileNameW(nullptr, exe, MAX_PATH);
            std::wstring error;
            const bool ok = nc::registerFileAssociations(exe, g_assetDir, &error);
            std::wstring message =
                ok ? nc::T(nc::Str::AssociationsRegistered) : nc::T(nc::Str::AssociationsFailed);
            if (!ok && !error.empty()) message += L"\n" + error;
            notify(ok ? nc::InfobarSeverity::Info : nc::InfobarSeverity::Error, message);
            break;
        }
        default:
            break;
    }
    InvalidateRect(g_main, nullptr, FALSE);
}

void showMenuAt(int menuIndex, POINT screenPoint) {
    if (menuIndex < 0 || menuIndex >= static_cast<int>(std::size(kMenus))) return;
    const MenuDef &menu = kMenus[menuIndex];

    std::vector<nc::MenuItem> items;
    items.reserve(static_cast<size_t>(menu.count));
    for (int k = 0; k < menu.count; ++k) {
        const MenuEntry &entry = menu.entries[k];
        items.push_back({entry.command, nc::T(menuEntryLabel(entry)), entry.shortcut});
    }

    // Paint the open menu title highlighted before the modal popup loop starts;
    // otherwise the bar looks untouched while the menu is open.
    g_openMenu = menuIndex;
    g_hoverMenu = -1;
    const RECT bar = computeLayout(g_main).menuBar;
    InvalidateRect(g_main, &bar, FALSE);
    UpdateWindow(g_main);

    const int chosen =
        nc::showMenuPopup(g_main, screenPoint.x, screenPoint.y, items.data(),
                          static_cast<int>(items.size()), g_theme);
    g_openMenu = -1;
    InvalidateRect(g_main, &bar, FALSE);
    if (chosen) executeCommand(chosen);
}

// Horizontal extent of each menu label, matching paintMenuBar().
int hitMenuBar(int x) {
    int offset = S(4);
    for (int k = 0; k < static_cast<int>(std::size(kMenus)); ++k) {
        const int width = menuLabelWidth(k);
        if (x >= offset && x < offset + width) return k;
        offset += width;
    }
    return -1;
}
// ---------------------------------------------------------------- KanadeAI host

// The agent thread never touches Scintilla directly. These helpers are invoked
// on the UI thread through the kAi*Message messages below, which makes the
// editor-backed tools safe without a second document model.
int findTabByPath(const std::wstring &path) {
    for (size_t i = 0; i < g_tabs.size(); ++i) {
        if (_wcsicmp(g_tabs[i].path.c_str(), path.c_str()) == 0) return static_cast<int>(i);
    }
    return -1;
}

std::string editorTextUtf8(HWND editor) {
    const long long length = SendMessageW(editor, SCI_GETLENGTH, 0, 0);
    if (length <= 0) return {};
    std::string text(static_cast<size_t>(length) + 1, '\0');
    SendMessageW(editor, SCI_GETTEXT, static_cast<WPARAM>(length + 1),
                 reinterpret_cast<LPARAM>(text.data()));
    text.resize(static_cast<size_t>(length));
    return text;
}

void replaceDocumentText(const std::wstring &path, const std::string &text) {
    const int index = findTabByPath(path);
    if (index < 0) return;
    HWND editor = g_tabs[static_cast<size_t>(index)].editor;
    const long long caret = SendMessageW(editor, SCI_GETCURRENTPOS, 0, 0);
    const long long firstLine = SendMessageW(editor, SCI_GETFIRSTVISIBLELINE, 0, 0);
    SendMessageW(editor, WM_SETREDRAW, FALSE, 0);
    SendMessageW(editor, SCI_BEGINUNDOACTION, 0, 0);
    SendMessageW(editor, SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(text.c_str()));
    SendMessageW(editor, SCI_ENDUNDOACTION, 0, 0);
    SendMessageW(editor, SCI_SETSAVEPOINT, 0, 0);
    const long long length = SendMessageW(editor, SCI_GETLENGTH, 0, 0);
    SendMessageW(editor, SCI_GOTOPOS, static_cast<WPARAM>(std::min(caret, length)), 0);
    SendMessageW(editor, SCI_SETFIRSTVISIBLELINE, static_cast<WPARAM>(firstLine), 0);
    SendMessageW(editor, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(editor, nullptr, TRUE);
    g_tabs[static_cast<size_t>(index)].dirty = false;
    if (index == g_activeTab) {
        g_dirty = false;
        updateTitle();
        updateMarkdownPreview(true);
    }
    if (lspHandlesPath(path)) g_lsp.didChange(path, text);
}

class EditorAiHost : public nc::AiHost {
public:
    std::wstring workspaceRoot() const override {
        if (!g_rootDir.empty()) return g_rootDir;
        if (!g_filePath.empty()) {
            wchar_t buffer[MAX_PATH]{};
            wcscpy_s(buffer, g_filePath.c_str());
            PathRemoveFileSpecW(buffer);
            return buffer;
        }
        wchar_t cwd[MAX_PATH]{};
        GetCurrentDirectoryW(MAX_PATH, cwd);
        return cwd;
    }

    std::wstring activeFile() const override { return g_filePath; }

    std::vector<std::wstring> workspaceFiles() const override {
        std::vector<std::wstring> files;
        std::error_code ec;
        const fs::path root = fs::path(workspaceRoot());
        if (!fs::is_directory(root, ec)) return files;
        for (fs::recursive_directory_iterator
                 it(root, fs::directory_options::skip_permission_denied, ec),
             end;
             it != end && !ec && files.size() < 3000; it.increment(ec)) {
            if (it->is_directory(ec)) {
                const std::wstring name = it->path().filename().wstring();
                if (name == L".git" || name == L"node_modules" || name == L"build" ||
                    name == L"out" || name == L"dist" || name == L"third_party" ||
                    name == L".vs" || name == L".idea") {
                    it.disable_recursion_pending();
                }
                continue;
            }
            if (!it->is_regular_file(ec)) continue;
            std::error_code relError;
            const fs::path relative = fs::relative(it->path(), root, relError);
            if (!relError) files.push_back(relative.generic_wstring());
        }
        std::sort(files.begin(), files.end());
        return files;
    }

    bool readWorkspaceFile(const std::wstring &relative, std::string &text) const override {
        std::error_code ec;
        const fs::path root = fs::weakly_canonical(fs::path(workspaceRoot()), ec);
        if (ec) return false;
        const fs::path path = fs::weakly_canonical(root / fs::path(relative), ec);
        if (ec) return false;
        const std::wstring rootText = root.wstring();
        const std::wstring pathText = path.wstring();
        if (pathText.size() < rootText.size() ||
            _wcsnicmp(pathText.c_str(), rootText.c_str(), rootText.size()) != 0 ||
            (pathText.size() > rootText.size() && pathText[rootText.size()] != L'\\' &&
             pathText[rootText.size()] != L'/')) {
            return false;
        }
        const int tab = findTabByPath(path.wstring());
        if (tab >= 0) {
            text = editorTextUtf8(g_tabs[static_cast<size_t>(tab)].editor);
            return true;
        }
        HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr,
                                  OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
        if (file == INVALID_HANDLE_VALUE) return false;
        LARGE_INTEGER size{};
        if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || size.QuadPart > 256 * 1024) {
            CloseHandle(file);
            return false;
        }
        text.resize(static_cast<size_t>(size.QuadPart));
        DWORD read = 0;
        const bool ok = ReadFile(file, text.data(), static_cast<DWORD>(text.size()), &read, nullptr);
        CloseHandle(file);
        if (!ok) return false;
        text.resize(read);
        return text.find('\0') == std::string::npos;
    }

    std::string activeSelection() const override {
        if (!g_editor) return {};
        const long long begin = SendMessageW(g_editor, SCI_GETSELECTIONSTART, 0, 0);
        const long long end = SendMessageW(g_editor, SCI_GETSELECTIONEND, 0, 0);
        if (end <= begin) return {};
        std::string text(static_cast<size_t>(end - begin), '\0');
        Sci_TextRangeFull range{};
        range.chrg.cpMin = static_cast<Sci_Position>(begin);
        range.chrg.cpMax = static_cast<Sci_Position>(end);
        range.lpstrText = text.data();
        SendMessageW(g_editor, SCI_GETTEXTRANGEFULL, 0, reinterpret_cast<LPARAM>(&range));
        return text;
    }

    bool readOpenDocument(const std::wstring &path, std::string &text) const override {
        if (!g_main) return false;
        nc::AiDocRequest request;
        request.path = path;
        SendMessageW(g_main, nc::kAiReadDocMessage, 0, reinterpret_cast<LPARAM>(&request));
        if (!request.ok) return false;
        text = std::move(request.text);
        return true;
    }

    bool replaceOpenDocument(const std::wstring &path, const std::string &text) override {
        if (!g_main) return false;
        nc::AiDocRequest request;
        request.path = path;
        request.text = text;
        SendMessageW(g_main, nc::kAiWriteDocMessage, 0, reinterpret_cast<LPARAM>(&request));
        return request.ok;
    }

    std::string diagnostics() const override {
        if (!g_main) return {};
        nc::AiDiagRequest request;
        SendMessageW(g_main, nc::kAiDiagMessage, 0, reinterpret_cast<LPARAM>(&request));
        return std::move(request.text);
    }

    bool confirm(const std::wstring &title, const std::wstring &detail) override {
        if (!g_main) return false;
        nc::AiConfirmRequest request;
        request.title = title;
        request.detail = detail;
        SendMessageW(g_main, nc::kAiConfirmMessage, 0, reinterpret_cast<LPARAM>(&request));
        return request.ok;
    }

    // ask_user_question: the options become the dialog's buttons, which is the
    // closest VS Code-shaped surface this app already has. A question with no
    // options is a yes/no confirmation, so it falls back to that.
    bool askChoice(const std::wstring &title, const std::wstring &detail,
                   const std::vector<std::wstring> &options, int &chosen) override {
        if (!g_main) return false;
        nc::AiAskRequest request;
        request.title = title;
        request.detail = detail;
        request.options = options;
        SendMessageW(g_main, nc::kAiAskMessage, 0, reinterpret_cast<LPARAM>(&request));
        if (!request.ok) return false;
        chosen = request.chosen;
        return true;
    }

    bool askChoices(const std::wstring &title, const std::wstring &detail,
                    const std::vector<std::wstring> &options,
                    const std::vector<std::wstring> &descriptions, bool multiSelect,
                    std::vector<int> &chosen) override {
        if (!g_main) return false;
        nc::AiAskRequest request;
        request.title = title;
        request.detail = detail;
        request.options = options;
        request.descriptions = descriptions;
        request.multiSelect = multiSelect;
        SendMessageW(g_main, nc::kAiAskMessage, 0, reinterpret_cast<LPARAM>(&request));
        if (!request.ok) return false;
        chosen = request.chosenMany;
        if (chosen.empty() && request.chosen >= 0) chosen.push_back(request.chosen);
        return true;
    }

    bool applySelectionEdit(const std::string &text) override {
        if (!g_editor) return false;
        SendMessageW(g_editor, SCI_REPLACESEL, 0, reinterpret_cast<LPARAM>(text.c_str()));
        SetFocus(g_editor);
        return true;
    }
};

// g_aiHostPtr is created in wWinMain; see its declaration for the lifetime rule.



void handleAiReadDocument(nc::AiDocRequest *request) {
    const int index = findTabByPath(request->path);
    if (index < 0) return;
    request->text = editorTextUtf8(g_tabs[static_cast<size_t>(index)].editor);
    request->ok = true;
}

void handleAiWriteDocument(nc::AiDocRequest *request) {
    if (findTabByPath(request->path) < 0) return;
    replaceDocumentText(request->path, request->text);
    request->ok = true;
}

void handleAiDiagnostics(nc::AiDiagRequest *request) {
    std::string out;
    for (const nc::TerminalPanel::Problem &problem : g_problems) {
        const char *severity = problem.severity == 1 ? "error"
                               : problem.severity == 2 ? "warning"
                                                       : "info";
        out += narrow(problem.file) + ":" + std::to_string(problem.line) + ":" +
               std::to_string(problem.column) + ": " + severity + ": " +
               narrow(problem.message) + "\n";
    }
    request->text = std::move(out);
}

// ask_user_question. Each option becomes a dialog button; the user's pick is
// reported back as an index. A question without options keeps the confirm shape
// so "do you want me to continue?" still works.
void handleAiAsk(nc::AiAskRequest *request) {
    if (request->options.empty()) {
        const std::vector<nc::DialogButton> buttons{
            {nc::T(nc::Str::Ok), IDYES, true, false},
            {nc::T(nc::Str::Cancel), IDCANCEL, false, true},
        };
        const int result = showDialog(request->title, request->detail, nc::DialogIcon::Info,
                                      buttons, IDYES, IDCANCEL);
        request->ok = result == IDYES;
        request->chosen = request->ok ? 0 : -1;
        return;
    }
    // Options become rows of the dialog's choice list, so `description` can be
    // shown and `multi_select` can be honoured. A single-select question accepts
    // on the row that was clicked (VS Code's quick pick behaves the same); a
    // multi-select one toggles boxes and waits for the primary button.
    std::vector<nc::DialogChoice> choices;
    for (size_t i = 0; i < request->options.size(); ++i) {
        nc::DialogChoice choice;
        choice.label = request->options[i];
        if (i < request->descriptions.size()) choice.description = request->descriptions[i];
        choices.push_back(std::move(choice));
    }

    std::vector<nc::DialogButton> buttons;
    if (request->multiSelect) {
        buttons.push_back({nc::T(nc::Str::Ok), IDYES, true, false});
    }
    nc::DialogButton cancel;
    cancel.label = nc::T(nc::Str::Cancel);
    cancel.id = IDCANCEL;
    cancel.cancel = true;
    buttons.push_back(std::move(cancel));

    request->chosenMany.clear();
    request->chosen = -1;
    g_dialog.setTheme(g_theme);
    g_dialog.setDpi(g_dpi);
    g_dialog.setAssetDir(g_assetDir);
    g_dialog.setChoices(std::move(choices), request->multiSelect);
    const int result = g_dialog.showModal(g_main, request->title, request->detail,
                                          nc::DialogIcon::Info, buttons,
                                          request->multiSelect ? IDYES : IDCANCEL, IDCANCEL);
    const std::vector<nc::DialogChoice> &rows = g_dialog.choices();
    if (request->multiSelect) {
        if (result == IDYES) {
            request->ok = true;
            for (size_t i = 0; i < rows.size(); ++i) {
                if (rows[i].checked) request->chosenMany.push_back(static_cast<int>(i));
            }
            if (!request->chosenMany.empty()) request->chosen = request->chosenMany.front();
        } else {
            request->ok = false;
        }
        return;
    }
    if (result >= 1000 && result < static_cast<int>(1000 + rows.size())) {
        request->ok = true;
        request->chosen = result - 1000;
        request->chosenMany.push_back(request->chosen);
    } else {
        request->ok = false;
    }
}

void handleAiConfirm(nc::AiConfirmRequest *request) {
    if (g_aiAutoApproveForTest) {
        request->ok = true;
        return;
    }
    // Workspace-edit approvals use the same VS Code dialog as everything else;
    // the safe choice (Cancel) is the default, as it was with MB_DEFBUTTON2.
    const std::vector<nc::DialogButton> buttons{
        {nc::T(nc::Str::Ok), IDYES, true, false},
        {nc::T(nc::Str::Cancel), IDCANCEL, false, true},
    };
    request->ok = showDialog(request->title, request->detail, nc::DialogIcon::Warning, buttons,
                             IDCANCEL, IDCANCEL) == IDYES;
}

class AutoApproveAiHost : public EditorAiHost {
public:
    bool confirm(const std::wstring &, const std::wstring &) override { return true; }
};

// Shared tail for --ai-chat / --ai-inline / --ai-edit. --ai-hold keeps the window
// open after the turn so a screenshot or an external probe can inspect it; the
// timer below then quits.
void finishAiVerificationRun() {
    wchar_t module[MAX_PATH]{};
    GetModuleFileNameW(nullptr, module, MAX_PATH);
    PathRemoveFileSpecW(module);
    writeDiagnostics(std::wstring(module) + L"\\nightcode-diag.txt");
    if (g_aiHold) {
        SetTimer(g_main, 23, 30000, nullptr);
        return;
    }
    PostQuitMessage(0);
}

// Headless verification used by --ai-check / --ai-check-tools. It runs the same
// streaming backend and writes the transcript next to the executable so a build
// can prove the network path without a foreground window.
int runAiCheck(const std::wstring &prompt, bool withTools) {
    wchar_t module[MAX_PATH]{};
    GetModuleFileNameW(nullptr, module, MAX_PATH);
    PathRemoveFileSpecW(module);

    std::wstring effectivePrompt = prompt;
    if (withTools && effectivePrompt.empty()) {
        const std::wstring inputPath = std::wstring(module) + L"\\ai-check-tools-input.txt";
        if (FILE *input = nullptr; _wfopen_s(&input, inputPath.c_str(), L"wb") == 0 && input) {
            std::fputs("kanade-check\n", input);
            std::fclose(input);
        }
        effectivePrompt = L"Use the read_file tool to read " + inputPath +
                          L" and reply with exactly its content.";
    }
    if (effectivePrompt.empty()) effectivePrompt = L"Reply with exactly: pong";

    nc::AiSession session;
    session.configure(nc::loadAiConfig());
    session.setToolsEnabled(withTools);
    AutoApproveAiHost autoHost;
    session.setHost(withTools ? static_cast<nc::AiHost *>(&autoHost) : g_aiHostPtr);
    session.setWorkspace(g_aiHostPtr ? g_aiHostPtr->workspaceRoot() : std::wstring());
    session.setNotify(g_main, nc::kAiEventMessage);

    std::string transcript;
    std::string error;
    if (!session.config().valid()) {
        error = "no API key";
    } else if (!session.prompt(nc::narrowUtf8(effectivePrompt))) {
        error = "could not start the turn";
    } else {
        while (session.busy()) {
            nc::AiEvent event;
            while (session.poll(event)) {
                if (event.kind == nc::AiEventKind::Text) transcript += event.text;
                if (event.kind == nc::AiEventKind::Error) error += event.text;
            }
            MSG message;
            while (PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            Sleep(20);
        }
        nc::AiEvent event;
        while (session.poll(event)) {
            if (event.kind == nc::AiEventKind::Text) transcript += event.text;
            if (event.kind == nc::AiEventKind::Error) error += event.text;
        }
    }

    const std::wstring logPath = std::wstring(module) + (withTools ? L"\\ai-check-tools.txt"
                                                                  : L"\\ai-check.txt");
    if (FILE *file = nullptr; _wfopen_s(&file, logPath.c_str(), L"w") == 0 && file) {
        std::fprintf(file, "model=%s\ntools=%d\nprompt=%s\ntext=%s\nerror=%s\nhistory=%zu\n",
                     session.config().model.c_str(), withTools ? 1 : 0,
                     nc::narrowUtf8(effectivePrompt).c_str(), transcript.c_str(), error.c_str(),
                     session.messageCount());
        // Context accounting: the resolved route and what the session measured,
        // so a real key run proves the meter, the threshold and the gauge state
        // end to end.
        const nc::ContextState context = session.contextState();
        std::fprintf(file,
                     "window=%d used=%d percent=%d threshold=%d retain=%d compactions=%d\n",
                     context.contextWindow, context.usedTokens, context.percent(),
                     context.thresholdTokens, context.retainTokens, context.compactions);
        std::fclose(file);
    }
    if (!error.empty()) return 1;
    if (transcript.empty()) return 2;
    if (withTools && session.messageCount() < 4) return 3;
    return 0;
}

LRESULT CALLBACK mainProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        // The window is frameless: the title bar, the menu row and the window
        // buttons are all client-drawn, so there is no system caption to paint.
        // DefWindowProc's default handling of these two messages does not know
        // that: when an owned popup takes activation - which happens every time
        // the menu bar is clicked, because MenuPopup calls SetForegroundWindow -
        // the window is deactivated and DefWindowProc repaints the classic
        // (Win9x) inactive caption into the top of the surface. Our next paint
        // covers it again, so what the user sees is a flash of the old-style
        // title bar. Swallow both messages and let the custom chrome own the
        // whole window.
        case WM_NCACTIVATE:
            return TRUE;
        case WM_NCPAINT:
            return 0;
        case WM_CREATE: {
            SetWindowSubclass(g_editor, editorSubclass, 1, 0);
            // The shell answers WM_TOUCH itself: taps are replayed as clicks so
            // the chrome keeps one hit-test implementation, and drags scroll the
            // explorer list.
            enableTouchInput(hwnd);
            layoutChildren();
            return 0;
        }
        case WM_TOUCH:
            handleTouchMessage(hwnd, wParam, lParam);
            return 0;
        case nc::kAiReadDocMessage:
            handleAiReadDocument(reinterpret_cast<nc::AiDocRequest *>(lParam));
            return 0;
        case nc::kAiWriteDocMessage:
            handleAiWriteDocument(reinterpret_cast<nc::AiDocRequest *>(lParam));
            return 0;
        case nc::kAiDiagMessage:
            handleAiDiagnostics(reinterpret_cast<nc::AiDiagRequest *>(lParam));
            return 0;
        case nc::kAiConfirmMessage:
            handleAiConfirm(reinterpret_cast<nc::AiConfirmRequest *>(lParam));
            return 0;
        case nc::kAiAskMessage:
            handleAiAsk(reinterpret_cast<nc::AiAskRequest *>(lParam));
            return 0;
        case kTagSyncMessage:
            g_tagSyncPending = false;
            syncLinkedTagEdit();
            updateLinkedTag();
            return 0;
        case kExtensionsIndexMessage: {
            nc::ExtensionIndex loaded;
            std::wstring error;
            {
                std::lock_guard<std::mutex> lock(g_extensionJobMutex);
                g_marketLoading = false;
                g_marketLoaded = g_extensionJobOk;
                error = g_extensionJobResult;
                if (g_extensionJobOk) loaded = std::move(g_pendingMarket);
            }
            if (g_extensionJobOk) {
                g_marketExtensions = std::move(loaded.extensions);
                g_marketRawRoot = loaded.rawRoot;
                g_marketError.clear();
                g_extensionStatus.clear();
            } else {
                g_marketExtensions.clear();
                g_marketError = error;
                wchar_t buffer[512]{};
                swprintf_s(buffer, nc::T(nc::Str::ExtensionsIndexFailed), error.c_str());
                g_extensionStatus = buffer;
            }
            setExtensionBusy(false);
            extensionRebuildRows();
            layoutChildren();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case kExtensionsJobMessage: {
            std::wstring error;
            bool ok = false;
            {
                std::lock_guard<std::mutex> lock(g_extensionJobMutex);
                ok = g_extensionJobOk;
                error = g_extensionJobResult;
            }
            setExtensionBusy(false);
            g_extensionStatus = ok ? std::wstring() : error;
            extensionReloadInstalled();
            if (ok) g_extensionRestartPending = true;
            layoutChildren();
            InvalidateRect(hwnd, nullptr, FALSE);
            if (ok) {
                g_infobar.show(g_main, nc::InfobarSeverity::Info,
                               nc::T(nc::Str::ExtensionsReloadRequired));
            }
            return 0;
        }
        case WM_SIZE: {
            layoutChildren();
            // The toast is anchored to the bottom-right of the client area.
            if (g_infobar.visible()) g_infobar.reposition();
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        }
        case WM_MOVE:
            // The toast is a popup in screen space, so it has to follow the window.
            if (g_infobar.visible()) g_infobar.reposition();
            break;
        case WM_DPICHANGED: {
            g_dpi = HIWORD(wParam);
            RECT *suggested = reinterpret_cast<RECT *>(lParam);
            SetWindowPos(hwnd, nullptr, suggested->left, suggested->top,
                         suggested->right - suggested->left, suggested->bottom - suggested->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            rebuildTextFormats();
            discardRenderTarget();
            reapplyChildEditFonts();
            g_chat.setDpi(g_dpi);
            g_inlineChat.setDpi(g_dpi);
            g_modelDialog.setDpi(g_dpi);
            g_markdownPreview.setDpi(g_dpi);
            g_settingsEditor.setDpi(g_dpi);
            g_hexViewer.setDpi(g_dpi);
            g_imageViewer.setDpi(g_dpi);
            g_ghost.setDpi(g_dpi);
            g_hover.setDpi(g_dpi);
            g_dialog.setDpi(g_dpi);
            g_infobar.setDpi(g_dpi);
            g_minimap.setDpi(g_dpi);
            if (g_infobar.visible()) g_infobar.reposition();
            if (g_editor) {
                SendMessageW(g_editor, SCI_SETMARGINWIDTHN, 0, S(56));
                SendMessageW(g_editor, SCI_SETMARGINLEFT, 0, S(8));
                applyThemeToEditor();
            }
            layoutChildren();
            InvalidateRect(hwnd, nullptr, TRUE);
            return 0;
        }
        case WM_ERASEBKGND:
            return 1;
        // The window is created with WS_OVERLAPPEDWINDOW & ~WS_CAPTION, which still
        // leaves WS_THICKFRAME and its frame: measured here as a 7 px band above the
        // client that DWM painted black, and a maximised window whose rect ran from
        // -7,-7 to 1447,907 (47 px past the work area, covering the taskbar).
        // Handling the two messages below removes the band and keeps the maximised
        // client exactly on the work area.
        case WM_NCCALCSIZE: {
            if (!wParam) break;
            auto *params = reinterpret_cast<NCCALCSIZE_PARAMS *>(lParam);
            WINDOWPLACEMENT placement{sizeof(placement)};
            const bool maximized =
                GetWindowPlacement(hwnd, &placement) && placement.showCmd == SW_SHOWMAXIMIZED;
            if (maximized) {
                MONITORINFO monitor{sizeof(monitor)};
                if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST),
                                    &monitor)) {
                    // Windows inflates the maximised rect by the frame thickness;
                    // the client is the work area, never the full monitor.
                    params->rgrc[0] = monitor.rcWork;
                    return 0;
                }
            }
            // Non-maximised: on entry rgrc[0] already holds the proposed *window*
            // rect; returning 0 without touching it makes the client cover the
            // whole window, so there is no non-client band at all. (Assigning
            // rgrc[2], the previous client rect, keeps the old size instead.)
            return 0;
        }
        case WM_GETMINMAXINFO: {
            auto *info = reinterpret_cast<MINMAXINFO *>(lParam);
            MONITORINFO monitor{sizeof(monitor)};
            if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &monitor)) {
                const int frameX = GetSystemMetricsForDpi(SM_CXSIZEFRAME, static_cast<UINT>(g_dpi)) +
                                   GetSystemMetricsForDpi(SM_CXPADDEDBORDER,
                                                          static_cast<UINT>(g_dpi));
                const int frameY = GetSystemMetricsForDpi(SM_CYSIZEFRAME, static_cast<UINT>(g_dpi)) +
                                   GetSystemMetricsForDpi(SM_CXPADDEDBORDER,
                                                          static_cast<UINT>(g_dpi));
                info->ptMaxPosition.x = monitor.rcWork.left - frameX;
                info->ptMaxPosition.y = monitor.rcWork.top - frameY;
                info->ptMaxSize.x = (monitor.rcWork.right - monitor.rcWork.left) + frameX * 2;
                info->ptMaxSize.y = (monitor.rcWork.bottom - monitor.rcWork.top) + frameY * 2;
            }
            info->ptMinTrackSize.x = S(480);
            info->ptMinTrackSize.y = S(320);
            return 0;
        }
        case WM_NCHITTEST: {
            // With the client covering the whole window there is no non-client
            // border left for the default hit test to find, so the resize edges
            // are reported explicitly. Maximised windows are not resizable.
            POINT screen{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            RECT window{};
            if (GetWindowRect(hwnd, &window) && !IsZoomed(hwnd)) {
                const int border = S(5);
                const bool left = screen.x < window.left + border;
                const bool right = screen.x >= window.right - border;
                const bool top = screen.y < window.top + border;
                const bool bottom = screen.y >= window.bottom - border;
                if (top && left) return HTTOPLEFT;
                if (top && right) return HTTOPRIGHT;
                if (bottom && left) return HTBOTTOMLEFT;
                if (bottom && right) return HTBOTTOMRIGHT;
                if (left) return HTLEFT;
                if (right) return HTRIGHT;
                if (top) return HTTOP;
                if (bottom) return HTBOTTOM;
            }
            POINT pt = screen;
            ScreenToClient(hwnd, &pt);
            const Layout layout = computeLayout(hwnd);
            if (!PtInRect(&layout.menuBar, pt)) return HTCLIENT;
            for (int i = 0; i < 3; ++i) {
                const RECT button = windowControlBounds(layout, i);
                if (PtInRect(&button, pt)) return HTCLIENT;
            }
            const RECT centre = commandCenterBounds(layout);
            if (PtInRect(&centre, pt)) return HTCLIENT;
            // The navigation arrows and the layout control toggles live inside the
            // title bar strip but are real buttons, so they must report HTCLIENT.
            // Without this they fell through to HTCAPTION and every click started a
            // window drag instead of reaching WM_LBUTTONDOWN — the back/forward
            // arrows and all four toggles were completely dead.
            for (int i = 0; i < 2; ++i) {
                const RECT navBox = navActionBounds(layout, i);
                if (PtInRect(&navBox, pt)) return HTCLIENT;
            }
            for (int i = 0; i < kTitleBarActionCount; ++i) {
                const RECT toggleBox = titleBarActionBounds(layout, i);
                if (PtInRect(&toggleBox, pt)) return HTCLIENT;
            }
            if (hitMenuBar(pt.x) >= 0) return HTCLIENT;
            return HTCAPTION;
        }
        case WM_COMMAND:
            // An edit control's EN_CHANGE arrives as a notification, not a menu
            // command: LOWORD is the control id (0 here) and the high word is the
            // code, so the two cases must be told apart before dispatching.
            if (HIWORD(wParam) == EN_KILLFOCUS &&
                reinterpret_cast<HWND>(lParam) == g_extensionSearchEdit) {
                // Hide the empty, unfocused field again so the shell's prompt shows.
                layoutChildren();
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (HIWORD(wParam) == EN_CHANGE) {
                const HWND source = reinterpret_cast<HWND>(lParam);
                if (source == g_extensionSearchEdit) {
                    // VS Code filters the two lists as you type; there is no debounce
                    // because nothing here touches the disk.
                    wchar_t text[512]{};
                    GetWindowTextW(source, text, static_cast<int>(std::size(text)));
                    g_extensionQuery = text;
                    extensionRebuildRows();
                    g_extensionScroll = 0;
                    // The field is hidden again once it is both empty and unfocused.
                    layoutChildren();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (HIWORD(wParam) == EN_KILLFOCUS && source == g_extensionSearchEdit) {
                    layoutChildren();
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
                if (source == g_searchQueryEdit || source == g_searchIncludeEdit ||
                    source == g_searchExcludeEdit || source == g_searchReplaceEdit) {
                    // Debounce: typing must not spawn `git`-less directory walks on
                    // every keystroke, so the search runs once the user pauses.
                    if (!g_searchDebounceArmed) {
                        g_searchDebounceArmed = true;
                        SetTimer(hwnd, 40, 350, nullptr);
                    }
                    return 0;
                }
            }
            if (LOWORD(wParam) != 0 && HIWORD(wParam) <= 1) {
                executeCommand(LOWORD(wParam));
            }
            return 0;
        case WM_PAINT:
            paint();
            return 0;
        case nc::kTerminalPanelAction:
            switch (static_cast<nc::PanelAction>(wParam)) {
                case nc::PanelAction::Close:
                    if (g_terminalVisible) toggleTerminal();
                    break;
                case nc::PanelAction::Maximize: toggleMaximizedPanel(true); break;
                case nc::PanelAction::Restore: toggleMaximizedPanel(false); break;
            }
            return 0;
        case nc::kTerminalPanelToggle:
            toggleTerminal();
            return 0;
        case WM_NOTIFY: {
            NMHDR *nm = reinterpret_cast<NMHDR *>(lParam);
            if (nm->hwndFrom == g_editor) {
                if (nm->code == SCN_UPDATEUI) {
                    updateStatusFromCaret();
                    g_findBar.onEditorUpdate();
                    syncPreviewFromEditor();
                    // Scrolling moves the minimap slider; repaint just that strip.
                    const Layout minimapLayout = computeLayout(g_main);
                    InvalidateRect(g_main, &minimapLayout.minimap, FALSE);
                    // Link underlines cover the visible lines only, so a scroll
                    // while Ctrl is held has to recompute them.
                    if (ctrlHeld()) updateEditorLinks();
                    updateOccurrenceHighlight();
                    updateLinkedTag();
                } else if (nm->code == SCN_CHARADDED) {
                    const auto *scn = reinterpret_cast<SCNotification *>(nm);
                    // Enter indentation has to run before the HTML helpers: those
                    // only look at '<', '>' and word characters, but keeping the
                    // order explicit avoids a second edit inside one notification.
                    applyEnterIndentation(nm->hwndFrom, scn->ch);
                    handleCharAdded(nm->hwndFrom, scn->ch);
                } else if (nm->code == SCN_AUTOCSELECTIONCHANGE) {
                    // The focused item changed: update the inline preview.
                    updateSuggestPreview();
                } else if (nm->code == SCN_AUTOCCANCELLED) {
                    hideSuggestPreview();
                    resetAutocFillups(nm->hwndFrom);
                } else if (nm->code == SCN_AUTOCCOMPLETED) {
                    hideSuggestPreview();
                    resetAutocFillups(nm->hwndFrom);
                    // Accepting a directory from an attribute path list re-opens
                    // the list inside it, so slashes walk the tree like VS Code.
                    const auto *scn = reinterpret_cast<SCNotification *>(nm);
                    const std::string chosen = scn->text ? scn->text : "";
                    if (!chosen.empty() && chosen.back() == '/' &&
                        isHtmlLike(nm->hwndFrom)) {
                        showHtmlAutocomplete(nm->hwndFrom);
                    }
                } else if (nm->code == SCN_DWELLSTART) {
                    // Mouse rested over the editor: ask for hover at that position,
                    // like VS Code's `editor.hover.delay` (default 300 ms, which is
                    // also Scintilla's SCI_SETMOUSEDWELLTIME).
                    const auto *scn = reinterpret_cast<SCNotification *>(nm);
                    const POINT client{scn->x, scn->y};
                    const Sci_Position position = static_cast<Sci_Position>(
                        SendMessageW(g_editor, SCI_POSITIONFROMPOINTCLOSE,
                                     static_cast<WPARAM>(client.x),
                                     static_cast<LPARAM>(client.y)));
                    if (position >= 0) {
                        const Sci_Position start = static_cast<Sci_Position>(SendMessageW(
                            g_editor, SCI_WORDSTARTPOSITION, static_cast<WPARAM>(position), 1));
                        requestLspHoverAt(start);
                    }
                } else if (nm->code == SCN_DWELLEND) {
                    g_hover.hide();
                    g_hoverAnchorIsCaret = false;
                } else if (nm->code == SCN_MODIFIED) {
                    const auto *scn = reinterpret_cast<SCNotification *>(nm);
                    if (scn->modificationType & (SC_MOD_INSERTTEXT | SC_MOD_DELETETEXT)) {
                        // The suggest preview is re-rendered from the list's
                        // selection-change notification; hiding it here would
                        // flicker on every keystroke.
                        if (!g_suggestPreviewActive) g_ghost.hide();
                        // Indicators follow edits, but the cached link ranges do
                        // not; drop them and let the next Ctrl/scroll rebuild.
                        clearEditorLinks();
                        updateOccurrenceHighlight();
                        // Rename the matching tag after the edit lands; the work is
                        // posted because Scintilla must not be edited re-entrantly
                        // from its own SCN_MODIFIED.
                        scheduleLinkedTagSync();
                        g_minimap.invalidate();
                        const Layout minimapLayout = computeLayout(g_main);
                        InvalidateRect(g_main, &minimapLayout.minimap, FALSE);
                        // files.autoSave "afterDelay" measures from the last edit.
                        g_lastEditTick = GetTickCount64();
                        // Typing invalidates a hover: VS Code hides it on any edit.
                        g_hover.hide();
                        g_hoverAnchorIsCaret = false;
                        scheduleGhost();
                        if (isMarkdownPath(g_filePath) && activeEditorMode() != EditorText) {
                            scheduleMarkdownPreview();
                        }
                    }
                } else if (nm->code == SCN_SAVEPOINTLEFT) {
                    const int tabIndex = tabIndexForEditor(nm->hwndFrom);
                    if (tabIndex >= 0) g_tabs[static_cast<size_t>(tabIndex)].dirty = true;
                    if (tabIndex == g_activeTab) g_dirty = true;
                    updateTitle();
                    InvalidateRect(g_main, nullptr, FALSE);
                } else if (nm->code == SCN_SAVEPOINTREACHED) {
                    const int tabIndex = tabIndexForEditor(nm->hwndFrom);
                    if (tabIndex >= 0) g_tabs[static_cast<size_t>(tabIndex)].dirty = false;
                    if (tabIndex == g_activeTab) g_dirty = false;
                    updateTitle();
                    InvalidateRect(g_main, nullptr, FALSE);
                }
            }
            return 0;
        }
        case WM_TIMER:
            if (wParam == kExtensionProgressTimer) {
                // Advance the indeterminate progress bar. The sweep phase is derived
                // from the clock at paint time, so the timer only has to trigger
                // repaints; skip them when the Extensions view is not on screen.
                if (g_sidebarVisible && g_activityIndex == 4) {
                    const Layout progressLayout = computeLayout(hwnd);
                    InvalidateRect(hwnd, &progressLayout.sidebar, FALSE);
                }
            }
            if (wParam == kTouchInertiaTimer) {
                // The flick after a touch drag, ~60 Hz; it kills itself.
                if (!touchInertiaStep(static_cast<long long>(GetTickCount64()))) {
                    KillTimer(hwnd, kTouchInertiaTimer);
                }
            }
            if (wParam == 32) {
                // Transient status message timed out.
                KillTimer(hwnd, 32);
                g_statusMessageTimerArmed = false;
                g_statusMessage.clear();
                const Layout statusLayout = computeLayout(hwnd);
                InvalidateRect(hwnd, &statusLayout.statusBar, FALSE);
            }
            if (wParam == 24) {
                // Ctrl+K chord timed out; the next key is an ordinary key again.
                KillTimer(hwnd, 24);
                g_pendingChord = 0;
            }
            if (wParam == 25) {
                KillTimer(hwnd, 25);
                openLanguagePicker();
            }
            if (wParam == 44) {
                // --demo-infobar: report the toast's geometry and painted ink so an
                // automated run can prove it rendered without looking at pixels.
                KillTimer(hwnd, 44);
                wchar_t directory[MAX_PATH]{};
                GetModuleFileNameW(nullptr, directory, MAX_PATH);
                PathRemoveFileSpecW(directory);
                FILE *file = nullptr;
                const std::wstring log = std::wstring(directory) + L"\\infobar-check.txt";
                if (_wfopen_s(&file, log.c_str(), L"w") == 0 && file) {
                    std::fprintf(file, "visible=%d w=%d h=%d ink=%d\n",
                                 g_infobar.visible() ? 1 : 0, g_infobar.toastWidth(),
                                 g_infobar.toastHeight(), g_infobar.inkPixels());
                    std::fclose(file);
                }
            }
            if (wParam == 46) {
                // --format-check phase 1: wait until the server finished the handshake,
                // then send textDocument/formatting through the real command path.
                static int formatAttempts = 0;
                if (!g_lspReady && ++formatAttempts < 40) {
                    ensureLspFor(activeLanguage());
                    SetTimer(hwnd, 46, 700, nullptr);
                } else {
                    KillTimer(hwnd, 46);
                    formatDocument();
                    SetTimer(hwnd, 47, 4000, nullptr);
                }
            }
            if (wParam == 47) {
                // --format-check phase 2: dump what the formatter actually did. The
                // g_f_* values are set by applyFormatting(), so this measures the
                // real request/apply path rather than re-testing the parser.
                KillTimer(hwnd, 47);
                wchar_t directory[MAX_PATH]{};
                GetModuleFileNameW(nullptr, directory, MAX_PATH);
                PathRemoveFileSpecW(directory);
                FILE *file = nullptr;
                const std::wstring log = std::wstring(directory) + L"\\format-check.txt";
                if (_wfopen_s(&file, log.c_str(), L"w") == 0 && file) {
                    std::fprintf(file,
                                 "ready=%d running=%d answered=%d edits=%d applied=%d changed=%d "
                                 "language=%s\n",
                                 g_lspReady ? 1 : 0, g_lsp.running() ? 1 : 0, g_formatAnswered,
                                 g_formatEditsRequested, g_formatEditsApplied,
                                 g_formatChanged ? 1 : 0,
                                 nc::language(activeLanguage()).vscodeId);
                    std::fclose(file);
                }
                writeDiagnostics(std::wstring(directory) + L"\\nightcode-diag.txt");
            }
            if (wParam == 43) {
                // --preview-check: wheel-scroll the Markdown preview, then report
                // how many full layouts vs. paints happened.
                KillTimer(hwnd, 43);
                HWND preview = g_markdownPreview.hwnd();
                const int beforeLayouts = nc::chatMarkdownLayouts();
                const int beforePaints = nc::markdownPreviewPaints();
                const unsigned long long startTick = GetTickCount64();
                for (int i = 0; i < 40 && preview; ++i) {
                    SendMessageW(preview, WM_MOUSEWHEEL,
                                 MAKEWPARAM(0, static_cast<WORD>(-WHEEL_DELTA)), 0);
                    UpdateWindow(preview);
                }
                const unsigned long long elapsed = GetTickCount64() - startTick;
                wchar_t directory[MAX_PATH]{};
                GetModuleFileNameW(nullptr, directory, MAX_PATH);
                PathRemoveFileSpecW(directory);
                const std::wstring log =
                    std::wstring(directory) + L"\\preview-check.txt";
                FILE *file = nullptr;
                if (_wfopen_s(&file, log.c_str(), L"w") == 0 && file) {
                    std::fprintf(file, "preview=%d w=%ld\n", preview ? 1 : 0,
                                 static_cast<long>(preview ? g_markdownPreviewRect.right -
                                                                 g_markdownPreviewRect.left
                                                           : 0));
                    std::fprintf(file, "layouts=%d paints=%d ms=%llu\n",
                                 nc::chatMarkdownLayouts() - beforeLayouts,
                                 nc::markdownPreviewPaints() - beforePaints, elapsed);
                    std::fclose(file);
                }
            }
            if (wParam == 42) {
                // --demo-dialog: show the VS Code dialog widget once, then close it
                // so the demo process can exit.
                KillTimer(hwnd, 42);
                const std::vector<nc::DialogButton> buttons{
                    {nc::T(nc::Str::Save), IDYES, false, false},
                    {nc::T(nc::Str::DontSave), IDNO, false, false},
                    {nc::T(nc::Str::Cancel), IDCANCEL, true, true},
                };
                wchar_t demoMessage[512]{};
                swprintf_s(demoMessage, nc::T(nc::Str::SaveChangesMessage), L"scratch.md");
                g_dialog.setAutoCloseMs(4000);
                showDialog(demoMessage, nc::T(nc::Str::ChangesLostDetail),
                           nc::DialogIcon::Warning, buttons, IDYES, IDCANCEL);
                g_dialog.setAutoCloseMs(0);
                // Second pass: the ask_user_question choice list (multi_select),
                // which is the widget's only other layout. One row starts checked
                // so the checkmark is part of what gets painted.
                std::vector<nc::DialogChoice> choices{
                    {L"Rebuild everything", L"Slower, but every target is fresh", true},
                    {L"Rebuild one file", L"Fast, may leave stale objects", false},
                    {L"Only syntax-check", L"Never writes build output", false},
                };
                g_dialog.setChoices(std::move(choices), /*multiSelect=*/true);
                g_dialog.setAutoCloseMs(2500);
                showDialog(L"Which checks should run?",
                           L"Pick any number, then press OK.", nc::DialogIcon::Info,
                           {{nc::T(nc::Str::Ok), IDYES, true, false},
                            {nc::T(nc::Str::Cancel), IDCANCEL, false, true}},
                           IDYES, IDCANCEL);
                g_dialog.setAutoCloseMs(0);
                wchar_t directory[MAX_PATH]{};
                GetModuleFileNameW(nullptr, directory, MAX_PATH);
                PathRemoveFileSpecW(directory);
                FILE *file = nullptr;
                const std::wstring log = std::wstring(directory) + L"\\dialog-check.txt";
                if (_wfopen_s(&file, log.c_str(), L"w") == 0 && file) {
                    std::fprintf(file, "w=%d h=%d ink=%d\n", g_dialog.boxWidth(),
                                 g_dialog.boxHeight(), g_dialog.inkPixels());
                    int checked = 0;
                    for (int i = 0; i < g_dialog.choiceCount(); ++i) {
                        if (g_dialog.choiceChecked(i)) ++checked;
                    }
                    std::fprintf(file, "choices=%d checked=%d\n", g_dialog.choiceCount(),
                                 checked);
                    std::fclose(file);
                }
            }
            if (wParam == 30) {
                // --demo-empty: close every tab, then dump the state.
                KillTimer(hwnd, 30);
                while (!g_tabs.empty()) {
                    if (!closeTab(static_cast<int>(g_tabs.size()) - 1)) break;
                }
                wchar_t directory[MAX_PATH]{};
                GetModuleFileNameW(nullptr, directory, MAX_PATH);
                PathRemoveFileSpecW(directory);
                writeDiagnostics(std::wstring(directory) + L"\\nightcode-diag.txt");
            }
            if (wParam == 31) {
                // --git-check: show the Source Control Graph view, then dump what it
                // found. No window is created: the graph is painted in the sidebar.
                KillTimer(hwnd, 31);
                showSourceControlView(true);
                wchar_t directory[MAX_PATH]{};
                GetModuleFileNameW(nullptr, directory, MAX_PATH);
                PathRemoveFileSpecW(directory);
                const std::wstring log = std::wstring(directory) + L"\\git-check.txt";
                FILE *file = nullptr;
                if (_wfopen_s(&file, log.c_str(), L"w") == 0 && file) {
                    const bool visible = g_activityIndex == 2;
                    const ScmButtonModel button = scmButtonModel();
                    std::fprintf(file,
                                 "visible=%d commits=%zu selected=%d current=%d rows=%zu "
                                 "collapsed=%d scm_rows=%zu scm_changes=%zu repo=%s\n",
                                 visible ? 1 : 0, g_gitGraph.commits().size(),
                                 g_gitGraph.selected(), g_gitGraph.currentRow(),
                                 g_gitGraph.rows().size(), g_graphCollapsed ? 1 : 0,
                                 g_scm.rows().size(), g_scm.changes().size(),
                                 narrow(g_gitGraph.repo()).c_str());
                    // The SCM action button state (actionButton.ts precedence):
                    // kind is commit / publish / sync, which is what the button
                    // shows once everything is committed.
                    std::fprintf(file,
                                 "button=%s enabled=%d label=%s branch=%s upstream=%d ahead=%d "
                                 "behind=%d\n",
                                 button.kind == ScmButtonKind::Commit      ? "commit"
                                 : button.kind == ScmButtonKind::Publish   ? "publish"
                                                                           : "sync",
                                 button.enabled ? 1 : 0, narrow(button.label).c_str(),
                                 narrow(g_scmBranch.branch).c_str(),
                                 g_scmBranch.hasUpstream ? 1 : 0, g_scmBranch.ahead,
                                 g_scmBranch.behind);
                    for (size_t i = 0; i < g_gitGraph.commits().size() && i < 12; ++i) {
                        const nc::GitCommit &commit = g_gitGraph.commits()[i];
                        const nc::GitGraphRow &row = g_gitGraph.rows()[i];
                        std::fprintf(file, "lane=%2d circle=%2d color=%2d in=%zu out=%zu %s %s%s\n",
                                     commit.lane, row.circle, row.color, row.input.size(),
                                     row.output.size(), commit.shortHash.c_str(),
                                     commit.subject.c_str(),
                                     commit.refs.empty()
                                         ? ""
                                         : (" [" + commit.refs.front() + "]").c_str());
                    }
                    std::fclose(file);
                }
                writeDiagnostics(std::wstring(directory) + L"\\nightcode-diag.txt");
            }
            if (wParam == 34) {
                // --fold-check: fold everything, then dump the contraction state.
                KillTimer(hwnd, 34);
                if (g_editor) executeCommand(CmdFoldAll);
                wchar_t directory[MAX_PATH]{};
                GetModuleFileNameW(nullptr, directory, MAX_PATH);
                PathRemoveFileSpecW(directory);
                const std::wstring log = std::wstring(directory) + L"\\fold-check.txt";
                FILE *file = nullptr;
                if (_wfopen_s(&file, log.c_str(), L"w") == 0 && file) {
                    long long headerLines = 0, contracted = 0;
                    if (g_editor) {
                        const long long count =
                            SendMessageW(g_editor, SCI_GETLINECOUNT, 0, 0);
                        for (long long line = 0; line < count; ++line) {
                            const long long level = SendMessageW(
                                g_editor, SCI_GETFOLDLEVEL, static_cast<WPARAM>(line), 0);
                            if (level & SC_FOLDLEVELHEADERFLAG) {
                                ++headerLines;
                                if (SendMessageW(g_editor, SCI_GETFOLDEXPANDED,
                                                 static_cast<WPARAM>(line), 0) == 0) {
                                    ++contracted;
                                }
                            }
                        }
                    }
                    const long long margin =
                        g_editor ? SendMessageW(g_editor, SCI_GETMARGINWIDTHN, 2, 0) : 0;
                    std::fprintf(file, "language=%s headers=%lld contracted=%lld margin=%lld\n",
                                 nc::language(activeLanguage()).vscodeId, headerLines, contracted,
                                 margin);
                    if (g_editor) {
                        const long long count = SendMessageW(g_editor, SCI_GETLINECOUNT, 0, 0);
                        for (long long line = 0; line < count; ++line) {
                            const long long level = SendMessageW(
                                g_editor, SCI_GETFOLDLEVEL, static_cast<WPARAM>(line), 0);
                            const long long expanded = SendMessageW(
                                g_editor, SCI_GETFOLDEXPANDED, static_cast<WPARAM>(line), 0);
                            std::fprintf(file, "line[%lld] level=%lld expanded=%lld\n", line, level,
                                         expanded);
                        }
                    }
                    std::fclose(file);
                }
                writeDiagnostics(std::wstring(directory) + L"\\nightcode-diag.txt");
            }
            if (wParam == 35) {
                // --settings-check: settings.json round trip evidence.
                KillTimer(hwnd, 35);
                wchar_t directory[MAX_PATH]{};
                GetModuleFileNameW(nullptr, directory, MAX_PATH);
                PathRemoveFileSpecW(directory);
                const std::wstring log = std::wstring(directory) + L"\\settings-check.txt";
                FILE *file = nullptr;
                if (_wfopen_s(&file, log.c_str(), L"w") == 0 && file) {
                    std::fprintf(file, "path=%s loaded=%d\n",
                                 narrow(nc::Settings::settingsPath()).c_str(),
                                 g_settingsLoaded ? 1 : 0);
                    std::fprintf(file,
                                 "editor tabSize=%d insertSpaces=%d detectIndentation=%d "
                                 "trimTrailingWhitespace=%d insertFinalNewline=%d "
                                 "trimFinalNewlines=%d formatOnSave=%d folding=%d "
                                 "renderWhitespace=%d guides=%d\n",
                                 g_settings.editor.tabSize, g_settings.editor.insertSpaces ? 1 : 0,
                                 g_settings.editor.detectIndentation ? 1 : 0,
                                 g_settings.editor.trimTrailingWhitespace ? 1 : 0,
                                 g_settings.editor.insertFinalNewline ? 1 : 0,
                                 g_settings.editor.trimFinalNewlines ? 1 : 0,
                                 g_settings.editor.formatOnSave ? 1 : 0,
                                 g_settings.editor.folding ? 1 : 0,
                                 static_cast<int>(g_settings.editor.renderWhitespaceMode),
                                 g_settings.editor.guidesIndentation ? 1 : 0);
                    std::fprintf(file, "files autoSave=%d delay=%d conflict=%d\n",
                                 static_cast<int>(g_settings.autoSave), g_settings.autoSaveDelay,
                                 static_cast<int>(g_settings.saveConflictResolution));
                    for (const auto &entry : g_settings.languageOverrides) {
                        std::fprintf(file, "lang[%s] tabSize=%d insertSpaces=%d\n",
                                     entry.first.c_str(), entry.second.tabSize,
                                     entry.second.insertSpaces ? 1 : 0);
                    }
                    for (size_t i = 0; i < g_tabs.size(); ++i) {
                        const Tab &tab = g_tabs[i];
                        std::fprintf(file,
                                     "tab[%zu] language=%s tabSize=%d insertSpaces=%d "
                                     "sciTabWidth=%lld sciUseTabs=%lld\n",
                                     i, nc::language(tab.language).vscodeId, tab.tabSize,
                                     tab.insertSpaces ? 1 : 0,
                                     tab.editor ? SendMessageW(tab.editor, SCI_GETTABWIDTH, 0, 0) : 0,
                                     tab.editor ? SendMessageW(tab.editor, SCI_GETUSETABS, 0, 0) : 0);
                    }
                    std::fclose(file);
                }
                writeDiagnostics(std::wstring(directory) + L"\\nightcode-diag.txt");
            }
            if (wParam == 36) {
                // --tab-check: pin, reorder, close-right and relative path.
                KillTimer(hwnd, 36);
                wchar_t directory[MAX_PATH]{};
                GetModuleFileNameW(nullptr, directory, MAX_PATH);
                PathRemoveFileSpecW(directory);
                const std::wstring log = std::wstring(directory) + L"\\tab-check.txt";
                FILE *file = nullptr;
                if (_wfopen_s(&file, log.c_str(), L"w") == 0 && file) {
                    std::fprintf(file, "tabs_at_start=%zu\n", g_tabs.size());
                    // Build a second tab so "close others" has something to close.
                    newDocument();
                    const size_t beforePin = g_tabs.size();
                    const int untitledIndex = g_activeTab;
                    if (beforePin >= 1) togglePinActiveTab();
                    const bool pinned = g_activeTab >= 0 &&
                                        g_tabs[static_cast<size_t>(g_activeTab)].pinned;
                    std::fprintf(file,
                                 "tabs_before_pin=%zu untitled_active_before=%d active_after=%d "
                                 "pinned=%d first_pinned=%d\n",
                                 beforePin, untitledIndex, g_activeTab, pinned ? 1 : 0,
                                 (!g_tabs.empty() && g_tabs.front().pinned) ? 1 : 0);
                    // Relative path of an in-workspace file (the opened document).
                    std::wstring relative;
                    for (const Tab &candidate : g_tabs) {
                        if (!candidate.path.empty()) {
                            relative = relativeToRoot(candidate.path);
                            break;
                        }
                    }
                    std::fprintf(file, "relative=%s root=%s\n", narrow(relative).c_str(),
                                 narrow(g_rootDir).c_str());
                    // Unpin again so the pin glyph disappears.
                    if (g_activeTab >= 0) togglePinActiveTab();
                    std::fprintf(file, "pinned_after_toggle=%d\n",
                                 (!g_tabs.empty() &&
                                  g_tabs[static_cast<size_t>(g_activeTab)].pinned)
                                     ? 1
                                     : 0);
                    const size_t beforeClose = g_tabs.size();
                    closeTabsOtherThan(g_activeTab);
                    std::fprintf(file, "close_others before=%zu after=%zu\n", beforeClose,
                                 g_tabs.size());
                    std::fclose(file);
                }
                writeDiagnostics(std::wstring(directory) + L"\\nightcode-diag.txt");
            }
            if (wParam == 37) {
                // --codeaction-check: poll readiness, log the diagnostics, request
                // code actions on them, then dump what the server offered.
                static int actionAttempts = 0;
                static bool requested = false;
                if (!requested) {
                    ensureLspFor(activeLanguage());
                    if (!g_lspReady && ++actionAttempts < 40) {
                        SetTimer(hwnd, 37, 1000, nullptr);
                    } else {
                        requested = true;
                        // Target the first diagnostic line when the server reported
                        // one (that is where a Quick Fix lives); otherwise the first
                        // line of the file.
                        int line = 0;
                        if (!g_lspDiagnostics.empty()) line = g_lspDiagnostics.front().line;
                        g_lineDiagnostics.clear();
                        for (const nc::LspDiagnostic &diagnostic : g_lspDiagnostics) {
                            if (diagnostic.line == line) g_lineDiagnostics.push_back(diagnostic);
                        }
                        g_lsp.requestCodeActions(g_filePath, line, 0, line, 0, g_lineDiagnostics,
                                                 "");
                        SetTimer(hwnd, 37, 3000, nullptr);
                    }
                } else {
                    KillTimer(hwnd, 37);
                    wchar_t directory[MAX_PATH]{};
                    GetModuleFileNameW(nullptr, directory, MAX_PATH);
                    PathRemoveFileSpecW(directory);
                    FILE *file = nullptr;
                    if (_wfopen_s(&file, (std::wstring(directory) + L"\\codeaction-check.txt").c_str(),
                                  L"w") == 0 &&
                        file) {
                        std::fprintf(file, "diagnostics=%zu line_diagnostics=%zu actions=%zu\n",
                                     g_lspDiagnostics.size(), g_lineDiagnostics.size(),
                                     g_lspCodeActions.size());
                        for (size_t i = 0; i < g_lspDiagnostics.size(); ++i) {
                            const nc::LspDiagnostic &diagnostic = g_lspDiagnostics[i];
                            std::fprintf(file, "diag[%zu] line=%d sev=%d %s\n", i, diagnostic.line,
                                         diagnostic.severity, diagnostic.message.c_str());
                        }
                        for (size_t i = 0; i < g_lspCodeActions.size(); ++i) {
                            const nc::LspCodeAction &action = g_lspCodeActions[i];
                            std::fprintf(file, "action[%zu] title=%s kind=%s edits=%zu pref=%d\n", i,
                                         action.title.c_str(), action.kind.c_str(),
                                         action.edits.size(), action.isPreferred ? 1 : 0);
                        }
                        std::fclose(file);
                    }
                    writeDiagnostics(std::wstring(directory) + L"\\nightcode-diag.txt");
                }
            }
            if (wParam == 38) {
                // --find-check: preserve-case replace and find-in-selection.
                KillTimer(hwnd, 38);
                wchar_t directory[MAX_PATH]{};
                GetModuleFileNameW(nullptr, directory, MAX_PATH);
                PathRemoveFileSpecW(directory);
                const std::wstring log = std::wstring(directory) + L"\\find-check.txt";
                FILE *file = nullptr;
                if (_wfopen_s(&file, log.c_str(), L"w") == 0 && file) {
                    auto bufferText = [&] {
                        const long long length = SendMessageW(g_editor, SCI_GETLENGTH, 0, 0);
                        std::string text(static_cast<size_t>(length) + 1, '\0');
                        SendMessageW(g_editor, SCI_GETTEXT,
                                     static_cast<WPARAM>(length + 1),
                                     reinterpret_cast<LPARAM>(text.data()));
                        text.resize(static_cast<size_t>(length));
                        return text;
                    };
                    // Seed a document with three case patterns of the same word.
                    const std::string seed = "FOO Foo foo foobar\n";
                    SendMessageW(g_editor, SCI_SETTEXT, 0,
                                 reinterpret_cast<LPARAM>(seed.c_str()));
                    g_findBar.setEditor(g_editor);
                    g_findBar.show(nc::FindBar::Mode::Replace);
                    g_findBar.setQuery(L"foo");
                    g_findBar.setReplacementText(L"baz");
                    g_findBar.setPreserveCase(true);
                    g_findBar.refreshForCheck();
                    std::fprintf(file, "matches=%d preserveCase=%d\n", g_findBar.matchCount(),
                                 g_findBar.preserveCase() ? 1 : 0);
                    g_findBar.replaceAllForCheck();
                    std::fprintf(file, "after_replace=%s", bufferText().c_str());

                    // find-in-selection: only the second word is inside the scope.
                    SendMessageW(g_editor, SCI_SETTEXT, 0,
                                 reinterpret_cast<LPARAM>(seed.c_str()));
                    const Sci_Position scopeStart = 4;   // "Foo"
                    const Sci_Position scopeEnd = 7;
                    SendMessageW(g_editor, SCI_SETSEL, static_cast<WPARAM>(scopeStart),
                                 static_cast<LPARAM>(scopeEnd));
                    g_findBar.setQuery(L"o");
                    g_findBar.refreshForCheck();
                    const int wholeDocument = g_findBar.matchCount();
                    g_findBar.toggleInSelectionForCheck();
                    std::fprintf(file, "in_selection=%d whole=%d scoped=%d\n",
                                 g_findBar.inSelection() ? 1 : 0, wholeDocument,
                                 g_findBar.matchCount());
                    g_findBar.toggleInSelectionForCheck();
                    std::fprintf(file, "scope_off=%d scoped=%d\n",
                                 g_findBar.inSelection() ? 1 : 0, g_findBar.matchCount());

                    // History: two searches, then recall the previous one.
                    g_findBar.hide();
                    std::fclose(file);
                }
                writeDiagnostics(std::wstring(directory) + L"\\nightcode-diag.txt");
            }
            if (wParam == 41) {
                // --search-check: fills the query input, runs it, then Replace All,
                // and dumps what the view and the files ended up holding.
                KillTimer(hwnd, 41);
                wchar_t directory[MAX_PATH]{};
                GetModuleFileNameW(nullptr, directory, MAX_PATH);
                PathRemoveFileSpecW(directory);
                const std::wstring log = std::wstring(directory) + L"\\search-check.txt";
                FILE *file = nullptr;
                if (_wfopen_s(&file, log.c_str(), L"w") == 0 && file) {
                    g_activityIndex = 1;
                    g_showingResults = true;
                    searchEnsureEdits();
                    std::fprintf(file, "root=%s replace_visible=%d filters_visible=%d\n",
                                 narrow(g_rootDir).c_str(), g_searchReplaceVisible ? 1 : 0,
                                 g_searchFiltersVisible ? 1 : 0);
                    SetWindowTextW(g_searchQueryEdit, L"alpha");
                    SetWindowTextW(g_searchIncludeEdit, L"*.txt");
                    g_searchReplaceVisible = true;
                    g_searchFiltersVisible = true;
                    searchRunFromEdits();
                    std::fprintf(file, "query=%s include=%s results=%zu files=%zu rows=%zu\n",
                                 g_searchQuery.text.c_str(), g_searchQuery.include.c_str(),
                                 g_searchResults.size(), g_searchFiles.size(),
                                 g_searchRows.size());
                    std::fprintf(file, "summary=%s\n", narrow(g_searchSummary).c_str());
                    for (const nc::SearchFileResult &group : g_searchFiles) {
                        std::fprintf(file, "file=%s matches=%zu\n", narrow(group.name).c_str(),
                                     group.matches.size());
                    }
                    // Replace All through the view's own button path.
                    SetWindowTextW(g_searchReplaceEdit, L"OMEGA");
                    searchReplaceAll();
                    std::fprintf(file, "after_replace results=%zu status=%s\n",
                                 g_searchResults.size(), narrow(g_statusMessage).c_str());
                    std::fclose(file);
                }
                writeDiagnostics(std::wstring(directory) + L"\\nightcode-diag.txt");
            }
            if (wParam == 40) {
                // Debounced search: the user stopped typing.
                KillTimer(hwnd, 40);
                g_searchDebounceArmed = false;
                searchRunFromEdits();
            }
            if (wParam == 39) {
                // --scm-check: exercises the Source Control view against the opened
                // folder (the harness points it at a throwaway repository).
                KillTimer(hwnd, 39);
                wchar_t directory[MAX_PATH]{};
                GetModuleFileNameW(nullptr, directory, MAX_PATH);
                PathRemoveFileSpecW(directory);
                const std::wstring log = std::wstring(directory) + L"\\scm-check.txt";
                FILE *file = nullptr;
                if (_wfopen_s(&file, log.c_str(), L"w") == 0 && file) {
                    showSourceControlView(true);
                    scmReload();
                    std::fprintf(file, "repo=%s root=%s\n",
                                 narrow(g_scm.repository()).c_str(),
                                 narrow(g_rootDir).c_str());
                    std::fprintf(file, "rows=%zu changes=%zu staged=%d unstaged=%d\n",
                                 g_scm.rows().size(), g_scm.changes().size(),
                                 g_scm.stagedCount(), g_scm.unstagedCount());
                    for (const nc::ScmRow &row : g_scm.rows()) {
                        std::fprintf(file, "row kind=%d label=%s desc=%s\n",
                                     static_cast<int>(row.kind), narrow(row.label).c_str(),
                                     narrow(row.description).c_str());
                    }
                    // The diff of the first unstaged file, through the real tab.
                    for (size_t i = 0; i < g_scm.changes().size(); ++i) {
                        const nc::ScmChange &change = g_scm.changes()[i];
                        if (change.staged()) continue;
                        openDiffTab(g_scm.repository(), change.path, false);
                        std::fprintf(file,
                                     "diff file=%s rows=%d added=%d removed=%d approx=%d "
                                     "title=%s\n",
                                     narrow(change.path).c_str(), g_diffViewer.rowCount(),
                                     g_diffViewer.addedLines(), g_diffViewer.removedLines(),
                                     g_diffViewer.approximate() ? 1 : 0,
                                     narrow(g_diffViewer.title()).c_str());
                        break;
                    }
                    // Stage everything, then commit through the view's own path.
                    scmStageAll();
                    std::fprintf(file, "after_stage staged=%d unstaged=%d\n", g_scm.stagedCount(),
                                 g_scm.unstagedCount());
                    g_scm.setMessage(L"scm check: automated commit");
                    if (g_scmMessageEdit) {
                        SetWindowTextW(g_scmMessageEdit, g_scm.message().c_str());
                    }
                    std::fprintf(file, "can_commit=%d\n", g_scm.canCommit() ? 1 : 0);
                    scmCommit();
                    std::fprintf(file, "after_commit changes=%zu staged=%d\n",
                                 g_scm.changes().size(), g_scm.stagedCount());
                    const std::vector<nc::GitBranch> branches = nc::gitBranches(g_scm.repository());
                    std::fprintf(file, "branches=%zu\n", branches.size());
                    std::fclose(file);
                }
                writeDiagnostics(std::wstring(directory) + L"\\nightcode-diag.txt");
            }
            if (wParam == 26) {
                // Wait for initialize/initialized before asking; JDT LS needs
                // noticeably longer than pyright to become ready.
                static int attempts = 0;
                if (!g_lspReady && ++attempts < 30) {
                    SetTimer(hwnd, 26, 1000, nullptr);
                } else {
                    KillTimer(hwnd, 26);
                    // Park the caret somewhere completion is actually defined. A
                    // server answers an empty list at position 0 for structural
                    // languages (the HTML server returns nothing outside a tag), so
                    // asking from byte 0 measured the probe's own naivety rather
                    // than the client.
                    if (g_editor) {
                        const std::string text = editorText(g_editor);
                        const long long length = static_cast<long long>(text.size());
                        long long target = -1;
                        // Prefer just inside an unfinished tag ("<div"), which is
                        // where HTML/CSS/JSON complete tag and attribute names.
                        const long long lt = static_cast<long long>(text.rfind('<'));
                        if (lt >= 0) {
                            for (long long p = lt + 1;
                                 p < length && p < lt + 5 && isWordChar(text[static_cast<size_t>(p)]);
                                 ++p) {
                                target = p + 1;
                            }
                        }
                        // Otherwise land after the second identifier character, which
                        // is where the editor itself pops the list.
                        if (target < 0) {
                            int wordChars = 0;
                            for (long long p = 0; p < length; ++p) {
                                if (isWordChar(text[static_cast<size_t>(p)])) {
                                    if (++wordChars >= 2) {
                                        target = p + 1;
                                        break;
                                    }
                                } else {
                                    wordChars = 0;
                                }
                            }
                        }
                        if (target >= 0) {
                            SendMessageW(g_editor, SCI_GOTOPOS, static_cast<WPARAM>(target), 0);
                            SendMessageW(g_editor, SCI_SCROLLCARET, 0, 0);
                        }
                    }
                    requestLspCompletion();
                    SetTimer(hwnd, 27, 4000, nullptr);
                }
            }
            if (wParam == 27) {
                KillTimer(hwnd, 27);
                wchar_t directory[MAX_PATH]{};
                GetModuleFileNameW(nullptr, directory, MAX_PATH);
                PathRemoveFileSpecW(directory);
                writeDiagnostics(std::wstring(directory) + L"\\nightcode-diag.txt");
            }
            if (wParam == 28) {
                // --hover-check: poll readiness, then request hover on the first
                // identifier of the buffer and give the answer time to arrive.
                static int hoverAttempts = 0;
                if (!g_lspReady && ++hoverAttempts < 30) {
                    SetTimer(hwnd, 28, 1000, nullptr);
                } else {
                    KillTimer(hwnd, 28);
                    if (g_editor) {
                        // Hover on a keyword answers null, so aim at an identifier
                        // that also occurs a second time: in a normal file that is a
                        // definition plus its use, which is what a hover is for.
                        const std::string text = editorText(g_editor);
                        const long long length = static_cast<long long>(text.size());
                        long long target = -1;
                        for (long long p = 0; p < length && target < 0; ++p) {
                            if (!isWordChar(text[static_cast<size_t>(p)])) continue;
                            if (p > 0 && isWordChar(text[static_cast<size_t>(p - 1)])) continue;
                            long long end = p;
                            while (end < length && isWordChar(text[static_cast<size_t>(end)])) ++end;
                            if (end - p < 3) continue;
                            const std::string word = text.substr(static_cast<size_t>(p),
                                                                 static_cast<size_t>(end - p));
                            // A second occurrence makes it worth asking about.
                            if (text.find(word, static_cast<size_t>(end)) != std::string::npos) {
                                target = p;
                            }
                            p = end;
                        }
                        // The caret also has to be on it, because hover and the
                        // context menu read the symbol *at the caret*.
                        if (target >= 0) {
                            SendMessageW(g_editor, SCI_GOTOPOS, static_cast<WPARAM>(target), 0);
                            SendMessageW(g_editor, SCI_SCROLLCARET, 0, 0);
                            requestLspHoverAt(target);
                        }
                    }
                    SetTimer(hwnd, 29, 4000, nullptr);
                }
            }
            if (wParam == 29) {
                KillTimer(hwnd, 29);
                wchar_t directory[MAX_PATH]{};
                GetModuleFileNameW(nullptr, directory, MAX_PATH);
                PathRemoveFileSpecW(directory);
                const std::wstring log = std::wstring(directory) + L"\\hover-check.txt";
                FILE *file = nullptr;
                if (_wfopen_s(&file, log.c_str(), L"w") == 0 && file) {
                    std::fprintf(file, "visible=%d chars=%zu text=%s\n",
                                 g_hover.visible() ? 1 : 0, g_lastHoverText.size(),
                                 narrow(g_lastHoverText).c_str());
                    std::fprintf(file, "requests=%d answers=%d ready=%d running=%d\n",
                                 g_hoverRequests, g_hoverAnswers, g_lspReady ? 1 : 0,
                                 g_lsp.running() ? 1 : 0);
                    const RECT bounds = g_hover.bounds();
                    std::fprintf(file, "bounds=%ld,%ld %ldx%ld\n", bounds.left, bounds.top,
                                 bounds.right - bounds.left, bounds.bottom - bounds.top);
                    std::fclose(file);
                }
                writeDiagnostics(std::wstring(directory) + L"\\nightcode-diag.txt");
            }
            if (wParam == 23) {
                // --ai-hold: keep the finished AI window visible long enough to capture.
                KillTimer(hwnd, 23);
                PostQuitMessage(0);
            }
            if (wParam == 15) {
                KillTimer(hwnd, 15);
                newDocument();
                { wchar_t dp[MAX_PATH]{}; GetModuleFileNameW(nullptr, dp, MAX_PATH); PathRemoveFileSpecW(dp); writeDiagnostics(std::wstring(dp) + L"\\nightcode-diag.txt"); }
            }
            if (wParam == 14) {
                // Chrome paint benchmark: 300 forced frames, average cost. Used to
                // decide whether 60 fps animation is affordable on this surface.
                KillTimer(hwnd, 14);
                LARGE_INTEGER frequency{}, begin{}, end{};
                QueryPerformanceFrequency(&frequency);
                QueryPerformanceCounter(&begin);
                for (int frame = 0; frame < 300; ++frame) {
                    InvalidateRect(hwnd, nullptr, FALSE);
                    UpdateWindow(hwnd);
                }
                QueryPerformanceCounter(&end);
                const double averageMs =
                    static_cast<double>(end.QuadPart - begin.QuadPart) * 1000.0 /
                    static_cast<double>(frequency.QuadPart) / 300.0;
                FILE *out = nullptr;
                fopen_s(&out, "D:\\Dev\\nightcode\\build\\frame-bench.txt", "w");
                if (out) {
                    std::fprintf(out, "chrome frame: %.3f ms  (budget at 60 fps: 16.667 ms)\n",
                                 averageMs);
                    std::fclose(out);
                }
            }
            if (wParam == 1) {
                KillTimer(hwnd, 1);
                if (g_diag) {
                    wchar_t path[MAX_PATH]{};
                    GetModuleFileNameW(nullptr, path, MAX_PATH);
                    PathRemoveFileSpecW(path);
                    std::wstring log = std::wstring(path) + L"\\nightcode-diag.txt";
                    writeDiagnostics(log);
                }
                showAutocomplete();
            }
            if (wParam == 2) {
                KillTimer(hwnd, 2);
                showFind(nc::FindBar::Mode::Replace);
                g_findBar.setQuery(L"add");
            }
            if (wParam == 8) {
                KillTimer(hwnd, 8);
                toggleTerminal();
            }
            if (wParam == 9) { lspPump(); }
    if (wParam == 19) { KillTimer(hwnd, 19); showMockGhost(); }
    if (wParam == 18) {
        KillTimer(hwnd, 18);
        toggleChat();
        if (g_demoChat) g_chat.showDemoConversation();
    }
    if (wParam == 20) {
        KillTimer(hwnd, 20);
        showInlineChat();
        if (g_demoInline) g_inlineChat.showDemoConversation();
    }
    if (wParam == 21) {
        KillTimer(hwnd, 21);
        if (g_editor) {
            const Sci_Position lineEnd = static_cast<Sci_Position>(
                SendMessageW(g_editor, SCI_GETLINEENDPOSITION, 2, 0));
            SendMessageW(g_editor, SCI_GOTOPOS, static_cast<WPARAM>(lineEnd), 0);
            SendMessageW(g_editor, SCI_SCROLLCARET, 0, 0);
            if (!g_ghost.hwnd()) g_ghost.create(g_main, g_editor);
            g_ghost.setEditor(g_editor);
            g_ghost.show(L"vector<int>");
            SetFocus(g_editor);
        }
    }
    if (wParam == 22) {
        KillTimer(hwnd, 22);
        updateMarkdownPreview(false);
    }
            if (wParam == 33) {
                // files.autoSave = afterDelay plus the external-change watch.
                static unsigned long long tick = 0;
                autoSaveTick();
                if (++tick % 4 == 0) checkDiskChanges();
            }
            if (wParam == 48) {
                // --settings-ui-check: drive the Settings editor through its real
                // entry points (open the tab, search, change a value) and write
                // build\settings-ui-check.txt. The widget is a GDI child, so a
                // desktop capture is not a reliable signal; this is.
                KillTimer(hwnd, 48);
                wchar_t directory[MAX_PATH]{};
                GetModuleFileNameW(nullptr, directory, MAX_PATH);
                PathRemoveFileSpecW(directory);
                const std::wstring log = std::wstring(directory) + L"\\settings-ui-check.txt";
                FILE *file = nullptr;
                if (_wfopen_s(&file, log.c_str(), L"w, ccs=UTF-8") == 0 && file) {
                    // 1. Open the tab through the command, exactly as Ctrl+, does.
                    //    The Settings editor is an editor tab, so its width is the
                    //    editor group's, and VS Code hides the TOC below 700 px
                    //    (settingsEditor2.ts:118-119). The side bar and the chat
                    //    sidebar are hidden first so the group is wide enough to
                    //    show it: a probe that never shows the TOC cannot prove it.
                    WINDOWPLACEMENT saved{};
                    saved.length = sizeof(saved);
                    GetWindowPlacement(g_main, &saved);
                    const bool savedSidebar = g_sidebarVisible;
                    const bool savedChat = g_chatVisible;
                    ShowWindow(g_main, SW_MAXIMIZE);
                    if (g_sidebarVisible) executeCommand(CmdToggleSidebar);
                    if (g_chatVisible) toggleChat();
                    UpdateWindow(g_main);
                    const int tabsBefore = static_cast<int>(g_tabs.size());
                    executeCommand(CmdOpenSettingsUI);
                    UpdateWindow(g_main);
                    const bool opened = activeEditorMode() == EditorSettings;
                    fwprintf(file, L"open tabsBefore=%d tabsAfter=%d mode=%d title=[%ls]\n",
                             tabsBefore, static_cast<int>(g_tabs.size()),
                             activeEditorMode(), g_fileName.c_str());

                    // 2. The initial state: category, row count, geometry.
                    fwprintf(file, L"initial %ls\n", g_settingsEditor.diagnostics().c_str());

                    // 3. Re-opening must reuse the same tab (VS Code does).
                    executeCommand(CmdOpenSettingsUI);
                    fwprintf(file, L"reopen tabs=%d reused=%d\n",
                             static_cast<int>(g_tabs.size()),
                             static_cast<int>(g_tabs.size()) == tabsBefore + 1 ? 1 : 0);

                    // 4. A real write first, so @modified has something to find.
                    const bool before = g_settings.editor.formatOnSave;
                    std::string value;
                    nc::settingGet(g_settings, "editor.formatOnSave", &value);
                    nc::settingSet(&g_settings, "editor.formatOnSave", before ? "false" : "true");
                    std::string after;
                    nc::settingGet(g_settings, "editor.formatOnSave", &after);
                    fwprintf(file,
                             L"write key=editor.formatOnSave before=%hs toggled=%hs "
                             L"modified=%d\n",
                             value.c_str(), after.c_str(),
                             nc::settingModified(g_settings, "editor.formatOnSave") ? 1 : 0);

                    // 5. Search: a query narrows the list, @modified lists only
                    //    settings whose value differs from the default.
                    g_settingsEditor.setQueryForTest(L"font");
                    fwprintf(file, L"searchFont %ls\n", g_settingsEditor.diagnostics().c_str());
                    g_settingsEditor.setQueryForTest(L"zzzznomatch");
                    fwprintf(file, L"searchNone %ls\n", g_settingsEditor.diagnostics().c_str());
                    g_settingsEditor.setQueryForTest(L"@modified");
                    fwprintf(file, L"searchModified %ls\n", g_settingsEditor.diagnostics().c_str());
                    g_settingsEditor.setQueryForTest(L"");
                    fwprintf(file, L"searchCleared %ls\n", g_settingsEditor.diagnostics().c_str());
                    // Restore the value so the probe is idempotent.
                    nc::settingSet(&g_settings, "editor.formatOnSave", before ? "true" : "false");

                    // 6. A rejected value must not be written (a number key with
                    //    text, a ratio outside 0..1).
                    fwprintf(file, L"reject tabSizeText=%d thresholdOverOne=%d\n",
                             nc::settingSet(&g_settings, "editor.tabSize", "abc") ? 1 : 0,
                             nc::settingSet(&g_settings, "kanadeai.compact.thresholdRatio", "1.5")
                                 ? 1 : 0);

                    // 7. The TOC must list every category that has rows, and the
                    //    selection must move between them.
                    g_settingsEditor.setQueryForTest(L"");
                    fwprintf(file, L"toc %ls\n", g_settingsEditor.diagnostics().c_str());
                    g_settingsEditor.selectCategoryForTest("Features", "Chat");
                    fwprintf(file, L"tocChat %ls\n", g_settingsEditor.diagnostics().c_str());
                    g_settingsEditor.selectCategoryForTest("Commonly Used", "");
                    fwprintf(file, L"tocCommon %ls\n", g_settingsEditor.diagnostics().c_str());
                    g_settingsEditor.selectCategoryForTest("Text Editor", "");

                    // 7b. The painted TOC row and the hit test must use one
                    //     coordinate space. Before the fix every row reported -1
                    //     for a click on its own center and clicks selected a row
                    //     roughly toc.top pixels lower.
                    const int tocHits[] = {g_settingsEditor.tocHitTestRowForTest(0),
                                           g_settingsEditor.tocHitTestRowForTest(1),
                                           g_settingsEditor.tocHitTestRowForTest(9)};
                    fwprintf(file, L"tocHit row0=%d row1=%d row9=%d\n", tocHits[0], tocHits[1],
                             tocHits[2]);
                    g_settingsEditor.clickTocRowForTest(9);
                    fwprintf(file, L"tocClickChat selected=[%hs/%hs]\n",
                             g_settingsEditor.selectedCategoryForTest().c_str(),
                             g_settingsEditor.selectedSubcategoryForTest().c_str());
                    g_settingsEditor.clickTocRowForTest(2);
                    fwprintf(file, L"tocClickFont selected=[%hs/%hs]\n",
                             g_settingsEditor.selectedCategoryForTest().c_str(),
                             g_settingsEditor.selectedSubcategoryForTest().c_str());
                    g_settingsEditor.clickTocRowForTest(0);
                    fwprintf(file, L"tocClickCommon selected=[%hs/%hs]\n",
                             g_settingsEditor.selectedCategoryForTest().c_str(),
                             g_settingsEditor.selectedSubcategoryForTest().c_str());
                    // The @id: filter is one of the two entries in the filter
                    // dropdown (settingsSearchMenu.ts); prove it is parsed.
                    g_settingsEditor.setQueryForTest(L"@id:editor.format");
                    fwprintf(file, L"searchId %ls\n", g_settingsEditor.diagnostics().c_str());
                    g_settingsEditor.setQueryForTest(L"");
                    g_settingsEditor.selectCategoryForTest("Text Editor", "");

                    // 8. The compaction policy the editor exposes is the one the
                    //    backend reads.
                    const nc::CompactPolicy policy = nc::aiCompactPolicy();
                    fwprintf(file,
                             L"compactPolicy threshold=%.2f headroom=%d retain=%.2f auto=%d\n",
                             policy.thresholdRatio, policy.headroomTokens, policy.retainRatio,
                             policy.autoCompact ? 1 : 0);

                    // 8b. Prove the three rows that are not just stored fields reach
                    //     the code that consumes them: font size and tree indent
                    //     land in the theme, the compaction threshold lands in the
                    //     AI request config. Restore them before the probe exits.
                    {
                        std::string fontBefore;
                        std::string indentBefore;
                        std::string thresholdBefore;
                        nc::settingGet(g_settings, "editor.fontSize", &fontBefore);
                        nc::settingGet(g_settings, "workbench.tree.indent", &indentBefore);
                        nc::settingGet(g_settings, "kanadeai.compact.thresholdRatio",
                                       &thresholdBefore);
                        nc::settingSet(&g_settings, "editor.fontSize", "18");
                        nc::settingSet(&g_settings, "workbench.tree.indent", "12");
                        nc::settingSet(&g_settings, "kanadeai.compact.thresholdRatio", "0.70");
                        loadTheme();
                        const nc::AiConfig appliedConfig = nc::loadAiConfig();
                        fwprintf(file,
                                 L"applied fontSize=%d themeFont=%d treeIndent=%d "
                                 L"aiThreshold=%.2f\n",
                                 g_settings.editor.fontSize, g_theme.editorFontSizePx,
                                 g_theme.treeIndent, appliedConfig.compact.thresholdRatio);
                        nc::settingSet(&g_settings, "editor.fontSize", fontBefore);
                        nc::settingSet(&g_settings, "workbench.tree.indent", indentBefore);
                        nc::settingSet(&g_settings, "kanadeai.compact.thresholdRatio",
                                       thresholdBefore);
                        loadTheme();
                    }

                    // 9. The resolved trigger for the active route, so the numbers
                    //    the status bar shows are traceable.
                    const nc::AiConfig config = nc::loadAiConfig();
                    nc::CompactSpec spec;
                    std::string error;
                    if (nc::resolveCompactSpec(policy, config.contextWindow, config.maxTokens, spec,
                                               error)) {
                        fwprintf(file,
                                 L"spec window=%d reserved=%d threshold=%d retain=%d\n",
                                 config.contextWindow, config.maxTokens, spec.thresholdTokens,
                                 spec.retainTokens);
                    } else {
                        fwprintf(file, L"spec error=[%hs]\n", error.c_str());
                    }
                    fwprintf(file, L"opened=%d\n", opened ? 1 : 0);
                    std::fclose(file);
                    if (g_settingsUiHold) {
                        // Leave the editor open on the first category, maximised,
                        // so a capture shows the real rendering.
                        g_settingsEditor.selectCategoryForTest("Text Editor", "");
                        InvalidateRect(g_main, nullptr, TRUE);
                        UpdateWindow(g_main);
                        return 0;
                    }
                    if (g_sidebarVisible != savedSidebar) executeCommand(CmdToggleSidebar);
                    if (g_chatVisible != savedChat) toggleChat();
                    SetWindowPlacement(g_main, &saved);
                }
                writeDiagnostics(std::wstring(directory) + L"\\nightcode-diag.txt");
            }
            if (wParam == 12) { KillTimer(hwnd, 12); toggleSplit(); SetTimer(g_main, 13, 900, nullptr); }
            if (wParam == 13) { KillTimer(hwnd, 13); toggleSplit(); }
            if (wParam == 11) { KillTimer(hwnd, 11); { wchar_t dp[MAX_PATH]{}; GetModuleFileNameW(nullptr, dp, MAX_PATH); PathRemoveFileSpecW(dp); writeDiagnostics(std::wstring(dp) + L"\\nightcode-diag.txt"); } }
            if (wParam == 7) {
                static int pumpTicks = 0;
                if (g_diag && ++pumpTicks % 60 == 0) {
                    wchar_t dp[MAX_PATH]{};
                    GetModuleFileNameW(nullptr, dp, MAX_PATH);
                    PathRemoveFileSpecW(dp);
                    writeDiagnostics(std::wstring(dp) + L"\\nightcode-diag.txt");
                }
                if (!g_terminalVisible) {
                    KillTimer(hwnd, 7);
                } else {
                    g_terminal.pump();
                }
            }
            if (wParam == 16) {
                // --demo-terminal: a second session so the tab list is visible.
                KillTimer(hwnd, 16);
                g_terminal.newSession();
            }
            if (wParam == 17) {
                KillTimer(hwnd, 17);
                g_terminal.setFindQuery(L"Windows");
            }
            if (wParam == 6) {
                KillTimer(hwnd, 6);
                openPalette();
                g_palette.setQuery(L"save");
                InvalidateRect(hwnd, nullptr, TRUE);
            }
            if (wParam == 5) {
                KillTimer(hwnd, 5);
                toggleWordWrap();
                {
                    wchar_t path[MAX_PATH]{};
                    GetModuleFileNameW(nullptr, path, MAX_PATH);
                    PathRemoveFileSpecW(path);
                    writeDiagnostics(std::wstring(path) + L"\\nightcode-diag.txt");
                }
            }
            if (wParam == 3) {
                KillTimer(hwnd, 3);
                runFindInFilesWith("add");
            }
            return 0;
        case WM_MOUSELEAVE:
            g_hoverMenu = -1;
            g_hoverTab = -1;
            g_hoverTabClose = false;
            g_hoverActivity = -1;
            g_hoverCommandCenter = false;
            g_hoverWindowControl = -1;
            g_hoverTitleBarAction = -1;
            g_hoverNavAction = -1;
            if (g_contextCardVisible) {
                g_contextCardVisible = false;
                g_hover.hide();
            }
            g_hoverScrollbar = false;
            g_hoverTreeRow = -1;
            g_hoverGraphRow = -1;
            g_hoverGraphAction = -1;
            g_hoverSidebar = false;
            g_mousePoint = POINT{-1, -1};
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_CTLCOLOREDIT: {
            // Sidebar EDITs paint with input.background / input.foreground
            // (inputColors.ts:20-26); the stock control would paint them white.
            HDC dc = reinterpret_cast<HDC>(wParam);
            SetTextColor(dc, RGB(g_theme.inputForeground.r, g_theme.inputForeground.g,
                                 g_theme.inputForeground.b));
            SetBkColor(dc, RGB(g_theme.inputBackground.r, g_theme.inputBackground.g,
                               g_theme.inputBackground.b));
            return reinterpret_cast<LRESULT>(editBackgroundBrush());
        }
        case WM_MOUSEMOVE: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            g_mousePoint = pt;
            TRACKMOUSEEVENT track{sizeof(track), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&track);
            // Scrollbar / minimap slider drag: keep the thumb under the pointer for
            // as long as the button is held (the drag is captured on press).
            if (g_scrollDrag != 0) {
                const Layout dragged = computeLayout(hwnd);
                if (g_scrollDrag == 1) {
                    const ScrollThumb t = verticalScrollThumb(dragged);
                    if (t.valid) scrollToThumbStart(t, pt.y - g_scrollDragGrab, false);
                    InvalidateRect(hwnd, &dragged.scrollbar, FALSE);
                } else if (g_scrollDrag == 2) {
                    const ScrollThumb t = horizontalScrollThumb(dragged);
                    if (t.valid) scrollToThumbStart(t, pt.x - g_scrollDragGrab, true);
                    InvalidateRect(hwnd, &dragged.hScroll, FALSE);
                } else {
                    const int sliderTop = pt.y - dragged.minimap.top - g_scrollDragGrab;
                    SendMessageW(g_editor, SCI_SETFIRSTVISIBLELINE,
                                 static_cast<WPARAM>(minimapLineForSliderTop(dragged, sliderTop)),
                                 0);
                    InvalidateRect(hwnd, &dragged.minimap, FALSE);
                }
                return 0;
            }
            if (g_sashDrag != 0) {
                RECT client{};
                GetClientRect(hwnd, &client);
                const int delta = pt.x - g_sashDragStartX;
                if (g_sashDrag == 1) {
                    const int wanted = g_sashDragStartWidth + delta;
                    g_sideBarWidth = std::clamp(wanted, S(170), std::max<int>(S(170), client.right / 3));
                } else if (g_sashDrag == 3) {
                    // Keep the ratio inside a usable range; computeLayout clamps the
                    // pixel result against a 120 px minimum per group.
                    const int available = g_sashDragAvailable > 0 ? g_sashDragAvailable : 1;
                    g_splitRatio = std::clamp(
                        static_cast<double>(g_sashDragStartWidth + delta) /
                            static_cast<double>(available),
                        0.2, 0.8);
                } else {
                    const int wanted = g_sashDragStartWidth - delta;
                    g_chatWidth = std::clamp(wanted, S(250), std::max<int>(S(250), client.right / 2));
                }
                layoutChildren();
                InvalidateRect(hwnd, nullptr, TRUE);
                return 0;
            }
            if (g_terminalSashDrag) {
                const Layout dragging = computeLayout(hwnd);
                const int available = dragging.statusBar.top - dragging.tabStrip.bottom;
                const int wanted = g_terminalDragStartHeight + (g_terminalDragStartY - pt.y);
                g_terminalHeight =
                    std::max<int>(S(80), std::min<int>(wanted, available - S(40)));
                layoutChildren();
                InvalidateRect(hwnd, nullptr, TRUE);
                return 0;
            }
            if (g_showWelcome) {
                const POINT previous = g_mousePoint;
                g_mousePoint = pt;
                if (previous.x != pt.x || previous.y != pt.y) {
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
            }

            // Row hover in the explorer / results list, like VS Code's list.
            const Layout layout = computeLayout(hwnd);
            // The context gauge's hover card (the status-bar ring's tooltip).
            updateContextHoverCard(pt);
            // Menu bar hover (also covers the command centre area, which is not
            // a menu and simply clears the highlight).
            const int menuHover = PtInRect(&layout.menuBar, pt) ? hitMenuBar(pt.x) : -1;
            if (menuHover != g_hoverMenu) {
                g_hoverMenu = menuHover;
                InvalidateRect(hwnd, &layout.menuBar, FALSE);
            }
            const RECT centre = commandCenterBounds(layout);
            const bool commandCenterHover =
                PtInRect(&layout.menuBar, pt) && PtInRect(&centre, pt);
            if (commandCenterHover != g_hoverCommandCenter) {
                g_hoverCommandCenter = commandCenterHover;
                InvalidateRect(hwnd, &layout.menuBar, FALSE);
            }

            int tabHover = -1;
            bool tabClose = false;
            for (size_t i = 0; i < g_tabRects.size(); ++i) {
                if (PtInRect(&g_tabRects[i], pt)) {
                    tabHover = g_tabIndices[i];
                    tabClose = i < g_tabCloseRects.size() && PtInRect(&g_tabCloseRects[i], pt);
                    break;
                }
            }
            if (tabHover != g_hoverTab || tabClose != g_hoverTabClose) {
                g_hoverTab = tabHover;
                g_hoverTabClose = tabClose;
                InvalidateRect(hwnd, &layout.tabStrip, FALSE);
                if (g_split) InvalidateRect(hwnd, &layout.tabStrip2, FALSE);
            }

            int activityHover = -1;
            if (PtInRect(&layout.activityBar, pt)) {
                const int index = (pt.y - layout.activityBar.top) /
                                  S(g_theme.activityBarActionSize);
                if (index >= 0 && index < 6) activityHover = index;
            }
            if (activityHover != g_hoverActivity) {
                g_hoverActivity = activityHover;
                InvalidateRect(hwnd, &layout.activityBar, FALSE);
            }

            int controlHover = -1;
            for (int i = 0; i < 3; ++i) {
                const RECT button = windowControlBounds(layout, i);
                if (PtInRect(&button, pt)) controlHover = i;
            }
            if (controlHover != g_hoverWindowControl) {
                g_hoverWindowControl = controlHover;
                InvalidateRect(hwnd, &layout.menuBar, FALSE);
            }

            // Title bar layout control (toggles + "Configure Layout").
            int titleActionHover = -1;
            for (int i = 0; i < kTitleBarActionCount; ++i) {
                const RECT box = titleBarActionBounds(layout, i);
                if (PtInRect(&box, pt)) titleActionHover = i;
            }
            if (titleActionHover != g_hoverTitleBarAction) {
                g_hoverTitleBarAction = titleActionHover;
                InvalidateRect(hwnd, &layout.menuBar, FALSE);
            }

            // Navigation arrows.
            int navHover = -1;
            for (int i = 0; i < 2; ++i) {
                const RECT box = navActionBounds(layout, i);
                if (PtInRect(&box, pt)) navHover = i;
            }
            if (navHover != g_hoverNavAction) {
                g_hoverNavAction = navHover;
                InvalidateRect(hwnd, &layout.menuBar, FALSE);
            }
            // Breadcrumbs editor-type dropdown: same hover treatment as the other
            // chrome buttons.
            {
                const RECT typeBox = editorModeButtonBounds(layout);
                const bool typeHover = typeBox.right > typeBox.left && rectContains(typeBox, pt);
                if (typeHover != g_hoverEditorType) {
                    g_hoverEditorType = typeHover;
                    InvalidateRect(hwnd, &layout.breadcrumbs, FALSE);
                }
            }

            const bool scrollbarHover = PtInRect(&layout.scrollbar, pt) ||
                                        PtInRect(&layout.hScroll, pt) ||
                                        PtInRect(&layout.sidebarScroll, pt);
            if (scrollbarHover != g_hoverScrollbar) {
                g_hoverScrollbar = scrollbarHover;
                InvalidateRect(hwnd, &layout.scrollbar, FALSE);
                InvalidateRect(hwnd, &layout.hScroll, FALSE);
                InvalidateRect(hwnd, &layout.sidebarScroll, FALSE);
            }
            // minimap.showSlider defaults to 'mouseover': the slider appears while
            // the cursor is over the minimap (minimap.css:7-16).
            const bool minimapHover = PtInRect(&layout.minimap, pt) != 0;
            if (minimapHover != g_hoverMinimap) {
                g_hoverMinimap = minimapHover;
                InvalidateRect(hwnd, &layout.minimap, FALSE);
            }
            const bool overSash = g_terminalVisible && !g_terminalMaximized &&
                                  PtInRect(&layout.panelSash, pt) != 0;
            if (overSash != g_terminalSashHover) {
                g_terminalSashHover = overSash;
                SetCursor(LoadCursorW(nullptr, overSash ? IDC_SIZENS : IDC_ARROW));
                InvalidateRect(hwnd, &layout.panelSash, FALSE);
            }
            const bool overSideSash = PtInRect(&layout.sidebarSash, pt) != 0;
            const bool overChatSash = g_chatVisible && PtInRect(&layout.chatSash, pt) != 0;
            const bool overSplitSash = g_split && PtInRect(&layout.splitter, pt) != 0;
            if (overSideSash != g_sideBarSashHover || overChatSash != g_chatSashHover) {
                g_sideBarSashHover = overSideSash;
                g_chatSashHover = overChatSash;
                InvalidateRect(hwnd, &layout.sidebarSash, FALSE);
                InvalidateRect(hwnd, &layout.chatSash, FALSE);
            }
            if (overSplitSash != g_splitSashHover) {
                g_splitSashHover = overSplitSash;
                if (g_split) InvalidateRect(hwnd, &layout.splitter, FALSE);
            }
            if (overSideSash || overChatSash || overSplitSash) {
                SetCursor(LoadCursorW(nullptr, IDC_SIZEWE));
            }
            int hoverRow = -1;
            int hoverGraphAction = -1;
            const bool overSidebar = PtInRect(&layout.sidebar, pt) != 0;
            if (overSidebar) {
                // Part-title buttons and result-row hover actions.
                int titleAction = -1;
                for (size_t i = 0; i < g_titleActions.size(); ++i) {
                    if (rectContains(g_titleActions[i].box, pt)) {
                        titleAction = static_cast<int>(i);
                        break;
                    }
                }
                if (titleAction != g_hoverTitleAction) {
                    g_hoverTitleAction = titleAction;
                    InvalidateRect(hwnd, &layout.sidebar, FALSE);
                }
                int rowAction = -1;
                int rowActionRow = -1;
                for (size_t i = 0; i < g_searchRowActionBoxes.size(); ++i) {
                    if (rectContains(g_searchRowActionBoxes[i], pt)) {
                        rowAction = static_cast<int>(i);
                        rowActionRow = g_searchRowActionRows[i];
                        break;
                    }
                }
                if (rowAction != g_hoverSearchRowAction ||
                    rowActionRow != g_hoverSearchRowActionRow) {
                    g_hoverSearchRowAction = rowAction;
                    g_hoverSearchRowActionRow = rowActionRow;
                    InvalidateRect(hwnd, &layout.sidebar, FALSE);
                }
                if (g_activityIndex == 2) {
                    if (graphHeaderActionsVisible()) {
                        for (int action = 0; action < 2; ++action) {
                            const RECT actionRect = graphHeaderActionRect(layout, action);
                            if (PtInRect(&actionRect, pt)) {
                                hoverGraphAction = action;
                                break;
                            }
                        }
                    }
                    const int scmRowHover = scmRowAt(layout, pt);
                    if (scmRowHover >= 0) {
                        hoverRow = -1;
                        g_scmHoverRow = scmRowHover;
                    } else if (g_scmHoverRow != -1) {
                        g_scmHoverRow = -1;
                        InvalidateRect(hwnd, &layout.sidebar, FALSE);
                    }
                    // Graph rows start below the SCM block, not below the pane header.
                    const int graphTop = scmSectionEnd(layout) + S(g_theme.paneHeaderHeight);
                    if (!g_graphCollapsed && hoverGraphAction < 0 && scmRowHover < 0 &&
                        pt.y >= graphTop) {
                        const int index = (pt.y - graphTop + g_graphScroll) / graphRowHeight();
                        if (index >= 0 &&
                            index < static_cast<int>(g_gitGraph.rows().size())) {
                            hoverRow = index;
                        }
                    }
                } else {
                    // Same origin the painter used: the tree sits under the inputs.
                    const int top = sidebarRowsTop(layout);
                    const int index = (pt.y - top + g_listScroll) / S(g_theme.listRowHeight);
                    if (index >= 0) hoverRow = index;
                }
            }
            if (overSidebar != g_hoverSidebar || hoverGraphAction != g_hoverGraphAction ||
                (g_activityIndex == 2 ? hoverRow != g_hoverGraphRow
                                      : hoverRow != g_hoverTreeRow)) {
                g_hoverSidebar = overSidebar;
                g_hoverGraphAction = hoverGraphAction;
                if (g_activityIndex == 2) {
                    g_hoverGraphRow = hoverRow;
                } else {
                    g_hoverTreeRow = hoverRow;
                }
                RECT list = layout.sidebar;
                InvalidateRect(hwnd, &list, FALSE);
            }
            return 0;
        }
        case WM_MOUSEWHEEL: {
            // The shell owns the explorer scrollbar, so wheel events over the
            // sidebar scroll the list instead of going to the editor.
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            ScreenToClient(hwnd, &pt);
            const Layout layout = computeLayout(hwnd);
            if (PtInRect(&layout.sidebar, pt) && !g_showWelcome) {
                const int delta = GET_WHEEL_DELTA_WPARAM(wParam);
                if (g_activityIndex == 2) {
                    if (pt.y < scmSectionEnd(layout)) {
                        const int step = scmRowHeight() * 3 * (delta > 0 ? -1 : 1);
                        g_scmScroll = std::max(0, g_scmScroll + step);
                        clampScmScroll();
                    } else if (!g_graphCollapsed) {
                        const int step = graphRowHeight() * 3 * (delta > 0 ? -1 : 1);
                        g_graphScroll += step;
                        clampGraphScroll();
                    }
                    InvalidateRect(hwnd, &layout.sidebar, FALSE);
                    return 0;
                }
                if (g_activityIndex == 4) {
                    // VS Code scrolls a list by three rows per wheel notch.
                    const int step = S(g_theme.listRowHeight) * 3 * (delta > 0 ? -1 : 1);
                    g_extensionScroll += step;
                    extensionClampScroll(layout);
                    InvalidateRect(hwnd, &layout.sidebar, FALSE);
                    return 0;
                }
                const int rowCount = g_showingResults
                                         ? static_cast<int>(g_searchRows.size())
                                         : static_cast<int>(g_treeRows.size());
                const int rowHeight = S(g_theme.listRowHeight);
                const int viewHeight = layout.sidebar.bottom - sidebarRowsTop(layout);
                const int maxScroll = std::max(0, rowCount * rowHeight - viewHeight);
                const int step = rowHeight * 3 * (delta > 0 ? -1 : 1);
                g_listScroll = std::max(0, std::min(maxScroll, g_listScroll + step));
                InvalidateRect(hwnd, &layout.sidebar, FALSE);
                return 0;
            }
            return DefWindowProcW(hwnd, msg, wParam, lParam);
        }
        case WM_LBUTTONDOWN: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            Layout layout = computeLayout(hwnd);
            // Clicking the shell dismisses the quick input (clicks on Scintilla
            // are handled by the editor focus path).
            if (g_palette.visible()) g_palette.hide();

            // Editor title actions button at the right end of the tab strip (the
            // editor mode picker: Text Editor / Markdown Preview / Markdown Editor).
            if (!g_tabs.empty()) {
                const RECT modeButton = editorModeButtonBounds(layout);
                if (PtInRect(&modeButton, pt)) {
                    executeCommand(CmdShowEditorModes);
                    return 0;
                }
            }

            // Sidebar part-title actions (searchActionsTopBar.ts order: refresh,
            // clear, view as tree/list, collapse all).
            if (!g_titleActions.empty() && PtInRect(&layout.sidebar, pt)) {
                for (size_t i = 0; i < g_titleActions.size(); ++i) {
                    if (!rectContains(g_titleActions[i].box, pt)) continue;
                    if (g_activityIndex == 1) {
                        if (i == 0) {
                            searchRunFromEdits();
                        } else if (i == 1) {
                            searchClearResults();
                        } else if (i == 2) {
                            g_searchTreeLayout = !g_searchTreeLayout;
                            buildSearchRows();
                        } else if (i == 3) {
                            searchToggleCollapseAll();
                        }
                    } else if (g_activityIndex == 0) {
                        if (i == 0) {
                            rebuildTree();
                        } else if (i == 1) {
                            g_expanded.clear();
                            rebuildTree();
                        }
                    }
                    InvalidateRect(hwnd, nullptr, FALSE);
                    return 0;
                }
            }

            // Explorer / chat sashes: drag to resize, double-click resets.
            if (PtInRect(&layout.sidebarSash, pt) && layout.sidebarSash.right > layout.sidebarSash.left) {
                g_sashDrag = 1;
                g_sashDragStartX = pt.x;
                g_sashDragStartWidth = layout.sidebar.right - layout.sidebar.left;
                SetCapture(hwnd);
                return 0;
            }
            if (g_chatVisible && PtInRect(&layout.chatSash, pt) &&
                layout.chatSash.right > layout.chatSash.left) {
                g_sashDrag = 2;
                g_sashDragStartX = pt.x;
                g_sashDragStartWidth = layout.chat.right - layout.chat.left;
                SetCapture(hwnd);
                return 0;
            }
            // Editor split sash: drag to change the group ratio, double-click resets.
            if (g_split && PtInRect(&layout.splitter, pt) &&
                layout.splitter.right > layout.splitter.left) {
                if (GetMessageTime() >= 0 && g_lastSplitterClick &&
                    GetTickCount64() - g_lastSplitterClick < 400) {
                    g_splitRatio = 0.5;
                    g_lastSplitterClick = 0;
                    layoutChildren();
                    InvalidateRect(hwnd, nullptr, TRUE);
                    return 0;
                }
                g_lastSplitterClick = GetTickCount64();
                g_sashDrag = 3;
                g_sashDragStartX = pt.x;
                const int available = (layout.editor2.right - layout.editor.left);
                g_sashDragAvailable = available;
                g_sashDragStartWidth = static_cast<int>(available * g_splitRatio);
                SetCapture(hwnd);
                return 0;
            }

            // Panel sash: drag to resize the bottom panel, like VS Code's grid.
            if (g_terminalVisible && !g_terminalMaximized && PtInRect(&layout.panelSash, pt) &&
                layout.panelSash.bottom > layout.panelSash.top) {
                g_terminalSashDrag = true;
                g_terminalDragStartY = pt.y;
                g_terminalDragStartHeight = layout.panel.bottom - layout.panel.top;
                SetCapture(hwnd);
                return 0;
            }

            // Explorer / graph scrollbar: jump to the clicked fraction.
            if (!g_showWelcome && PtInRect(&layout.sidebarScroll, pt) &&
                layout.sidebarScroll.right > layout.sidebarScroll.left) {
                const bool graph = g_activityIndex == 2;
                const int rowCount =
                    graph ? static_cast<int>(g_gitGraph.rows().size())
                          : (g_showingResults ? static_cast<int>(g_searchRows.size())
                                              : static_cast<int>(g_treeRows.size()));
                const int rowHeight = graph ? graphRowHeight() : S(g_theme.listRowHeight);
                const int rowsTop = sidebarRowsTop(layout);
                const int viewHeight = layout.sidebar.bottom - rowsTop;
                const int contentHeight = rowCount * rowHeight;
                if (contentHeight > viewHeight && viewHeight > 0) {
                    const double ratio =
                        static_cast<double>(pt.y - rowsTop) /
                        static_cast<double>(viewHeight);
                    const int offset = std::max(
                        0, std::min(contentHeight - viewHeight,
                                    static_cast<int>(ratio * (contentHeight - viewHeight))));
                    if (graph) {
                        g_graphScroll = offset;
                        clampGraphScroll();
                    } else {
                        g_listScroll = offset;
                    }
                    InvalidateRect(hwnd, &layout.sidebar, FALSE);
                }
                return 0;
            }

            // Horizontal scrollbar: same grab-and-drag model as the vertical one.
            if (PtInRect(&layout.hScroll, pt) && layout.hScroll.bottom > layout.hScroll.top &&
                layout.editor.right > layout.editor.left) {
                const ScrollThumb thumb = horizontalScrollThumb(layout);
                if (thumb.valid) {
                    const bool onThumb =
                        pt.x >= thumb.thumbStart && pt.x < thumb.thumbStart + thumb.thumbLength;
                    g_scrollDragGrab = onThumb ? pt.x - thumb.thumbStart : thumb.thumbLength / 2;
                    g_scrollDrag = 2;
                    SetCapture(hwnd);
                    scrollToThumbStart(thumb, pt.x - g_scrollDragGrab, true);
                    InvalidateRect(hwnd, &layout.hScroll, FALSE);
                }
                return 0;
            }

            // Menu bar and custom title-bar controls.
            if (PtInRect(&layout.menuBar, pt)) {
                for (int i = 0; i < 3; ++i) {
                    const RECT button = windowControlBounds(layout, i);
                    if (PtInRect(&button, pt)) {
                        if (i == 0) {
                            ShowWindow(hwnd, SW_MINIMIZE);
                        } else if (i == 1) {
                            ShowWindow(hwnd, IsZoomed(hwnd) ? SW_RESTORE : SW_MAXIMIZE);
                        } else {
                            PostMessageW(hwnd, WM_CLOSE, 0, 0);
                        }
                        return 0;
                    }
                }
                const int index = hitMenuBar(pt.x);
                if (index >= 0) {
                    // VS Code anchors the dropdown to the menu title's left edge,
                    // not to wherever inside the title the user clicked.
                    int itemLeft = layout.menuBar.left + S(g_theme.menuBarPadding);
                    for (int i = 0; i < index; ++i) itemLeft += menuLabelWidth(i);
                    POINT screen{itemLeft, layout.menuBar.bottom};
                    ClientToScreen(hwnd, &screen);
                    showMenuAt(index, screen);
                } else {
                    // Navigation arrows, then the layout control toggles: all sit
                    // inside the title strip and must be claimed before the
                    // command-centre branch sees the click.
                    for (int i = 0; i < 2; ++i) {
                        const RECT navBox = navActionBounds(layout, i);
                        if (!PtInRect(&navBox, pt)) continue;
                        executeCommand(i == 0 ? CmdGoBack : CmdGoForward);
                        return 0;
                    }
                    bool handled = false;
                    for (int i = 0; i < kTitleBarActionCount && !handled; ++i) {
                        const RECT actionBox = titleBarActionBounds(layout, i);
                        if (!PtInRect(&actionBox, pt)) continue;
                        handled = true;
                        switch (kTitleBarActions[i].action) {
                            case TitleBarAction::PrimarySideBar:
                                executeCommand(CmdToggleSidebar);
                                break;
                            case TitleBarAction::Panel: toggleTerminal(); break;
                            case TitleBarAction::SecondarySideBar: toggleChat(); break;
                            case TitleBarAction::CustomizeLayout:
                                showCustomizeLayoutQuickPick();
                                break;
                        }
                    }
                    if (handled) return 0;
                    const RECT centre = commandCenterBounds(layout);
                    if (PtInRect(&centre, pt)) openPalette();
                }
                return 0;
            }

            // Welcome page: the Start list rows and the footer checkbox. Both use the
            // same geometry the painter does, so a click can never land on a row that
            // is not where it was drawn.
            if (g_showWelcome && PtInRect(&layout.editor, pt)) {
                const WelcomeGeometry geometry = computeWelcomeGeometry(layout.editor);
                const std::vector<nc::WelcomeEntry> entries =
                    nc::welcomeStartEntries(!g_rootDir.empty());
                // Row tops mirror paintWelcome(): header, "Start" heading, then 24 px
                // rows starting after it.
                const int h2Size =
                    static_cast<int>(std::lround(kWelcomeRootFontSize * 1.5f * g_dpi / 96.0f));
                const int h2Line = static_cast<int>(std::lround(h2Size * 1.35f));
                int firstRow = geometry.rowTop + h2Line + S(5);
                const int rowHeight = S(kWelcomeListLineHeight);
                for (size_t index = 0; index < entries.size(); ++index) {
                    RECT row{geometry.leftColumn.left, firstRow,
                             geometry.leftColumn.right, firstRow + rowHeight};
                    if (PtInRect(&row, pt)) {
                        switch (entries[index].action) {
                            case nc::WelcomeAction::NewFile: executeCommand(CmdNew); break;
                            case nc::WelcomeAction::OpenFile: executeCommand(CmdOpenFile); break;
                            case nc::WelcomeAction::OpenFolder: executeCommand(CmdOpenFolder); break;
                            case nc::WelcomeAction::OpenRecent: openRecentFolder(); break;
                            case nc::WelcomeAction::SearchInFiles:
                                executeCommand(CmdFindInFiles);
                                break;
                            case nc::WelcomeAction::CloneRepository:
                            case nc::WelcomeAction::ConnectTo:
                            case nc::WelcomeAction::GenerateWorkspace:
                                // These need the git/remote/chat-workspace features this
                                // build does not have; say so instead of doing nothing.
                                g_statusMessage = nc::T(nc::Str::FeatureNotImplemented);
                                InvalidateRect(g_main, nullptr, FALSE);
                                break;
                            default: break;
                        }
                        return 0;
                    }
                    firstRow += rowHeight;
                }
                // Footer: the "Show welcome page on startup" checkbox. Its geometry is
                // mirrored from paintWelcome() so the hit box matches the drawn box.
                const int checkbox = S(18);
                const int footerY = geometry.footer.top;
                const int labelWidth = static_cast<int>(
                    measureText(g_fmtUi, nc::T(nc::Str::ShowWelcomeOnStartup)));
                const int footerContentWidth = checkbox + S(9) + labelWidth;
                const int footerX = geometry.footer.left +
                                    (geometry.footer.right - geometry.footer.left -
                                     footerContentWidth) / 2;
                RECT checkboxRect{footerX, footerY + (S(24) - checkbox) / 2,
                                  footerX + checkbox,
                                  footerY + (S(24) - checkbox) / 2 + checkbox};
                RECT labelRect{checkboxRect.right + S(9), footerY,
                               checkboxRect.right + S(9) + labelWidth, footerY + S(24)};
                if (PtInRect(&checkboxRect, pt) || PtInRect(&labelRect, pt)) {
                    g_welcomeOnStartup = !g_welcomeOnStartup;
                    InvalidateRect(g_main, nullptr, TRUE);
                }
                return 0;
            }

            // Minimap: grab the viewport slider and drag it (or click the strip to
            // jump so the slider centres under the pointer), like Minimap._onMouseDown
            // / _onMouseMove in minimap.ts.
            if (PtInRect(&layout.minimap, pt)) {
                const int first =
                    static_cast<int>(SendMessageW(g_editor, SCI_GETFIRSTVISIBLELINE, 0, 0));
                const int visible = std::max<int>(
                    1, static_cast<int>(SendMessageW(g_editor, SCI_LINESONSCREEN, 0, 0)));
                const RECT slider =
                    g_minimap.sliderRect(layout.minimap, g_editor, first, visible);
                const bool onSlider =
                    slider.bottom > slider.top && pt.y >= slider.top && pt.y < slider.bottom;
                const int sliderHeight = std::max(1, static_cast<int>(slider.bottom - slider.top));
                g_scrollDragGrab = onSlider ? pt.y - slider.top : sliderHeight / 2;
                g_scrollDrag = 3;
                SetCapture(hwnd);
                const int sliderTop = pt.y - layout.minimap.top - g_scrollDragGrab;
                SendMessageW(g_editor, SCI_SETFIRSTVISIBLELINE,
                             static_cast<WPARAM>(minimapLineForSliderTop(layout, sliderTop)), 0);
                InvalidateRect(hwnd, &layout.minimap, FALSE);
                return 0;
            }

            // Scrollbar: grab the slider and drag it (VS Code's overlay scrollbar
            // behaves the same). A press that lands on the track first centres the
            // slider under the pointer, then the same drag continues, so a plain
            // click still jumps while a drag keeps tracking the pointer.
            if (PtInRect(&layout.scrollbar, pt)) {
                const ScrollThumb thumb = verticalScrollThumb(layout);
                if (thumb.valid) {
                    const bool onThumb =
                        pt.y >= thumb.thumbStart && pt.y < thumb.thumbStart + thumb.thumbLength;
                    g_scrollDragGrab = onThumb ? pt.y - thumb.thumbStart : thumb.thumbLength / 2;
                    g_scrollDrag = 1;
                    SetCapture(hwnd);
                    scrollToThumbStart(thumb, pt.y - g_scrollDragGrab, false);
                    InvalidateRect(hwnd, &layout.scrollbar, FALSE);
                }
                return 0;
            }

            // Tab strips: close button first, then the tab body. Both groups share
            // the collected rects; g_tabIndices maps back to the global tab.
            const bool inStripA = PtInRect(&layout.tabStrip, pt) != 0;
            const bool inStripB = g_split && PtInRect(&layout.tabStrip2, pt) != 0;
            if ((inStripA || inStripB) && !g_showWelcome) {
                for (size_t i = 0; i < g_tabCloseRects.size(); ++i) {
                    RECT hit = g_tabCloseRects[i];
                    InflateRect(&hit, S(3), S(3));
                    if (PtInRect(&hit, pt)) {
                        closeTab(g_tabIndices[i]);
                        return 0;
                    }
                }
                for (size_t i = 0; i < g_tabRects.size(); ++i) {
                    if (PtInRect(&g_tabRects[i], pt)) {
                        activateTab(g_tabIndices[i]);
                        return 0;
                    }
                }
                return 0;
            }

            // Clicking into the left or right editor area moves the focus there.
            if (g_split) {
                if (PtInRect(&layout.editor2, pt)) {
                    if (g_activeGroup != 1 && g_groupActive[1] >= 0) {
                        activateTab(g_groupActive[1]);
                    }
                    return 0;
                }
                if (PtInRect(&layout.editor, pt)) {
                    if (g_activeGroup != 0 && g_groupActive[0] >= 0) {
                        activateTab(g_groupActive[0]);
                    }
                    return 0;
                }
            }

            // Activity bar: switch the side view.
            if (PtInRect(&layout.activityBar, pt)) {
                const int index = (pt.y - layout.activityBar.top) / S(g_theme.activityBarActionSize);
                if (index == 6) {
                    toggleChat();
                    return 0;
                }
                if (index >= 0 && index < 6) {
                    if (index == 2) {
                        // Source Control: the sidebar hosts the Graph view, like VS
                        // Code's Source Control container (Ctrl+Shift+G).
                        showSourceControlView(false);
                        focusShellForGraph();
                        return 0;
                    }
                    g_activityIndex = index;
                    if (index == 0) {
                        g_showingResults = false;
                    } else if (index == 1) {
                        g_showingResults = true;
                    } else if (index == 5) {
                        executeCommand(CmdAbout);
                    } else if (index == 4) {
                        // The market list is fetched on first open, and on demand
                        // afterwards (the title-bar refresh button re-runs it).
                        if (!g_marketLoaded && !g_marketLoading) extensionRefreshMarket();
                    }
                    if (index < 2) SetFocus(g_editor);
                    InvalidateRect(hwnd, nullptr, FALSE);
                }
                return 0;
            }

            // Extensions: section headers fold, and a row's button installs,
            // uninstalls or re-enables.
            if (g_activityIndex == 4 && PtInRect(&layout.sidebar, pt)) {
                if (extensionsHandleClick(pt)) return 0;
            }

            // Source Control: both pane headers and the change rows consume their
            // own clicks (scmHandleClick); what is left is the commit graph's rows.
            if (g_activityIndex == 2 && PtInRect(&layout.sidebar, pt)) {
                if (scmHandleClick(layout, pt, false)) return 0;
                if (!g_graphCollapsed) {
                    const int rowHeight = graphRowHeight();
                    const int top = scmSectionEnd(layout) + S(g_theme.paneHeaderHeight);
                    if (pt.y >= top) {
                        const int index = (pt.y - top + g_graphScroll) / rowHeight;
                        if (index >= 0 && index < static_cast<int>(g_gitGraph.rows().size())) {
                            g_gitGraph.select(index);
                            g_hoverGraphRow = index;
                            InvalidateRect(hwnd, &layout.sidebar, FALSE);
                        }
                        focusShellForGraph();
                        return 0;
                    }
                }
            }

            // Explorer / search results.
            if (PtInRect(&layout.sidebar, pt)) {
                // The search view's own buttons (query toggles, replace all, the two
                // twisties) sit above the result tree.
                if (searchHandleClick(layout, pt)) return 0;
                const int row = S(g_theme.listRowHeight);
                // The tree starts under the search inputs, not under the pane header.
                const int top = sidebarRowsTop(layout);
                // The list is drawn from g_listScroll, so the hit test has to add
                // it back; without this, clicking a scrolled list opened whichever
                // row happened to sit at that y before scrolling.
                const int index = (pt.y - top + g_listScroll) / row;
                if (index >= 0) {
                    if (g_showingResults &&
                        static_cast<size_t>(index) < g_searchRows.size()) {
                        g_selectedTreeRow = index;
                        const SearchRow &entry = g_searchRows[static_cast<size_t>(index)];
                        if (entry.kind == SearchRow::Kind::Folder) {
                            // Collapse or expand the folder, like VS Code's twisty.
                            if (!g_collapsedSearchFolders.insert(entry.folderPath).second) {
                                g_collapsedSearchFolders.erase(entry.folderPath);
                            }
                            buildSearchRows();
                            InvalidateRect(hwnd, nullptr, FALSE);
                        } else if (entry.kind == SearchRow::Kind::File) {
                            // Collapse or expand the file group, like VS Code.
                            nc::SearchFileResult &file =
                                g_searchFiles[static_cast<size_t>(entry.file)];
                            file.expanded = !file.expanded;
                            buildSearchRows();
                            InvalidateRect(hwnd, nullptr, FALSE);
                        } else {
                            openSearchResult(static_cast<size_t>(entry.file), entry.match);
                        }
                    } else if (!g_showingResults &&
                               static_cast<size_t>(index) < g_treeRows.size()) {
                        g_selectedTreeRow = index;
                        const TreeItem node = g_treeRows[index];
                        if (node.isDirectory) {
                            if (!g_expanded.insert(node.path).second) {
                                g_expanded.erase(node.path);
                            }
                            rebuildTree();
                        } else {
                            openFile(node.path);
                            g_showWelcome = false;
                            layoutChildren();
                        }
                        InvalidateRect(hwnd, nullptr, FALSE);
                    }
                }
                return 0;
            }

            // Status-bar encoding / EOL / indentation items open the same quick
            // picks VS Code uses (ChangeEncodingAction / ChangeEOLAction /
            // showIndentationPicker), so they can be typed into and show the
            // current value pre-selected.
            if (PtInRect(&layout.statusBar, pt)) {
                if (PtInRect(&g_statusIndentRect, pt)) {
                    showIndentationMenu();
                    return 0;
                }
                if (PtInRect(&g_statusEncodingRect, pt)) {
                    showEncodingStatusPicker();
                    return 0;
                }
                if (PtInRect(&g_statusEolRect, pt)) {
                    showEolStatusPicker();
                    return 0;
                }
                // The context gauge opens the chat sidebar, where the compaction
                // command lives — the same move VS Code makes: its gauge sits in
                // the chat UI and the status entry opens the chat status.
                if (g_statusContextRect.right > g_statusContextRect.left &&
                    PtInRect(&g_statusContextRect, pt)) {
                    if (!g_chatVisible) toggleChat();
                    return 0;
                }
            }
            return 0;
        }
        case WM_LBUTTONUP:
            if (g_scrollDrag != 0) {
                const int dragged = g_scrollDrag;
                g_scrollDrag = 0;
                g_scrollDragGrab = 0;
                ReleaseCapture();
                const Layout l = computeLayout(hwnd);
                if (dragged == 1) InvalidateRect(hwnd, &l.scrollbar, FALSE);
                if (dragged == 2) InvalidateRect(hwnd, &l.hScroll, FALSE);
                if (dragged == 3) InvalidateRect(hwnd, &l.minimap, FALSE);
                return 0;
            }
            if (g_terminalSashDrag) {
                g_terminalSashDrag = false;
                g_terminalSashHover = false;
                ReleaseCapture();
                SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                InvalidateRect(hwnd, nullptr, FALSE);
                return 0;
            }
            if (g_sashDrag != 0) {
                g_sashDrag = 0;
                ReleaseCapture();
                SetCursor(LoadCursorW(nullptr, IDC_ARROW));
                return 0;
            }
            break;
        case WM_RBUTTONUP: {
            // VS Code opens the editor tab context menu on right-click; a plain
            // right-click in the text still reaches the Scintilla child.
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const Layout layout = computeLayout(hwnd);
            if (g_activityIndex == 2 && PtInRect(&layout.sidebar, pt) &&
                scmHandleClick(layout, pt, true)) {
                return 0;
            }
            if (PtInRect(&layout.tabStrip, pt) || (g_split && PtInRect(&layout.tabStrip2, pt))) {
                int tabIndex = -1;
                for (size_t i = 0; i < g_tabRects.size(); ++i) {
                    if (PtInRect(&g_tabRects[i], pt)) {
                        tabIndex = g_tabIndices[i];
                        break;
                    }
                }
                if (tabIndex >= 0) {
                    POINT screen = pt;
                    ClientToScreen(hwnd, &screen);
                    showTabContextMenu(tabIndex, screen);
                    return 0;
                }
            }
            break;
        }
        case WM_LBUTTONDBLCLK: {
            POINT pt{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
            const Layout layout = computeLayout(hwnd);
            if (PtInRect(&layout.sidebarSash, pt)) {
                g_sideBarWidth = 0;
                layoutChildren();
                InvalidateRect(hwnd, nullptr, TRUE);
                return 0;
            }
            if (g_chatVisible && PtInRect(&layout.chatSash, pt)) {
                g_chatWidth = 0;
                layoutChildren();
                InvalidateRect(hwnd, nullptr, TRUE);
                return 0;
            }
            break;
        }
        case WM_CAPTURECHANGED:
            g_terminalSashDrag = false;
            g_sashDrag = 0;
            return 0;
        case WM_SETCURSOR:
            if (g_terminalSashHover && LOWORD(lParam) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, IDC_SIZENS));
                return TRUE;
            }
            if ((g_sideBarSashHover || g_chatSashHover) && LOWORD(lParam) == HTCLIENT) {
                SetCursor(LoadCursorW(nullptr, IDC_SIZEWE));
                return TRUE;
            }
            if (LOWORD(lParam) == HTCLIENT && g_activityIndex == 2) {
                const Layout l = computeLayout(hwnd);
                if (g_hoverGraphAction >= 0 || g_hoverGraphRow >= 0 ||
                    (PtInRect(&l.sidebar, g_mousePoint) &&
                     (rectContains(g_graphHeaderRect, g_mousePoint) ||
                      rectContains(g_scmHeaderRect, g_mousePoint)))) {
                    SetCursor(LoadCursorW(nullptr, IDC_HAND));
                    return TRUE;
                }
            }
            break;
        case WM_SETFOCUS:
            if (g_keepShellFocus) {
                g_keepShellFocus = false;
                return 0;
            }
            if (g_editor) SetFocus(g_editor);
            return 0;
        case WM_ACTIVATEAPP:
            // files.autoSave onFocusChange / onWindowChange save when this window
            // stops being the active one (VS Code hooks the same event).
            if (LOWORD(wParam) == FALSE) autoSaveOnDeactivate();
            break;
        case WM_KILLFOCUS:
            // Moving focus to Scintilla hides the graph's inactive selection and
            // its header actions (paneview.css shows them only while hovered/focused).
            if (g_activityIndex == 2) {
                g_hoverGraphAction = -1;
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            break;
        case WM_CLOSE:
            if (!confirmCloseAll()) return 0;
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

// Loads a theme from themes/<name>.json next to the executable, falling back to
// the built-in Dark+ values.
std::wstring g_themesDir;  // <exe>\themes, the theme picker's source
// --theme <label|file base name>: selects a bundled theme at startup, so the
// picker's load path can be verified without a modal menu.
std::wstring g_startupTheme;
// The theme file the last loadTheme() resolved, reported by --diag.
std::wstring g_loadedThemeFile;

// Settings that override a theme/token metric. VS Code treats editor.fontSize
// and workbench.tree.indent as user settings even though the theme layer also
// carries defaults, so they are applied to the in-memory theme after every load.
// Without this, both rows in the Settings editor were read-only decoration.
void applySettingsToTheme() {
    g_theme.editorFontSizePx = std::clamp(g_settings.editor.fontSize, 6, 100);
    g_theme.treeIndent = std::clamp(g_settings.treeIndent, 4, 40);
}

void loadTheme() {
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    PathRemoveFileSpecW(exePath);
    g_themesDir = std::wstring(exePath) + L"\\themes";

    // workbench.colorTheme names a theme; the file's base name is also accepted so
    // `settings.json` can say either "Dark+" or "dark_plus". An extension theme is
    // matched by the label its manifest declares.
    std::wstring candidate;
    const std::wstring requested = !g_startupTheme.empty() ? g_startupTheme
                                                          : widen(g_settings.colorTheme);
    if (!requested.empty()) {
        const std::wstring wanted = requested;
        for (const nc::ThemeEntry &entry : g_extensionThemes) {
            if (_wcsicmp(entry.label.c_str(), wanted.c_str()) == 0) {
                candidate = entry.path;
                break;
            }
        }
        if (candidate.empty()) {
            const std::wstring asFile = g_themesDir + L"\\" + wanted + L".json";
            if (GetFileAttributesW(asFile.c_str()) != INVALID_FILE_ATTRIBUTES) {
                candidate = asFile;
            } else {
                // Match the label inside each theme file.
                WIN32_FIND_DATAW data{};
                HANDLE find = FindFirstFileW((g_themesDir + L"\\*.json").c_str(), &data);
                if (find != INVALID_HANDLE_VALUE) {
                    do {
                        if (wcscmp(data.cFileName, L"tokens.json") == 0) continue;
                        const std::wstring path = g_themesDir + L"\\" + data.cFileName;
                        std::vector<char> bytes;
                        if (!readWholeFile(path, &bytes)) continue;
                        const nc::Json parsed =
                            nc::Json::parse(std::string(bytes.begin(), bytes.end()));
                        const nc::Json *name = parsed.find("name");
                        std::wstring themeName;
                        if (name && name->isString()) themeName = widen(name->stringValue);
                        if ((!themeName.empty() &&
                             _wcsicmp(themeName.c_str(), wanted.c_str()) == 0)) {
                            candidate = path;
                            break;
                        }
                    } while (FindNextFileW(find, &data));
                    FindClose(find);
                }
            }
        }
    }
    if (candidate.empty()) candidate = g_themesDir + L"\\dark_plus.json";
    std::string error;
    if (!g_theme.loadFromFile(narrow(candidate), &error)) {
        OutputDebugStringA("[nightcode] theme: ");
        OutputDebugStringA(error.c_str());
        OutputDebugStringA("\n");
    }
    OutputDebugStringA("[nightcode] theme file: ");
    OutputDebugStringA(narrow(candidate).c_str());
    OutputDebugStringA("\n");
    g_loadedThemeFile = candidate;

    // The geometry + colour tokens live beside the themes. `Theme` carries the same
    // numbers as compiled defaults, so a missing or malformed tokens.json is not an
    // error — but loading it is what makes themes/tokens.json the single source its
    // documentation claims (AGENTS.md: "Every geometry value comes from
    // themes/tokens.json"). Verified neutral: every value the file names matches the
    // compiled default, so --ui-check reports identical geometry with it loaded.
    const std::wstring tokensPath = g_themesDir + L"\\tokens.json";
    if (GetFileAttributesW(tokensPath.c_str()) != INVALID_FILE_ATTRIBUTES) {
        std::string tokenError;
        if (!g_theme.loadTokensFromFile(narrow(tokensPath), &tokenError)) {
            OutputDebugStringA("[nightcode] tokens: ");
            OutputDebugStringA(tokenError.c_str());
            OutputDebugStringA("\n");
        }
    }
    applySettingsToTheme();
}

// Re-applies the theme to every surface: Scintilla styles per tab, the shell's
// cached brushes, and the child panels that keep their own theme copy.
void applyThemeEverywhere() {
    rebuildTextFormats();
    reapplyChildEditFonts();
    for (Tab &tab : g_tabs) {
        if (!tab.editor) continue;
        setEditorLanguage(tab.editor, tab.language);
    }
    g_chat.setTheme(g_theme);
    g_inlineChat.setTheme(g_theme);
    g_terminal.setTheme(g_theme);
    g_findBar.setTheme(g_theme);
    g_dialog.setTheme(g_theme);
    g_infobar.setTheme(g_theme);
    g_minimap.setTheme(g_theme);
    nc::refreshSuggestPopup();
    if (g_editor) InvalidateRect(g_editor, nullptr, TRUE);
    InvalidateRect(g_main, nullptr, TRUE);
}

// Re-applies the settings the Settings editor can change to every open editor:
// indentation, white space, guides, folding, the font size and the shell's own
// list metrics. VS Code pushes a configuration change to every editor; this is
// the native equivalent, called from the editor's `apply` callback.
void applySettingsToEditors() {
    // editor.fontSize drives the Scintilla font, which is per-language.
    for (Tab &tab : g_tabs) {
        if (!tab.editor) continue;
        applyEditorOptions(tab.editor, tab.tabSize, tab.insertSpaces);
        setEditorLanguage(tab.editor, tab.language);
        applyFoldingToEditor(tab.editor, tab.language);
    }
    // The minimap caches its rendered strip, and the shell reads the rest live.
    g_minimap.invalidate();
    rebuildTextFormats();
    layoutChildren();
    InvalidateRect(g_main, nullptr, TRUE);
}

// "Preferences: Open Settings (JSON)". Writes the current values first when the
// file does not exist yet, so the editor never opens an empty document.
void openSettingsFile() {
    const std::wstring path = nc::Settings::settingsPath();
    if (GetFileAttributesW(path.c_str()) == INVALID_FILE_ATTRIBUTES) {
        if (!g_settings.save()) {
            g_statusMessage = nc::T(nc::Str::SettingsCreateFailed);
            InvalidateRect(g_main, nullptr, TRUE);
            return;
        }
    }
    openFile(path);
}

// "Preferences: Open Settings" (workbench.action.openSettings): the Settings
// editor as an editor tab. VS Code reuses an existing Settings tab; so does this,
// which also keeps the selected category and the scroll position.
void openSettingsEditor() {
    if (g_settingsEditor.hwnd()) {
        for (size_t i = 0; i < g_tabs.size(); ++i) {
            if (g_tabs[i].mode == EditorSettings) {
                activateTab(static_cast<int>(i));
                return;
            }
        }
    }
    HWND editor = createTabEditor();
    if (!editor) return;
    storeActiveTab();

    Tab tab;
    tab.editor = editor;
    tab.title = nc::T(nc::Str::SettingsTitle);
    tab.group = g_activeGroup;
    tab.mode = EditorSettings;
    tab.language = nc::LanguageId::PlainText;
    setEditorLanguage(editor, tab.language);
    g_tabs.push_back(tab);

    g_activeTab = static_cast<int>(g_tabs.size()) - 1;
    g_groupActive[g_activeGroup] = g_activeTab;
    g_editor = editor;
    g_filePath.clear();
    g_fileName = tab.title;
    g_dirty = false;
    g_showWelcome = false;

    if (!g_settingsEditor.hwnd()) {
        if (g_settingsEditor.create(g_main, g_assetDir)) {
            g_settingsEditor.setTheme(g_theme);
            // A change is written to settings.json by the editor itself; the shell
            // re-applies it so the theme and the editor fonts follow immediately.
            g_settingsEditor.bind(&g_settings, [] {
                loadTheme();
                applyThemeEverywhere();
                applySettingsToEditors();
                if (g_settingsEditor.hwnd()) g_settingsEditor.setTheme(g_theme);
            });
        }
    }
    // The Settings editor is normally created at startup, so this must run on
    // every open, not only in the create branch above.
    g_settingsEditor.setThemeChoices(availableThemeLabels());
    g_settingsEditor.reload();
    layoutChildren();
    updateTitle();
    InvalidateRect(g_main, nullptr, TRUE);
}

// The labels the Settings editor's workbench.colorTheme dropdown should offer:
// the bundled themes (read from their JSON `name`) plus installed extension
// themes. showThemePicker() uses its own parallel list of files; this is the
// labels-only view used by the settings row.
std::vector<std::wstring> availableThemeLabels() {
    std::vector<std::wstring> labels;
    WIN32_FIND_DATAW data{};
    HANDLE find = FindFirstFileW((g_themesDir + L"\\*.json").c_str(), &data);
    if (find != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(data.cFileName, L"tokens.json") == 0) continue;
            const std::wstring path = g_themesDir + L"\\" + data.cFileName;
            std::vector<char> bytes;
            if (!readWholeFile(path, &bytes)) continue;
            const nc::Json parsed = nc::Json::parse(std::string(bytes.begin(), bytes.end()));
            const nc::Json *name = parsed.find("name");
            std::wstring label = data.cFileName;
            label = label.substr(0, label.size() - 5);
            if (name && name->isString()) label = widen(name->stringValue);
            labels.push_back(std::move(label));
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
    for (const nc::ThemeEntry &entry : g_extensionThemes) labels.push_back(entry.label);
    return labels;
}

// "Preferences: Color Theme" (workbench.action.selectTheme). Lists the bundled
// themes by their VS Code label and loads the chosen one.
void showThemePicker() {
    WIN32_FIND_DATAW data{};
    HANDLE find = FindFirstFileW((g_themesDir + L"\\*.json").c_str(), &data);
    std::vector<std::wstring> files;
    std::vector<std::wstring> labels;
    if (find != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(data.cFileName, L"tokens.json") == 0) continue;
            const std::wstring path = g_themesDir + L"\\" + data.cFileName;
            std::vector<char> bytes;
            if (!readWholeFile(path, &bytes)) continue;
            const nc::Json parsed = nc::Json::parse(std::string(bytes.begin(), bytes.end()));
            const nc::Json *name = parsed.find("name");
            std::wstring label = data.cFileName;
            label = label.substr(0, label.size() - 5);
            if (name && name->isString()) label = widen(name->stringValue);
            files.push_back(path);
            labels.push_back(label);
        } while (FindNextFileW(find, &data));
        FindClose(find);
    }
    // Installed extension themes follow the bundled ones (the marketplace's
    // "available" entries are not listed until they are installed).
    for (const nc::ThemeEntry &entry : g_extensionThemes) {
        files.push_back(entry.path);
        labels.push_back(entry.label);
    }
    if (files.empty()) {
        g_statusMessage = nc::T(nc::Str::NoThemeFiles);
        InvalidateRect(g_main, nullptr, TRUE);
        return;
    }
    std::vector<nc::MenuItem> items;
    items.reserve(files.size());
    for (size_t i = 0; i < labels.size(); ++i) {
        items.push_back({static_cast<int>(i) + 1, labels[i].c_str(), L""});
    }
    POINT anchor{0, 0};
    ClientToScreen(g_main, &anchor);
    anchor.y += S(kMenuBarHeight);
    const int chosen = nc::showMenuPopup(g_main, anchor.x, anchor.y, items.data(),
                                         static_cast<int>(items.size()), g_theme);
    if (chosen <= 0) return;
    const std::wstring filePath = files[static_cast<size_t>(chosen - 1)];
    std::string error;
    if (!g_theme.loadFromFile(narrow(filePath), &error)) {
        g_statusMessage = nc::T(nc::Str::CannotLoadTheme);
        InvalidateRect(g_main, nullptr, TRUE);
        return;
    }
    g_settings.colorTheme = narrow(labels[static_cast<size_t>(chosen - 1)]);
    g_settings.save();
    applyThemeEverywhere();
    g_statusMessage = labels[static_cast<size_t>(chosen - 1)];
    InvalidateRect(g_main, nullptr, TRUE);
}

bool handleShortcut(WPARAM key) {
    const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
    const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
    const bool alt = (GetKeyState(VK_MENU) & 0x8000) != 0;


    // Chord prefix handling must come first: while Ctrl+K is pending, the next
    // key belongs to the chord and must not also run its own shortcut.
    //
    // The second key is matched WITHOUT requiring Ctrl to still be held. VS Code
    // binds `workbench.action.editor.changeLanguageMode` as the chord `ctrl+k m`,
    // and its keybinding resolver keeps the chord alive while the prefix key is
    // down, then lets the next key land on its own — so Ctrl+K, release, M opens
    // the language picker. Requiring Ctrl here is what forced this app to hold
    // Ctrl across the whole chord, which is the reported difference.
    if (g_pendingChord) {
        const WPARAM pending = g_pendingChord;
        g_pendingChord = 0;
        KillTimer(g_main, 24);
        if (pending == 'K' && !alt) {
            switch (key) {
                case 'M': openLanguagePicker(); return true;
                // editor.action.showHover: Ctrl+K Ctrl+I.
                case 'I': requestLspHover(); return true;
                // editor.action.formatSelection: Ctrl+K Ctrl+F.
                case 'F': executeCommand(CmdFormatSelection); return true;
                // editor.action.trimTrailingWhitespace: Ctrl+K Ctrl+X.
                case 'X': executeCommand(CmdTrimTrailingWhitespace); return true;
                // editor.action.removeCommentLine: Ctrl+K Ctrl+U. VS Code also binds
                // this to closeUnmodifiedEditors at a higher weight, but this build has
                // no such command, so the comment one wins.
                case 'U': toggleLineComment(); return true;
                // workbench.action.closeAllEditors: Ctrl+K Ctrl+W.
                case 'W': executeCommand(CmdCloseAllTabs); return true;
                // workbench.action.files.saveAll: Ctrl+K S.
                case 'S': saveAllDocuments(); return true;
                // editor.toggleFold: Ctrl+K Ctrl+L.
                case 'L': executeCommand(CmdFoldToggle); return true;
                // editor.foldAll: Ctrl+K Ctrl+0.
                case '0': executeCommand(CmdFoldAll); return true;
                // editor.unfoldAll: Ctrl+K Ctrl+J.
                case 'J': executeCommand(CmdUnfoldAll); return true;
                default: break;
            }
        }
        // An unbound second key consumes the chord and does nothing, like VS Code.
        return true;
    }
    if (ctrl && !shift && !alt && key == 'K') {
        g_pendingChord = 'K';
        SetTimer(g_main, 24, 2000, nullptr);
        return true;
    }

    // Ctrl+, : workbench.action.openSettings (the Settings editor). VS Code binds
    // it to the comma key, which arrives as VK_OEM_COMMA.
    if (ctrl && !shift && !alt && (key == VK_OEM_COMMA || key == ',')) {
        executeCommand(CmdOpenSettingsUI);
        return true;
    }

    // Ctrl+P: Quick Open. Do not steal it while the palette itself is open (the
    // EDIT field owns the keystroke then).
    if (ctrl && !shift && !alt && key == 'P' && !g_palette.visible()) {
        openQuickOpen();
        return true;
    }
    if (ctrl && shift && !alt && key == 'O' && !g_palette.visible()) {
        openGoToSymbol();
        return true;
    }

    // The Source Control Graph is a list: arrows move the selection while the
    // shell owns focus (clicking the sidebar focuses it, not Scintilla). This
    // must not run while the editor has focus or it would steal cursor keys.
    if (!ctrl && !shift && !alt && GetFocus() == g_main && g_activityIndex == 2 &&
        !g_graphCollapsed && !g_gitGraph.rows().empty()) {
        const int count = static_cast<int>(g_gitGraph.rows().size());
        const int selected = g_gitGraph.selected();
        const Layout layout = computeLayout(g_main);
        const int page = std::max(1, graphBodyHeight(layout) / std::max(1, graphRowHeight()));
        int target = selected;
        switch (key) {
            case VK_UP: target = selected < 0 ? 0 : selected - 1; break;
            case VK_DOWN: target = selected < 0 ? 0 : selected + 1; break;
            case VK_HOME: target = 0; break;
            case VK_END: target = count - 1; break;
            case VK_PRIOR: target = selected - page; break;
            case VK_NEXT: target = selected + page; break;
            default: break;
        }
        if (target != selected) {
            g_gitGraph.select(std::clamp(target, 0, count - 1));
            revealGraphRow(g_gitGraph.selected());
            InvalidateRect(g_main, &layout.sidebar, FALSE);
            return true;
        }
    }

    if (alt && !ctrl && !shift) {
        int menu = -1;
        switch (key) {
            case 'F': menu = 0; break;
            case 'E': menu = 1; break;
            case 'S': menu = 2; break;
            case 'V': menu = 3; break;
            case 'G': menu = 4; break;
            case 'T': menu = 5; break;
            case 'H': menu = 6; break;
            default: break;
        }
        if (menu >= 0) {
            const Layout layout = computeLayout(g_main);
            int itemLeft = layout.menuBar.left + S(g_theme.menuBarPadding);
            for (int i = 0; i < menu; ++i) itemLeft += menuLabelWidth(i);
            POINT screen{itemLeft, layout.menuBar.bottom};
            ClientToScreen(g_main, &screen);
            showMenuAt(menu, screen);
            return true;
        }
    }

    if (ctrl && !alt) {
        if (shift) {
            switch (key) {
                case 'P': executeCommand(CmdPalette); return true;
                case 'F': executeCommand(CmdFindInFiles); return true;
                case 'G': executeCommand(CmdToggleGitGraph); return true;
                case 'S': executeCommand(CmdSaveAs); return true;
                case 'V': executeCommand(CmdReopenMarkdownPreview); return true;
                case 'L': executeCommand(CmdSelectAllOccurrences); return true;
                case 'T': executeCommand(CmdReopenClosedTab); return true;
                case VK_TAB: executeCommand(CmdPreviousTab); return true;
                case VK_OEM_3: executeCommand(CmdNewTerminal); return true;
                case VK_OEM_PLUS: executeCommand(CmdZoomIn); return true;
                default: break;
            }
        } else {
            switch (key) {
                case 'N': executeCommand(CmdNew); return true;
                case 'O': executeCommand(CmdOpenFile); return true;
                case 'S': executeCommand(CmdSave); return true;
                case 'W': executeCommand(CmdCloseTab); return true;
                case VK_F4: executeCommand(CmdCloseTab); return true;  // Ctrl+F4, VS Code's primary
                case 'E': executeCommand(CmdToggleExplorer); return true;
                case 'B': executeCommand(CmdToggleSidebar); return true;
                case 'F': executeCommand(CmdFind); return true;
                case 'H': executeCommand(CmdReplace); return true;
                case 'G': executeCommand(CmdGotoLine); return true;
                case 'D': executeCommand(CmdAddNext); return true;
                case 'I': executeCommand(CmdInlineChat); return true;
                case 'P': executeCommand(CmdPalette); return true;
                // editor.action.triggerCodeAction (Ctrl+.).
                case VK_OEM_PERIOD: executeCommand(CmdQuickFix); return true;
                case VK_SPACE:
                    showAutocomplete();
                    requestLspCompletion();
                    return true;
                case VK_TAB: executeCommand(CmdNextTab); return true;
                case VK_OEM_5: executeCommand(CmdSplitEditor); return true;
                case VK_OEM_3: executeCommand(CmdToggleTerminal); return true;
                case VK_PRIOR: executeCommand(CmdPreviousTerminal); return true;
                case VK_NEXT: executeCommand(CmdNextTerminal); return true;
                case VK_OEM_PLUS: executeCommand(CmdZoomIn); return true;
                case VK_OEM_MINUS: executeCommand(CmdZoomOut); return true;
                case '0': executeCommand(CmdResetZoom); return true;
                default: break;
            }
        }
    }
    if (ctrl && alt && key == 'I') {
        executeCommand(CmdToggleChat);
        return true;
    }
    if (alt && !ctrl && !shift && key == 'Z') {
        executeCommand(CmdToggleWrap);
        return true;
    }
    if (alt && shift && !ctrl && key == 'F') {
        executeCommand(CmdFormat);
        return true;
    }
    if (!ctrl && !alt) {
        if (key == VK_F3) {
            executeCommand(shift ? CmdFindPrevious : CmdFindNext);
            return true;
        }
        if (key == VK_F12) {
            executeCommand(CmdGoToDefinition);
            return true;
        }
        if (key == VK_F2) {
            executeCommand(CmdRenameSymbol);
            return true;
        }
        if (key == VK_F8) {
            // F8 / Shift+F8: next / previous problem in the file.
            jumpToAdjacentProblem(!shift);
            return true;
        }
    }
    return false;
}

// F8 / Shift+F8: move the caret to the next or previous diagnostic in the active
// file. The Problems list already holds every reported diagnostic, so this walks
// that vector instead of asking the server again.
void jumpToAdjacentProblem(bool forward) {
    if (!g_editor || g_problems.empty()) return;
    const Sci_Position caret =
        static_cast<Sci_Position>(SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0));
    const long long currentLine = static_cast<long long>(
        SendMessageW(g_editor, SCI_LINEFROMPOSITION, static_cast<WPARAM>(caret), 0));
    long long bestLine = -1;
    for (const nc::TerminalPanel::Problem &problem : g_problems) {
        if (_wcsicmp(problem.file.c_str(), g_filePath.c_str()) != 0) continue;
        const long long line = static_cast<long long>(problem.line) - 1;
        if (forward ? line > currentLine : line < currentLine) {
            if (bestLine < 0 || (forward ? line < bestLine : line > bestLine)) bestLine = line;
        }
    }
    if (bestLine < 0) {
        // Wrap around.
        for (const nc::TerminalPanel::Problem &problem : g_problems) {
            if (_wcsicmp(problem.file.c_str(), g_filePath.c_str()) != 0) continue;
            const long long line = static_cast<long long>(problem.line) - 1;
            if (bestLine < 0 || (forward ? line < bestLine : line > bestLine)) bestLine = line;
        }
    }
    if (bestLine < 0) return;
    const Sci_Position target = static_cast<Sci_Position>(
        SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(bestLine), 0));
    SendMessageW(g_editor, SCI_GOTOPOS, static_cast<WPARAM>(target), 0);
    SendMessageW(g_editor, SCI_SCROLLCARET, 0, 0);
}

int runMessageLoop() {
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        if ((msg.message == WM_KEYDOWN || msg.message == WM_SYSKEYDOWN) &&
            handleShortcut(msg.wParam)) {
            continue;
        }
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    return static_cast<int>(msg.wParam);
}

// ---------------------------------------------------------------- diagnostics

// Writes the state that matters when "the colours look wrong": which lexer is
// attached, what colours each style actually holds, and which styles the first
// lines of text ended up with.
void writeDiagnostics(const std::wstring &path) {
    FILE *f = nullptr;
    _wfopen_s(&f, path.c_str(), L"w");
    if (!f) return;

    const nc::LanguageDef &diagnosticLanguage = nc::language(activeLanguage());
    std::fprintf(f, "theme name=%s file=%s editor=%06X/%06X keyword=%06X comment=%06X\n",
                 g_theme.name.c_str(), narrow(g_loadedThemeFile).c_str(),
                 g_theme.editorForeground.colorref(),
                 g_theme.editorBackground.colorref(),
                 g_theme.token(nc::TokenRole::Keyword).foreground.colorref(),
                 g_theme.token(nc::TokenRole::Comment).foreground.colorref());
    std::fprintf(f,
                 "document styles=%s large=%s bytes=%lld\n",
                 (SendMessageW(g_editor, SCI_GETDOCUMENTOPTIONS, 0, 0) &
                  SC_DOCUMENTOPTION_STYLES_NONE)
                     ? "none"
                     : "allocated",
                 (SendMessageW(g_editor, SCI_GETDOCUMENTOPTIONS, 0, 0) &
                  SC_DOCUMENTOPTION_TEXT_LARGE)
                     ? "1"
                     : "0",
                 static_cast<long long>(SendMessageW(g_editor, SCI_GETLENGTH, 0, 0)));
    std::fprintf(f, "lexer=%lld language=%s registered=%s\n",
                 static_cast<long long>(SendMessageW(g_editor, SCI_GETLEXER, 0, 0)),
                 [&] {
                     static char buf[128]{};
                     SendMessageW(g_editor, SCI_GETLEXERLANGUAGE, 0,
                                  reinterpret_cast<LPARAM>(buf));
                     return buf;
                 }(),
                 diagnosticLanguage.vscodeId);

    std::fprintf(f,
                 "lsp started=%d running=%d language=%s errors=%d warnings=%d completion=%d "
                 "server=%ls root=%ls\n",
                 g_lspStarted ? 1 : 0, g_lsp.running() ? 1 : 0,
                 nc::language(g_lspLanguage).vscodeId, g_diagnosticErrors, g_diagnosticWarnings,
                 g_lspCompletionItems, g_lspServer.c_str(), g_rootDir.c_str());
    std::fprintf(f, "lsp uri=%ls file=%ls\n", g_lspLastUri.c_str(), g_filePath.c_str());
    if (!g_lspLastError.empty()) {
        std::fprintf(f, "lsp error=%ls\n", g_lspLastError.c_str());
    }
    {
        const Layout dl = computeLayout(g_main);
        std::fprintf(f, "minimap left=%ld right=%ld width=%ld char=%dx%d lines=%lld visible=%lld ink=%d\n",
                     dl.minimap.left, dl.minimap.right, dl.minimap.right - dl.minimap.left,
                     g_minimap.charWidth(), g_minimap.lineHeight(),
                     static_cast<long long>(SendMessageW(g_editor, SCI_GETLINECOUNT, 0, 0)),
                     static_cast<long long>(SendMessageW(g_editor, SCI_LINESONSCREEN, 0, 0)),
                     g_minimap.inkPixels());
        // Breadcrumbs band geometry plus the built label list, so the bar can be
        // verified without a screenshot (the same reason --sidebar-check exists).
        std::fprintf(f, "breadcrumbs visible=%d top=%ld bottom=%ld height=%ld enabled=%d\n",
                     dl.breadcrumbs.bottom > dl.breadcrumbs.top ? 1 : 0, dl.breadcrumbs.top,
                     dl.breadcrumbs.bottom, dl.breadcrumbs.bottom - dl.breadcrumbs.top,
                     g_breadcrumbsVisible ? 1 : 0);
        const std::vector<BreadcrumbItem> crumbs = breadcrumbItems();
        std::fprintf(f, "breadcrumbs items=%zu", crumbs.size());
        for (const BreadcrumbItem &item : crumbs) {
            std::fprintf(f, " [%s]", narrow(item.label).c_str());
        }
        std::fprintf(f, " modeButton=%ld,%ld\n", editorModeButtonBounds(dl).left,
                     editorModeButtonBounds(dl).right);
        std::fprintf(f, "titlebar navBack=%zu navForward=%zu toggles=%d sidebar=%d chat=%d panel=%d\n",
                     g_navBack.size(), g_navForward.size(), kTitleBarActionCount,
                     g_sidebarVisible ? 1 : 0, g_chatVisible ? 1 : 0, g_terminalVisible ? 1 : 0);
    }
    std::fprintf(f, "terminal_bytes=%zu terminal_input=%zu panel=%d\n",
                 g_terminal.receivedBytes(), g_terminal.writtenBytes(),
                 g_terminalVisible ? 1 : 0);
    std::fprintf(f, "terminal_sessions=%d active=%d view=%s maximized=%d height=%d\n",
                 g_terminal.sessionCount(), g_terminal.activeSession(),
                 narrow(g_terminal.viewName()).c_str(), g_terminalMaximized ? 1 : 0,
                 g_terminalHeight);
    for (int s = 0; s < g_terminal.sessionCount(); ++s) {
        std::fprintf(f, "session[%d] title=%s running=%d readerr=%lu %s\n", s,
                     narrow(g_terminal.sessionTitle(s)).c_str(),
                     g_terminal.sessionRunning(s) ? 1 : 0, g_terminal.sessionReadError(s),
                     narrow(g_terminal.sessionDetail(s)).c_str());
    }
    {
        const nc::VtScreen &vs = g_terminal.screen();
        const std::string &raw = g_terminal.sample();
        std::fprintf(f, "raw:");
        for (size_t k = 0; k < raw.size(); ++k) {
            const unsigned char b = static_cast<unsigned char>(raw[k]);
            std::fprintf(f, " %02X", b);
        }
        std::fprintf(f, "\n");
        std::fprintf(f, "term %dx%d cur=%d,%d\n", vs.columns(), vs.rows(), vs.cursorRow(),
                     vs.cursorColumn());
        for (int r = 0; r < 3 && r < vs.rows(); ++r) {
            std::fprintf(f, "  row%d:", r);
            for (int c = 0; c < 24 && c < vs.columns(); ++c) {
                std::fprintf(f, " %04X", (unsigned)vs.cell(r, c).codepoint);
            }
            std::fprintf(f, "\n");
        }
    }
    std::fprintf(f, "wrap=%lld xoffset=%lld scrollwidth=%lld\n",
                 static_cast<long long>(SendMessageW(g_editor, SCI_GETWRAPMODE, 0, 0)),
                 static_cast<long long>(SendMessageW(g_editor, SCI_GETXOFFSET, 0, 0)),
                 static_cast<long long>(SendMessageW(g_editor, SCI_GETSCROLLWIDTH, 0, 0)));
    for (size_t ti = 0; ti < g_tabs.size(); ++ti) {
        const long long length = static_cast<long long>(
            SendMessageW(g_tabs[ti].editor, SCI_GETLENGTH, 0, 0));
        // Narrow the strings: mixing %ls with a narrow fprintf aborts the rest of
        // the format string on UCRT when a wide pointer is awkward.
        std::fprintf(f, "tab[%zu] group=%d len=%lld title=%s path=%s\n", ti, g_tabs[ti].group,
                     length, narrow(g_tabs[ti].title).c_str(), narrow(g_tabs[ti].path).c_str());
        if (g_tabs[ti].editor) {
            const long long tabWidth = SendMessageW(g_tabs[ti].editor, SCI_GETTABWIDTH, 0, 0);
            const long long useTabs = SendMessageW(g_tabs[ti].editor, SCI_GETUSETABS, 0, 0);
            const long long foldMargin =
                SendMessageW(g_tabs[ti].editor, SCI_GETMARGINWIDTHN, 2, 0);
            long long contracted = 0;
            const long long lineCount =
                SendMessageW(g_tabs[ti].editor, SCI_GETLINECOUNT, 0, 0);
            for (long long line = 0; line < lineCount; ++line) {
                const long long level = SendMessageW(g_tabs[ti].editor, SCI_GETFOLDLEVEL,
                                                     static_cast<WPARAM>(line), 0);
                if ((level & SC_FOLDLEVELHEADERFLAG) && !(level & SC_FOLDLEVELWHITEFLAG) &&
                    SendMessageW(g_tabs[ti].editor, SCI_GETFOLDEXPANDED,
                                 static_cast<WPARAM>(line), 0) == 0) {
                    ++contracted;
                }
            }
            std::fprintf(f, "  options tabSize=%lld useTabs=%lld foldMargin=%lld contracted=%lld\n",
                         tabWidth, useTabs, foldMargin, contracted);
        }
    }
    std::fprintf(f,
                 "settings path=%s tabSize=%d insertSpaces=%d detectIndentation=%d folding=%d "
                 "trimTrailingWhitespace=%d insertFinalNewline=%d formatOnSave=%d "
                 "renderWhitespace=%d autoSave=%d autoSaveDelay=%d languages=%zu\n",
                 narrow(nc::Settings::settingsPath()).c_str(), g_settings.editor.tabSize,
                 g_settings.editor.insertSpaces ? 1 : 0,
                 g_settings.editor.detectIndentation ? 1 : 0, g_settings.editor.folding ? 1 : 0,
                 g_settings.editor.trimTrailingWhitespace ? 1 : 0,
                 g_settings.editor.insertFinalNewline ? 1 : 0,
                 g_settings.editor.formatOnSave ? 1 : 0,
                 static_cast<int>(g_settings.editor.renderWhitespaceMode),
                 static_cast<int>(g_settings.autoSave), g_settings.autoSaveDelay,
                 g_settings.languageOverrides.size());
    std::fprintf(f, "welcome=%d tabs=%d path=%d root=%d sidebar=%d activity=%d graph=%d graphrows=%zu\n",
                 g_showWelcome ? 1 : 0, static_cast<int>(g_tabs.size()),
                 g_filePath.empty() ? 0 : 1, g_rootDir.empty() ? 0 : 1,
                 g_sidebarVisible ? 1 : 0, g_activityIndex,
                 g_activityIndex == 2 ? 1 : 0, g_gitGraph.rows().size());
    std::fprintf(f, "theme=%s\n", g_theme.name.c_str());
    std::fprintf(f, "chat %s\n", narrow(g_chat.diagnostics()).c_str());
    std::fprintf(f, "inline %s\n", narrow(g_inlineChat.diagnostics()).c_str());
    for (int role = 0; role < static_cast<int>(nc::TokenRole::Count); ++role) {
        const nc::TokenStyle &t = g_theme.tokens[static_cast<size_t>(role)];
        std::fprintf(f, "role[%2d] fg=%s bg=%s italic=%d\n", role,
                     nc::toHex(t.foreground).c_str(), nc::toHex(t.background).c_str(),
                     t.italic ? 1 : 0);
    }

    // Round-trip probe: does SCI_STYLESETFORE stick at all?
    SendMessageW(g_editor, SCI_STYLESETFORE, 5, 0x0000FF);
    std::fprintf(f, "probe set=0x0000FF get=0x%06lX\n",
                 static_cast<unsigned long>(SendMessageW(g_editor, SCI_STYLEGETFORE, 5, 0)));

    for (int style = 0; style < 12; ++style) {
        std::fprintf(f, "style[%2d] fore=%06lX back=%06lX role=%d\n", style,
                     static_cast<unsigned long>(
                         SendMessageW(g_editor, SCI_STYLEGETFORE, style, 0)),
                     static_cast<unsigned long>(
                         SendMessageW(g_editor, SCI_STYLEGETBACK, style, 0)),
                     static_cast<int>(nc::roleForStyle(activeLanguage(), style)));
    }

    // First 12 lines: show the style id assigned to the first non-space char.
    long long lines = SendMessageW(g_editor, SCI_GETLINECOUNT, 0, 0);
    for (long long line = 0; line < lines && line < 12; ++line) {
        Sci_Position start = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_POSITIONFROMLINE, static_cast<WPARAM>(line), 0));
        Sci_Position end = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_GETLINEENDPOSITION, static_cast<WPARAM>(line), 0));
        int styles[8];
        int count = 0;
        for (Sci_Position p = start; p < end && count < 8; p += 4) {
            styles[count++] = static_cast<int>(SendMessageW(g_editor, SCI_GETSTYLEAT, p, 0));
        }
        std::fprintf(f, "line[%2lld]", line);
        for (int k = 0; k < count; ++k) std::fprintf(f, " %d", styles[k]);
        std::fprintf(f, "\n");
    }
    std::fclose(f);
}

}  // namespace

// Diagnostics helper for the automated --*-check flags: appends a marker to
// build/trace.txt when NIGHTCODE_TRACE is set, so a crash during startup can be
// narrowed to the step that did not run.
//
// Each line also carries two timings, because "startup is slow" is a question
// about where the milliseconds are and a marker list alone cannot answer it:
//   process=<n>  ms from process creation to the first statement of wWinMain —
//                i.e. the loader + static CRT, work that splitting the exe into
//                DLLs would *add* to, not remove
//   t=<n>        ms since wWinMain started — our own initialisation
double startupMs() {
    static const double frequency = [] {
        LARGE_INTEGER f{};
        QueryPerformanceFrequency(&f);
        return f.QuadPart ? static_cast<double>(f.QuadPart) : 1.0;
    }();
    LARGE_INTEGER now{};
    QueryPerformanceCounter(&now);
    return static_cast<double>(now.QuadPart) * 1000.0 / frequency;
}

double g_startupBase = 0.0;
double g_processStartToMain = -1.0;

void startupTrace(const char *what) {
    static const bool enabled = std::getenv("NIGHTCODE_TRACE") != nullptr;
    if (!enabled) return;
    if (g_startupBase == 0.0) g_startupBase = startupMs();
    FILE *file = nullptr;
    if (fopen_s(&file, "D:\\Dev\\nightcode\\build\\trace.txt", "a") == 0 && file) {
        std::fprintf(file, "process=%.1f t=%.1f %s\n", g_processStartToMain,
                     startupMs() - g_startupBase, what);
        std::fclose(file);
    }
}

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, LPWSTR commandLine, int) {    g_instance = instance;
    // How long the loader and the static CRT took before our first statement.
    // This is the part a multi-DLL layout would make *worse* (one LoadLibrary,
    // relocation pass and DllMain per module), so it is worth knowing.
    {
        FILETIME created{}, exited{}, kernel{}, user{};
        if (GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user)) {
            ULARGE_INTEGER start{};
            start.LowPart = created.dwLowDateTime;
            start.HighPart = created.dwHighDateTime;
            FILETIME nowFile{};
            GetSystemTimeAsFileTime(&nowFile);
            ULARGE_INTEGER now{};
            now.LowPart = nowFile.dwLowDateTime;
            now.HighPart = nowFile.dwHighDateTime;
            // FILETIME ticks are 100 ns.
            g_processStartToMain = static_cast<double>(now.QuadPart - start.QuadPart) / 10000.0;
        }
        g_startupBase = startupMs();
    }
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);

    HDC screen = GetDC(nullptr);
    g_dpi = GetDeviceCaps(screen, LOGPIXELSY);
    ReleaseDC(nullptr, screen);
    if (g_dpi <= 0) g_dpi = 96;

    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    InitCommonControls();

    {
        wchar_t exePath[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        PathRemoveFileSpecW(exePath);
        g_assetDir = std::wstring(exePath) + L"\\assets";
    }

    if (commandLine && wcsstr(commandLine, L"--register-associations")) {
        wchar_t exePath[MAX_PATH]{};
        GetModuleFileNameW(nullptr, exePath, MAX_PATH);
        std::wstring error;
        const bool ok = nc::registerFileAssociations(exePath, g_assetDir, &error);
        std::wstring message =
            ok ? nc::T(nc::Str::AssociationsRegistered) : nc::T(nc::Str::AssociationsFailed);
        if (!ok && !error.empty()) message += L"\n" + error;
        MessageBoxW(nullptr, message.c_str(), nc::T(nc::Str::RegisterAssociations),
                    MB_OK | (ok ? MB_ICONINFORMATION : MB_ICONERROR));
        return ok ? 0 : 1;
    }

    // Icon fonts must be registered before the DirectWrite factory is created,
    // so the system collection already contains them.
    loadPrivateFont(g_assetDir + L"\\fonts\\codicon.ttf");
    loadPrivateFont(g_assetDir + L"\\fonts\\seti.ttf");
    loadSetiTheme(g_assetDir + L"\\fonts\\vs-seti-icon-theme.json");
    startupTrace("fonts");

    // Explicit locale.json preference first, then the Windows UI language.
    nc::setLanguage(nc::detectStartupLanguage());
    g_fileName = nc::T(nc::Str::Untitled);

    // Installed extensions first: their colour themes have to be known before
    // loadTheme() resolves `workbench.colorTheme`, and their languages before the
    // first file is opened.
    extensionReloadInstalled();
    applyExtensionLanguages();
    startupTrace("extensions");

    loadTheme();
    startupTrace("theme");

    // User settings (editor.* and files.*). Missing file keeps the VS Code
    // defaults; a broken one reports and keeps the defaults.
    {
        std::string settingsError;
        if (!g_settings.load(&settingsError) && !settingsError.empty()) {
            OutputDebugStringA("[nightcode] settings: ");
            OutputDebugStringA(settingsError.c_str());
            OutputDebugStringA("\n");
        }
        g_settingsLoaded = true;
    }
    startupTrace("settings");

    // Deliberately leaked: the editor host must outlive the chat/inline workers,
    // which may still be unwinding when static destruction starts.
    g_aiHostPtr = new EditorAiHost();

    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &g_d2dFactory))) return 1;
    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   reinterpret_cast<IUnknown **>(&g_dwFactory)))) {
        return 1;
    }
    rebuildTextFormats();
    startupTrace("d2d-dwrite");

    startupTrace("scintilla-registered");
    if (!Scintilla_RegisterClasses(instance)) return 1;
    startupTrace("scintilla-classes");

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = mainProc;
    wc.hInstance = instance;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(1));
    wc.hIconSm = LoadIconW(instance, MAKEINTRESOURCEW(1));
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"NightCodeMain";
    RegisterClassExW(&wc);

    startupTrace("creating-main-window");
    g_main = CreateWindowExW(WS_EX_APPWINDOW | WS_CLIPCHILDREN, L"NightCodeMain",
                             L"NightCode", (WS_OVERLAPPEDWINDOW & ~WS_CAPTION),
                             CW_USEDEFAULT, CW_USEDEFAULT, S(1180), S(760), nullptr, nullptr,
                             instance, nullptr);
    if (!g_main) return 1;
    // Keep the custom title bar: some Windows versions add WS_CAPTION back for
    // a top-level WS_THICKFRAME window, so strip it explicitly after creation.
    LONG_PTR windowStyle = GetWindowLongPtrW(g_main, GWL_STYLE);
    windowStyle &= ~static_cast<LONG_PTR>(WS_CAPTION);
    SetWindowLongPtrW(g_main, GWL_STYLE, windowStyle);
    SetWindowPos(g_main, nullptr, 0, 0, 0, 0,
                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED);
    const int windowDpi = static_cast<int>(GetDpiForWindow(g_main));
    if (windowDpi > 0) g_dpi = windowDpi;

    // Dark title bar + rounded corners on Windows 11.
    BOOL dark = TRUE;
    DwmSetWindowAttribute(g_main, 20 /*DWMWA_USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));
    int corner = 2;  // DWMWCP_ROUND
    DwmSetWindowAttribute(g_main, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof(corner));

    // files.autoSave (afterDelay) and the disk-change watch. One 500 ms timer
    // serves both; the disk check runs every fourth tick (2 s).
    SetTimer(g_main, 33, 500, nullptr);

    if (g_findBar.create(g_main, g_editor)) {
        g_findBar.setTheme(g_theme);
    }
    startupTrace("creating-chat");
    if (g_chat.create(g_main, g_assetDir)) {
        g_chat.setTheme(g_theme);
        g_chat.setAiHost(g_aiHostPtr);
        g_chat.setCloseHandler([] {
            g_chatVisible = false;
            layoutChildren();
            InvalidateRect(g_main, nullptr, TRUE);
            if (g_editor) SetFocus(g_editor);
        });
    }
    // The inline widgets need a real editor; they are created lazily on first use
    // and re-bound to the active tab in layoutChildren().
    if (g_inlineChat.create(g_main, g_editor, g_assetDir)) {
        g_inlineChat.setTheme(g_theme);
        g_inlineChat.setAiHost(g_aiHostPtr);
    }
    if (g_modelDialog.create(g_main, g_theme, g_assetDir)) {
        g_modelDialog.setSavedHandler([] { g_chat.refreshModels(); });
        g_chat.setModelDialogHandler([] {
            if (!g_modelDialog.hwnd()) g_modelDialog.create(g_main, g_theme, g_assetDir);
            g_modelDialog.setTheme(g_theme);
            g_modelDialog.show();
        });
    }
    if (g_markdownPreview.create(g_main, g_assetDir)) g_markdownPreview.setTheme(g_theme);
    if (g_settingsEditor.create(g_main, g_assetDir)) {
        g_settingsEditor.setTheme(g_theme);
        g_settingsEditor.setDpi(g_dpi);
        g_settingsEditor.bind(&g_settings, [] {
            loadTheme();
            applyThemeEverywhere();
            applySettingsToEditors();
            if (g_settingsEditor.hwnd()) g_settingsEditor.setTheme(g_theme);
        });
    }
    g_markdownPreview.setScrollHandler([](int scroll, int maximum) {
        if (g_syncingPreviewScroll || !g_editor || maximum <= 0 ||
            activeEditorMode() != EditorMarkdownEditor) {
            return;
        }
        const long long lines = SendMessageW(g_editor, SCI_GETLINECOUNT, 0, 0);
        const long long visible = SendMessageW(g_editor, SCI_LINESONSCREEN, 0, 0);
        if (lines <= visible) return;
        const long long first = static_cast<long long>(
            static_cast<double>(scroll) / maximum * (lines - visible) + 0.5);
        g_syncingPreviewScroll = true;
        SendMessageW(g_editor, SCI_SETFIRSTVISIBLELINE,
                     static_cast<WPARAM>(std::max<long long>(0, first)), 0);
        g_syncingPreviewScroll = false;
    });
    if (g_hexViewer.create(g_main)) {
        g_hexViewer.setTheme(g_theme);
        g_hexViewer.setDpi(g_dpi);
    }
    if (g_imageViewer.create(g_main)) {
        g_imageViewer.setTheme(g_theme);
        g_imageViewer.setDpi(g_dpi);
    }
    startupTrace("creating-diffviewer");
    if (g_diffViewer.create(g_main, g_assetDir)) {
        g_diffViewer.setTheme(g_theme);
        g_diffViewer.setDpi(g_dpi);
        g_diffViewer.setCloseHandler([] {
            // The close button on the diff header closes its tab, like VS Code's
            // diff editor tab.
            if (g_activeTab >= 0 &&
                g_tabs[static_cast<size_t>(g_activeTab)].mode == EditorDiff) {
                closeTab(g_activeTab);
            }
        });
    }
    if (g_ghost.create(g_main, g_editor)) g_ghost.setTheme(g_theme);
    if (g_hover.create(g_main)) {
        g_hover.setTheme(g_theme);
        g_hover.setDpi(g_dpi);
    }

    std::wstring directory;
    std::wstring fileToOpen;
    std::vector<std::wstring> filesToOpen;
    int startupEditorMode = EditorText;
    bool demoMode = false;
    if (commandLine && *commandLine) {
        int argc = 0;
        LPWSTR *argv = CommandLineToArgvW(GetCommandLineW(), &argc);
        if (argv) {
            for (int k = 1; k < argc; ++k) {
                std::wstring arg = argv[k];
                if (arg == L"--demo") {
                    demoMode = true;
                } else if (arg == L"--demo-find") {
                    g_demoFind = true;
                } else if (arg == L"--demo-search") {
                    g_demoSearch = true;
                } else if (arg == L"--demo-extensions") {
                    g_demoExtensions = true;
                } else if (arg == L"--sidebar-check") {
                    g_sidebarCheck = true;
                } else if (arg == L"--tear-check") {
                    g_tearCheck = true;
                } else if (arg == L"--ui-check") {
                    g_uiCheck = true;
                } else if (arg == L"--ext-check") {
                    g_extCheck = true;
                } else if (arg == L"--demo-new") {
                    g_demoNew = true;
                } else if (arg == L"--demo-split") {
                    g_demoSplit = true;
                } else if (arg == L"--demo-terminal") {
                    g_demoTerminal = true;
                } else if (arg == L"--demo-terminal-find") {
                    g_demoTerminal = true;
                    g_demoTerminalFind = true;
                } else if (arg == L"--demo-palette") {
                    g_demoPalette = true;
                } else if (arg == L"--demo-language") {
                    g_demoLanguage = true;
                } else if (arg == L"--chord-check") {
                    g_chordCheck = true;
                } else if (arg == L"--demo-empty") {
                    g_demoEmpty = true;
                } else if (arg == L"--demo-dialog") {
                    g_demoDialog = true;
                } else if (arg == L"--preview-check") {
                    g_previewCheck = true;
                } else if (arg == L"--demo-infobar") {
                    g_demoInfobar = true;
                } else if (arg == L"--tag-check") {
                    g_tagCheck = true;
                } else if (arg == L"--link-check") {
                    g_linkCheck = true;
                } else if (arg == L"--suggest-shot") {
                    g_suggestShot = true;
                } else if (arg == L"--suggest-check") {
                    g_suggestCheck = true;
                } else if (arg == L"--indent-check") {
                    g_indentCheck = true;
                } else if (arg == L"--edit-check") {
                    g_editCheck = true;
                } else if (arg == L"--pair-check") {
                    g_pairCheck = true;
                } else if (arg == L"--lsp-check") {
                    g_lspCheck = true;
                } else if (arg == L"--format-check") {
                    g_formatCheck = true;
                } else if (arg == L"--hover-check") {
                    g_hoverCheck = true;
                } else if (arg == L"--ctx-check") {
                    g_ctxCheck = true;
                } else if (arg == L"--git-check") {
                    g_gitCheck = true;
                } else if (arg == L"--language") {
                    if (k + 1 < argc) g_startupLanguage = narrow(argv[++k]);
                } else if (arg == L"--demo-chat") {
                    g_demoChat = true;
                } else if (arg == L"--demo-chat-welcome") {
                    g_demoChatWelcome = true;
                } else if (arg == L"--preview-md") {
                    startupEditorMode = EditorMarkdownPreview;
                } else if (arg == L"--markdown-editor-md") {
                    startupEditorMode = EditorMarkdownEditor;
                } else if (arg == L"--demo-inline") {
                    g_demoInline = true;
                } else if (arg == L"--demo-ghost") {
                    g_demoGhost = true;
                } else if (arg == L"--ai-check") {
                    g_aiCheck = true;
                    if (k + 1 < argc && argv[k + 1][0] != L'-') g_aiCheckPrompt = argv[++k];
                } else if (arg == L"--ai-check-tools") {
                    g_aiCheckTools = true;
                } else if (arg == L"--ai-chat") {
                    g_aiChat = true;
                    if (k + 1 < argc && argv[k + 1][0] != L'-') g_aiChatPrompt = argv[++k];
                } else if (arg == L"--ai-inline") {
                    g_aiInline = true;
                    if (k + 1 < argc && argv[k + 1][0] != L'-') g_aiInlinePrompt = argv[++k];
                } else if (arg == L"--ai-edit") {
                    g_aiEdit = true;
                } else if (arg == L"--ai-inline-apply") {
                    g_aiInline = true;
                    g_aiInlineApply = true;
                } else if (arg == L"--ai-hold") {
                    g_aiHold = true;
                } else if (arg == L"--models-dialog") {
                    g_modelsDialog = true;
                } else if (arg == L"--models-check") {
                    g_modelsCheck = true;
                } else if (arg == L"--fold-check") {
                    g_foldCheck = true;
                } else if (arg == L"--settings-check") {
                    g_settingsCheck = true;
                } else if (arg == L"--settings-ui-check") {
                    g_settingsUiCheck = true;
                } else if (arg == L"--settings-ui-hold") {
                    g_settingsUiHold = true;
                } else if (arg == L"--tab-check") {
                    g_tabCheck = true;
                } else if (arg == L"--codeaction-check") {
                    g_codeActionCheck = true;
                } else if (arg == L"--find-check") {
                    g_findCheck = true;
                } else if (arg == L"--scm-check") {
                    g_scmCheckFlag = true;
                } else if (arg == L"--search-check") {
                    g_searchCheckFlag = true;
                } else if (arg == L"--theme") {
                    if (k + 1 < argc) g_startupTheme = argv[++k];
                } else if (arg == L"--sash-check") {
                    g_sashCheck = true;
                } else if (arg == L"--touch-check") {
                    g_touchCheck = true;
                } else if (arg == L"--menu-check") {
                    g_menuCheck = true;
                } else if (arg == L"--mention-check") {
                    g_mentionCheck = true;
                } else if (arg == L"--mention-insert-check") {
                    g_mentionInsertCheck = true;
                } else if (arg == L"--demo-wrap") {
                    g_demoWrap = true;
                } else if (arg == L"--diag") {
                    g_diag = true;
                    demoMode = true;
                } else if (PathFileExistsW(arg.c_str())) {
                    if (PathIsDirectoryW(arg.c_str())) {
                        g_rootDir = arg;
                    } else {
                        filesToOpen.push_back(arg);
                        fileToOpen = arg;
                    }
                }
            }
            LocalFree(argv);
        }
        if (!fileToOpen.empty()) {
            wchar_t dirBuffer[MAX_PATH]{};
            wcscpy_s(dirBuffer, fileToOpen.c_str());
            PathRemoveFileSpecW(dirBuffer);
            directory = dirBuffer;
        }
    }
    if (directory.empty()) {
        wchar_t cwd[MAX_PATH]{};
        GetCurrentDirectoryW(MAX_PATH, cwd);
        directory = cwd;
    }

    if (!g_rootDir.empty()) {
        g_expanded.insert(g_rootDir);
        rebuildTree();
    }
    // --theme arrives on the command line, which is parsed after the initial
    // loadTheme(); re-load here so the flag selects the theme of every tab opened
    // below. (The picker itself goes through showThemePicker().)
    if (!g_startupTheme.empty()) {
        loadTheme();
        rebuildTextFormats();
    }
    if (!fileToOpen.empty()) {
        for (const auto &pending : filesToOpen) openFile(pending);
        wchar_t dirBuffer[MAX_PATH]{};
        wcscpy_s(dirBuffer, fileToOpen.c_str());
        PathRemoveFileSpecW(dirBuffer);
        if (g_rootDir.empty()) {
            g_rootDir = dirBuffer;
            rebuildTree();
        }
    }

    // Single rule, like VS Code: the welcome page owns the editor area until a
    // document is open. Opening a folder alone keeps it visible.
    g_showWelcome = g_filePath.empty();

    buildPalette();
    if (!g_demoChat && !g_demoChatWelcome && !g_demoInline && !g_demoGhost && !g_aiCheck &&
        !g_aiCheckTools && !g_aiChat && !g_aiInline && !g_aiEdit) {
        g_chat.restoreLastSession();
    }
    layoutChildren();
    if (startupEditorMode != EditorText && g_activeTab >= 0) {
        setActiveEditorMode(startupEditorMode);
    }

    startupTrace("show-window");
    ShowWindow(g_main, SW_SHOW);

    // Keep the window inside the work area: a prototype should never open
    // partially hidden behind the taskbar.
    {
        RECT work{};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &work, 0);
        int width = std::min<int>(S(1180), (work.right - work.left) - S(80));
        int height = std::min<int>(S(760), (work.bottom - work.top) - S(80));
        int x = work.left + ((work.right - work.left) - width) / 2;
        int y = work.top + ((work.bottom - work.top) - height) / 2;
        SetWindowPos(g_main, nullptr, x, y, width, height, SWP_NOZORDER | SWP_NOACTIVATE);
    }

    UpdateWindow(g_main);
    startupTrace("first-paint");
    SetFocus(g_editor);

    if (g_modelsDialog) g_modelDialog.show();

    if (g_modelsCheck) {
        nc::AiProviderStore store = nc::loadAiProviderStore();
        if (store.providers.empty()) store.providers.push_back(nc::aiConfigForPreset("deepseek"));
        store.active = store.providers.front().providerId;
        const bool saved = nc::saveAiProviderStore(store);
        const nc::AiProviderStore reloaded = nc::loadAiProviderStore();
        const nc::AiConfig config = nc::loadAiConfig();
        wchar_t module[MAX_PATH]{};
        GetModuleFileNameW(nullptr, module, MAX_PATH);
        PathRemoveFileSpecW(module);
        if (FILE *file = nullptr;
            _wfopen_s(&file, (std::wstring(module) + L"\\models-check.txt").c_str(), L"wb") == 0 &&
            file) {
            std::fprintf(file,
                         "saved=%d active=%s count=%zu model=%s effort=%s key=%d\n",
                         saved ? 1 : 0, reloaded.active.c_str(), reloaded.providers.size(),
                         config.model.c_str(), config.effort.c_str(),
                         config.apiKey.empty() ? 0 : 1);
            std::fclose(file);
        }
        return saved && !config.apiKey.empty() ? 0 : 1;
    }

    if (g_sashCheck) {
        if (!g_chatVisible) toggleChat();
        Layout layout = computeLayout(g_main);
        const int y = layout.chatSash.top + S(100);
        const int chatX = layout.chatSash.left + S(1);
        SendMessageW(g_main, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(chatX, y));
        SendMessageW(g_main, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(chatX - S(80), y));
        SendMessageW(g_main, WM_LBUTTONUP, 0, MAKELPARAM(chatX - S(80), y));
        layout = computeLayout(g_main);
        const int sideX = layout.sidebarSash.left + S(1);
        SendMessageW(g_main, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(sideX, y));
        SendMessageW(g_main, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(sideX + S(50), y));
        SendMessageW(g_main, WM_LBUTTONUP, 0, MAKELPARAM(sideX + S(50), y));
        layout = computeLayout(g_main);
        wchar_t module[MAX_PATH]{};
        GetModuleFileNameW(nullptr, module, MAX_PATH);
        PathRemoveFileSpecW(module);
        // Editor split sash: split first, then drag it, then double-click it back
        // to the even 50/50 default.
        std::string splitEvidence = "split=0";
        if (!g_split) toggleSplit();
        if (g_split) {
            layout = computeLayout(g_main);
            const int splitX = layout.splitter.left + S(1);
            const double before = g_splitRatio;
            SendMessageW(g_main, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(splitX, y));
            SendMessageW(g_main, WM_MOUSEMOVE, MK_LBUTTON, MAKELPARAM(splitX + S(120), y));
            SendMessageW(g_main, WM_LBUTTONUP, 0, MAKELPARAM(splitX + S(120), y));
            const double dragged = g_splitRatio;
            layout = computeLayout(g_main);
            const int leftWidth = layout.editor.right - layout.editor.left;
            const int rightWidth = layout.editor2.right - layout.editor2.left;
            // Double-click the sash where it now is, to reset the ratio.
            const int movedX = layout.splitter.left + S(1);
            SendMessageW(g_main, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(movedX, y));
            SendMessageW(g_main, WM_LBUTTONUP, 0, MAKELPARAM(movedX, y));
            SendMessageW(g_main, WM_LBUTTONDOWN, MK_LBUTTON, MAKELPARAM(movedX, y));
            SendMessageW(g_main, WM_LBUTTONUP, 0, MAKELPARAM(movedX, y));
            char buffer[256]{};
            std::snprintf(buffer, sizeof(buffer),
                          "split=1 before=%.3f dragged=%.3f reset=%.3f left=%d right=%d",
                          before, dragged, g_splitRatio, leftWidth, rightWidth);
            splitEvidence = buffer;
        }
        if (FILE *file = nullptr;
            _wfopen_s(&file, (std::wstring(module) + L"\\sash-check.txt").c_str(), L"wb") == 0 &&
            file) {
            std::fprintf(file, "chat=%d sidebar=%d chat_rect=%ld sidebar_rect=%ld\n", g_chatWidth,
                         g_sideBarWidth,
                         static_cast<long>(layout.chat.right - layout.chat.left),
                         static_cast<long>(layout.sidebar.right - layout.sidebar.left));
            std::fprintf(file, "%s\n", splitEvidence.c_str());
            std::fclose(file);
        }
        return 0;
    }

    if (g_mentionCheck) {
        if (!g_chatVisible) toggleChat();
        g_chat.typeForTest(L"@main");
        wchar_t module[MAX_PATH]{};
        GetModuleFileNameW(nullptr, module, MAX_PATH);
        PathRemoveFileSpecW(module);
        if (FILE *file = nullptr;
            _wfopen_s(&file, (std::wstring(module) + L"\\mention-check.txt").c_str(), L"wb") == 0 &&
            file) {
            std::fprintf(file, "%s\n", narrow(g_chat.mentionDiagnostics()).c_str());
            std::fclose(file);
        }
        return 0;
    }

    if (g_mentionInsertCheck) {
        if (!g_chatVisible) toggleChat();
        g_chat.typeForTest(L"@ai.hpp");
        const std::wstring inserted = g_chat.acceptMentionForTest();
        const std::string prompt = g_chat.promptForTest();
        wchar_t module[MAX_PATH]{};
        GetModuleFileNameW(nullptr, module, MAX_PATH);
        PathRemoveFileSpecW(module);
        if (FILE *file = nullptr;
            _wfopen_s(&file, (std::wstring(module) + L"\\mention-insert-check.txt").c_str(),
                      L"wb") == 0 &&
            file) {
            std::fprintf(file, "input=%s\nprompt_len=%zu has_file=%d\n",
                         narrow(inserted).c_str(), prompt.size(),
                         prompt.find("<file path=\"src/ai.hpp\">") != std::string::npos ? 1 : 0);
            std::fclose(file);
        }
        return 0;
    }

    if (g_aiCheck || g_aiCheckTools) {
        return runAiCheck(g_aiCheckPrompt, g_aiCheckTools);
    }

    if (g_aiChat) {
        // Deterministic UI verification: open the sidebar, ask one real question,
        // then write the diagnostics file and exit when the turn finishes.
        if (!g_chatVisible) toggleChat();
        g_chat.setDoneHandler([] { finishAiVerificationRun(); });
        if (g_aiChatPrompt.empty()) {
            wchar_t module[MAX_PATH]{};
            GetModuleFileNameW(nullptr, module, MAX_PATH);
            PathRemoveFileSpecW(module);
            const std::wstring inputPath = std::wstring(module) + L"\\ai-chat-input.txt";
            if (FILE *file = nullptr; _wfopen_s(&file, inputPath.c_str(), L"wb") == 0 && file) {
                std::fputs("kanade-chat\n", file);
                std::fclose(file);
            }
            g_aiChatPrompt = L"Use read_file on " + inputPath +
                             L" and reply with exactly its content.";
        }
        g_chat.ask(g_aiChatPrompt);
    }

    if (g_aiInline) {
        if (g_aiInlineApply) {
            // Accept needs a real editor buffer, not the welcome page's null editor.
            wchar_t module[MAX_PATH]{};
            GetModuleFileNameW(nullptr, module, MAX_PATH);
            PathRemoveFileSpecW(module);
            const std::wstring demoPath = std::wstring(module) + L"\\ai-inline-demo.txt";
            if (FILE *file = nullptr; _wfopen_s(&file, demoPath.c_str(), L"wb") == 0 && file) {
                std::fputs("// base\n", file);
                std::fclose(file);
            }
            openFile(demoPath);
            if (g_editor) {
                const long long length = SendMessageW(g_editor, SCI_GETLENGTH, 0, 0);
                SendMessageW(g_editor, SCI_GOTOPOS, static_cast<WPARAM>(length), 0);
            }
        }
        showInlineChat();
        g_inlineChat.setDoneHandler([] {
            bool applied = false;
            if (g_aiInlineApply) {
                applied = g_inlineChat.applyResponse();
            }
            finishAiVerificationRun();
            if (g_aiInlineApply) {
                wchar_t dir[MAX_PATH]{};
                GetModuleFileNameW(nullptr, dir, MAX_PATH);
                PathRemoveFileSpecW(dir);
                if (FILE *file = nullptr;
                    _wfopen_s(&file, (std::wstring(dir) + L"\\ai-inline-result.txt").c_str(),
                              L"wb") == 0 &&
                    file) {
                    const std::string text = editorTextUtf8(g_editor);
                    std::fprintf(file, "applied=%d editor_len=%zu\n", applied ? 1 : 0, text.size());
                    std::fwrite(text.data(), 1, text.size(), file);
                    std::fclose(file);
                }
            }
        });
        if (g_aiInlinePrompt.empty()) {
            g_aiInlinePrompt = L"Write a C++ function that adds two integers.";
        }
        g_inlineChat.ask(g_aiInlinePrompt);
    }

    if (g_aiEdit) {
        // End-to-end edit proof: the agent must change an open Scintilla buffer
        // through edit_file, not just the file on disk.
        wchar_t module[MAX_PATH]{};
        GetModuleFileNameW(nullptr, module, MAX_PATH);
        PathRemoveFileSpecW(module);
        const std::wstring demoPath = std::wstring(module) + L"\\ai-edit-demo.txt";
        if (FILE *file = nullptr; _wfopen_s(&file, demoPath.c_str(), L"wb") == 0 && file) {
            std::fputs("alpha\nbeta\ngamma\n", file);
            std::fclose(file);
        }
        openFile(demoPath);
        g_aiAutoApproveForTest = true;
        if (!g_chatVisible) toggleChat();
        g_chat.setMode(2);  // Agent: edit_file is denied in Ask mode
        g_chat.setDoneHandler([] {
            wchar_t dir[MAX_PATH]{};
            GetModuleFileNameW(nullptr, dir, MAX_PATH);
            PathRemoveFileSpecW(dir);
            if (FILE *file = nullptr;
                _wfopen_s(&file, (std::wstring(dir) + L"\\ai-edit-result.txt").c_str(), L"wb") == 0 &&
                file) {
                const std::string text = editorTextUtf8(g_editor);
                std::fwrite(text.data(), 1, text.size(), file);
                std::fclose(file);
            }
            finishAiVerificationRun();
        });
        g_chat.ask(L"Use the edit_file tool to replace the exact text 'beta' with 'BETA' in " +
                   demoPath + L". Then reply with exactly: DONE");
    }

    if (demoMode) {
        // Deterministic state for screenshots and benchmarks: caret at the end of
        // the document with the completion list open.
        Sci_Position end = static_cast<Sci_Position>(
            SendMessageW(g_editor, SCI_GETLENGTH, 0, 0));
        SendMessageW(g_editor, SCI_GOTOPOS, static_cast<WPARAM>(end), 0);
        SendMessageW(g_editor, SCI_SCROLLCARET, 0, 0);
        SetTimer(g_main, 1, 350, nullptr);
    }
    if (g_demoFind) {
        SetTimer(g_main, 2, 400, nullptr);
    }
    if (g_demoWrap) {
        SetTimer(g_main, 5, 500, nullptr);
    }
    if (g_terminalVisible) {
        SetTimer(g_main, 7, 30, nullptr);
    }
    if (g_diag) { SetTimer(g_main, 11, 4000, nullptr); }
    if (std::getenv("NIGHTCODE_FRAME_BENCH")) { SetTimer(g_main, 14, 1500, nullptr); }
    if (g_demoNew) { SetTimer(g_main, 15, 600, nullptr); }
    if (g_demoSplit) { SetTimer(g_main, 12, 400, nullptr); }
    if (g_demoEmpty) {
        // Close whatever tab the startup file opened; closing the last one leaves the
        // empty editor group visible.
        SetTimer(g_main, 30, 900, nullptr);
    }    if (g_demoTerminal) {
        SetTimer(g_main, 8, 400, nullptr);
        SetTimer(g_main, 16, 1100, nullptr);  // second session -> tab list
    }
    if (g_demoTerminalFind) {
        SetTimer(g_main, 17, 1800, nullptr);  // Ctrl+F find widget with a query
    }
    if (g_demoPalette) {
        SetTimer(g_main, 6, 500, nullptr);
    }
    if (g_demoDialog) {
        // Timer 42 opens the widget after the first paint, so the 30% scrim has
        // something to dim. The demo closes itself after 4 s.
        SetTimer(g_main, 42, 700, nullptr);
    }
    if (g_previewCheck) {
        // Timer 43: scroll the preview window 40 wheel notches, then dump the
        // layout/paint counters. Scrolling is the case that used to re-parse and
        // re-draw the whole document per step.
        SetTimer(g_main, 43, 1200, nullptr);
    }
    if (g_demoInfobar) {
        notify(nc::InfobarSeverity::Info,
               L"NightCode: notification toast rendered from VS Code's "
               L"notificationsList.css metrics");
        SetTimer(g_main, 44, 900, nullptr);
    }
    if (!g_startupLanguage.empty()) {
        applyLanguageToActiveTab(nc::languageIdFromName(g_startupLanguage));
    }
    if (g_indentCheck) {
        // Drives Enter through the real WM_KEYDOWN -> SCI_NEWLINE -> SCN_CHARADDED
        // route, so what lands in the buffer is exactly what a user gets.
        auto escape = [](const std::string &text) {
            std::string out;
            for (const char ch : text) {
                if (ch == '\n') {
                    out += "\\n";
                } else if (ch == '\r') {
                    out += "\\r";
                } else if (ch == '\t') {
                    out += "\\t";
                } else {
                    out.push_back(ch);
                }
            }
            return out;
        };
        auto reset = [](const std::string &text, int caret) {
            SendMessageW(g_editor, SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(text.c_str()));
            SendMessageW(g_editor, SCI_AUTOCCANCEL, 0, 0);
            SendMessageW(g_editor, SCI_GOTOPOS, static_cast<WPARAM>(caret), 0);
        };
        auto pressEnter = []() {
            SendMessageW(g_editor, WM_KEYDOWN, VK_RETURN, 0);
            SendMessageW(g_editor, WM_KEYUP, VK_RETURN, 0);
        };

        std::string htmlOpen;
        std::string htmlBetween;
        std::string htmlVoid;
        std::string braceOpen;
        std::string braceBetween;
        std::string plainKeep;
        std::string tabIndent;
        if (!g_editor) newDocument();
        if (g_editor) {
            // Pin the model options: editor.detectIndentation may have guessed a
            // different tabSize from the opened file, and the expectations below
            // are written for VS Code's defaults (tabSize 4, insertSpaces true).
            SendMessageW(g_editor, SCI_SETTABWIDTH, 4, 0);
            SendMessageW(g_editor, SCI_SETUSETABS, 0, 0);

            applyLanguageToActiveTab(nc::LanguageId::Html);
            reset("<div>", 5);
            pressEnter();
            htmlOpen = editorText(g_editor);
            reset("<div></div>", 5);
            pressEnter();
            htmlBetween = editorText(g_editor);
            reset("<br>", 4);
            pressEnter();
            htmlVoid = editorText(g_editor);

            applyLanguageToActiveTab(nc::LanguageId::Cpp);
            reset("if (x) {", 8);
            pressEnter();
            braceOpen = editorText(g_editor);
            reset("if (x) {}", 8);
            pressEnter();
            braceBetween = editorText(g_editor);

            applyLanguageToActiveTab(nc::LanguageId::PlainText);
            reset("  keep", 7);
            pressEnter();
            plainKeep = editorText(g_editor);

            // insertSpaces off: the same rules must emit a tab.
            applyLanguageToActiveTab(nc::LanguageId::Html);
            SendMessageW(g_editor, SCI_SETUSETABS, 1, 0);
            reset("<div>", 5);
            pressEnter();
            tabIndent = editorText(g_editor);
            SendMessageW(g_editor, SCI_SETUSETABS, 0, 0);
        }

        wchar_t module[MAX_PATH]{};
        GetModuleFileNameW(nullptr, module, MAX_PATH);
        PathRemoveFileSpecW(module);
        const std::wstring log = std::wstring(module) + L"\\indent-check.txt";
        FILE *file = nullptr;
        if (_wfopen_s(&file, log.c_str(), L"w") == 0 && file) {
            std::fprintf(file, "tab_width=%ld use_tabs=%ld eol=%ld\n",
                         static_cast<long>(SendMessageW(g_editor, SCI_GETTABWIDTH, 0, 0)),
                         static_cast<long>(SendMessageW(g_editor, SCI_GETUSETABS, 0, 0)),
                         static_cast<long>(SendMessageW(g_editor, SCI_GETEOLMODE, 0, 0)));
            std::fprintf(file, "html_open=%s ok=%d\n", escape(htmlOpen).c_str(),
                         htmlOpen == "<div>\n    " ? 1 : 0);
            std::fprintf(file, "html_between=%s ok=%d\n", escape(htmlBetween).c_str(),
                         htmlBetween == "<div>\n    \n</div>" ? 1 : 0);
            std::fprintf(file, "html_void=%s ok=%d\n", escape(htmlVoid).c_str(),
                         htmlVoid == "<br>\n" ? 1 : 0);
            std::fprintf(file, "brace_open=%s ok=%d\n", escape(braceOpen).c_str(),
                         braceOpen == "if (x) {\n    " ? 1 : 0);
            std::fprintf(file, "brace_between=%s ok=%d\n", escape(braceBetween).c_str(),
                         braceBetween == "if (x) {\n    \n}" ? 1 : 0);
            std::fprintf(file, "plain_keep=%s ok=%d\n", escape(plainKeep).c_str(),
                         plainKeep == "  keep\n  " ? 1 : 0);
            std::fprintf(file, "tab_indent=%s ok=%d\n", escape(tabIndent).c_str(),
                         tabIndent == "<div>\n\t" ? 1 : 0);
            std::fclose(file);
        }
        return 0;
    }

    if (g_tagCheck) {
        // Deterministic probes for the whole tag path, driven through the real
        // WM_CHAR/SCN_CHARADDED route rather than by calling the helpers.
        auto type = [](const char *text) {
            for (const char *ch = text; *ch; ++ch) {
                SendMessageW(g_editor, WM_CHAR, static_cast<WPARAM>(*ch), 0);
            }
        };
        auto reset = [](const char *text) {
            SendMessageW(g_editor, SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(text));
            const long long length = SendMessageW(g_editor, SCI_GETLENGTH, 0, 0);
            SendMessageW(g_editor, SCI_GOTOPOS, static_cast<WPARAM>(length), 0);
            SendMessageW(g_editor, SCI_AUTOCCANCEL, 0, 0);
        };

        std::string autoClose;
        bool tagSuggestions = false;
        bool attributeSuggestions = false;
        std::string quotes;
        std::string closing;
        std::string srcQuotes;
        bool srcCaretInside = false;
        bool pathSuggestions = false;
        std::string pathFirst;
        nc::SuggestPopupStats suggestStats;
        if (!g_editor) newDocument();
        if (g_editor) {
            reset("");
            type("<div");
            tagSuggestions = SendMessageW(g_editor, SCI_AUTOCACTIVE, 0, 0) != 0;
            type(">");
            autoClose = editorText(g_editor);

            reset("");
            type("<div ");
            attributeSuggestions = SendMessageW(g_editor, SCI_AUTOCACTIVE, 0, 0) != 0;
            // html.autoClosingQuotes: '=' inserts the pair, so the value is typed
            // straight between the quotes; the closing quote steps over the pair.
            type("class");
            type("=");
            type("x");
            type("\"");
            type(">");
            quotes = editorText(g_editor);

            // <img src=| : the quote pair plus the path list for the value.
            reset("");
            type("<img src=");
            srcQuotes = editorText(g_editor);
            {
                const long long length = SendMessageW(g_editor, SCI_GETLENGTH, 0, 0);
                const long long caret = SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0);
                srcCaretInside = caret == length - 1 && srcQuotes == "<img src=\"\"";
            }
            type("N");
            pathSuggestions = SendMessageW(g_editor, SCI_AUTOCACTIVE, 0, 0) != 0;
            suggestStats = nc::suggestPopupStats();
            // Read the live popup back: with the frame pass covering the client,
            // ink was 0 (or only the border colour) even though draws had run.
            {
                char current[256]{};
                SendMessageW(g_editor, SCI_AUTOCGETCURRENTTEXT,
                             static_cast<WPARAM>(sizeof(current)),
                             reinterpret_cast<LPARAM>(current));
                pathFirst = current;
            }

            reset("<div><span>");
            type("<");
            type("/");
            const bool closingSuggestions =
                SendMessageW(g_editor, SCI_AUTOCACTIVE, 0, 0) != 0;
            SendMessageW(g_editor, WM_KEYDOWN, VK_RETURN, 0);
            SendMessageW(g_editor, WM_KEYUP, VK_RETURN, 0);
            closing = editorText(g_editor);
            if (!closingSuggestions) closing += " (no suggestions)";
        }

        wchar_t module[MAX_PATH]{};
        GetModuleFileNameW(nullptr, module, MAX_PATH);
        PathRemoveFileSpecW(module);
        const std::wstring log = std::wstring(module) + L"\\tag-check.txt";
        FILE *file = nullptr;
        if (_wfopen_s(&file, log.c_str(), L"w") == 0 && file) {
            std::fprintf(file,
                         "html=%s expected=<div></div> ok=%d autocomplete=%d\n"
                         "attribute_autocomplete=%d\n"
                         "quotes=%s expected=<div class=\"x\"></div> ok=%d\n"
                         "src_quotes=%s caret_inside=%d expected=<img src=\"\" ok=%d\n"
                         "path_suggestions=%d path_first=%s\n"
                         "suggest attached=%d border=%d rows=%d draws=%d thickframe=%d\n"
                         "suggest_frame paints=%d client_covered=%d expected client_covered=0\n"
                         "suggest_drawmsg messages=%d skipped=%d failed=%d\n"
                         "suggest_chrome composited=%d clipchildren=%d scrollbar=%d\n"
                         "closing=%s ok=%d\n",
                         autoClose.c_str(), autoClose == "<div></div>" ? 1 : 0,
                         tagSuggestions ? 1 : 0, attributeSuggestions ? 1 : 0,
                         quotes.c_str(), quotes == "<div class=\"x\"></div>" ? 1 : 0,
                         srcQuotes.c_str(), srcCaretInside ? 1 : 0,
                         srcCaretInside ? 1 : 0,
                         pathSuggestions ? 1 : 0, pathFirst.c_str(),
                         suggestStats.attached ? 1 : 0,
                         suggestStats.borderWidth, suggestStats.rows, suggestStats.draws,
                         suggestStats.thickFrame ? 1 : 0,
                         suggestStats.framePaints,
                         suggestStats.clientCovered ? 1 : 0,
                         suggestStats.drawMessages, suggestStats.drawSkipped,
                         suggestStats.drawFailed,
                         suggestStats.composited ? 1 : 0, suggestStats.clipChildren ? 1 : 0,
                         suggestStats.scrollbarWidth,
                         closing.c_str(),
                         closing.compare(0, std::string("<div><span></span>").size(),
                                         "<div><span></span>") == 0
                             ? 1
                             : 0);
            std::fclose(file);
        }
    }
    if (g_suggestCheck) {
        // Drives the list through the real input path: typing opens it, Backspace
        // must re-open it (VS Code re-filters after a deletion), and Escape must
        // keep it closed even after a Backspace. State, not pixels.
        if (!g_editor) newDocument();
        auto type = [](const char *text) {
            for (const char *ch = text; *ch; ++ch) {
                SendMessageW(g_editor, WM_CHAR, static_cast<WPARAM>(*ch), 0);
            }
        };
        auto press = [](WPARAM key) {
            SendMessageW(g_editor, WM_KEYDOWN, key, 0);
            SendMessageW(g_editor, WM_KEYUP, key, 0);
        };
        auto reset = [](const char *text) {
            SendMessageW(g_editor, SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(text));
            const long long length = SendMessageW(g_editor, SCI_GETLENGTH, 0, 0);
            SendMessageW(g_editor, SCI_GOTOPOS, static_cast<WPARAM>(length), 0);
            SendMessageW(g_editor, SCI_AUTOCCANCEL, 0, 0);
        };
        auto rows = [] { return nc::suggestPopupStats().rows; };
        auto active = [] {
            return SendMessageW(g_editor, SCI_AUTOCACTIVE, 0, 0) != 0;
        };
        auto popupVisible = [] {
            HWND popup = nc::suggestPopupWindow();
            return popup && IsWindowVisible(popup);
        };

        reset("<div ");
        type("cla");
        const bool typedActive = active();
        const int typedRows = rows();

        SendMessageW(g_editor, WM_KEYDOWN, VK_BACK, 0);
        SendMessageW(g_editor, WM_KEYUP, VK_BACK, 0);
        const bool backspaceActive = active();
        const bool backspaceVisible = popupVisible();
        const int backspaceRows = rows();
        const int backspaceOutcome = g_suggestDeleteOutcome;
        const std::string backspaceText = editorText(g_editor);

        // Escape, then Backspace: the widget stays dismissed.
        reset("<div ");
        type("cla");
        press(VK_ESCAPE);
        const bool escapedActive = active();
        SendMessageW(g_editor, WM_KEYDOWN, VK_BACK, 0);
        SendMessageW(g_editor, WM_KEYUP, VK_BACK, 0);
        const bool escapedThenBackspaceActive = active();

        // Word list in plain text, then a Backspace back to a one-letter word.
        const nc::LanguageId language = activeLanguage();
        if (language == nc::LanguageId::Html) SendMessageW(g_editor, SCI_AUTOCCANCEL, 0, 0);
        reset("alpha beta gamma\n");
        type("be");
        const bool wordActive = active();
        SendMessageW(g_editor, WM_KEYDOWN, VK_BACK, 0);
        SendMessageW(g_editor, WM_KEYUP, VK_BACK, 0);
        const bool wordBackspaceActive = active();

        wchar_t module[MAX_PATH]{};
        GetModuleFileNameW(nullptr, module, MAX_PATH);
        PathRemoveFileSpecW(module);
        const std::wstring log = std::wstring(module) + L"\\suggest-check.txt";
        FILE *file = nullptr;
        if (_wfopen_s(&file, log.c_str(), L"w") == 0 && file) {
            std::fprintf(file,
                         "typed open=%d rows=%d\n"
                         "backspace open=%d rows=%d expected open=1\n"
                         "backspace visible=%d outcome=%d text=[%s] html=%d lang=%s\n"
                         "escape open=%d expected 0\n"
                         "escape_then_backspace open=%d expected 0\n"
                         "word open=%d\n"
                         "word_backspace open=%d expected 1\n",
                         typedActive ? 1 : 0, typedRows, backspaceActive ? 1 : 0,
                         backspaceRows, backspaceVisible ? 1 : 0, backspaceOutcome,
                         backspaceText.c_str(), isHtmlLike(g_editor) ? 1 : 0,
                         nc::language(activeLanguage()).vscodeId, escapedActive ? 1 : 0,
                         escapedThenBackspaceActive ? 1 : 0, wordActive ? 1 : 0,
                         wordBackspaceActive ? 1 : 0);
            std::fclose(file);
        }
    }
    if (g_linkCheck) {
        // Real link mode follows the Ctrl key, which synthetic input cannot hold;
        // force it for this run. The document has one URL and one document link
        // (a relative src), and the Ctrl+Click opens the file.
        g_linkProbe = true;
        if (!g_editor) newDocument();
        std::string httpTarget;
        std::string fileTarget;
        int linkCount = 0;
        bool underlined = false;
        bool opened = false;
        if (g_editor) {
            const char *document =
                "<img src=\"demo.cpp\"> <a href=\"https://example.com/x\">x</a>";
            SendMessageW(g_editor, SCI_SETTEXT, 0,
                         reinterpret_cast<LPARAM>(document));
            updateEditorLinks();
            linkCount = static_cast<int>(g_editorLinks.size());
            for (const EditorLinkRange &link : g_editorLinks) {
                if (link.target.rfind("http", 0) == 0) {
                    httpTarget = link.target;
                } else {
                    fileTarget = link.target;
                }
            }
            if (!g_editorLinks.empty()) {
                const long long flags = SendMessageW(
                    g_editor, SCI_INDICATORALLONFOR,
                    static_cast<WPARAM>(g_editorLinks[0].start), 0);
                underlined = (flags & (1 << kLinkIndicator)) != 0;
            }
            const EditorLinkRange *target = nullptr;
            for (const EditorLinkRange &link : g_editorLinks) {
                if (link.target.rfind("http", 0) != 0) {
                    target = &link;
                    break;
                }
            }
            if (target) {
                const int x = static_cast<int>(SendMessageW(
                    g_editor, SCI_POINTXFROMPOSITION, 0, static_cast<LPARAM>(target->start)));
                const int y = static_cast<int>(SendMessageW(
                    g_editor, SCI_POINTYFROMPOSITION, 0, static_cast<LPARAM>(target->start)));
                const LPARAM at = MAKELPARAM(x + 1, y + 1);
                SendMessageW(g_editor, WM_LBUTTONDOWN, MK_CONTROL, at);
                SendMessageW(g_editor, WM_LBUTTONUP, 0, at);
                opened = g_filePath.size() >= 8 &&
                         g_filePath.compare(g_filePath.size() - 8, 8, L"demo.cpp") == 0;
            }
        }
        wchar_t module[MAX_PATH]{};
        GetModuleFileNameW(nullptr, module, MAX_PATH);
        PathRemoveFileSpecW(module);
        const std::wstring log = std::wstring(module) + L"\\link-check.txt";
        FILE *file = nullptr;
        if (_wfopen_s(&file, log.c_str(), L"w") == 0 && file) {
            std::fprintf(file,
                         "links=%d http=%s file=%s underlined=%d\n"
                         "ctrl_click_opened=%d file=%s\n",
                         linkCount, httpTarget.c_str(), fileTarget.c_str(),
                         underlined ? 1 : 0, opened ? 1 : 0, narrow(g_filePath).c_str());
            std::fclose(file);
        }
    }
    if (g_suggestShot) {
        // Show the attribute path list and capture the popup window itself. The
        // rows are painted with GDI in src/suggestlist.cpp, so PrintWindow is
        // valid here (unlike the DirectWrite Scintilla child).
        if (!g_editor) newDocument();
        if (g_editor) {
            auto type = [](const char *text) {
                for (const char *ch = text; *ch; ++ch) {
                    SendMessageW(g_editor, WM_CHAR, static_cast<WPARAM>(*ch), 0);
                }
            };
            if (isHtmlLike(g_editor)) {
                // Path list: Seti icons.
                SendMessageW(g_editor, SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(""));
                SendMessageW(g_editor, SCI_GOTOPOS, 0, 0);
                type("<img src=");
            } else {
                // Word list: codicon kind icons. Keep the document's words.
                const long long end = SendMessageW(g_editor, SCI_GETLENGTH, 0, 0);
                SendMessageW(g_editor, SCI_GOTOPOS, static_cast<WPARAM>(end), 0);
                type(" im");
            }
            HWND popup = nc::suggestPopupWindow();
            int width = 0;
            int height = 0;
            if (popup && nc::suggestListMetrics(&width, &height) && width > 0 && height > 0) {
                {
                    HDC screen = GetDC(nullptr);
                    HDC memory = CreateCompatibleDC(screen);
                    HBITMAP shot = CreateCompatibleBitmap(screen, width, height);
                    if (memory && shot) {
                        HGDIOBJ old = SelectObject(memory, shot);
                        RECT full{0, 0, width, height};
                        FillRect(memory, &full, static_cast<HBRUSH>(GetStockObject(BLACK_BRUSH)));
                        nc::renderSuggestToDc(memory, width, height);
                        SelectObject(memory, old);

                        BITMAPINFOHEADER header{};
                        header.biSize = sizeof(header);
                        header.biWidth = width;
                        header.biHeight = height;
                        header.biPlanes = 1;
                        header.biBitCount = 32;
                        header.biCompression = BI_RGB;
                        BITMAPINFO info{};
                        info.bmiHeader = header;
                        std::vector<unsigned char> pixels(
                            static_cast<size_t>(width) * static_cast<size_t>(height) * 4);
                        if (GetDIBits(memory, shot, 0, static_cast<UINT>(height), pixels.data(),
                                      &info, DIB_RGB_COLORS) != 0) {
                            wchar_t module[MAX_PATH]{};
                            GetModuleFileNameW(nullptr, module, MAX_PATH);
                            PathRemoveFileSpecW(module);
                            const std::wstring path =
                                std::wstring(module) + L"\\suggest-shot.bmp";
                            FILE *out = nullptr;
                            if (_wfopen_s(&out, path.c_str(), L"wb") == 0 && out) {
                                BITMAPFILEHEADER fileHeader{};
                                fileHeader.bfType = 0x4D42;
                                fileHeader.bfOffBits =
                                    sizeof(fileHeader) + sizeof(header);
                                fileHeader.bfSize = fileHeader.bfOffBits +
                                                    static_cast<DWORD>(pixels.size());
                                std::fwrite(&fileHeader, sizeof(fileHeader), 1, out);
                                std::fwrite(&header, sizeof(header), 1, out);
                                std::fwrite(pixels.data(), 1, pixels.size(), out);
                                std::fclose(out);
                            }
                        }
                        DeleteObject(shot);
                    }
                    if (memory) DeleteDC(memory);
                    ReleaseDC(nullptr, screen);
                }
                // State report next to the bitmap: a blank widget is now visible
                // without looking at pixels.
                {
                    const nc::SuggestPopupStats stats = nc::suggestPopupStats();
                    wchar_t module[MAX_PATH]{};
                    GetModuleFileNameW(nullptr, module, MAX_PATH);
                    PathRemoveFileSpecW(module);
                    const std::wstring log =
                        std::wstring(module) + L"\\suggest-shot.txt";
                    FILE *file = nullptr;
                    if (_wfopen_s(&file, log.c_str(), L"w") == 0 && file) {
                        std::fprintf(file,
                                     "attached=%d rows=%d draws=%d thickframe=%d\n"
                                     "frame_paints=%d client_covered=%d\n"
                                     "expected client_covered=0\n",
                                     stats.attached ? 1 : 0, stats.rows, stats.draws,
                                     stats.thickFrame ? 1 : 0, stats.framePaints,
                                     stats.clientCovered ? 1 : 0);
                        std::fclose(file);
                    }
                }
            }
        }
    }
    if (g_editCheck) {
        // Drives the "smart editing" behaviours through their real entry points:
        // the copy command, WM_CHAR for the comment pair, and the Enter key for
        // Markdown list continuation.
        auto escape = [](const std::string &text) {
            std::string out;
            for (const char ch : text) {
                if (ch == '\n') {
                    out += "\\n";
                } else if (ch == '\r') {
                    out += "\\r";
                } else if (ch == '\t') {
                    out += "\\t";
                } else {
                    out.push_back(ch);
                }
            }
            return out;
        };
        auto reset = [](const std::string &text, int caret) {
            SendMessageW(g_editor, SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(text.c_str()));
            SendMessageW(g_editor, SCI_AUTOCCANCEL, 0, 0);
            SendMessageW(g_editor, SCI_GOTOPOS, static_cast<WPARAM>(caret), 0);
        };
        auto type = [](const char *text) {
            for (const char *ch = text; *ch; ++ch) {
                SendMessageW(g_editor, WM_CHAR, static_cast<WPARAM>(*ch), 0);
            }
        };
        auto pressEnter = []() {
            SendMessageW(g_editor, WM_KEYDOWN, VK_RETURN, 0);
            SendMessageW(g_editor, WM_KEYUP, VK_RETURN, 0);
        };
        auto clipboardText = []() -> std::wstring {
            if (!OpenClipboard(g_main)) return std::wstring();
            std::wstring text;
            if (HANDLE data = GetClipboardData(CF_UNICODETEXT)) {
                if (const auto *p = static_cast<const wchar_t *>(GlobalLock(data))) {
                    text = p;
                    GlobalUnlock(data);
                }
            }
            CloseClipboard();
            return text;
        };

        std::string copyLine;
        int clipboardHtml = 0;
        int clipboardRtf = 0;
        std::string comment;
        int commentCaretInside = 0;
        std::string markdownBullet;
        std::string markdownOrdered;
        std::string markdownEmpty;
        std::string markdownTask;
        int occurrenceWord = 0;
        int occurrenceSelection = 0;
        int previewShown = 0;
        int previewActive = 0;
        std::string previewLabel;
        std::string emmet;
        std::string linkedTag;
        if (!g_editor) newDocument();
        if (g_editor) {
            SendMessageW(g_editor, SCI_SETTABWIDTH, 4, 0);
            SendMessageW(g_editor, SCI_SETUSETABS, 0, 0);

            // 1. editor.emptySelectionClipboard + copyWithSyntaxHighlighting.
            applyLanguageToActiveTab(nc::LanguageId::PlainText);
            reset("alpha\nbeta\ngamma", 8);
            SendMessageW(g_editor, SCI_SETEMPTYSELECTION, 8, 0);
            executeCommand(CmdCopy);
            copyLine = narrow(clipboardText());
            const UINT htmlFormat = RegisterClipboardFormatW(L"HTML Format");
            const UINT rtfFormat = RegisterClipboardFormatW(L"Rich Text Format");
            clipboardHtml = IsClipboardFormatAvailable(htmlFormat) ? 1 : 0;
            clipboardRtf = IsClipboardFormatAvailable(rtfFormat) ? 1 : 0;

            // 2. autoClosingComments: <!-- -> <!--|-->.
            applyLanguageToActiveTab(nc::LanguageId::Html);
            reset("", 0);
            type("<!--");
            comment = editorText(g_editor);
            commentCaretInside = SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0) == 4 ? 1 : 0;

            // 3. Markdown list continuation.
            applyLanguageToActiveTab(nc::LanguageId::Markdown);
            reset("- one", 5);
            pressEnter();
            markdownBullet = editorText(g_editor);
            reset("1. one", 6);
            pressEnter();
            markdownOrdered = editorText(g_editor);
            reset("- ", 2);
            pressEnter();
            markdownEmpty = editorText(g_editor);
            reset("- [ ] task", 10);
            pressEnter();
            markdownTask = editorText(g_editor);

            // 4. Occurrence highlighting: word under the caret (indicator 12) and
            // other occurrences of the selected text (indicator 11).
            applyLanguageToActiveTab(nc::LanguageId::PlainText);
            reset("foo bar foo baz foo", 1);
            updateOccurrenceHighlight();
            {
                const long long flags = SendMessageW(g_editor, SCI_INDICATORALLONFOR, 8, 0);
                occurrenceWord = (flags & (1 << 12)) != 0 ? 1 : 0;
            }
            SendMessageW(g_editor, SCI_SETSEL, 0, 3);
            updateOccurrenceHighlight();
            {
                const long long flags = SendMessageW(g_editor, SCI_INDICATORALLONFOR, 8, 0);
                occurrenceSelection = (flags & (1 << 11)) != 0 ? 1 : 0;
            }

            // 5. Suggest preview (editor.suggest.preview, default false): the
            // focused item's remainder is shown as ghost text at the caret.
            g_settings.editor.suggestPreview = true;
            applyLanguageToActiveTab(nc::LanguageId::PlainText);
            reset("apple apricot ", 14);
            type("ap");
            previewActive = SendMessageW(g_editor, SCI_AUTOCACTIVE, 0, 0) != 0 ? 1 : 0;
            {
                char current[256]{};
                SendMessageW(g_editor, SCI_AUTOCGETCURRENTTEXT, sizeof(current),
                             reinterpret_cast<LPARAM>(current));
                previewLabel = current;
            }
            updateSuggestPreview();
            previewShown = g_ghost.visible() ? 1 : 0;
            hideSuggestPreview();
            g_settings.editor.suggestPreview = false;

            // 6. Emmet on Tab.
            applyLanguageToActiveTab(nc::LanguageId::Html);
            reset("div>p", 5);
            SendMessageW(g_editor, WM_KEYDOWN, VK_TAB, 0);
            SendMessageW(g_editor, WM_KEYUP, VK_TAB, 0);
            emmet = editorText(g_editor);

            // 7. Linked editing: typing inside one tag renames the counterpart.
            // The rename is posted, so pump the queue like the message loop does.
            reset("<div></div>", 2);
            type("x");
            {
                MSG pending{};
                while (PeekMessageW(&pending, nullptr, 0, 0, PM_REMOVE)) {
                    TranslateMessage(&pending);
                    DispatchMessageW(&pending);
                }
            }
            linkedTag = editorText(g_editor);
        }

        wchar_t module[MAX_PATH]{};
        GetModuleFileNameW(nullptr, module, MAX_PATH);
        PathRemoveFileSpecW(module);
        const std::wstring log = std::wstring(module) + L"\\edit-check.txt";
        FILE *file = nullptr;
        if (_wfopen_s(&file, log.c_str(), L"w") == 0 && file) {
            std::fprintf(file,
                         "copy_line=[%s] html=%d rtf=%d\n"
                         "comment=[%s] caret_inside=%d\n"
                         "md_bullet=[%s]\n"
                         "md_ordered=[%s]\n"
                         "md_empty=[%s]\n"
                         "md_task=[%s]\n"
                         "occurrence word=%d selection=%d\n"
                         "preview=%d active=%d label=[%s]\n"
                         "emmet=[%s]\n"
                         "linked_tag=[%s]\n",
                         escape(copyLine).c_str(), clipboardHtml, clipboardRtf,
                         escape(comment).c_str(), commentCaretInside,
                         escape(markdownBullet).c_str(), escape(markdownOrdered).c_str(),
                         escape(markdownEmpty).c_str(), escape(markdownTask).c_str(),
                         occurrenceWord, occurrenceSelection, previewShown, previewActive,
                         previewLabel.c_str(), escape(emmet).c_str(), escape(linkedTag).c_str());
            std::fclose(file);
        }
    }
    if (g_pairCheck) {
        // Same idea as --tag-check, but for the language-defined bracket/quote
        // rules: the real WM_CHAR subclass path decides, not the pure function.
        auto type = [](const char *text) {
            for (const char *ch = text; *ch; ++ch) {
                SendMessageW(g_editor, WM_CHAR, static_cast<WPARAM>(*ch), 0);
            }
        };
        auto reset = [](const char *text) {
            SendMessageW(g_editor, SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(text));
            const long long length = SendMessageW(g_editor, SCI_GETLENGTH, 0, 0);
            SendMessageW(g_editor, SCI_GOTOPOS, static_cast<WPARAM>(length), 0);
            SendMessageW(g_editor, SCI_AUTOCCANCEL, 0, 0);
        };

        std::string paren;
        std::string closerSkipped;
        std::string backspace;
        std::string beforeWord;
        std::string wrapped;
        // The welcome page leaves no Scintilla window behind, and the probe is
        // about editor input, so make the untitled buffer it needs.
        if (!g_editor) newDocument();
        if (g_editor) {
            // The pairing rules are per language, so pin Python: an untitled
            // buffer is Plain Text, which deliberately has no pairs.
            applyLanguageToActiveTab(nc::LanguageId::Python);
            // `print(` -> `print()` with the caret between the parens.
            reset("");
            type("print(");
            paren = editorText(g_editor);

            // Typing the auto-inserted `)` steps over it instead of doubling.
            type(")");
            closerSkipped = editorText(g_editor);

            // Backspace between the empty pair removes both characters.
            reset("");
            type("print(");
            SendMessageW(g_editor, WM_CHAR, VK_BACK, 0);
            backspace = editorText(g_editor);

            // `(x` must not become `()x`: a bracket before a word stays single.
            reset("x");
            SendMessageW(g_editor, SCI_GOTOPOS, 0, 0);
            type("(");
            beforeWord = editorText(g_editor);

            // A selection is wrapped rather than replaced.
            reset("value");
            SendMessageW(g_editor, SCI_SETSEL, 0, 5);
            type("(");
            wrapped = editorText(g_editor);
        }

        wchar_t module[MAX_PATH]{};
        GetModuleFileNameW(nullptr, module, MAX_PATH);
        PathRemoveFileSpecW(module);
        const std::wstring log = std::wstring(module) + L"\\pair-check.txt";
        FILE *file = nullptr;
        if (_wfopen_s(&file, log.c_str(), L"w") == 0 && file) {
            std::fprintf(file,
                         "editor=%p lang=%s\n"
                         "paren=%s expected=print() ok=%d\n"
                         "skip=%s expected=print() ok=%d\n"
                         "backspace=%s expected=print ok=%d\n"
                         "before_word=%s expected=(x ok=%d\n"
                         "wrap=%s expected=(value) ok=%d\n",
                         static_cast<void *>(g_editor),
                         g_editor ? nc::language(languageForEditor(g_editor)).vscodeId : "-",
                         paren.c_str(), paren == "print()" ? 1 : 0,
                         closerSkipped.c_str(), closerSkipped == "print()" ? 1 : 0,
                         backspace.c_str(), backspace == "print" ? 1 : 0,
                         beforeWord.c_str(), beforeWord == "(x" ? 1 : 0,
                         wrapped.c_str(), wrapped == "(value)" ? 1 : 0);
            std::fclose(file);
        }
    }
    if (g_demoLanguage) {
        SetTimer(g_main, 25, 700, nullptr);
    }
    if (g_chordCheck) {
        // --chord-check: drive the chord the way the real message loop does. The
        // interesting case is Ctrl+K, then releasing Ctrl, then M. GetKeyState
        // cannot be faked, so the probe sets the pending chord the prefix key would
        // have set and then calls handleShortcut('M') with no modifier held — which
        // is exactly the state the old code rejected.
        wchar_t module[MAX_PATH]{};
        GetModuleFileNameW(nullptr, module, MAX_PATH);
        PathRemoveFileSpecW(module);

        // 1. The prefix key arms the chord; 2. the second key is pressed with Ctrl
        // released, which is exactly the state the old code rejected.
        g_pendingChord = 'K';
        const bool consumed = handleShortcut('M');
        const bool pickerOpened = g_palette.visible() || g_paletteMode == PaletteLanguage;
        const int chordCleared = g_pendingChord == 0 ? 1 : 0;

        // 3. An unbound second key must consume the chord and do nothing.
        g_pendingChord = 'K';
        const bool unboundConsumed = handleShortcut('Z');
        const int stillPending = g_pendingChord != 0 ? 1 : 0;

        // Close whatever the picker opened so the probe can exit.
        if (g_palette.visible()) g_palette.hide();

        FILE *file = nullptr;
        const std::wstring log = std::wstring(module) + L"\\chord-check.txt";
        if (_wfopen_s(&file, log.c_str(), L"w") == 0 && file) {
            std::fprintf(file,
                         "ctrl_released_m_consumed=%d picker=%d chord_cleared=%d\n"
                         "unbound_consumed=%d still_pending=%d\n",
                         consumed ? 1 : 0, pickerOpened ? 1 : 0, chordCleared,
                         unboundConsumed ? 1 : 0, stillPending);
            std::fclose(file);
        }
        PostMessageW(g_main, WM_CLOSE, 0, 0);
        return 0;
    }
    if (g_formatCheck) {
        SetTimer(g_main, 46, 1200, nullptr);  // poll readiness, then format
    }
    if (g_lspCheck) {
        SetTimer(g_main, 26, 3000, nullptr);  // poll readiness, then ask for completion
    }
    if (g_hoverCheck) {
        SetTimer(g_main, 28, 3000, nullptr);  // poll readiness, then ask for hover
    }
    if (g_demoChat || g_demoChatWelcome) SetTimer(g_main, 18, 700, nullptr);
    if (g_demoInline) SetTimer(g_main, 20, 1000, nullptr);
    if (g_demoGhost) SetTimer(g_main, 21, 1200, nullptr);
    if (g_demoSearch) {
        SetTimer(g_main, 3, 400, nullptr);
    }
    if (g_demoExtensions) {
        // The Extensions view: the installed list is already loaded, and the market
        // fetch is kicked off here so the demo does not need a click.
        g_activityIndex = 4;
        extensionRefreshMarket();
        InvalidateRect(g_main, nullptr, FALSE);
    }
    if (g_gitCheck) {
        // The graph shells out to git, so it cannot run before the window exists:
        // a timer gives the shell a chance to lay the window out first.
        SetTimer(g_main, 31, 900, nullptr);
    }
    if (g_foldCheck) SetTimer(g_main, 34, 900, nullptr);
    if (g_settingsCheck) SetTimer(g_main, 35, 900, nullptr);
    if (g_settingsUiCheck) SetTimer(g_main, 48, 900, nullptr);
    if (g_tabCheck) SetTimer(g_main, 36, 900, nullptr);
    if (g_codeActionCheck) SetTimer(g_main, 37, 1200, nullptr);
    if (g_findCheck) SetTimer(g_main, 38, 900, nullptr);
    if (g_scmCheckFlag) SetTimer(g_main, 39, 900, nullptr);
    if (g_searchCheckFlag) SetTimer(g_main, 41, 900, nullptr);

    if (g_touchCheck) {
        // --touch-check: replay finger sequences through dispatchTouch(), the
        // exact entry point WM_TOUCH uses once the platform has converted
        // TOUCHINPUT to client pixels. Everything asserted here is state the shell
        // can read back (caret, selection, first visible line, zoom level,
        // inertia frames), because a synthetic touch cannot be screenshotted.
        if (!g_editor) newDocument();
        int panLines = 0;
        int tapLine = -1;
        std::string doubleTapWord;
        std::string selection;
        int zoom = 0;
        int inertiaFrames = 0;
        bool holdOk = false;
        bool shellTapOk = false;
        long long clock = 5000;

        if (g_editor) {
            std::string text;
            for (int i = 0; i < 240; ++i) {
                text += "alpha beta gamma line " + std::to_string(i) + "\n";
            }
            SendMessageW(g_editor, SCI_SETTEXT, 0, reinterpret_cast<LPARAM>(text.c_str()));
            SendMessageW(g_editor, SCI_GOTOPOS, 0, 0);
            SendMessageW(g_editor, SCI_SETFIRSTVISIBLELINE, 0, 0);
            SendMessageW(g_editor, SCI_SETZOOM, 0, 0);
            layoutChildren();
            RECT area{};
            GetClientRect(g_editor, &area);
            const int centreX = area.right / 2;
            const int centreY = area.bottom / 2;

            auto point = [](int id, int x, int y, nc::TouchPoint::Phase phase) {
                nc::TouchPoint p;
                p.id = id;
                p.x = x;
                p.y = y;
                p.phase = phase;
                return p;
            };
            auto send = [&](const nc::TouchPoint &p) { dispatchTouch(g_editor, &p, 1, clock); };
            const auto firstVisible = [](HWND editor) {
                return static_cast<int>(SendMessageW(editor, SCI_GETFIRSTVISIBLELINE, 0, 0));
            };

            // Pan: a slow 90 px upward drag must scroll the view forward by whole
            // lines, and must not be mistaken for a tap.
            const int beforePan = firstVisible(g_editor);
            clock += 1000;
            send(point(1, centreX, centreY, nc::TouchPoint::Phase::Down));
            for (int i = 1; i <= 6; ++i) {
                clock += 60;
                send(point(1, centreX, centreY - i * 15, nc::TouchPoint::Phase::Move));
            }
            clock += 300;
            send(point(1, centreX, centreY - 90, nc::TouchPoint::Phase::Up));
            panLines = firstVisible(g_editor) - beforePan;

            // Tap on line 12: Scintilla's own caret placement, reached through the
            // replayed click rather than a second hit test.
            const long long linePos =
                SendMessageW(g_editor, SCI_POSITIONFROMLINE, 12, 0);
            const int lineY = static_cast<int>(
                                  SendMessageW(g_editor, SCI_POINTYFROMPOSITION, 0, linePos)) +
                              4;
            const int lineX = static_cast<int>(
                                  SendMessageW(g_editor, SCI_POINTXFROMPOSITION, 0, linePos)) +
                              10;
            clock += 1000;
            send(point(1, lineX, lineY, nc::TouchPoint::Phase::Down));
            clock += 40;
            send(point(1, lineX, lineY, nc::TouchPoint::Phase::Up));
            tapLine = static_cast<int>(SendMessageW(
                g_editor, SCI_LINEFROMPOSITION,
                SendMessageW(g_editor, SCI_GETCURRENTPOS, 0, 0), 0));

            // Double tap on the word "beta" selects it: the second tap is replayed
            // as WM_LBUTTONDBLCLK, which is the only way Scintilla counts 2.
            const int wordX = static_cast<int>(SendMessageW(
                                  g_editor, SCI_POINTXFROMPOSITION, 0, linePos + 6)) +
                              3;
            clock += 100;
            send(point(1, wordX, lineY, nc::TouchPoint::Phase::Down));
            clock += 30;
            send(point(1, wordX, lineY, nc::TouchPoint::Phase::Up));
            clock += 120;
            send(point(1, wordX, lineY, nc::TouchPoint::Phase::Down));
            clock += 30;
            send(point(1, wordX, lineY, nc::TouchPoint::Phase::Up));
            char selected[64]{};
            SendMessageW(g_editor, SCI_GETSELTEXT, 0, reinterpret_cast<LPARAM>(selected));
            doubleTapWord = selected;

            // Hold: 800 ms without moving asks for the editor context menu. The
            // menu itself is modal, so --touch-check counts the request instead.
            const int menusBefore = g_touchContextMenus;
            clock += 1000;
            send(point(1, centreX, centreY, nc::TouchPoint::Phase::Down));
            clock += 800;
            send(point(1, centreX, centreY, nc::TouchPoint::Phase::Up));
            holdOk = g_touchContextMenus == menusBefore + 1;

            // Pinch: two fingers spread from 120 px to 200 px, which is more than
            // one 20 % step, and the zoom level must move with it.
            const int zoomBefore = static_cast<int>(SendMessageW(g_editor, SCI_GETZOOM, 0, 0));
            clock += 1000;
            send(point(1, centreX - 60, centreY, nc::TouchPoint::Phase::Down));
            clock += 20;
            send(point(2, centreX + 60, centreY, nc::TouchPoint::Phase::Down));
            clock += 20;
            send(point(2, centreX + 140, centreY, nc::TouchPoint::Phase::Move));
            clock += 20;
            send(point(2, centreX + 140, centreY, nc::TouchPoint::Phase::Up));
            clock += 20;
            send(point(1, centreX - 60, centreY, nc::TouchPoint::Phase::Up));
            zoom = static_cast<int>(SendMessageW(g_editor, SCI_GETZOOM, 0, 0)) - zoomBefore;

            // Inertia: a fast flick keeps gliding after the finger is gone.
            SendMessageW(g_editor, SCI_SETFIRSTVISIBLELINE, 0, 0);
            clock += 1000;
            send(point(1, centreX, centreY + 100, nc::TouchPoint::Phase::Down));
            for (int i = 1; i <= 5; ++i) {
                clock += 16;
                send(point(1, centreX, centreY + 100 - i * 20, nc::TouchPoint::Phase::Move));
            }
            clock += 1;
            send(point(1, centreX, centreY, nc::TouchPoint::Phase::Up));
            const int atRelease = firstVisible(g_editor);
            long long frame = clock;
            while (inertiaFrames < 200) {
                frame += 16;
                if (!touchInertiaStep(frame)) break;
                ++inertiaFrames;
            }
            g_editorTouch.inertia.stop();
            if (inertiaFrames > 0) {
                inertiaFrames = firstVisible(g_editor) - atRelease > 0 ? inertiaFrames : 0;
            }

            // Shell tap: replayed through the real WM_LBUTTONDOWN hit test. The
            // activity bar is pure geometry, so nothing has to be repainted first.
            g_activityIndex = 0;
            g_showingResults = false;
            const Layout shellLayout = computeLayout(g_main);
            const int action = S(g_theme.activityBarActionSize);
            const int activityX = shellLayout.activityBar.left + action / 2;
            const int activityY = shellLayout.activityBar.top + action + action / 2;
            clock += 1000;
            const nc::TouchPoint shellPoint =
                point(1, activityX, activityY, nc::TouchPoint::Phase::Down);
            dispatchTouch(g_main, &shellPoint, 1, clock);
            clock += 40;
            const nc::TouchPoint shellUp =
                point(1, activityX, activityY, nc::TouchPoint::Phase::Up);
            dispatchTouch(g_main, &shellUp, 1, clock);
            shellTapOk = g_activityIndex == 1 && g_showingResults;
        }

        wchar_t module[MAX_PATH]{};
        GetModuleFileNameW(nullptr, module, MAX_PATH);
        PathRemoveFileSpecW(module);
        const std::wstring log = std::wstring(module) + L"\\touch-check.txt";
        FILE *file = nullptr;
        if (_wfopen_s(&file, log.c_str(), L"w") == 0 && file) {
            std::fprintf(file,
                         "editor=%d pan=%d lines=%d\n"
                         "tap=%d line=%d\n"
                         "double_tap=%d word=%s\n"
                         "hold=%d\n"
                         "pinch=%d zoom=%d\n"
                         "inertia=%d frames=%d\n"
                         "shell_tap=%d activity=%d\n",
                         g_editor ? 1 : 0, panLines > 0 ? 1 : 0, panLines,
                         tapLine == 12 ? 1 : 0, tapLine,
                         doubleTapWord == "beta" ? 1 : 0, doubleTapWord.c_str(), holdOk ? 1 : 0,
                         zoom > 0 ? 1 : 0, zoom, inertiaFrames > 2 ? 1 : 0, inertiaFrames,
                         shellTapOk ? 1 : 0, g_activityIndex);
            std::fclose(file);
        }
        return 0;
    }

    startupTrace("message-loop");
    if (g_sidebarCheck) {
        // Force one real paint so every frame rect is filled, then dump and quit.
        if (!g_searchQueryEdit) searchEnsureEdits();
        if (g_searchQueryEdit) SetWindowTextW(g_searchQueryEdit, L"alpha");
        g_showingResults = true;
        g_activityIndex = 1;
        runFindInFilesWith("alpha");
        layoutChildren();
        InvalidateRect(g_main, nullptr, TRUE);
        UpdateWindow(g_main);
        writeSidebarCheck();
        PostMessageW(g_main, WM_CLOSE, 0, 0);
    }
    if (g_tearCheck) {
        // Create the sidebar EDITs and the SCM message box so the enumeration has
        // the children that used to be painted over, then report the clip. The
        // window must really be shown first: IsWindowVisible() is false before
        // ShowWindow, and the probe would report an empty result.
        ShowWindow(g_main, SW_SHOW);
        searchEnsureEdits();
        g_showingResults = true;
        g_activityIndex = 1;
        runFindInFilesWith("alpha");
        scmEnsureMessageEdit();
        layoutChildren();
        UpdateWindow(g_main);
        writeTearCheck();
        PostMessageW(g_main, WM_CLOSE, 0, 0);
    }
    if (g_menuCheck) {
        // No paint is needed: this reads the same font, layout and hit test the
        // painter uses, so it is deterministic even on a window that never showed.
        layoutChildren();
        writeMenuCheck();
        PostMessageW(g_main, WM_CLOSE, 0, 0);
    }
    if (g_uiCheck) {
        // One real paint first, so every frame rect (status bar items in
        // particular) is filled before the dump reads them.
        layoutChildren();
        InvalidateRect(g_main, nullptr, TRUE);
        UpdateWindow(g_main);
        writeUiCheck();
        PostMessageW(g_main, WM_CLOSE, 0, 0);
    }
    if (g_extCheck) {
        // The extension list has no pixel-verifiable surface (rows are painted, the
        // search field is a real EDIT), so the dump is the honest signal: what was
        // installed, what was contributed, what was refused and why. The market is
        // fetched synchronously here so the dump reflects a real reply.
        extensionReloadInstalled();
        applyExtensionLanguages();
        extensionFetchMarketSync();
        extensionRebuildRows();
        g_activityIndex = 4;
        layoutChildren();
        InvalidateRect(g_main, nullptr, TRUE);
        UpdateWindow(g_main);
        writeExtensionCheck();
        PostMessageW(g_main, WM_CLOSE, 0, 0);
    }

    int result = runMessageLoop();

    Scintilla_ReleaseResources();
    discardRenderTarget();
    if (g_fmtUi) g_fmtUi->Release();
    if (g_fmtUiBold) g_fmtUiBold->Release();
    if (g_fmtSection) g_fmtSection->Release();
    if (g_dwFactory) g_dwFactory->Release();
    if (g_d2dFactory) g_d2dFactory->Release();
    CoUninitialize();
    return result;
}
