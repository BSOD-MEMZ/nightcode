// NightCode - tiny string table. Two languages, no dependency, no allocation on
// the hot path: T() returns a pointer into a static table.
#pragma once

namespace nc {

enum class Str {
    AppName,
    // Menu bar
    MenuFile, MenuEdit, MenuSelection, MenuView, MenuGo, MenuHelp,
    // File menu
    NewFile, OpenFile, OpenFolder, Save, SaveAs, Exit,
    // Edit menu
    Undo, Redo, Cut, Copy, Paste, SelectAll, Find, Replace,
    // Selection
    AddNextOccurrence, SelectAllOccurrences,
    // View
    Explorer, SearchResults, WordWrap, Terminal, SplitEditor, ZoomIn, ZoomOut, ResetZoom,
    // Go
    GotoLine, SearchInFiles,
    // Help
    About,
    // Welcome
    Slogan, WelcomeStart, WelcomeOpenFolder,
    // Explorer / status
    Untitled, NoFolder, EmptyFolder, LnCol, NoResults, Matches, Replaced,
    NoMatchingCommands,
    Wrapped, OutOfRange, AboutBody,
    // Search panel
    SearchPlaceholder,
    SwitchLanguage,
    // Bottom panel / terminal (appended: keeps every earlier index stable)
    Problems,
    Output,
    DebugConsole,
    Ports,
    NewTerminal,
    NextTerminal,
    PreviousTerminal,
    KillTerminal,
    ClearTerminal,
    MaximizePanel,
    RestorePanel,
    ClosePanel,
    TerminalFind,
    TerminalMatchCount,
    TerminalNoResults,
    ProcessExited,
    DragViewHere,
    NoProblems,
    FindMatchCount,
    FormatDocument,
    Formatting,
    Formatted,
    NoFormatChanges,
    NoFormatter,
    CopilotChat,
    Copilot,
    AskCopilot,
    NewChat,
    SendMessage,
    ChatMockReply,
    InlineChatMockReply,
    ChatContext,
    ChatWelcome,
    ChatTitle,
    ChatWelcomeTitle,
    ChatDisclaimer,
    ChatWorking,
    ChatCopy,
    ChatCopied,
    ChatGoodResponse,
    ChatBadResponse,
    ChatRegenerate,
    ChatHide,
    ChatAttach,
    ChatModeAsk,
    ChatModeEdit,
    ChatModeAgent,
    ChatAccept,
    ChatDiscard,
    ChatStop,
    ChatDemoQuestion,
    ChatDemoAnswer,
    ChatWelcomeEditTitle,
    ChatWelcomeEditMessage,
    ChatWelcomeAgentTitle,
    ChatWelcomeAgentMessage,
    ChatNoHistory,
    RegisterAssociations,
    AssociationsRegistered,
    AssociationsFailed,
    TextEditor,
    MarkdownPreview,
    MarkdownEditor,
    NotMarkdown,
    UnsavedChanges,
    SaveChangesMessage,
    // KanadeAI backend (appended: keeps every earlier index stable)
    ChatPermissionEdit,
    ChatPermissionWrite,
    ChatPermissionCommand,
    ChatNoApiKey,
    ChatStopped,
    ChatThinking,
    ChatError,
    ManageModels,
    HexViewer,
    ImageViewer,
    NotImage,
    // Editor context menu and symbol navigation (appended: keeps indices stable)
    GoToDefinition,
    GoToDeclaration,
    GoToTypeDefinition,
    GoToImplementation,
    GoToReferences,
    PeekDefinition,
    RenameSymbol,
    ChangeAllOccurrences,
    ToggleLineComment,
    ToggleBlockComment,
    DeleteLine,
    MoveLineUp,
    MoveLineDown,
    CopyLineUp,
    CopyLineDown,
    InsertLineBelow,
    InsertLineAbove,
    AddCursorAbove,
    AddCursorBelow,
    JumpToBracket,
    IndentLines,
    OutdentLines,
    TrimTrailingWhitespace,
    TransformToUppercase,
    TransformToLowercase,
    NoSymbolUnderCaret,
    NoDefinitionFound,
    NoImplementationFound,
    NoTypeDefinitionFound,
    NoReferencesFound,
    RenamePrompt,
    RenameFailed,
    RenamedSymbol,
    ShowWelcomePage,
    ClosingEditorGroup,
    CloseAllEditors,
    ReopenClosedEditor,
    CommandPalette,
    SourceControl,
    NoRepository,
    CommitGraph,
    Changes,
    NoChanges,
    GitNotAvailable,
    Count
};

// Selects the language: true = Simplified Chinese, false = English.
void setLanguage(bool chinese);
bool isChinese();

// Returns the string for the current language.
const wchar_t *T(Str id);

// Returns the English string regardless of the current language. The command
// palette matches queries against both, so typing "save" finds 保存.
const wchar_t *TEnglish(Str id);

}  // namespace nc
