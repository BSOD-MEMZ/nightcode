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
    {L"25\u6642\u3001Nightcode\u3067\u3002", L"25時、Nightcodeで。"},   // Slogan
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
    {L"Search in files", L"在文件中搜索"},                             // SearchPlaceholder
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
    {L"Hide Panel", L"隐藏面板"},                                       // ClosePanel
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
    {L"Copilot Chat", L"Copilot Chat"},                                  // CopilotChat
    {L"Copilot", L"Copilot"},                                            // Copilot
    {L"Ask Copilot...", L"询问 Copilot..."},                             // AskCopilot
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
