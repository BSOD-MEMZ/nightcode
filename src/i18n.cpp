#include "i18n.hpp"

#include <windows.h>

#include <iterator>

namespace nc {
namespace {

struct Entry {
    const wchar_t *en;
    const wchar_t *zh;
};

// Indexed by Str. Kept as a plain table so adding a language is one more column.
constexpr Entry kStrings[] = {
    {L"NightCode", L"NightCode"},                                     // AppName
    {L"File", L"文件"},                                                // MenuFile
    {L"Edit", L"编辑"},                                                // MenuEdit
    {L"Selection", L"选择"},                                           // MenuSelection
    {L"View", L"视图"},                                                // MenuView
    {L"Go", L"转到"},                                                  // MenuGo
    {L"Help", L"帮助"},                                                // MenuHelp
    {L"New File", L"新建文件"},                                        // NewFile
    {L"Open File...", L"打开文件..."},                                 // OpenFile
    {L"Open Folder...", L"打开文件夹..."},                             // OpenFolder
    {L"Save", L"保存"},                                                // Save
    {L"Save As...", L"另存为..."},                                     // SaveAs
    {L"Exit", L"退出"},                                                // Exit
    {L"Undo", L"撤销"},                                                // Undo
    {L"Redo", L"重做"},                                                // Redo
    {L"Cut", L"剪切"},                                                 // Cut
    {L"Copy", L"复制"},                                                // Copy
    {L"Paste", L"粘贴"},                                               // Paste
    {L"Select All", L"全选"},                                          // SelectAll
    {L"Find", L"查找"},                                                // Find
    {L"Replace", L"替换"},                                             // Replace
    {L"Add Next Occurrence", L"添加下一个匹配项"},                     // AddNextOccurrence
    {L"Select All Occurrences", L"选择所有匹配项"},                    // SelectAllOccurrences
    {L"Explorer", L"资源管理器"},                                      // Explorer
    {L"Search Results", L"搜索结果"},                                  // SearchResults
    {L"Word Wrap", L"自动换行"},                                       // WordWrap
    {L"Terminal", L"终端"},                                            // Terminal
    {L"Split Editor", L"拆分编辑器"},                                  // SplitEditor
    {L"Zoom In", L"放大"},                                             // ZoomIn
    {L"Zoom Out", L"缩小"},                                            // ZoomOut
    {L"Reset Zoom", L"重置缩放"},                                      // ResetZoom
    {L"Go to Line...", L"转到行..."},                                  // GotoLine
    {L"Search in Files", L"在文件中查找"},                             // SearchInFiles
    {L"About NightCode", L"关于 NightCode"},                           // About
    {L"Start", L"开始"},                                               // WelcomeStart
    {L"Open Folder", L"打开文件夹"},                                   // WelcomeOpenFolder
    {L"untitled", L"未命名"},                                          // Untitled
    {L"No folder open", L"未打开文件夹"},                              // NoFolder
    {L"(empty folder)", L"（空文件夹）"},                              // EmptyFolder
    {L"Ln %d, Col %d", L"行 %d，列 %d"},                               // LnCol
    {L"No results", L"无结果"},                                        // NoResults
    {L"%d matches", L"%d 个匹配"},                                     // Matches
    {L"%d replaced", L"已替换 %d 处"},                                 // Replaced
    {L"No matching commands", L"没有匹配的命令"},                        // NoMatchingCommands
    {L"Wrapped", L"已回绕"},                                           // Wrapped
    {L"Out of range", L"超出范围"},                                    // OutOfRange
    {L"NightCode\n\n25\u6642\u3001Nightcode\u3067\u3002\n\n"
     L"Pure Win32 + Scintilla + Direct2D. No Electron, no Qt.",
     L"NightCode\n\n25時、Nightcodeで。\n\n"
     L"纯 Win32 + Scintilla + Direct2D，没有 Electron，没有 Qt。"},     // AboutBody
    {L"Switch Language", L"切换语言"},                                  // SwitchLanguage
    {L"Problems", L"问题"},                                             // Problems
    {L"Output", L"输出"},                                               // Output
    {L"Debug Console", L"调试控制台"},                                  // DebugConsole
    {L"Ports", L"端口"},                                                // Ports
    {L"New Terminal", L"新建终端"},                                     // NewTerminal
    {L"Next Terminal", L"下一个终端"},                                  // NextTerminal
    {L"Previous Terminal", L"上一个终端"},                              // PreviousTerminal
    {L"Kill Terminal", L"终止终端"},                                    // KillTerminal
    {L"Clear Terminal", L"清除终端"},                                   // ClearTerminal
    {L"Maximize Panel Size", L"最大化面板大小"},                        // MaximizePanel
    {L"Restore Panel Size", L"还原面板大小"},                           // RestorePanel
    {L"Find", L"查找"},                                                 // TerminalFind
    {L"%d of %d", L"%d / %d"},                                          // TerminalMatchCount
    {L"No results", L"无结果"},                                         // TerminalNoResults
    {L"Process exited", L"进程已退出"},                                 // ProcessExited
    {L"Drag a view here to display.", L"将视图拖放到此处以显示。"},      // DragViewHere
    {L"No problems have been detected in the workspace so far.",
     L"到目前为止，未检测到工作区中的问题。"},                            // NoProblems
    {L"%d of %d", L"%d / %d"},                                          // FindMatchCount
    {L"Format Document", L"格式化文档"},                                 // FormatDocument
    {L"Formatting...", L"正在格式化..."},                                // Formatting
    {L"Formatted document", L"已格式化文档"},                            // Formatted
    {L"No formatting changes", L"没有需要格式化的内容"},                  // NoFormatChanges
    {L"No formatter available for this file", L"此文件没有可用的格式化程序"},  // NoFormatter
    {L"KanadeAI Chat", L"KanadeAI 聊天"},                                  // CopilotChat
    {L"KanadeAI", L"KanadeAI"},                                           // Copilot
    {L"Ask KanadeAI...", L"询问 KanadeAI..."},                            // AskCopilot
    {L"New Chat", L"新建对话"},                                           // NewChat
    {L"Send", L"发送"},                                                  // SendMessage
    {L"Mock reply: the chat backend is not connected yet. This bubble proves the "
     L"frontend shell, not a model answer.",
     L"模拟回复：聊天后端尚未接入。这条消息只用于验证前端壳子，不是模型回答。"},  // ChatMockReply
    {L"Mock inline reply: the backend is not connected. Wire an OpenAI-compatible "
     L"endpoint to replace this text.",
     L"模拟内联回复：后端尚未接入。接入 OpenAI 兼容端点后替换这段文字。"},  // InlineChatMockReply
    {L"Current file", L"当前文件"},                                       // ChatContext
    {L"Ask about the current file, or start a new chat.",
     L"询问当前文件，或开始新对话。"},                                     // ChatWelcome
    {L"Chat", L"聊天"},                                                   // ChatTitle
    {L"Ask KanadeAI about your code.", L"向 KanadeAI 询问你的代码。"},    // ChatWelcomeTitle
    {L"Chat is powered by AI, so mistakes are possible. Review output carefully before use.",
     L"聊天由 AI 驱动，因此可能出现错误。使用前请仔细检查输出。"},         // ChatDisclaimer
    {L"Working", L"正在工作"},                                            // ChatWorking
    {L"Copy", L"复制"},                                                   // ChatCopy
    {L"Copied", L"已复制"},                                               // ChatCopied
    {L"Good response", L"回答有帮助"},                                    // ChatGoodResponse
    {L"Bad response", L"回答没帮助"},                                     // ChatBadResponse
    {L"Regenerate", L"重新生成"},                                         // ChatRegenerate
    {L"Hide Chat", L"隐藏聊天"},                                          // ChatHide
    {L"Attach context", L"附加上下文"},                                   // ChatAttach
    {L"View Only", L"仅查看"},                                             // ChatModeAsk
    {L"Workspace Edit", L"工作区修改"},                                    // ChatModeEdit
    {L"Full Access", L"完全权限"},                                         // ChatModeAgent
    {L"Accept", L"接受"},                                                 // ChatAccept
    {L"Discard", L"放弃"},                                                // ChatDiscard
    {L"Stop", L"停止"},                                                   // ChatStop
    {L"How do I iterate over a std::vector and print each value?",
     L"如何遍历 std::vector 并打印每个值？"},                              // ChatDemoQuestion
    {L"Use a range-based `for` loop:\n\n"
     L"```cpp\n#include <iostream>\n#include <vector>\n\nint main() {\n"
     L"    std::vector<int> values{1, 2, 3};\n"
     L"    for (int value : values) {\n        std::cout << value << '\\n';\n    }\n}\n```\n\n"
     L"**Note:** this prints one value per line.\n\n"
     L"- `std::vector` owns its elements.\n"
     L"- Use `const auto&` when the elements are expensive to copy.",
     L"使用范围 `for` 循环：\n\n"
     L"```cpp\n#include <iostream>\n#include <vector>\n\nint main() {\n"
     L"    std::vector<int> values{1, 2, 3};\n"
     L"    for (int value : values) {\n        std::cout << value << '\\n';\n    }\n}\n```\n\n"
     L"**注意：** 每个值打印一行。\n\n"
     L"- `std::vector` 拥有它的元素。\n"
     L"- 元素复制代价较高时使用 `const auto&`。"},                          // ChatDemoAnswer
    {L"Change the workspace.", L"修改工作区。"},                           // ChatWelcomeEditTitle
    {L"KanadeAI can edit files and run commands here, but every change asks for your "
     L"approval first.",
     L"在这个模式下，KanadeAI 可以修改文件、运行命令，但每一步都会先征得你的同意。"}, // ChatWelcomeEditMessage
    {L"Full access.", L"完全权限。"},                                       // ChatWelcomeAgentTitle
    {L"KanadeAI edits files and runs commands without asking. Only use this when you trust "
     L"the task and the workspace is safe to change.",
     L"KanadeAI 会直接修改文件、运行命令，不再逐次询问。请只在信任任务、且工作区可以安全改动时使用。"}, // ChatWelcomeAgentMessage
    {L"No chat history yet", L"暂无聊天记录"},                             // ChatNoHistory
    {L"Register File Associations...", L"注册文件关联..."},               // RegisterAssociations
    {L"File associations registered.", L"文件关联已注册。"},              // AssociationsRegistered
    {L"Could not register file associations.", L"无法注册文件关联。"},    // AssociationsFailed
    {L"Text Editor", L"文本编辑器"},                                      // TextEditor
    {L"Markdown Preview", L"Markdown 预览"},                              // MarkdownPreview
    {L"Markdown Editor", L"Markdown 编辑器"},                             // MarkdownEditor
    {L"This command only applies to Markdown files.",
     L"此命令仅适用于 Markdown 文件。"},                                  // NotMarkdown
    {L"Unsaved Changes", L"未保存的更改"},                                // UnsavedChanges
    {L"Do you want to save the changes you made to \"%s\"?",
     L"是否保存对“%s”所做的更改？"},                                      // SaveChangesMessage
    {L"Allow KanadeAI to make this edit?", L"允许 KanadeAI 进行此编辑吗？"}, // ChatPermissionEdit
    {L"Allow KanadeAI to write this file?", L"允许 KanadeAI 写入此文件吗？"}, // ChatPermissionWrite
    {L"Allow KanadeAI to run this command?", L"允许 KanadeAI 运行此命令吗？"}, // ChatPermissionCommand
    {L"KanadeAI has no API key. Set DEEPSEEK_API_KEY or add one to %APPDATA%\\NightCode\\ai.json.",
     L"KanadeAI 没有可用的 API 密钥。请设置 DEEPSEEK_API_KEY，或在 %APPDATA%\\NightCode\\ai.json "
     L"中填写。"},                                                         // ChatNoApiKey
    {L"Stopped", L"已停止"},                                              // ChatStopped
    {L"Thinking", L"正在思考"},                                           // ChatThinking
    {L"KanadeAI could not complete the request.", L"KanadeAI 无法完成该请求。"}, // ChatError
    {L"Manage Models...", L"管理模型..."},                                  // ManageModels
    {L"Hex Viewer", L"Hex 查看器"},                                        // HexViewer
    {L"Image Viewer", L"图片查看器"},                                      // ImageViewer
    {L"This command only applies to image files.", L"此命令仅适用于图片文件。"}, // NotImage
    {L"Go to Definition", L"转到定义"},                                    // GoToDefinition
    {L"Go to Declaration", L"转到声明"},                                   // GoToDeclaration
    {L"Go to Type Definition", L"转到类型定义"},                            // GoToTypeDefinition
    {L"Go to Implementations", L"转到实现"},                               // GoToImplementation
    {L"Go to References", L"转到引用"},                                    // GoToReferences
    {L"Peek Definition", L"速览定义"},                                     // PeekDefinition
    {L"Rename Symbol", L"重命名符号"},                                     // RenameSymbol
    {L"Change All Occurrences", L"更改所有匹配项"},                         // ChangeAllOccurrences
    {L"Toggle Line Comment", L"切换行注释"},                                // ToggleLineComment
    {L"Toggle Block Comment", L"切换块注释"},                               // ToggleBlockComment
    {L"Delete Line", L"删除行"},                                          // DeleteLine
    {L"Move Line Up", L"上移行"},                                          // MoveLineUp
    {L"Move Line Down", L"下移行"},                                        // MoveLineDown
    {L"Copy Line Up", L"向上复制行"},                                      // CopyLineUp
    {L"Copy Line Down", L"向下复制行"},                                    // CopyLineDown
    {L"Insert Line Below", L"在下方插入行"},                                // InsertLineBelow
    {L"Insert Line Above", L"在上方插入行"},                                // InsertLineAbove
    {L"Add Cursor Above", L"在上方添加光标"},                               // AddCursorAbove
    {L"Add Cursor Below", L"在下方添加光标"},                               // AddCursorBelow
    {L"Go to Bracket", L"转到括号"},                                       // JumpToBracket
    {L"Indent Line", L"增加行缩进"},                                        // IndentLines
    {L"Outdent Line", L"减少行缩进"},                                       // OutdentLines
    {L"Trim Trailing Whitespace", L"删除行尾空格"},                          // TrimTrailingWhitespace
    {L"Transform to Uppercase", L"转换为大写"},                             // TransformToUppercase
    {L"Transform to Lowercase", L"转换为小写"},                             // TransformToLowercase
    {L"No symbol under the caret", L"光标处没有符号"},                       // NoSymbolUnderCaret
    {L"No definition found", L"未找到定义"},                                // NoDefinitionFound
    {L"No implementation found", L"未找到实现"},                            // NoImplementationFound
    {L"No type definition found", L"未找到类型定义"},                        // NoTypeDefinitionFound
    {L"No references found", L"未找到引用"},                                // NoReferencesFound
    {L"New name", L"新名称"},                                              // RenamePrompt
    {L"Rename failed", L"重命名失败"},                                      // RenameFailed
    {L"Renamed %d occurrence(s)", L"已重命名 %d 处"},                        // RenamedSymbol
    {L"Show Welcome Page", L"显示欢迎页"},                                  // ShowWelcomePage
    {L"Close All Editors", L"关闭所有编辑器"},                              // CloseAllEditors
    {L"Reopen Closed Editor", L"重新打开已关闭的编辑器"},                      // ReopenClosedEditor
    {L"This editor group has no open editors. Use File > New File to start, or open a folder.",
     L"此编辑器组没有打开的编辑器。使用“文件 > 新建文件”开始，或打开文件夹。"}, // ClosingEditorGroup
    {L"Command Palette...", L"命令面板..."},                                // CommandPalette
    {L"Source Control", L"源代码管理"},                                     // SourceControl
    {L"No git repository in this folder", L"此文件夹不是 Git 仓库"},          // NoRepository
    {L"Commit Graph", L"提交图形"},                                        // CommitGraph
    {L"Graph", L"图形"},                                                   // Graph
    {L"Source Control Graph", L"源代码管理图形"},                            // SourceControlGraph
    {L"Changes", L"更改"},                                                // Changes
    {L"No changes", L"没有更改"},                                          // NoChanges
    {L"Git is not available", L"Git 不可用"},                              // GitNotAvailable
    {L"Reopen with Encoding", L"通过编码重新打开"},                          // ReopenWithEncoding
    {L"Save with Encoding", L"通过编码保存"},                                // SaveWithEncoding
    {L"Change File Encoding", L"更改文件编码"},                              // ChangeFileEncoding
    {L"End of Line Sequence", L"行尾序列"},                                  // EndOfLineSequence
    {L"The file has unsaved changes. Reopening it will discard them. Continue?",
     L"文件有未保存的更改。重新打开将丢弃这些更改。是否继续？"},                  // DiscardAndReopen
    {L"Save the file before changing its encoding", L"请先保存文件再更改编码"}, // SaveFileFirst
    {L"Could not save the file with this encoding", L"无法使用此编码保存文件"},  // EncodingSaveFailed
    {L"Go to File...", L"转到文件..."},                                       // GoToFile
    {L"Search files by name", L"按文件名搜索文件"},                          // QuickOpenPlaceholder
    {L"Go to Symbol...", L"转到符号..."},                                    // GoToSymbol
    {L"No symbols found", L"未找到符号"},                                    // NoSymbolsFound
    {L"Loading symbols...", L"正在加载符号..."},                              // LoadingSymbols
    {L"Save All", L"全部保存"},                                             // SaveAll
    {L"Revert File", L"还原文件"},                                          // RevertFile
    {L"Split Terminal", L"拆分终端"},                                       // SplitTerminal
    {L"%s (Default)", L"%s（默认）"},                                       // DefaultProfileName
    {L"Command Prompt", L"命令提示符"},                                     // ProfileCommandPrompt
    {L"Windows PowerShell", L"Windows PowerShell"},                        // ProfileWindowsPowerShell
    {L"PowerShell 7", L"PowerShell 7"},                                    // ProfilePowerShell7
    {L"Git Bash", L"Git Bash"},                                            // ProfileGitBash
    {L"Select Action", L"选择操作"},                                        // SelectAction
    {L"change view", L"更改视图"},                                          // ChangeView
    {L"convert file", L"转换文件"},                                         // ConvertFile
    {L"Indent Using Spaces", L"使用空格缩进"},                              // IndentUsingSpaces
    {L"Indent Using Tabs", L"使用制表符缩进"},                              // IndentUsingTabs
    {L"Change Tab Display Size", L"更改制表符显示大小"},                    // ChangeTabDisplaySize
    {L"Detect Indentation from Content", L"从内容检测缩进"},                 // DetectIndentationFromContent
    {L"Convert Indentation to Spaces", L"将缩进转换为空格"},                // ConvertIndentationToSpaces
    {L"Convert Indentation to Tabs", L"将缩进转换为制表符"},                // ConvertIndentationToTabs
    {L"Preferences: Open Settings (JSON)", L"首选项：打开设置(JSON)"},       // OpenSettingsJson
    {L"Settings saved", L"设置已保存"},                                     // SettingsSaved
    {L"The file has changed on disk.", L"文件已在磁盘上更改。"},             // FileChangedOnDisk
    {L"Reload from Disk", L"从磁盘重新加载"},                               // ReloadFromDisk
    {L"Keep Changes", L"保留更改"},                                        // KeepChanges
    {L"Fold", L"折叠"},                                                    // Fold
    {L"Unfold", L"展开"},                                                  // Unfold
    {L"Toggle Fold", L"切换折叠"},                                         // ToggleFold
    {L"Fold All", L"全部折叠"},                                            // FoldAll
    {L"Unfold All", L"全部展开"},                                          // UnfoldAll
    {L"Close", L"关闭"},                                                   // Close
    {L"Close Others", L"关闭其他"},                                        // CloseOthers
    {L"Close to the Right", L"关闭右侧"},                                   // CloseToTheRight
    {L"Pin", L"固定"},                                                     // PinTab
    {L"Unpin", L"取消固定"},                                               // UnpinTab
    {L"Copy Path", L"复制路径"},                                           // CopyPath
    {L"Copy Relative Path", L"复制相对路径"},                               // CopyRelativePath
    {L"Reveal in Explorer", L"在资源管理器中显示"},                         // RevealInExplorer
    {L"Color Theme", L"颜色主题"},                                          // ColorTheme
    {L"Select Color Theme", L"选择颜色主题"},                               // SelectColorTheme
    {L"Preserve Case", L"保留大小写"},                                      // PreserveCase
    {L"Find in Selection", L"在选定内容中查找"},                             // FindInSelection
    {L"Previous Match", L"上一个匹配项"},                                   // PreviousMatch
    {L"Next Match", L"下一个匹配项"},                                       // NextMatch
    {L"Quick Fix...", L"快速修复..."},                                     // QuickFix
    {L"Code Actions", L"代码操作"},                                        // CodeActions
    {L"No code actions available", L"没有可用的代码操作"},                  // NoCodeActions
    {L"Staged Changes", L"暂存的更改"},                                     // StagedChanges
    {L"Commit", L"提交"},                                                  // Commit
    {L"Message ({0})", L"消息（{0}）"},                                     // CommitMessage
    {L"Stage All Changes", L"暂存所有更改"},                                // StageAll
    {L"Unstage All Changes", L"取消暂存所有更改"},                          // UnstageAll
    {L"Stage Changes", L"暂存更改"},                                        // Stage
    {L"Unstage Changes", L"取消暂存更改"},                                  // Unstage
    {L"Discard Changes", L"放弃更改"},                                      // DiscardChanges
    {L"Discard the changes to %s?", L"要放弃 %s 的更改吗？"},                // ConfirmDiscard
    {L"Push", L"推送"},                                                    // Push
    {L"Pull", L"拉取"},                                                    // Pull
    {L"Branches", L"分支"},                                                // Branches
    {L"Select Branch", L"选择分支"},                                        // SelectBranch
    {L"Nothing to commit", L"没有可提交的更改"},                            // NothingToCommit
    {L"Commit failed", L"提交失败"},                                        // CommitFailed
    {L"Changes discarded", L"已放弃更改"},                                  // Discarded
    {L"Staged", L"已暂存"},                                                // Staged
    {L"Unstaged", L"未暂存"},                                              // Unstaged
    {L"Working Tree", L"工作区"},                                          // WorkingTree
    {L"Index", L"暂存区"},                                                 // Index
    {L"Open Changes", L"打开更改"},                                        // OpenChanges
    {L"Committed", L"已提交"},                                             // Committed
    {L"Refresh Source Control", L"刷新源代码管理"},                         // RefreshSourceControl
    {L"Don't Save", L"不保存"},                                            // DontSave
    {L"Cancel", L"取消"},                                                  // Cancel
    {L"OK", L"确定"},                                                      // Ok
    {L"Your changes will be lost if you don't save them.",
     L"如果不保存，你的更改将丢失。"},                                        // ChangesLostDetail
    {L"Search", L"搜索"},                                                  // SearchViewTitle
    {L"Search", L"搜索"},                                                  // SearchQueryPlaceholder
    {L"Replace", L"替换"},                                                 // ReplaceInputPlaceholder
    {L"files to include", L"要包含的文件"},                                 // FilesToIncludeTitle
    {L"files to exclude", L"要排除的文件"},                                 // FilesToExcludeTitle
    {L"e.g. *.ts, src/**/include", L"例如 *.ts, src/**/include"},           // FilesToIncludeHint
    {L"e.g. *.ts, src/**/exclude", L"例如 *.ts, src/**/exclude"},           // FilesToExcludeHint
    {L"Use Exclude Settings and Ignore Files", L"使用“排除设置”和“忽略文件”"},  // UseExcludeSettings
    {L"Open in editor", L"在编辑器中打开"},                                 // OpenInEditor
    {L"No results found.", L"未找到结果。"},                                // NoResultsFound
    {L"Match Case", L"区分大小写"},                                        // MatchCase
    {L"Match Whole Word", L"匹配整个单词"},                                 // MatchWholeWord
    {L"Use Regular Expression", L"使用正则表达式"},                          // UseRegularExpression
    {L"Toggle Replace", L"切换替换"},                                       // ToggleReplace
    {L"Toggle Search Details", L"切换搜索详细信息"},                         // ToggleSearchDetails
    {L"Clear Search Results", L"清除搜索结果"},                             // ClearSearchResults
    {L"Collapse All", L"全部折叠"},                                         // CollapseAll
    {L"Expand All", L"全部展开"},                                           // ExpandAll
    {L"View as Tree", L"以树状视图查看"},                                    // ViewAsTree
    {L"View as List", L"以列表视图查看"},                                    // ViewAsList
    {L"Refresh", L"刷新"},                                                 // Refresh
    {L"Dismiss", L"关闭"},                                                 // Dismiss
    {L"%d result in %d file", L"%d 个结果，共 %d 个文件"},                    // SearchResultsOneOne
    {L"%d result in %d files", L"%d 个结果，共 %d 个文件"},                   // SearchResultsOneMany
    {L"%d results in %d file", L"%d 个结果，共 %d 个文件"},                   // SearchResultsManyOne
    {L"%d results in %d files", L"%d 个结果，共 %d 个文件"},                  // SearchResultsManyMany
    {L"Could not write the file", L"无法写入文件"},                          // ReplaceFailed
    {L"Ctrl+Enter to commit", L"Ctrl+Enter 提交"},                          // CommitHint
    {L"Toggle Primary Side Bar Visibility", L"切换主侧栏可见性"},             // TogglePrimarySideBar
    {L"Toggle Panel Visibility", L"切换面板可见性"},                         // TogglePanel
    {L"Toggle Secondary Side Bar Visibility", L"切换辅助侧栏可见性"},          // ToggleSecondarySideBar
    {L"Customize Layout...", L"自定义布局..."},                             // CustomizeLayout
    {L"Hide Primary Side Bar", L"隐藏主侧栏"},                              // HidePrimarySideBar
    {L"Hide Panel", L"隐藏面板"},                                          // HidePanel
    {L"Hide Secondary Side Bar", L"隐藏辅助侧栏"},                            // HideSecondarySideBar
    {L"Visibility", L"可见性"},                                             // LayoutVisibility
    {L"Primary Side Bar Position", L"主侧栏位置"},                            // LayoutPrimarySideBarPosition
    {L"Panel Alignment", L"面板对齐"},                                      // LayoutPanelAlignment
    {L"Quick Input Position", L"快速输入位置"},                              // LayoutQuickInputPosition
    {L"Modes", L"模式"},                                                    // LayoutModes
    {L"Left", L"左"},                                                       // LayoutLeft
    {L"Right", L"右"},                                                      // LayoutRight
    {L"Center", L"居中"},                                                   // LayoutCenter
    {L"Justify", L"两端对齐"},                                               // LayoutJustify
    {L"Top", L"顶部"},                                                      // LayoutTop
    {L"Full Screen", L"全屏"},                                              // LayoutFullScreen
    {L"Zen Mode", L"禅模式"},                                               // LayoutZenMode
    {L"Centered Layout", L"居中布局"},                                       // LayoutCenteredLayout
    {L"Restore Defaults", L"恢复默认值"},                                    // LayoutRestoreDefaults
    {L"Menu Bar", L"菜单栏"},                                               // LayoutMenuBar
    {L"Activity Bar", L"活动栏"},                                           // LayoutActivityBar
    {L"Status Bar", L"状态栏"},                                             // LayoutStatusBar
    {L"Back", L"后退"},                                                     // Back
    {L"Forward", L"前进"},                                                  // Forward
    {L"Go to Line/Column", L"转到行/列"},                                    // GoToLineColumn
    {L"Change File Encoding", L"更改文件编码"},                              // ChangeEncoding
    {L"Select File Encoding to Reopen File", L"选择重新打开文件时使用的编码"},
    {L"Select File Encoding to Save with", L"选择保存文件时使用的编码"},
    {L"Select End of Line Sequence", L"选择行尾序列"},                        // SelectEndOfLineSequence
    {L"Select Indentation", L"选择缩进"},                                    // SelectIndentation
    {L"Change Indentation Size", L"更改缩进大小"},                            // ChangeIndentationSize
    {L"Breadcrumbs", L"面包屑导航"},                                         // Breadcrumbs
    {L"Toggle Breadcrumbs", L"切换面包屑导航"},                              // ToggleBreadcrumbs
    {L"Toggle Tab Moves Focus", L"切换 Tab 键移动焦点"},                       // ToggleTabFocusMode
    // extensions/git/src/actionButton.ts (1.104.0).
    {L"Publish Branch", L"发布分支"},                                        // PublishBranch
    {L"Sync Changes", L"同步更改"},                                          // SyncChanges
    {L"Synchronize Changes", L"同步更改"},                                   // SyncChangesTooltip
    {L"Commit (Amend)", L"提交（修订）"},                                     // CommitAmend
    {L"Commit & Push", L"提交并推送"},                                       // CommitAndPush
    {L"Commit & Sync", L"提交并同步"},                                       // CommitAndSync
    {L"Commit All Changes", L"提交所有更改"},                                 // CommitAllChanges
    {L"Commit Staged Changes", L"提交已暂存的更改"},                           // CommitStagedChanges
    {L"Markdown Preview", L"Markdown 预览"},                                // MarkdownPreviewMode
    {L"Markdown Editor", L"Markdown 编辑器"},                                // MarkdownEditorMode
    {L"Text Editor", L"文本编辑器"},                                         // TextEditorMode
    {L"Editor Mode", L"编辑器模式"},                                         // EditorMode
    {L"Switch Editor", L"切换编辑器"},                                       // SwitchEditor
    {L"Image", L"图片"},                                                    // ImageMode
    {L"Open Chat", L"打开聊天"},                                             // ChatSessionOpen
    {L"Delete Chat", L"删除聊天"},                                           // ChatSessionDelete
    {L"just now", L"刚刚"},                                                  // ChatAgeJustNow
    {L"Cannot open link: %s", L"无法打开链接：%s"},                          // LinkOpenFailed
    {L"Preferences: Open Settings", L"首选项：打开设置"},                    // OpenSettings
    {L"Search settings", L"搜索设置"},                                      // SettingsSearchPlaceholder
    {L"No Settings Found", L"未找到设置"},                                   // SettingsNoResults
    {L"%d%% of context used", L"上下文已用 %d%%"},                           // ChatContextUsage
    {L"Compact Conversation", L"压缩对话"},                                  // ChatCompactAction
    {L"Context compacted", L"上下文已压缩"},                                 // ChatCompactDone
    {L"Thinking...", L"思考中..."},                                         // ChatReasoningTitle
    {L"Thought for a few seconds...", L"思考了几秒..."},                     // ChatReasoningDone
    {L"System prompt", L"系统提示词"},                                        // ChatContextSystemPrompt
    {L"Tool definitions", L"工具定义"},                                        // ChatContextTools
    {L"Messages", L"对话消息"},                                               // ChatContextMessages
    {L"Recent", L"最近"},                                                     // WelcomeRecent
    {L"Extensions", L"扩展"},                                                 // ExtensionsViewTitle
    {L"Search Extensions in Marketplace", L"在市场中搜索扩展"},                 // ExtensionsSearchPlaceholder
    {L"Installed", L"已安装"},                                                // ExtensionsInstalledSection
    {L"Available", L"可安装"},                                                // ExtensionsAvailableSection
    {L"No extensions installed", L"尚未安装任何扩展"},                          // ExtensionsNoInstalled
    {L"No extensions in the marketplace", L"插件源里还没有扩展"},               // ExtensionsNoAvailable
    {L"No matching extensions", L"没有匹配的扩展"},                            // ExtensionsNoMatch
    {L"Install", L"安装"},                                                    // ExtensionsInstall
    {L"Uninstall", L"卸载"},                                                  // ExtensionsUninstall
    {L"Enable", L"启用"},                                                     // ExtensionsEnable
    {L"Disable", L"禁用"},                                                    // ExtensionsDisable
    {L"Disabled", L"已禁用"},                                                 // ExtensionsDisabled
    {L"Reload NightCode to apply", L"需要重启 NightCode 才能生效"},             // ExtensionsReloadRequired
    {L"Cannot load the extension index: %s", L"无法加载扩展源：%s"},             // ExtensionsIndexFailed
    {L"Refreshing the extension index...", L"正在刷新扩展源..."},               // ExtensionsRefreshing
    {L"1 Setting Found", L"找到 1 个设置"},                                    // SettingsFoundOne
    {L"%d Settings Found", L"找到 %d 个设置"},                                 // SettingsFoundMany
    {L"Modified", L"已修改"},                                                  // SettingsFilterModified
    {L"Setting ID...", L"设置 ID..."},                                         // SettingsFilterSettingId
    {L"User", L"用户"},                                                        // SettingsScopeUser
    {L"Commonly Used", L"常用设置"},                                           // TocCommonlyUsed
    {L"Text Editor", L"文本编辑器"},                                           // TocTextEditor
    {L"Font", L"字体"},                                                        // TocFont
    {L"Formatting", L"格式化"},                                                // TocFormatting
    {L"Suggestions", L"建议"},                                                 // TocSuggestions
    {L"Files", L"文件"},                                                       // TocFiles
    {L"Workbench", L"工作台"},                                                 // TocWorkbench
    {L"Appearance", L"外观"},                                                  // TocAppearance
    {L"Features", L"功能"},                                                    // TocFeatures
    {L"Chat", L"聊天"},                                                        // TocChat
};

bool g_chinese = false;

}  // namespace

// The table is positional, so a missing row silently shifts every later string.
// This assert caught exactly that after NoMatchingCommands was inserted in the
// wrong place.
static_assert(std::size(kStrings) == static_cast<size_t>(Str::Count),
              "kStrings must have exactly one row per Str value");

void setLanguage(bool chinese) { g_chinese = chinese; }

bool isChinese() { return g_chinese; }

const wchar_t *T(Str id) {
    const size_t index = static_cast<size_t>(id);
    if (index >= std::size(kStrings)) return L"";
    return g_chinese ? kStrings[index].zh : kStrings[index].en;
}

const wchar_t *TEnglish(Str id) {
    const size_t index = static_cast<size_t>(id);
    if (index >= std::size(kStrings)) return L"";
    return kStrings[index].en;
}

}  // namespace nc
