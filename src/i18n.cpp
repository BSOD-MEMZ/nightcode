// NightCode - display strings for Simplified Chinese, Traditional Chinese, English and
// Japanese. The table is positional: one row per Str, in the order of i18n.hpp.
// Official VS Code wording and translations are used wherever an entry corresponds to
// an upstream message.
#include "i18n.hpp"

#include <windows.h>

#include <algorithm>
#include <cwctype>
#include <filesystem>
#include <iterator>
#include <string>
#include <vector>

#include "strconv.hpp"

#include "json.hpp"

namespace nc {
namespace {

struct Entry {
    const wchar_t *en;
    const wchar_t *sc;
    const wchar_t *tc;
    const wchar_t *ja;
};

// Indexed by Str. The order is checked below, so a missing row cannot silently
// shift every later string.
constexpr Entry kStrings[] = {
    {L"NightCode",
     L"NightCode",
     L"NightCode",
     L"NightCode"}, // AppName
    {L"File",
     L"文件",
     L"檔案",
     L"ファイル"}, // MenuFile
    {L"Edit",
     L"编辑",
     L"編輯",
     L"編集"}, // MenuEdit
    {L"Selection",
     L"选择",
     L"選取項目",
     L"選択"}, // MenuSelection
    {L"View",
     L"视图",
     L"檢視",
     L"表示"}, // MenuView
    {L"Go",
     L"转到",
     L"前往",
     L"移動"}, // MenuGo
    {L"Help",
     L"帮助",
     L"說明",
     L"ヘルプ"}, // MenuHelp
    {L"New File",
     L"新建文件",
     L"新檔案",
     L"新しいファイル"}, // NewFile
    {L"Open File...",
     L"打开文件...",
     L"開啟檔案...",
     L"ファイルを開く..."}, // OpenFile
    {L"Open Folder...",
     L"打开文件夹...",
     L"開啟資料夾...",
     L"フォルダーを開く..."}, // OpenFolder
    {L"Save",
     L"保存",
     L"儲存",
     L"保存"}, // Save
    {L"Save As...",
     L"另存为...",
     L"另存新檔...",
     L"名前を付けて保存..."}, // SaveAs
    {L"Exit",
     L"退出",
     L"結束",
     L"終了"}, // Exit
    {L"Undo",
     L"撤销",
     L"復原",
     L"元に戻す"}, // Undo
    {L"Redo",
     L"重做",
     L"重做",
     L"やり直し"}, // Redo
    {L"Cut",
     L"剪切",
     L"剪下",
     L"切り取り"}, // Cut
    {L"Copy",
     L"复制",
     L"複製",
     L"コピー"}, // Copy
    {L"Paste",
     L"粘贴",
     L"貼上",
     L"貼り付け"}, // Paste
    {L"Select All",
     L"全选",
     L"全選",
     L"すべてを選択"}, // SelectAll
    {L"Find",
     L"查找",
     L"尋找",
     L"検索"}, // Find
    {L"Replace",
     L"替换",
     L"取代",
     L"置換"}, // Replace
    {L"Add Selection to Next Find Match",
     L"将选择内容添加到下一个查找匹配项",
     L"將選取項目加入下一個找到的相符項",
     L"選択範囲を次の一致項目に追加"}, // AddNextOccurrence
    {L"Select All Occurrences of Find Match",
     L"选择所有找到的查找匹配项",
     L"選取所有找到的相符項目",
     L"一致するすべての出現箇所を選択します"}, // SelectAllOccurrences
    {L"Column Selection Mode", L"列选择模式", L"欄選取模式", L"列選択モード"},
    {L"Explorer",
     L"资源管理器",
     L"總管",
     L"エクスプローラー"}, // Explorer
    {L"Search Results",
     L"搜索结果",
     L"搜尋結果",
     L"検索結果"}, // SearchResults
    {L"Word Wrap",
     L"自动换行",
     L"自動換行",
     L"行の折り返し"}, // WordWrap
    {L"Terminal",
     L"终端",
     L"終端機",
     L"ターミナル"}, // Terminal
    {L"Split Editor",
     L"拆分编辑器",
     L"分割編輯器",
     L"エディターの分割"}, // SplitEditor
    {L"Zoom In",
     L"放大",
     L"放大",
     L"拡大"}, // ZoomIn
    {L"Zoom Out",
     L"缩小",
     L"縮小",
     L"縮小"}, // ZoomOut
    {L"Reset Zoom",
     L"重置缩放",
     L"重設縮放",
     L"ズームのリセット"}, // ResetZoom
    {L"Go to Line/Column...",
     L"转到行/列...",
     L"前往行/欄...",
     L"行/列に移動する..."}, // GotoLine
    {L"Search in Files",
     L"在文件中查找",
     L"在檔案中搜尋",
     L"ファイル内を検索"}, // SearchInFiles
    {L"About NightCode",
     L"关于 NightCode",
     L"關於 NightCode",
     L"NightCode について"}, // About
    {L"Start",
     L"开始",
     L"開始",
     L"開始"}, // WelcomeStart
    {L"Open Folder",
     L"打开文件夹",
     L"開啟資料夾",
     L"フォルダーを開く"}, // WelcomeOpenFolder
    {L"untitled",
     L"未命名",
     L"未命名",
     L"無題"}, // Untitled
    {L"No folder open",
     L"未打开文件夹",
     L"未開啟資料夾",
     L"フォルダーが開かれていません"}, // NoFolder
    {L"(empty folder)",
     L"（空文件夹）",
     L"（空資料夾）",
     L"（空のフォルダー）"}, // EmptyFolder
    {L"Ln %d, Col %d",
     L"行 %d，列 %d",
     L"行 %d，欄 %d",
     L"%d 行、%d 列"}, // LnCol
    {L"No results",
     L"无结果",
     L"沒有結果",
     L"結果はありません"}, // NoResults
    {L"%d matches",
     L"%d 个匹配",
     L"%d 個相符項目",
     L"%d 件一致"}, // Matches
    {L"%d replaced",
     L"已替换 %d 处",
     L"已取代 %d 處",
     L"%d 件を置換しました"}, // Replaced
    {L"No matching commands",
     L"没有匹配的命令",
     L"沒有相符的命令",
     L"一致するコマンドがありません"}, // NoMatchingCommands
    {L"Wrapped",
     L"已回绕",
     L"已自動換行",
     L"折り返し済み"}, // Wrapped
    {L"Out of range",
     L"超出范围",
     L"超出範圍",
     L"範囲外"}, // OutOfRange
    {L"NightCode\n\n25時、Nightcodeで。\n\nPure Win32 + Scintilla + Direct2D. No Electron, no Qt.",
     L"NightCode\n\n25時、Nightcodeで。\n\n纯 Win32 + Scintilla + Direct2D，没有 Electron，没有 Qt。",
     L"NightCode\n\n25時、Nightcodeで。\n\n純 Win32 + Scintilla + Direct2D，沒有 Electron，沒有 Qt。",
     L"NightCode\n\n25時、Nightcodeで。\n\nPure Win32 + Scintilla + Direct2D。Electron も Qt もありません。"}, // AboutBody
    {L"Configure Display Language",
     L"配置显示语言",
     L"設定顯示語言",
     L"表示言語を構成する"}, // SwitchLanguage
    {L"Problems",
     L"问题",
     L"問題",
     L"問題"}, // Problems
    {L"Output",
     L"输出",
     L"輸出",
     L"出力"}, // Output
    {L"Debug Console",
     L"调试控制台",
     L"偵錯主控台",
     L"デバッグ コンソール"}, // DebugConsole
    {L"Ports",
     L"端口",
     L"連接埠",
     L"ポート"}, // Ports
    {L"New Terminal",
     L"新建终端",
     L"新增終端機",
     L"新しいターミナル"}, // NewTerminal
    {L"Next Terminal",
     L"下一个终端",
     L"下一個終端機",
     L"次のターミナル"}, // NextTerminal
    {L"Previous Terminal",
     L"上一个终端",
     L"上一個終端機",
     L"前のターミナル"}, // PreviousTerminal
    {L"Kill Terminal",
     L"终止终端",
     L"終止終端機",
     L"ターミナルの強制終了"}, // KillTerminal
    {L"Clear Terminal",
     L"清除终端",
     L"清除終端",
     L"ターミナルのクリア"}, // ClearTerminal
    {L"Maximize Panel Size",
     L"最大化面板大小",
     L"將面板大小最大化",
     L"パネル サイズを最大化"}, // MaximizePanel
    {L"Restore Panel Size",
     L"还原面板大小",
     L"還原面板大小",
     L"パネル サイズを元に戻す"}, // RestorePanel
    {L"Find",
     L"查找",
     L"尋找",
     L"検索"}, // TerminalFind
    {L"%d of %d",
     L"%d / %d",
     L"%d / %d",
     L"%d / %d"}, // TerminalMatchCount
    {L"No results",
     L"无结果",
     L"沒有結果",
     L"結果はありません"}, // TerminalNoResults
    {L"Process exited",
     L"进程已退出",
     L"處理程序已結束",
     L"プロセスが終了しました"}, // ProcessExited
    {L"Drag a view here to display.",
     L"将视图拖放到此处以显示。",
     L"將檢視拖曳到這裡顯示。",
     L"ここにビューをドラッグして表示します。"}, // DragViewHere
    {L"No problems have been detected in the workspace so far.",
     L"到目前为止，未检测到工作区中的问题。",
     L"到目前為止，尚未在工作區中偵測到任何問題。",
     L"これまでにワークスペースで問題は検出されていません。"}, // NoProblems
    {L"%d of %d",
     L"%d / %d",
     L"%d / %d",
     L"%d / %d"}, // FindMatchCount
    {L"Format Document",
     L"格式化文档",
     L"格式化文件",
     L"ドキュメントのフォーマット"}, // FormatDocument
    {L"Format Selection",
     L"格式化选定内容",
     L"格式化選取範圍",
     L"選択範囲のフォーマット"}, // FormatSelection
    {L"Formatting...",
     L"正在格式化...",
     L"正在格式化...",
     L"書式設定中..."}, // Formatting
    {L"Formatted document",
     L"已格式化文档",
     L"已格式化文件",
     L"ドキュメントを書式設定しました"}, // Formatted
    {L"No formatting changes",
     L"没有需要格式化的内容",
     L"沒有需要格式化的變更",
     L"書式設定の変更はありません"}, // NoFormatChanges
    {L"No formatter available for this file",
     L"此文件没有可用的格式化程序",
     L"此檔案沒有可用的格式器",
     L"このファイルに使用できるフォーマッタがありません"}, // NoFormatter
    {L"KanadeAI Chat",
     L"KanadeAI 聊天",
     L"KanadeAI 聊天",
     L"KanadeAI チャット"}, // CopilotChat
    {L"KanadeAI",
     L"KanadeAI",
     L"KanadeAI",
     L"KanadeAI"}, // Copilot
    {L"Ask KanadeAI...",
     L"询问 KanadeAI...",
     L"詢問 KanadeAI...",
     L"KanadeAI に質問..."}, // AskCopilot
    {L"New Chat",
     L"新建对话",
     L"新增聊天",
     L"新しいチャット"}, // NewChat
    {L"Send",
     L"发送",
     L"傳送",
     L"送信"}, // SendMessage
    {L"Current file",
     L"当前文件",
     L"目前檔案",
     L"現在のファイル"}, // ChatContext
    {L"Ask about the current file, or start a new chat.",
     L"询问当前文件，或开始新对话。",
     L"詢問目前檔案，或開始新的聊天。",
     L"現在のファイルについて質問するか、新しいチャットを開始します。"}, // ChatWelcome
    {L"Chat",
     L"聊天",
     L"聊天",
     L"チャット"}, // ChatTitle
    {L"Ask KanadeAI about your code.",
     L"向 KanadeAI 询问你的代码。",
     L"向 KanadeAI 詢問你的程式碼。",
     L"コードについて KanadeAI に質問します。"}, // ChatWelcomeTitle
    {L"Chat is powered by AI, so mistakes are possible. Review output carefully before use.",
     L"聊天由 AI 驱动，因此可能出现错误。使用前请仔细检查输出。",
     L"聊天由 AI 提供，因此可能發生錯誤。使用前請仔細檢查輸出。",
     L"チャットは AI によって提供されるため、誤りが含まれる可能性があります。使用する前に出力を慎重に確認してください。"}, // ChatDisclaimer
    {L"Working",
     L"正在工作",
     L"正在處理",
     L"処理中"}, // ChatWorking
    {L"Copy",
     L"复制",
     L"複製",
     L"コピー"}, // ChatCopy
    {L"Copied",
     L"已复制",
     L"已複製",
     L"コピーされました"}, // ChatCopied
    {L"Good response",
     L"回答有帮助",
     L"回答有幫助",
     L"良い回答"}, // ChatGoodResponse
    {L"Bad response",
     L"回答没帮助",
     L"回答沒幫助",
     L"良くない回答"}, // ChatBadResponse
    {L"Regenerate",
     L"重新生成",
     L"重新產生",
     L"再生成"}, // ChatRegenerate
    {L"Hide Chat",
     L"隐藏聊天",
     L"隱藏聊天",
     L"チャットを隠す"}, // ChatHide
    {L"Attach context",
     L"附加上下文",
     L"附加內容",
     L"コンテキストを添付"}, // ChatAttach
    {L"View Only",
     L"仅查看",
     L"僅檢視",
     L"表示のみ"}, // ChatModeAsk
    {L"Workspace Edit",
     L"工作区修改",
     L"工作區編輯",
     L"ワークスペースの編集"}, // ChatModeEdit
    {L"Full Access",
     L"完全权限",
     L"完整存取",
     L"フル アクセス"}, // ChatModeAgent
    {L"Accept",
     L"接受",
     L"接受",
     L"承諾"}, // ChatAccept
    {L"Discard",
     L"放弃",
     L"捨棄",
     L"破棄"}, // ChatDiscard
    {L"Stop",
     L"停止",
     L"停止",
     L"停止"}, // ChatStop
    {L"How do I iterate over a std::vector and print each value?",
     L"如何遍历 std::vector 并打印每个值？",
     L"如何逐一查看 std::vector 並列印每個值？",
     L"std::vector を反復処理して各値を出力するにはどうすればよいですか?"}, // ChatDemoQuestion
    {L"Use a range-based `for` loop:\n\n```cpp\n#include <iostream>\n#include <vector>\n\nint main() {\n    "
     L"std::vector<int> values{1, 2, 3};\n    for (int value : values) {\n        std::cout << value << "
     L"'\\n';\n    }\n}\n```\n\n**Note:** this prints one value per line.\n\n- `std::vector` owns its "
     L"elements.\n- Use `const auto&` when the elements are expensive to copy.",
     L"使用范围 `for` 循环：\n\n```cpp\n#include <iostream>\n#include <vector>\n\nint main() {\n    std::vector<int> "
     L"values{1, 2, 3};\n    for (int value : values) {\n        std::cout << value << '\\n';\n    }\n}\n```\n"
     L"\n**注意：** 每个值打印一行。\n\n- `std::vector` 拥有它的元素。\n- 元素复制代价较高时使用 `const auto&`。",
     L"使用範圍 `for` 迴圈：\n\n```cpp\n#include <iostream>\n#include <vector>\n\nint main() {\n    std::vector<int> "
     L"values{1, 2, 3};\n    for (int value : values) {\n        std::cout << value << '\\n';\n    }\n}\n```\n"
     L"\n**注意：** 每個值列印一行。\n\n- `std::vector` 擁有它的元素。\n- 元素複製成本較高時使用 `const auto&`。",
     L"範囲ベースの `for` ループを使用します:\n\n```cpp\n#include <iostream>\n#include <vector>\n\nint main() {\n    "
     L"std::vector<int> values{1, 2, 3};\n    for (int value : values) {\n        std::cout << value << "
     L"'\\n';\n    }\n}\n```\n\n**注意:** これは 1 行に 1 つの値を出力します。\n\n- `std::vector` はその要素を所有します。\n- "
     L"要素のコピーが高コストな場合は `const auto&` を使用します。"}, // ChatDemoAnswer
    {L"Change the workspace.",
     L"修改工作区。",
     L"變更工作區。",
     L"ワークスペースを変更します。"}, // ChatWelcomeEditTitle
    {L"KanadeAI can edit files and run commands here, but every change asks for your approval first.",
     L"在这个模式下，KanadeAI 可以修改文件、运行命令，但每一步都会先征得你的同意。",
     L"在這個模式下，KanadeAI 可以修改檔案、執行命令，但每一步都會先徵得你的同意。",
     L"このモードでは、KanadeAI がファイルの編集やコマンドの実行を行えますが、変更のたびに最初に承認を求めます。"}, // ChatWelcomeEditMessage
    {L"Full access.",
     L"完全权限。",
     L"完全權限。",
     L"完全アクセス。"}, // ChatWelcomeAgentTitle
    {L"KanadeAI edits files and runs commands without asking. Only use this when you trust the task "
     L"and the workspace is safe to change.",
     L"KanadeAI 会直接修改文件、运行命令，不再逐次询问。请只在信任任务、且工作区可以安全改动时使用。",
     L"KanadeAI 會直接修改檔案、執行命令，不再逐次詢問。請只在信任工作，且工作區可以安全變更時使用。",
     L"KanadeAI は確認なしでファイルを編集し、コマンドを実行します。タスクを信頼でき、ワークスペースを安全に変更できる場合にのみ使用してください。"}, // ChatWelcomeAgentMessage
    {L"No chat history yet",
     L"暂无聊天记录",
     L"尚無聊天記錄",
     L"チャット履歴はまだありません"}, // ChatNoHistory
    {L"Register File Associations...",
     L"注册文件关联...",
     L"註冊檔案關聯...",
     L"ファイルの関連付けを登録..."}, // RegisterAssociations
    {L"File associations registered.",
     L"文件关联已注册。",
     L"已註冊檔案關聯。",
     L"ファイルの関連付けを登録しました。"}, // AssociationsRegistered
    {L"Could not register file associations.",
     L"无法注册文件关联。",
     L"無法註冊檔案關聯。",
     L"ファイルの関連付けを登録できませんでした。"}, // AssociationsFailed
    {L"Text Editor",
     L"文本编辑器",
     L"文字編輯器",
     L"テキスト エディター"}, // TextEditor
    {L"Markdown Preview",
     L"Markdown 预览",
     L"Markdown 預覽",
     L"マークダウンのプレビュー"}, // MarkdownPreview
    {L"Markdown Editor",
     L"Markdown 编辑器",
     L"Markdown 編輯器",
     L"Markdown エディター"}, // MarkdownEditor
    {L"This command only applies to Markdown files.",
     L"此命令仅适用于 Markdown 文件。",
     L"此命令僅適用於 Markdown 檔案。",
     L"このコマンドは Markdown ファイルにのみ適用されます。"}, // NotMarkdown
    {L"Unsaved Changes",
     L"未保存的更改",
     L"未儲存的變更",
     L"保存されていない変更"}, // UnsavedChanges
    {L"Do you want to save the changes you made to \"%s\"?",
     L"是否保存对“%s”所做的更改？",
     L"是否要儲存對「%s」所做的變更？",
     L"「%s」に対する変更を保存しますか?"}, // SaveChangesMessage
    {L"Allow KanadeAI to make this edit?",
     L"允许 KanadeAI 进行此编辑吗？",
     L"允許 KanadeAI 進行此編輯嗎？",
     L"KanadeAI にこの編集を許可しますか?"}, // ChatPermissionEdit
    {L"Allow KanadeAI to write this file?",
     L"允许 KanadeAI 写入此文件吗？",
     L"允許 KanadeAI 寫入此檔案嗎？",
     L"KanadeAI にこのファイルへの書き込みを許可しますか?"}, // ChatPermissionWrite
    {L"Allow KanadeAI to run this command?",
     L"允许 KanadeAI 运行此命令吗？",
     L"允許 KanadeAI 執行此命令嗎？",
     L"KanadeAI にこのコマンドの実行を許可しますか?"}, // ChatPermissionCommand
    {L"KanadeAI has no API key. Set DEEPSEEK_API_KEY or add one to %APPDATA%\\NightCode\\ai.json.",
     L"KanadeAI 没有可用的 API 密钥。请设置 DEEPSEEK_API_KEY，或在 %APPDATA%\\NightCode\\ai.json 中填写。",
     L"KanadeAI 沒有可用的 API 金鑰。請設定 DEEPSEEK_API_KEY，或在 %APPDATA%\\NightCode\\ai.json 中填寫。",
     L"KanadeAI に API キーがありません。DEEPSEEK_API_KEY を設定するか、%APPDATA%\\NightCode\\ai.json に追加してください。"}, // ChatNoApiKey
    {L"Stopped",
     L"已停止",
     L"已停止",
     L"停止済み"}, // ChatStopped
    {L"Thinking",
     L"正在思考",
     L"思考中",
     L"考え中"}, // ChatThinking
    {L"KanadeAI could not complete the request.",
     L"KanadeAI 无法完成该请求。",
     L"KanadeAI 無法完成該要求。",
     L"KanadeAI は要求を完了できませんでした。"}, // ChatError
    {L"Manage Models...",
     L"管理模型...",
     L"管理模型...",
     L"モデルの管理..."}, // ManageModels
    {L"Hex Viewer",
     L"Hex 查看器",
     L"Hex 檢視器",
     L"Hex ビューアー"}, // HexViewer
    {L"Image Viewer",
     L"图片查看器",
     L"圖片檢視器",
     L"画像ビューアー"}, // ImageViewer
    {L"This command only applies to image files.",
     L"此命令仅适用于图片文件。",
     L"此命令僅適用於圖片檔案。",
     L"このコマンドはイメージ ファイルにのみ適用されます。"}, // NotImage
    {L"Go to Definition",
     L"转到定义",
     L"移至定義",
     L"定義へ移動"}, // GoToDefinition
    {L"Go to Declaration",
     L"转到声明",
     L"移至宣告",
     L"宣言へ移動"}, // GoToDeclaration
    {L"Go to Type Definition",
     L"转到类型定义",
     L"移至類型定義",
     L"型定義へ移動"}, // GoToTypeDefinition
    {L"Go to Implementations",
     L"转到实现",
     L"前往實作",
     L"実装へ移動"}, // GoToImplementation
    {L"Go to References",
     L"转到引用",
     L"前往參考",
     L"参照へ移動"}, // GoToReferences
    {L"Peek Definition",
     L"速览定义",
     L"瞄核定義",
     L"定義をここに表示"}, // PeekDefinition
    {L"Rename Symbol",
     L"重命名符号",
     L"重新命名符號",
     L"シンボルの名前変更"}, // RenameSymbol
    {L"Change All Occurrences",
     L"更改所有匹配项",
     L"變更所有發生次數",
     L"すべての出現箇所を変更"}, // ChangeAllOccurrences
    {L"Toggle Line Comment",
     L"切换行注释",
     L"切換行註解",
     L"行コメントの切り替え"}, // ToggleLineComment
    {L"Toggle Block Comment",
     L"切换块注释",
     L"切換區塊註解",
     L"ブロック コメントの切り替え"}, // ToggleBlockComment
    {L"Delete Line",
     L"删除行",
     L"刪除行",
     L"行の削除"}, // DeleteLine
    {L"Move Line Up",
     L"上移行",
     L"上移一行",
     L"行を上へ移動"}, // MoveLineUp
    {L"Move Line Down",
     L"下移行",
     L"下移一行",
     L"行を下へ移動"}, // MoveLineDown
    {L"Copy Line Up",
     L"向上复制行",
     L"將行向上複製",
     L"行を上へコピー"}, // CopyLineUp
    {L"Copy Line Down",
     L"向下复制行",
     L"將行向下複製",
     L"行を下へコピー"}, // CopyLineDown
    {L"Insert Line Below",
     L"在下方插入行",
     L"在下方插入行",
     L"行を下に挿入"}, // InsertLineBelow
    {L"Insert Line Above",
     L"在上方插入行",
     L"在上方插入行",
     L"行を上に挿入"}, // InsertLineAbove
    {L"Add Cursor Above",
     L"在上方添加光标",
     L"在上方加入游標",
     L"カーソルを上に挿入"}, // AddCursorAbove
    {L"Add Cursor Below",
     L"在下方添加光标",
     L"在下方加入游標",
     L"カーソルを下に挿入"}, // AddCursorBelow
    {L"Go to Bracket",
     L"转到括号",
     L"移至方括弧",
     L"ブラケットへ移動"}, // JumpToBracket
    {L"Indent Line",
     L"增加行缩进",
     L"縮排行",
     L"行のインデント"}, // IndentLines
    {L"Outdent Line",
     L"减少行缩进",
     L"凸排行",
     L"行のインデント解除"}, // OutdentLines
    {L"Trim Trailing Whitespace",
     L"删除行尾空格",
     L"修剪尾端空白",
     L"末尾の空白のトリミング"}, // TrimTrailingWhitespace
    {L"Transform to Uppercase",
     L"转换为大写",
     L"轉換到大寫",
     L"大文字に変換"}, // TransformToUppercase
    {L"Transform to Lowercase",
     L"转换为小写",
     L"轉換到小寫",
     L"小文字に変換"}, // TransformToLowercase
    {L"No symbol under the caret",
     L"光标处没有符号",
     L"游標處沒有符號",
     L"カーソル位置にシンボルがありません"}, // NoSymbolUnderCaret
    {L"No definition found",
     L"未找到定义",
     L"找不到任何定義",
     L"定義が見つかりません"}, // NoDefinitionFound
    {L"No implementation found",
     L"未找到实现",
     L"找不到任何實作",
     L"実装が見つかりません"}, // NoImplementationFound
    {L"No type definition found",
     L"未找到类型定义",
     L"找不到任何類型定義",
     L"型定義が見つかりません"}, // NoTypeDefinitionFound
    {L"No references found",
     L"未找到引用",
     L"未找到參考",
     L"参照が見つかりません"}, // NoReferencesFound
    {L"New name",
     L"新名称",
     L"新名稱",
     L"新しい名前"}, // RenamePrompt
    {L"Rename failed",
     L"重命名失败",
     L"重新命名失敗",
     L"名前の変更に失敗しました"}, // RenameFailed
    {L"Renamed %d occurrence(s)",
     L"已重命名 %d 处",
     L"已重新命名 %d 處",
     L"%d 個の出現箇所の名前を変更しました"}, // RenamedSymbol
    {L"Show Welcome Page",
     L"显示欢迎页",
     L"顯示歡迎頁面",
     L"ウェルカム ページを表示"}, // ShowWelcomePage
    {L"Close All Editors",
     L"关闭所有编辑器",
     L"關閉所有編輯器",
     L"すべてのエディターを閉じる"}, // ClosingEditorGroup
    {L"Reopen Closed Editor",
     L"重新打开已关闭的编辑器",
     L"重新開啟已關閉的編輯器",
     L"閉じたエディターを再度開く"}, // CloseAllEditors
    {L"This editor group has no open editors. Use File > New File to start, or open a folder.",
     L"此编辑器组没有打开的编辑器。使用“文件 > 新建文件”开始，或打开文件夹。",
     L"此編輯器群組沒有開啟的編輯器。使用「檔案 > 新增檔案」開始，或開啟資料夾。",
     L"このエディター グループには開いているエディターがありません。ファイル > 新規ファイル で開始するか、フォルダーを開いてください。"}, // ReopenClosedEditor
    {L"Command Palette...",
     L"命令面板...",
     L"命令選擇區...",
     L"コマンド パレット..."}, // CommandPalette
    {L"Source Control",
     L"源代码管理",
     L"原始檔控制",
     L"ソース管理"}, // SourceControl
    {L"No git repository in this folder",
     L"此文件夹不是 Git 仓库",
     L"此資料夾不是 Git 存放庫",
     L"このフォルダーには Git リポジトリがありません"}, // NoRepository
    {L"Commit Graph",
     L"提交图形",
     L"提交圖形",
     L"コミット グラフ"}, // CommitGraph
    {L"Graph",
     L"图形",
     L"圖形",
     L"グラフ"}, // Graph
    {L"Source Control Graph",
     L"源代码管理图形",
     L"原始檔控制圖表",
     L"ソース管理グラフ"}, // SourceControlGraph
    {L"Changes",
     L"更改",
     L"變更",
     L"変更点"}, // Changes
    {L"No changes",
     L"没有更改",
     L"沒有變更",
     L"変更なし"}, // NoChanges
    {L"Git is not available",
     L"Git 不可用",
     L"Git 無法使用",
     L"Git を利用できません"}, // GitNotAvailable
    {L"Reopen with Encoding",
     L"通过编码重新打开",
     L"以編碼重新開啟",
     L"エンコード付きで再度開く"}, // ReopenWithEncoding
    {L"Save with Encoding",
     L"通过编码保存",
     L"以編碼儲存",
     L"エンコード付きで保存"}, // SaveWithEncoding
    {L"Change File Encoding",
     L"更改文件编码",
     L"變更檔案的編碼",
     L"ファイルのエンコードの変更"}, // ChangeFileEncoding
    {L"End of Line Sequence",
     L"行尾序列",
     L"行尾順序",
     L"行末のシーケンス"}, // EndOfLineSequence
    {L"The file has unsaved changes. Reopening it will discard them. Continue?",
     L"文件有未保存的更改。重新打开将丢弃这些更改。是否继续？",
     L"檔案有未儲存的變更。重新開啟將捨棄這些變更。是否繼續？",
     L"ファイルに保存されていない変更があります。再度開くと失われます。続行しますか?"}, // DiscardAndReopen
    {L"Save the file before changing its encoding",
     L"请先保存文件再更改编码",
     L"請先儲存檔案再變更編碼",
     L"エンコードを変更する前にファイルを保存してください"}, // SaveFileFirst
    {L"Could not save the file with this encoding",
     L"无法使用此编码保存文件",
     L"無法使用此編碼儲存檔案",
     L"このエンコードでファイルを保存できませんでした"}, // EncodingSaveFailed
    {L"Go to File...",
     L"转到文件...",
     L"移至檔案...",
     L"ファイルに移動..."}, // GoToFile
    {L"Search files by name",
     L"按文件名搜索文件",
     L"依名稱搜尋檔案",
     L"名前でファイルを検索してください"}, // QuickOpenPlaceholder
    {L"Go to Symbol...",
     L"转到符号...",
     L"移至符號...",
     L"シンボルに移動..."}, // GoToSymbol
    {L"No symbols found",
     L"未找到符号",
     L"找不到符號",
     L"シンボルが見つかりません"}, // NoSymbolsFound
    {L"Loading symbols...",
     L"正在加载符号...",
     L"正在載入符號...",
     L"シンボルを読み込んでいます..."}, // LoadingSymbols
    {L"Save All",
     L"全部保存",
     L"全部儲存",
     L"すべて保存"}, // SaveAll
    {L"Revert File",
     L"还原文件",
     L"還原檔案",
     L"ファイルを元に戻す"}, // RevertFile
    {L"Split Terminal",
     L"拆分终端",
     L"分割終端機",
     L"ターミナルの分割"}, // SplitTerminal
    {L"%s (Default)",
     L"%s（默认）",
     L"%s (預設)",
     L"%s (既定)"}, // DefaultProfileName
    {L"Command Prompt",
     L"命令提示符",
     L"命令提示字元",
     L"コマンド プロンプト"}, // ProfileCommandPrompt
    {L"Windows PowerShell",
     L"Windows PowerShell",
     L"Windows PowerShell",
     L"Windows PowerShell"}, // ProfileWindowsPowerShell
    {L"PowerShell 7",
     L"PowerShell 7",
     L"PowerShell 7",
     L"PowerShell 7"}, // ProfilePowerShell7
    {L"Git Bash",
     L"Git Bash",
     L"Git Bash",
     L"Git Bash"}, // ProfileGitBash
    {L"Select Action",
     L"选择操作",
     L"選取動作",
     L"アクションの選択"}, // SelectAction
    {L"change view",
     L"更改视图",
     L"變更檢視",
     L"ビューの変更"}, // ChangeView
    {L"convert file",
     L"转换文件",
     L"轉換檔案",
     L"ファイルの変換"}, // ConvertFile
    {L"Indent Using Spaces",
     L"使用空格缩进",
     L"使用空格鍵進行縮排",
     L"スペースによるインデント"}, // IndentUsingSpaces
    {L"Indent Using Tabs",
     L"使用制表符缩进",
     L"使用 Tab 進行縮排",
     L"タブによるインデント"}, // IndentUsingTabs
    {L"Change Tab Display Size",
     L"更改制表符显示大小",
     L"變更定位點顯示大小",
     L"タブの表示サイズの変更"}, // ChangeTabDisplaySize
    {L"Detect Indentation from Content",
     L"从内容检测缩进",
     L"偵測內容中的縮排",
     L"内容からインデントを検出"}, // DetectIndentationFromContent
    {L"Convert Indentation to Spaces",
     L"将缩进转换为空格",
     L"將縮排轉換成空格",
     L"インデントをスペースに変換"}, // ConvertIndentationToSpaces
    {L"Convert Indentation to Tabs",
     L"将缩进转换为制表符",
     L"將縮排轉換成定位點",
     L"インデントをタブに変換"}, // ConvertIndentationToTabs
    {L"Preferences: Open Settings (JSON)",
     L"首选项：打开设置(JSON)",
     L"喜好設定：開啟設定 (JSON)",
     L"基本設定: 設定 (JSON) を開く"}, // OpenSettingsJson
    {L"Settings saved",
     L"设置已保存",
     L"設定已儲存",
     L"設定を保存しました"}, // SettingsSaved
    {L"The file has changed on disk.",
     L"文件已在磁盘上更改。",
     L"檔案已在磁碟上變更。",
     L"ファイルがディスク上で変更されました。"}, // FileChangedOnDisk
    {L"Reload from Disk",
     L"从磁盘重新加载",
     L"從磁碟重新載入",
     L"ディスクから再読み込み"}, // ReloadFromDisk
    {L"Keep Changes",
     L"保留更改",
     L"保留變更",
     L"変更を保持"}, // KeepChanges
    {L"Overwrite", L"覆盖", L"覆寫", L"上書き"},
    {L"Unable to reload settings. The previous settings are still active.", L"无法重新加载设置，已保留原设置。",
     L"無法重新載入設定，已保留原設定。", L"設定を再読み込みできません。以前の設定を引き続き使用します。"},
    {L"Fold",
     L"折叠",
     L"摺疊",
     L"折りたたみ"}, // Fold
    {L"Unfold",
     L"展开",
     L"展開",
     L"展開"}, // Unfold
    {L"Toggle Fold",
     L"切换折叠",
     L"切換摺疊",
     L"折りたたみの切り替え"}, // ToggleFold
    {L"Fold All",
     L"全部折叠",
     L"全部摺疊",
     L"すべて折りたたみ"}, // FoldAll
    {L"Unfold All",
     L"全部展开",
     L"全部展開",
     L"すべて展開"}, // UnfoldAll
    {L"Close",
     L"关闭",
     L"關閉",
     L"閉じる"}, // Close
    {L"Close Others",
     L"关闭其他",
     L"關閉其他",
     L"その他を閉じる"}, // CloseOthers
    {L"Close to the Right",
     L"关闭右侧",
     L"向右關閉",
     L"右側を閉じる"}, // CloseToTheRight
    {L"Pin",
     L"固定",
     L"釘選",
     L"ピン留め"}, // PinTab
    {L"Unpin",
     L"取消固定",
     L"取消釘選",
     L"ピン留めを外す"}, // UnpinTab
    {L"Copy Path",
     L"复制路径",
     L"複製路徑",
     L"パスのコピー"}, // CopyPath
    {L"Copy Relative Path",
     L"复制相对路径",
     L"複製相對路徑",
     L"相対パスをコピー"}, // CopyRelativePath
    {L"Reveal in Explorer",
     L"在资源管理器中显示",
     L"在檔案總管中顯示",
     L"エクスプローラーで表示"}, // RevealInExplorer
    {L"Color Theme",
     L"颜色主题",
     L"色彩佈景主題",
     L"配色テーマ"}, // ColorTheme
    {L"Select Color Theme",
     L"选择颜色主题",
     L"選取色彩佈景主題",
     L"配色テーマの選択"}, // SelectColorTheme
    {L"Preserve Case",
     L"保留大小写",
     L"保留大小寫",
     L"保持する"}, // PreserveCase
    {L"Find in Selection",
     L"在选定内容中查找",
     L"在選取範圍中尋找",
     L"選択範囲を検索"}, // FindInSelection
    {L"Previous Match",
     L"上一个匹配项",
     L"上一個相符項目",
     L"前の一致項目"}, // PreviousMatch
    {L"Next Match",
     L"下一个匹配项",
     L"下一個相符項目",
     L"次の一致項目"}, // NextMatch
    {L"Quick Fix...",
     L"快速修复...",
     L"快速修復...",
     L"クイック フィックス..."}, // QuickFix
    {L"Code Actions",
     L"代码操作",
     L"程式碼動作",
     L"コード アクション"}, // CodeActions
    {L"No code actions available",
     L"没有可用的代码操作",
     L"沒有可用的程式碼操作",
     L"利用可能なコード アクションはありません"}, // NoCodeActions
    {L"Staged Changes",
     L"暂存的更改",
     L"暫存的變更",
     L"ステージされた変更"}, // StagedChanges
    {L"Commit",
     L"提交",
     L"認可",
     L"コミット"}, // Commit
    {L"Message ({0})",
     L"消息（{0}）",
     L"訊息 ({0})",
     L"メッセージ ({0})"}, // CommitMessage
    {L"Message ({0} to commit on \"{1}\")",
     L"消息({0} 在“{1}”提交)",
     L"訊息({0} 在「{1}」提交)",
     L"メッセージ ({0} で \"{1}\" にコミット)"}, // CommitMessageOnBranch
    {L"Stage All Changes",
     L"暂存所有更改",
     L"暫存所有變更",
     L"すべての変更をステージ"}, // StageAll
    {L"Unstage All Changes",
     L"取消暂存所有更改",
     L"取消暫存所有變更",
     L"すべての変更のステージを解除"}, // UnstageAll
    {L"Stage Changes",
     L"暂存更改",
     L"暫存變更",
     L"変更をステージ"}, // Stage
    {L"Unstage Changes",
     L"取消暂存更改",
     L"取消暫存變更",
     L"変更のステージを解除"}, // Unstage
    {L"Discard Changes",
     L"放弃更改",
     L"捨棄變更",
     L"変更を破棄する"}, // DiscardChanges
    {L"Discard the changes to %s?",
     L"要放弃 %s 的更改吗？",
     L"要捨棄 %s 的變更嗎?",
     L"%s への変更を破棄しますか?"}, // ConfirmDiscard
    {L"Push",
     L"推送",
     L"推送",
     L"プッシュ"}, // Push
    {L"Pull",
     L"拉取",
     L"提取",
     L"プル"}, // Pull
    {L"Branches",
     L"分支",
     L"分支",
     L"ブランチ"}, // Branches
    {L"Select Branch",
     L"选择分支",
     L"選擇分支",
     L"ブランチを選択"}, // SelectBranch
    {L"Nothing to commit",
     L"没有可提交的更改",
     L"沒有可提交的變更",
     L"コミットするものはありません"}, // NothingToCommit
    {L"Commit failed",
     L"提交失败",
     L"提交失敗",
     L"コミットに失敗しました"}, // CommitFailed
    {L"Changes discarded",
     L"已放弃更改",
     L"已捨棄變更",
     L"変更を破棄しました"}, // Discarded
    {L"Staged",
     L"已暂存",
     L"已暫存",
     L"ステージ済み"}, // Staged
    {L"Unstaged",
     L"未暂存",
     L"未暫存",
     L"ステージされていません"}, // Unstaged
    {L"Working Tree",
     L"工作区",
     L"工作樹",
     L"作業ツリー"}, // WorkingTree
    {L"Index",
     L"暂存区",
     L"索引",
     L"インデックス"}, // Index
    {L"Open Changes",
     L"打开更改",
     L"開啟變更",
     L"変更点を開く"}, // OpenChanges
    {L"Committed",
     L"已提交",
     L"已提交",
     L"コミットしました"}, // Committed
    {L"Refresh Source Control",
     L"刷新源代码管理",
     L"重新整理原始碼管理",
     L"ソース管理を更新"}, // RefreshSourceControl
    {L"Don't Save",
     L"不保存",
     L"不儲存",
     L"保存しない"}, // DontSave
    {L"Cancel",
     L"取消",
     L"取消",
     L"キャンセル"}, // Cancel
    {L"OK",
     L"确定",
     L"確定",
     L"OK"}, // Ok
    {L"Your changes will be lost if you don't save them.",
     L"如果不保存，你的更改将丢失。",
     L"若未儲存，變更將會遺失。",
     L"保存していない場合、変更は失われます。"}, // ChangesLostDetail
    {L"Search",
     L"搜索",
     L"搜尋",
     L"検索"}, // SearchViewTitle
    {L"Search",
     L"搜索",
     L"搜尋",
     L"検索"}, // SearchQueryPlaceholder
    {L"Replace",
     L"替换",
     L"取代",
     L"置換"}, // ReplaceInputPlaceholder
    {L"files to include",
     L"要包含的文件",
     L"要包含的檔案",
     L"含めるファイル"}, // FilesToIncludeTitle
    {L"files to exclude",
     L"要排除的文件",
     L"要排除的檔案",
     L"除外するファイル"}, // FilesToExcludeTitle
    {L"e.g. *.ts, src/**/include",
     L"例如 *.ts, src/**/include",
     L"例如 *.ts、src/**/include",
     L"例: *.ts, src/**/include"}, // FilesToIncludeHint
    {L"e.g. *.ts, src/**/exclude",
     L"例如 *.ts, src/**/exclude",
     L"例如 *.ts、src/**/exclude",
     L"例: *.ts, src/**/exclude"}, // FilesToExcludeHint
    {L"Use Exclude Settings and Ignore Files",
     L"使用“排除设置”和“忽略文件”",
     L"使用排除設定與忽略檔案",
     L"除外設定を使用してファイルを無視"}, // UseExcludeSettings
    {L"Open in editor",
     L"在编辑器中打开",
     L"在編輯器中開啟",
     L"エディターで開く"}, // OpenInEditor
    {L"No results found.",
     L"未找到结果。",
     L"找不到結果。",
     L"結果が見つかりません。"}, // NoResultsFound
    {L"Match Case",
     L"区分大小写",
     L"大小寫須相符",
     L"大文字と小文字を区別する"}, // MatchCase
    {L"Match Whole Word",
     L"匹配整个单词",
     L"全字拼寫須相符",
     L"単語単位で検索する"}, // MatchWholeWord
    {L"Use Regular Expression",
     L"使用正则表达式",
     L"使用規則運算式",
     L"正規表現を使用する"}, // UseRegularExpression
    {L"Toggle Replace",
     L"切换替换",
     L"切換取代",
     L"置換の切り替え"}, // ToggleReplace
    {L"Toggle Search Details",
     L"切换搜索详细信息",
     L"切換搜尋詳細資料",
     L"詳細検索の切り替え"}, // ToggleSearchDetails
    {L"Clear Search Results",
     L"清除搜索结果",
     L"清除搜尋結果",
     L"検索結果のクリア"}, // ClearSearchResults
    {L"Collapse All",
     L"全部折叠",
     L"全部摺疊",
     L"すべて折りたたんで表示します。"}, // CollapseAll
    {L"Expand All",
     L"全部展开",
     L"全部展開",
     L"すべて展開"}, // ExpandAll
    {L"View as Tree",
     L"以树状视图查看",
     L"以樹狀方式檢視",
     L"ツリーとして表示"}, // ViewAsTree
    {L"View as List",
     L"以列表视图查看",
     L"清單檢視",
     L"一覧として表示"}, // ViewAsList
    {L"Refresh",
     L"刷新",
     L"重新整理",
     L"最新の情報に更新"}, // Refresh
    {L"Dismiss",
     L"关闭",
     L"關閉",
     L"閉じる"}, // Dismiss
    {L"%d result in %d file",
     L"%d 个结果，共 %d 个文件",
     L"%d 個結果，共 %d 個檔案",
     L"%d 件の結果、%d ファイル"}, // SearchResultsOneOne
    {L"%d result in %d files",
     L"%d 个结果，共 %d 个文件",
     L"%d 個結果，共 %d 個檔案",
     L"%d 件の結果、%d ファイル"}, // SearchResultsOneMany
    {L"%d results in %d file",
     L"%d 个结果，共 %d 个文件",
     L"%d 個結果，共 %d 個檔案",
     L"%d 件の結果、%d ファイル"}, // SearchResultsManyOne
    {L"%d results in %d files",
     L"%d 个结果，共 %d 个文件",
     L"%d 個結果，共 %d 個檔案",
     L"%d 件の結果、%d ファイル"}, // SearchResultsManyMany
    {L"Could not write the file",
     L"无法写入文件",
     L"無法寫入檔案",
     L"ファイルを書き込めませんでした"}, // ReplaceFailed
    {L"Ctrl+Enter to commit",
     L"Ctrl+Enter 提交",
     L"按 Ctrl+Enter 提交",
     L"Ctrl+Enter でコミット"}, // CommitHint
    {L"Toggle Primary Side Bar Visibility",
     L"切换主侧栏可见性",
     L"切換主要提要欄位可見度",
     L"プライマリ サイド バーの表示/非表示を切り替える"}, // TogglePrimarySideBar
    {L"Toggle Panel Visibility",
     L"切换面板可见性",
     L"切換面板可見度",
     L"パネルの表示/非表示の切り替え"}, // TogglePanel
    {L"Toggle Secondary Side Bar Visibility",
     L"切换辅助侧栏可见性",
     L"切換次要提要欄位可見度",
     L"セカンダリ サイド バーの表示/非表示を切り替える"}, // ToggleSecondarySideBar
    {L"Customize Layout...",
     L"自定义布局...",
     L"自訂版面配置...",
     L"レイアウトのカスタマイズ..."}, // CustomizeLayout
    {L"Hide Primary Side Bar",
     L"隐藏主侧栏",
     L"隱藏主要提要欄位",
     L"プライマリ サイド バーを非表示にする"}, // HidePrimarySideBar
    {L"Hide Panel",
     L"隐藏面板",
     L"隱藏面板",
     L"パネルを非表示にする"}, // HidePanel
    {L"Hide Secondary Side Bar",
     L"隐藏辅助侧栏",
     L"隱藏次要提要欄位",
     L"セカンダリ サイド バーを非表示にする"}, // HideSecondarySideBar
    {L"Visibility",
     L"可见性",
     L"可見度",
     L"表示範囲"}, // LayoutVisibility
    {L"Primary Side Bar Position",
     L"主侧栏位置",
     L"主要提要欄位位置",
     L"プライマリ サイド バーの位置"}, // LayoutPrimarySideBarPosition
    {L"Panel Alignment",
     L"面板对齐",
     L"面板對齊方式",
     L"パネルの配置"}, // LayoutPanelAlignment
    {L"Quick Input Position",
     L"快速输入位置",
     L"快速輸入位置",
     L"クイック入力位置"}, // LayoutQuickInputPosition
    {L"Modes",
     L"模式",
     L"模式",
     L"モード"}, // LayoutModes
    {L"Left",
     L"左",
     L"左",
     L"左"}, // LayoutLeft
    {L"Right",
     L"右",
     L"右",
     L"右"}, // LayoutRight
    {L"Center",
     L"居中",
     L"置中",
     L"中央揃え"}, // LayoutCenter
    {L"Justify",
     L"两端对齐",
     L"左右對齊",
     L"両端揃え"}, // LayoutJustify
    {L"Top",
     L"顶部",
     L"頂部",
     L"上部"}, // LayoutTop
    {L"Full Screen",
     L"全屏",
     L"全螢幕",
     L"全画面表示"}, // LayoutFullScreen
    {L"Zen Mode",
     L"禅模式",
     L"Zen Mode",
     L"禅モード"}, // LayoutZenMode
    {L"Centered Layout",
     L"居中布局",
     L"置中配置",
     L"中央揃えのレイアウト"}, // LayoutCenteredLayout
    {L"Restore Defaults",
     L"恢复默认值",
     L"還原預設值",
     L"既定値に戻す"}, // LayoutRestoreDefaults
    {L"Menu Bar",
     L"菜单栏",
     L"功能表列",
     L"メニュー バー"}, // LayoutMenuBar
    {L"Activity Bar",
     L"活动栏",
     L"活動列",
     L"アクティビティ バー"}, // LayoutActivityBar
    {L"Status Bar",
     L"状态栏",
     L"狀態列",
     L"ステータス バー"}, // LayoutStatusBar
    {L"Back",
     L"后退",
     L"上一步",
     L"戻る"}, // Back
    {L"Forward",
     L"前进",
     L"前進",
     L"進む"}, // Forward
    {L"Go to Line/Column",
     L"转到行/列",
     L"前往行/欄",
     L"行/列に移動"}, // GoToLineColumn
    {L"Change File Encoding",
     L"更改文件编码",
     L"變更檔案的編碼",
     L"ファイルのエンコードの変更"}, // ChangeEncoding
    {L"Select File Encoding to Reopen File",
     L"选择重新打开文件时使用的编码",
     L"選取檔案的編碼以重新開啟檔案",
     L"ファイルを再度開くときのファイルのエンコードの選択"}, // SelectFileEncodingToReopen
    {L"Select File Encoding to Save with",
     L"选择保存文件时使用的编码",
     L"選取用來儲存的檔案編碼",
     L"保存時のファイルのエンコードの選択"}, // SelectFileEncodingToSave
    {L"Select End of Line Sequence",
     L"选择行尾序列",
     L"選取行尾順序",
     L"改行コードの選択"}, // SelectEndOfLineSequence
    {L"Select Indentation",
     L"选择缩进",
     L"選擇縮排",
     L"インデントを選択"}, // SelectIndentation
    {L"Change Indentation Size",
     L"更改缩进大小",
     L"變更縮排大小",
     L"インデント サイズの変更"}, // ChangeIndentationSize
    {L"Breadcrumbs",
     L"面包屑导航",
     L"階層連結",
     L"階層リンク"}, // Breadcrumbs
    {L"Toggle Breadcrumbs",
     L"切换面包屑导航",
     L"切換軌跡",
     L"階層リンクの切り替え"}, // ToggleBreadcrumbs
    {L"Toggle Tab Moves Focus",
     L"切换 Tab 键移动焦点",
     L"切換 Tab 鍵移動焦點",
     L"Tab キーでフォーカスを移動するモードの切り替え"}, // ToggleTabFocusMode
    {L"Publish Branch",
     L"发布分支",
     L"發佈分支",
     L"ブランチを発行"}, // PublishBranch
    {L"Sync Changes",
     L"同步更改",
     L"同步變更",
     L"変更の同期"}, // SyncChanges
    {L"Synchronize Changes",
     L"同步更改",
     L"同步處理變更",
     L"変更の同期"}, // SyncChangesTooltip
    {L"Commit (Amend)",
     L"提交（修订）",
     L"提交 (修訂)",
     L"コミット (修正)"}, // CommitAmend
    {L"Commit & Push",
     L"提交并推送",
     L"提交並推送",
     L"コミットしてプッシュ"}, // CommitAndPush
    {L"Commit & Sync",
     L"提交并同步",
     L"提交並同步",
     L"コミットして同期"}, // CommitAndSync
    {L"Commit All Changes",
     L"提交所有更改",
     L"提交所有變更",
     L"すべての変更をコミット"}, // CommitAllChanges
    {L"Commit Staged Changes",
     L"提交已暂存的更改",
     L"提交暫存的變更",
     L"ステージされた変更をコミット"}, // CommitStagedChanges
    {L"Markdown Preview",
     L"Markdown 预览",
     L"Markdown 預覽",
     L"マークダウンのプレビュー"}, // MarkdownPreviewMode
    {L"Markdown Editor",
     L"Markdown 编辑器",
     L"Markdown 編輯器",
     L"Markdown エディター"}, // MarkdownEditorMode
    {L"Text Editor",
     L"文本编辑器",
     L"文字編輯器",
     L"テキスト エディター"}, // TextEditorMode
    {L"Editor Mode",
     L"编辑器模式",
     L"編輯器模式",
     L"エディター モード"}, // EditorMode
    {L"Switch Editor",
     L"切换编辑器",
     L"切換編輯器",
     L"エディターの切り替え"}, // SwitchEditor
    {L"Image",
     L"图片",
     L"圖片",
     L"画像"}, // ImageMode
    {L"Open Chat",
     L"打开聊天",
     L"開啟聊天",
     L"チャットを開く"}, // ChatSessionOpen
    {L"Delete Chat",
     L"删除聊天",
     L"刪除聊天",
     L"チャットを削除する"}, // ChatSessionDelete
    {L"just now",
     L"刚刚",
     L"剛剛",
     L"たった今"}, // ChatAgeJustNow
    {L"Cannot open link: %s",
     L"无法打开链接：%s",
     L"無法開啟連結：%s",
     L"リンクを開けません: %s"}, // LinkOpenFailed
    {L"Preferences: Open Settings",
     L"首选项：打开设置",
     L"喜好設定：開啟設定",
     L"基本設定: 設定を開く"}, // OpenSettings
    {L"Search settings",
     L"搜索设置",
     L"搜尋設定",
     L"設定の検索"}, // SettingsSearchPlaceholder
    {L"No Settings Found",
     L"未找到设置",
     L"找不到任何設定",
     L"設定が見つかりません"}, // SettingsNoResults
    {L"%d%% of context used",
     L"上下文已用 %d%%",
     L"已使用 %d%% 的內容",
     L"コンテキストの %d%% を使用"}, // ChatContextUsage
    {L"Compact Conversation",
     L"压缩对话",
     L"精簡交談",
     L"会話の圧縮"}, // ChatCompactAction
    {L"Context compacted",
     L"上下文已压缩",
     L"內容已壓縮",
     L"コンテキストを圧縮しました"}, // ChatCompactDone
    {L"Thinking...",
     L"思考中...",
     L"正在思考...",
     L"考え中..."}, // ChatReasoningTitle
    {L"Thought for a few seconds...",
     L"思考了几秒...",
     L"思考了幾秒...",
     L"数秒間思考しました..."}, // ChatReasoningDone
    {L"System prompt",
     L"系统提示词",
     L"系統提示",
     L"システム プロンプト"}, // ChatContextSystemPrompt
    {L"Tool definitions",
     L"工具定义",
     L"工具定義",
     L"ツールの定義"}, // ChatContextTools
    {L"Messages",
     L"对话消息",
     L"訊息",
     L"メッセージ"}, // ChatContextMessages
    {L"Recent",
     L"最近",
     L"最近",
     L"最近"}, // WelcomeRecent
    {L"Extensions",
     L"扩展",
     L"延伸模組",
     L"拡張機能"}, // ExtensionsViewTitle
    {L"Search Extensions in Marketplace",
     L"在市场中搜索扩展",
     L"在擴充功能市場中搜尋擴充功能",
     L"マーケットプレイスで拡張機能を検索"}, // ExtensionsSearchPlaceholder
    {L"Installed",
     L"已安装",
     L"已安裝",
     L"インストール済み"}, // ExtensionsInstalledSection
    {L"Available",
     L"可安装",
     L"可安裝",
     L"利用可能"}, // ExtensionsAvailableSection
    {L"No extensions installed",
     L"尚未安装任何扩展",
     L"尚未安裝任何擴充功能",
     L"インストールされている拡張機能はありません"}, // ExtensionsNoInstalled
    {L"No extensions in the marketplace",
     L"插件源里还没有扩展",
     L"市集中沒有擴充功能",
     L"マーケットプレイスに拡張機能はありません"}, // ExtensionsNoAvailable
    {L"No matching extensions",
     L"没有匹配的扩展",
     L"沒有符合的擴充功能",
     L"一致する拡張機能がありません"}, // ExtensionsNoMatch
    {L"Install",
     L"安装",
     L"安裝",
     L"インストール"}, // ExtensionsInstall
    {L"Uninstall",
     L"卸载",
     L"解除安裝",
     L"アンインストール"}, // ExtensionsUninstall
    {L"Enable",
     L"启用",
     L"啟用",
     L"有効にする"}, // ExtensionsEnable
    {L"Disable",
     L"禁用",
     L"停用",
     L"無効にする"}, // ExtensionsDisable
    {L"Disabled",
     L"已禁用",
     L"已停用",
     L"無効"}, // ExtensionsDisabled
    {L"Reload NightCode to apply",
     L"需要重启 NightCode 才能生效",
     L"需要重新載入 NightCode 才能套用",
     L"適用するには NightCode を再読み込みしてください"}, // ExtensionsReloadRequired
    {L"Cannot load the extension index: %s",
     L"无法加载扩展源：%s",
     L"無法載入擴充功能索引：%s",
     L"拡張機能インデックスを読み込めません: %s"}, // ExtensionsIndexFailed
    {L"Refreshing the extension index...",
     L"正在刷新扩展源...",
     L"正在重新整理擴充功能索引...",
     L"拡張機能インデックスを更新しています..."}, // ExtensionsRefreshing
    {L"Marketplace",
     L"市场",
     L"市集",
     L"マーケットプレイス"}, // ExtensionsMarketplaceSection
    {L"Enabled",
     L"已启用",
     L"已啟用",
     L"有効"}, // ExtensionsEnabledSection
    {L"Filter Extensions...",
     L"筛选扩展...",
     L"篩選擴充功能...",
     L"拡張機能をフィルター..."}, // ExtensionsFilter
    {L"Clear Extensions Search Results",
     L"清除扩展搜索结果",
     L"清除擴充功能搜尋結果",
     L"拡張機能の検索結果をクリア"}, // ExtensionsClearSearch
    {L"No enabled extensions",
     L"没有已启用的扩展",
     L"沒有已啟用的擴充功能",
     L"有効な拡張機能はありません"}, // ExtensionsNoEnabled
    {L"No disabled extensions",
     L"没有已禁用的扩展",
     L"沒有已停用的擴充功能",
     L"無効な拡張機能はありません"}, // ExtensionsNoDisabled
    {L"No extensions found.",
     L"未找到扩展。",
     L"找不到擴充功能。",
     L"拡張機能が見つかりません。"}, // ExtensionsNotFound
    {L"Loading extensions...",
     L"正在加载扩展...",
     L"正在載入擴充功能...",
     L"拡張機能を読み込んでいます..."}, // ExtensionsLoading
    {L"Installing...",
     L"正在安装...",
     L"正在安裝...",
     L"インストールしています..."}, // ExtensionsInstalling
    {L"Themes",
     L"主题",
     L"佈景主題",
     L"テーマ"}, // ExtensionsCategoryThemes
    {L"Programming Languages",
     L"编程语言",
     L"程式語言",
     L"プログラミング言語"}, // ExtensionsCategoryLanguages
    {L"Skills",
     L"技能",
     L"技能",
     L"スキル"}, // ExtensionsCategorySkills
    {L"1 Setting Found",
     L"找到 1 个设置",
     L"找到 1 項設定",
     L"1 個の設定が見つかりました"}, // SettingsFoundOne
    {L"%d Settings Found",
     L"找到 %d 个设置",
     L"找到 %d 項設置",
     L"%d 個の設定が見つかりました"}, // SettingsFoundMany
    {L"Modified",
     L"已更改",
     L"已修改",
     L"変更済み"}, // SettingsFilterModified
    {L"Setting ID...",
     L"设置 ID...",
     L"設定識別碼...",
     L"設定 ID..."}, // SettingsFilterSettingId
    {L"User",
     L"用户",
     L"使用者",
     L"ユーザー"}, // SettingsScopeUser
    {L"Commonly Used",
     L"常用设置",
     L"經常使用的",
     L"よく使用するもの"}, // TocCommonlyUsed
    {L"Text Editor",
     L"文本编辑器",
     L"文字編輯器",
     L"テキスト エディター"}, // TocTextEditor
    {L"Font",
     L"字体",
     L"字型",
     L"フォント"}, // TocFont
    {L"Formatting",
     L"格式化",
     L"格式化",
     L"書式設定"}, // TocFormatting
    {L"Suggestions",
     L"建议",
     L"建議",
     L"候補"}, // TocSuggestions
    {L"Files",
     L"文件",
     L"檔案",
     L"ファイル"}, // TocFiles
    {L"Workbench",
     L"工作台",
     L"工作台",
     L"ワークベンチ"}, // TocWorkbench
    {L"Appearance",
     L"外观",
     L"外觀",
     L"外観"}, // TocAppearance
    {L"Features",
     L"功能",
     L"功能",
     L"機能"}, // TocFeatures
    {L"Chat",
     L"聊天",
     L"聊天",
     L"チャット"}, // TocChat
    {L"Font Size",
     L"字体大小",
     L"字型大小",
     L"フォント サイズ"}, // SettingFontSizeLabel
    {L"Controls the font size in pixels.",
     L"控制字体大小(像素)。",
     L"控制字型大小 (像素)。",
     L"フォント サイズ (ピクセル単位) を制御します。"}, // SettingFontSizeDescription
    {L"Tab Size",
     L"制表符大小",
     L"Tab 大小",
     L"タブ サイズ"}, // SettingTabSizeLabel
    {L"The number of spaces a tab is equal to. This setting is overridden based on the file contents "
     L"when editor.detectIndentation is on.",
     L"一个制表符等于的空格数。当 editor.detectIndentation 打开时，将根据文件内容替代此设置。",
     L"與 Tab 相等的空格數量。當 editor.detectIndentation 開啟時，會根據檔案內容覆寫此設定。",
     L"1 つのタブに相当するスペースの数。editor.detectIndentation がオンの場合、この設定はファイル コンテンツに基づいて上書きされます。"}, // SettingTabSizeDescription
    {L"Insert Spaces",
     L"插入空格",
     L"插入空格",
     L"スペースを挿入"}, // SettingInsertSpacesLabel
    {L"Insert spaces when pressing Tab. This setting is overridden based on the file contents when "
     L"editor.detectIndentation is on.",
     L"按 Tab 时插入空格。当 editor.detectIndentation 打开时，将根据文件内容替代此设置。",
     L"在按 Tab 時插入空格。當 editor.detectIndentation 開啟時，會根據檔案內容覆寫此設定。",
     L"Tab キーを押すとスペースが挿入されます。editor.detectIndentation がオンの場合、この設定はファイル コンテンツに基づいて上書きされます。"}, // SettingInsertSpacesDescription
    {L"Detect Indentation",
     L"检测缩进",
     L"偵測縮排",
     L"インデントの検出"}, // SettingDetectIndentationLabel
    {L"Controls whether Tab Size and Insert Spaces will be automatically detected when a file is "
     L"opened based on the file contents.",
     L"控制在基于文件内容打开文件时是否自动检测制表符大小和插入空格。",
     L"根據檔案內容，控制當檔案開啟時，是否自動偵測 Tab 大小和插入空格。",
     L"ファイルの内容に基づいてファイルを開くとき、タブ サイズとスペースの挿入を自動的に検出するかどうかを制御します。"}, // SettingDetectIndentationDescription
    {L"Format On Save",
     L"保存时格式化",
     L"儲存時格式化",
     L"保存時の書式設定"}, // SettingFormatOnSaveLabel
    {L"Format a file on save. A formatter must be available and the editor must not be shutting down.",
     L"保存时设置文件格式。格式化程序必须可用，并且不得关闭编辑器。",
     L"儲存時格式化檔案。必須可以使用格式器，且編輯器不得關閉。",
     L"保存時にファイルを書式設定します。フォーマッタが使用可能である必要があり、エディターをシャットダウンすることはできません。"}, // SettingFormatOnSaveDescription
    {L"Trim Trailing Whitespace",
     L"删除行尾空格",
     L"修剪尾端空白",
     L"末尾の空白をトリミング"}, // SettingTrimTrailingWhitespaceLabel
    {L"When enabled, will trim trailing whitespace when saving a file.",
     L"启用后，将在保存文件时删除行尾的空格。",
     L"若啟用，將在儲存檔案時修剪尾端空白。",
     L"有効にすると、ファイルの保存時に末尾の空白をトリミングします。"}, // SettingTrimTrailingWhitespaceDescription
    {L"Insert Final Newline",
     L"插入最终新行",
     L"插入最後新行",
     L"最後の改行を挿入"}, // SettingInsertFinalNewlineLabel
    {L"When enabled, insert a final new line at the end of the file when saving it.",
     L"启用后，保存文件时在文件末尾插入一个最终新行。",
     L"啟用時，請在儲存檔案時在其結尾插入最後一個新行。",
     L"有効にすると、ファイルの保存時に改行を末尾に挿入します。"}, // SettingInsertFinalNewlineDescription
    {L"Trim Final Newlines",
     L"删除最终新行",
     L"修剪最後新行",
     L"最後の改行をトリミング"}, // SettingTrimFinalNewlinesLabel
    {L"When enabled, will trim all new lines after the final new line at the end of the file when "
     L"saving it.",
     L"启用后，保存文件时将删除在最终新行后的所有新行。",
     L"若啟用，則會在儲存檔案時，修剪檔案末新行尾的所有新行。",
     L"有効にすると、ファイルの保存時に最終行以降の新しい行をトリミングします。"}, // SettingTrimFinalNewlinesDescription
    {L"Preview",
     L"预览",
     L"預覽",
     L"プレビュー"}, // SettingSuggestPreviewLabel
    {L"Controls whether to preview the suggestion outcome in the editor.",
     L"控制是否在编辑器中预览建议结果。",
     L"控制是否要在編輯器中預覽建議結果。",
     L"提案の結果をエディターでプレビューするかどうかを制御します。"}, // SettingSuggestPreviewDescription
    {L"Folding",
     L"折叠",
     L"摺疊",
     L"折りたたみ"}, // SettingFoldingLabel
    {L"Controls whether the editor has code folding enabled.",
     L"控制编辑器是否启用了代码折叠。",
     L"控制編輯器是否啟用程式碼摺疊功能。",
     L"エディターでコードの折りたたみを有効にするかどうかを制御します。"}, // SettingFoldingDescription
    {L"Indentation",
     L"缩进",
     L"縮排",
     L"インデント"}, // SettingIndentationLabel
    {L"Controls whether the editor should render indent guides.",
     L"控制编辑器是否应呈现缩进参考线。",
     L"控制編輯器是否應顯示縮排參考線。",
     L"エディターでインデント ガイドを表示するかどうかを制御します。"}, // SettingIndentationDescription
    {L"Color Theme",
     L"颜色主题",
     L"色彩主題",
     L"配色テーマ"}, // SettingColorThemeLabel
    {L"Specifies the color theme used in the workbench.",
     L"指定工作台中使用的颜色主题。",
     L"指定工具台中使用的色彩主題。",
     L"ワークベンチで使用する配色テーマを指定します。"}, // SettingColorThemeDescription
    {L"Indent",
     L"缩进",
     L"縮排",
     L"インデント"}, // SettingIndentLabel
    {L"Controls tree indentation in pixels.",
     L"控制树缩进(以像素为单位)。",
     L"控制樹狀結構縮排 (像素)。",
     L"ツリーのインデントをピクセル単位で制御します。"}, // SettingIndentDescription
    {L"Encoding", L"编码", L"編碼", L"エンコード"},
    {L"The default character set encoding to use when reading and writing files. This setting can also be configured per language.",
     L"读写文件时使用的默认字符集编码。也可针对每种语言进行配置。", L"讀寫檔案時使用的預設字元集編碼。也可針對每種語言設定。",
     L"ファイルの読み書きに使用する既定の文字セット エンコード。言語ごとに構成することもできます。"},
    {L"Auto Guess Encoding", L"自动猜测编码", L"自動猜測編碼", L"エンコードの自動推測"},
    {L"When enabled, the editor will attempt to guess the character set encoding when opening files. This setting can also be configured per language.",
     L"启用后，编辑器将在打开文件时尝试猜测字符集编码。也可针对每种语言进行配置。", L"啟用後，編輯器會在開啟檔案時嘗試猜測字元集編碼。也可針對每種語言設定。",
     L"有効にすると、ファイルを開くときに文字セット エンコードを推測します。言語ごとに構成することもできます。"},
    {L"Some characters cannot be saved in this encoding.", L"部分字符无法使用此编码保存。", L"部分字元無法使用此編碼儲存。", L"このエンコードでは保存できない文字があります。"},
    {L"Saving may replace characters. Cancel and save with UTF-8 to keep all characters.", L"继续保存可能会替换字符。请取消并使用 UTF-8 保存以保留所有字符。",
     L"繼續儲存可能會取代字元。請取消並使用 UTF-8 儲存以保留所有字元。", L"保存すると文字が置換される可能性があります。すべての文字を保持するにはキャンセルして UTF-8 で保存してください。"},
    {L"Save Anyway", L"仍然保存", L"仍要儲存", L"強制的に保存"},
    {L"Could not decode the file. The editor contents have not changed.", L"无法解码文件，已保留编辑器中的内容。", L"無法解碼檔案，已保留編輯器中的內容。", L"ファイルをデコードできませんでした。エディターの内容は変更されていません。"},
    {L"Auto Save",
     L"自动保存",
     L"自動儲存",
     L"自動保存"}, // SettingAutoSaveLabel
    {L"Controls auto save of editors that have unsaved changes.",
     L"控制具有未保存更改的编辑器的自动保存。",
     L"控制具有未儲存變更之編輯器的自動儲存。",
     L"変更が保存されていないエディターの自動保存を制御します。"}, // SettingAutoSaveDescription
    {L"Auto Save Delay",
     L"自动保存延迟",
     L"自動儲存延遲",
     L"自動保存の遅延"}, // SettingAutoSaveDelayLabel
    {L"Controls the delay in milliseconds after which an editor with unsaved changes is saved "
     L"automatically. Only applies when files.autoSave is set to afterDelay.",
     L"控制自动保存具有未保存更改的编辑器之前的延迟(以毫秒为单位)。只有当 files.autoSave 设置为 afterDelay 时才适用。",
     L"控制具有未儲存變更之編輯器自動儲存後的延遲 (毫秒)。只有在 files.autoSave 設定為 afterDelay 時才適用。",
     L"変更が保存されていないエディターが自動で保存されるまでの遅延をミリ秒単位で制御します。files.autoSave が afterDelay に設定されている場合のみ適用されます。"}, // SettingAutoSaveDelayDescription
    {L"Context Compaction Threshold",
     L"上下文压缩阈值",
     L"上下文壓縮閾值",
     L"コンテキスト圧縮のしきい値"}, // SettingCompactThresholdLabel
    {L"Condense the conversation once this fraction of the model's context window is used.",
     L"当模型上下文窗口的使用比例达到该值时，压缩对话。",
     L"當模型內容視窗的使用比例達到此值時，精簡對話。",
     L"モデルのコンテキスト ウィンドウのこの割合が使用されたら、会話を要約します。"}, // SettingCompactThresholdDescription
    {L"Context Compaction Headroom",
     L"上下文压缩余量",
     L"上下文壓縮餘裕",
     L"コンテキスト圧縮のヘッドルーム"}, // SettingCompactHeadroomLabel
    {L"Tokens kept free beyond the request's output reservation.",
     L"在请求的输出预留之外保留的空闲 Token 数。",
     L"在要求的輸出保留量之外保留的 Token 數。",
     L"要求の出力予約を超えて空けておくトークン数。"}, // SettingCompactHeadroomDescription
    {L"Context Compaction Retention",
     L"上下文压缩保留比例",
     L"上下文壓縮保留比例",
     L"コンテキスト圧縮の保持率"}, // SettingCompactRetentionLabel
    {L"Fraction of the message budget kept verbatim after a condensation.",
     L"压缩后原样保留的消息预算比例。",
     L"壓縮後逐字保留的訊息預算比例。",
     L"圧縮後にメッセージ予算のうちそのまま保持する割合。"}, // SettingCompactRetentionDescription
    {L"Automatic Context Compaction",
     L"自动上下文压缩",
     L"自動上下文壓縮",
     L"コンテキストの自動圧縮"}, // SettingCompactEnabledLabel
    {L"Condense older history automatically as token pressure builds.",
     L"随着 Token 压力增大，自动压缩较早的对话历史。",
     L"隨著 Token 壓力增加，自動精簡較舊的歷史記錄。",
     L"トークンの圧力が高まると、古い履歴を自動的に要約します。"}, // SettingCompactEnabledDescription
    {L"Select Display Language",
     L"选择显示语言",
     L"選取顯示語言",
     L"表示言語の選択"}, // SelectDisplayLanguage
    {L"Settings",
     L"设置",
     L"設定",
     L"設定"}, // SettingsTitle
    {L"New file",
     L"新文件",
     L"新檔案",
     L"新しいファイル"}, // NewFileSubtitle
    {L"Word wrap skipped: file too large",
     L"文件过大，已跳过自动换行",
     L"檔案過大，已略過自動換行",
     L"ファイルが大きすぎるため、折り返しをスキップしました"}, // WordWrapSkipped
    {L"Word wrap: on",
     L"自动换行：开",
     L"自動換行：開啟",
     L"折り返し: オン"}, // WordWrapOn
    {L"Word wrap: off",
     L"自动换行：关",
     L"自動換行：關閉",
     L"折り返し: オフ"}, // WordWrapOff
    {L"Open a folder first",
     L"请先打开一个文件夹",
     L"請先開啟資料夾",
     L"最初にフォルダーを開いてください"}, // OpenFolderFirst
    {L"Invalid regular expression",
     L"正则表达式无效",
     L"規則運算式無效",
     L"正規表現が無効です"}, // InvalidRegex
    {L"Replace %d occurrences across %d files with '%s'?", L"是否将 %d 个匹配项（共 %d 个文件）替换为“%s”？",
     L"要將 %d 個相符項目（共 %d 個檔案）取代為「%s」嗎？", L"%d 件の一致（%d ファイル）を '%s' に置換しますか?"},
    {L"Replace All", L"全部替换", L"全部取代", L"すべて置換"},
    {L"Editors with unsaved changes will not be saved by Replace All.", L"已有未保存更改的编辑器只修改缓冲区，不会由“全部替换”保存。",
     L"有未儲存變更的編輯器只修改緩衝區，不會由「全部取代」儲存。", L"未保存の変更があるエディターは、すべて置換を実行しても保存されません。"},
    {L"Search results changed. Review the results and try again.", L"搜索结果已更改，请检查后重试。",
     L"搜尋結果已變更，請檢查後重試。", L"検索結果が変更されました。確認してから再試行してください。"},
    {L"Replaced %d in %d files",
     L"已替换 %d 处，涉及 %d 个文件",
     L"已取代 %d 處，涉及 %d 個檔案",
     L"%d 件を %d ファイルで置換しました"}, // ReplacedInFiles
    {L"some files failed",
     L"部分文件失败",
     L"部分檔案失敗",
     L"一部のファイルで失敗しました"}, // SomeFilesFailed
    {L"Pushed",
     L"已推送",
     L"已推送",
     L"プッシュしました"}, // Pushed
    {L"Branch published",
     L"已发布分支",
     L"已發佈分支",
     L"ブランチを発行しました"}, // BranchPublished
    {L"Synced",
     L"已同步",
     L"已同步",
     L"同期しました"}, // Synced
    {L"Pulled",
     L"已拉取",
     L"已提取",
     L"プルしました"}, // Pulled
    {L"Plain Text",
     L"纯文本",
     L"純文字",
     L"プレーンテキスト"}, // PlainText
    {L"No language server configured for this language",
     L"该语言没有配置语言服务器",
     L"此語言未設定語言伺服器",
     L"この言語には言語サーバーが構成されていません"}, // NoLanguageServerConfigured
    {L"Language server not found: %s (install it, then reopen the file)",
     L"未找到语言服务器: %s（安装后重新打开文件）",
     L"找不到語言伺服器: %s（安裝後重新開啟檔案）",
     L"言語サーバーが見つかりません: %s (インストールしてからファイルを再度開いてください)"}, // LspNotFound
    {L"Failed to start %s",
     L"无法启动 %s",
     L"無法啟動 %s",
     L"%s を起動できませんでした"}, // LspStartFailed
    {L"Language server failed to initialize: %s",
     L"语言服务器初始化失败: %s",
     L"語言伺服器初始化失敗: %s",
     L"言語サーバーの初期化に失敗しました: %s"}, // LspInitFailed
    {L"No line comment for this language",
     L"该语言没有行注释",
     L"此語言沒有行註解",
     L"この言語には行コメントがありません"}, // NoLineComment
    {L"No block comment for this language",
     L"该语言没有块注释",
     L"此語言沒有區塊註解",
     L"この言語にはブロック コメントがありません"}, // NoBlockComment
    {L"Select something to format",
     L"请先选择要格式化的内容",
     L"請先選取要格式化的內容",
     L"書式設定する範囲を選択してください"}, // SelectSomethingToFormat
    {L"No recent folder to open",
     L"没有可打开的近期文件夹",
     L"沒有可開啟的近期資料夾",
     L"開ける最近のフォルダーがありません"}, // NoRecentFolderToOpen
    {L"Language server unavailable",
     L"语言服务器不可用",
     L"語言伺服器無法使用",
     L"言語サーバーを利用できません"}, // LanguageServerUnavailable
    {L"%d references",
     L"%d 处引用",
     L"%d 個參考",
     L"%d 個の参照"}, // LspReferences
    {L"Access is denied",
     L"拒绝访问",
     L"存取被拒",
     L"アクセスが拒否されました"}, // AccessDenied
    {L"The file is in use",
     L"文件被其他程序占用",
     L"檔案正由其他程式使用",
     L"ファイルは使用中です"}, // FileInUse
    {L"There is not enough space",
     L"磁盘空间不足",
     L"磁碟空間不足",
     L"空き領域が不足しています"}, // NotEnoughSpace
    {L"The path does not exist",
     L"路径不存在",
     L"路徑不存在",
     L"パスが存在しません"}, // PathDoesNotExist
    {L"The disk is write-protected",
     L"磁盘为写保护",
     L"磁碟受寫入保護",
     L"ディスクが書き込み禁止になっています"}, // DiskWriteProtected
    {L"Unknown error",
     L"未知错误",
     L"未知的錯誤",
     L"不明なエラー"}, // UnknownError
    {L"Failed to save",
     L"保存失败",
     L"儲存失敗",
     L"保存に失敗しました"}, // SaveFailed
    {L"Viewer is read-only",
     L"查看器为只读",
     L"檢視器為唯讀",
     L"ビューアーは読み取り専用です"}, // ViewerReadOnly
    {L"Detected indentation from content",
     L"已从内容检测缩进",
     L"已從內容偵測縮排",
     L"内容からインデントを検出しました"}, // IndentationDetected
    {L"Could not detect indentation",
     L"未能检测到缩进",
     L"無法偵測縮排",
     L"インデントを検出できませんでした"}, // IndentationNotFound
    {L"Change Language Mode",
     L"更改语言模式",
     L"變更語言模式",
     L"言語モードの変更"}, // ChangeLanguageMode
    {L"Only one editor for this file",
     L"该文件只有一种编辑器",
     L"此檔案只有一種編輯器",
     L"このファイルには 1 つのエディターしかありません"}, // OnlyOneEditorForFile
    {L"No language server for this file",
     L"没有可用的语言服务器",
     L"此檔案沒有語言伺服器",
     L"このファイルには言語サーバーがありません"}, // NoLanguageServerForFile
    {L"This action runs as a server command (not supported)",
     L"该操作由语言服务器命令实现，暂不支持",
     L"此動作以伺服器命令執行 (不支援)",
     L"このアクションはサーバー コマンドとして実行されます (サポートされていません)"}, // ServerCommandUnsupported
    {L"Apply changes from the language server?", L"是否应用语言服务器的更改？", L"要套用語言伺服器的變更嗎？", L"言語サーバーの変更を適用しますか?"},
    {L"Apply", L"应用", L"套用", L"適用"},
    {L"The workspace edit could not be applied. Check the file and try again.", L"无法应用工作区编辑，请检查文件后重试。", L"無法套用工作區編輯，請檢查檔案後再試。", L"ワークスペースの編集を適用できません。ファイルを確認して再試行してください。"},
    {L"Unable to apply code action", L"无法应用代码操作", L"無法套用程式碼動作", L"コード アクションを適用できません"},
    {L"Format On Type", L"键入时格式化", L"輸入時格式化", L"入力時にフォーマット"},
    {L"Controls whether the editor should automatically format the line after typing.", L"控制编辑器是否在键入后自动格式化行。", L"控制編輯器是否在輸入後自動格式化該行。", L"入力後に行を自動的にフォーマットするかどうかを制御します。"},
    {L"Folding Strategy", L"折叠策略", L"摺疊策略", L"折りたたみ方法"},
    {L"Controls the strategy for computing folding ranges. Use indentation instead of a language-specific provider.", L"控制计算折叠范围的方式。选择 indentation 可使用缩进而非语言服务。", L"控制計算摺疊範圍的方式。選擇 indentation 可使用縮排而非語言服務。", L"折りたたみ範囲の計算方法を制御します。indentation は言語サービスの代わりにインデントを使用します。"},
    {L"Not implemented yet",
     L"此功能尚未实现",
     L"此功能尚未實作",
     L"まだ実装されていません"}, // FeatureNotImplemented
    {L"Folding is disabled",
     L"代码折叠已关闭",
     L"程式碼摺疊已停用",
     L"折りたたみが無効になっています"}, // FoldingDisabled
    {L"Cannot create settings.json",
     L"无法创建设置文件",
     L"無法建立設定檔",
     L"settings.json を作成できません"}, // SettingsCreateFailed
    {L"No theme files found",
     L"未找到主题文件",
     L"找不到主題檔案",
     L"テーマ ファイルが見つかりません"}, // NoThemeFiles
    {L"Cannot load theme",
     L"无法加载主题",
     L"無法載入主題",
     L"テーマを読み込めません"}, // CannotLoadTheme
    {L"Spaces: %d",
     L"空格: %d",
     L"空格: %d",
     L"スペース: %d"}, // SpacesCount
    {L"Tab Size: %d",
     L"制表符长度: %d",
     L"定位點大小: %d",
     L"タブのサイズ: %d"}, // TabSizeCount
    {L"Editing evolved",
     L"编辑进化",
     L"編輯已進化",
     L"進化した編集"}, // EditingEvolved
    {L"Show welcome page on startup",
     L"启动时显示欢迎页",
     L"啟動時顯示歡迎頁面",
     L"起動時にウェルカム ページを表示"}, // ShowWelcomeOnStartup
    {L"New File...",
     L"新建文件...",
     L"新增檔案...",
     L"新しいファイル..."}, // WelcomeNewFileTitle
    {L"Open a new untitled text file, notebook, or custom editor.",
     L"打开新的无标题文本文件、笔记本或自定义编辑器。",
     L"開啟新的無標題文字檔、筆記本或自訂編輯器。",
     L"無題の新しいテキスト ファイル、ノートブック、またはカスタム エディターを開きます。"}, // WelcomeNewFileDescription
    {L"Open File...",
     L"打开文件...",
     L"開啟檔案...",
     L"ファイルを開く..."}, // WelcomeOpenFileTitle
    {L"Open a file to start working",
     L"打开文件以开始工作",
     L"開啟檔案以開始工作",
     L"作業を開始するには、ファイルを開いてください"}, // WelcomeOpenFileDescription
    {L"Open Folder...",
     L"打开文件夹...",
     L"開啟資料夾...",
     L"フォルダーを開く..."}, // WelcomeOpenFolderTitle
    {L"Open a folder to start working",
     L"打开文件夹开始工作",
     L"開啟資料夾以開始工作",
     L"フォルダーを開いて作業を開始します"}, // WelcomeOpenFolderDescription
    {L"Clone Git Repository...",
     L"克隆 Git 仓库...",
     L"複製 Git 存放庫...",
     L"Git リポジトリのクローン..."}, // WelcomeCloneRepoTitle
    {L"Clone a remote repository to a local folder",
     L"将远程仓库克隆到本地文件夹",
     L"將遠端存放庫複製到本機資料夾",
     L"リモート リポジトリをローカル フォルダーにクローンする"}, // WelcomeCloneRepoDescription
    {L"Connect to...",
     L"连接到...",
     L"連接至...",
     L"接続..."}, // WelcomeConnectTitle
    {L"Connect to remote development workspaces.",
     L"连接到远程开发工作区。",
     L"連接至遠端開發工作區。",
     L"リモート開発ワークスペースに接続します。"}, // WelcomeConnectDescription
    {L"Generate New Workspace...",
     L"生成新工作区...",
     L"產生新工作區...",
     L"新しいワークスペースの生成..."}, // WelcomeGenerateTitle
    {L"Chat to create a new workspace",
     L"通过聊天创建新工作区",
     L"透過聊天建立新工作區",
     L"チャットで新しいワークスペースを作成"}, // WelcomeGenerateDescription
    {L"Open Recent...",
     L"打开最近的文件…",
     L"開啟最近使用的檔案...",
     L"最近開いた項目..."}, // WelcomeOpenRecentTitle
    {L"Open a recent folder",
     L"打开最近的文件夹",
     L"開啟最近的資料夾",
     L"最近使用したフォルダーを開く"}, // WelcomeOpenRecentDescription
    {L"Show All Commands",
     L"显示所有命令",
     L"顯示所有命令",
     L"すべてのコマンドの表示"}, // EmptyShowAllCommands
    {L"Open File",
     L"打开文件",
     L"開啟檔案",
     L"ファイルを開く"}, // EmptyOpenFile
    {L"Open Folder",
     L"打开文件夹",
     L"開啟資料夾",
     L"フォルダーを開く"}, // EmptyOpenFolder
    {L"Open Recent",
     L"打开最近的文件",
     L"開啟最近使用的檔案",
     L"最近開いた項目"}, // EmptyOpenRecent
    {L"Go to File",
     L"转到文件",
     L"前往檔案",
     L"ファイルに移動する"}, // EmptyGoToFile
    {L"Find in Files",
     L"在文件中查找",
     L"在檔案中尋找",
     L"フォルダーを指定して検索"}, // EmptyFindInFiles
    {L"You have no recent folders,",
     L"你没有最近使用的文件夹，",
     L"您沒有最近使用的資料夾，",
     L"最近使ったフォルダーはありません。"}, // WelcomeRecentEmptyPrefix
    {L"open a folder",
     L"打开文件夹",
     L"開啟資料夾",
     L"フォルダーを開く"}, // WelcomeRecentEmptyLink
    {L"to start.",
     L"以开始。",
     L"以開始。",
     L"と開始できます。"}, // WelcomeRecentEmptySuffix
    {L"More...",
     L"更多...",
     L"更多...",
     L"もっと見る..."}, // WelcomeRecentMore
    {L"Show All Recent Folders",
     L"显示所有最近的文件夹",
     L"顯示所有最近的資料夾",
     L"最近開いたフォルダーをすべて表示"}, // WelcomeShowMoreRecents
    {L"Remove from Recently Opened",
     L"从最近打开中移除",
     L"從最近開啟中移除",
     L"最近開いた項目から削除"}, // WelcomeRemoveRecent
    {L"Toggle Terminal",
     L"切换终端",
     L"切換終端機",
     L"ターミナルの切り替え"}, // EmptyToggleTerminal
    {L"Open Settings",
     L"打开设置",
     L"開啟設定",
     L"設定を開く"}, // EmptyOpenSettings
    {L"%d occurrences",
     L"%d 个匹配项",
     L"%d 個相符項目",
     L"%d 個の一致"}, // OccurrencesCount
    {L"Saved",
     L"已保存",
     L"已儲存",
     L"保存しました"}, // FileSaved
    {L"Shell is starting...",
     L"Shell 正在启动...",
     L"Shell 正在啟動...",
     L"シェルを起動しています..."}, // ShellStarting
    {L"Terminal is unavailable (no ConPTY or WinPTY backend).",
     L"终端不可用（未找到 ConPTY 或 WinPTY 后端）。",
     L"終端無法使用（找不到 ConPTY 或 WinPTY 後端）。",
     L"ターミナルを利用できません (ConPTY または WinPTY が見つかりません)。"}, // ConPtyUnavailable
    {L"Unable to read file",
     L"无法读取文件",
     L"無法讀取檔案",
     L"ファイルを読み取れません"}, // FileUnreadable
    {L"Empty file",
     L"文件为空",
     L"檔案是空的",
     L"空のファイル"}, // EmptyFile
    {L"Unable to load image",
     L"无法加载图片",
     L"無法載入圖片",
     L"画像を読み込めません"}, // ImageLoadFailed
    {L"No image",
     L"没有图片",
     L"沒有圖片",
     L"画像がありません"}, // NoImage
    {L"[image unavailable]",
     L"[图片不可用]",
     L"[圖片無法使用]",
     L"[画像を利用できません]"}, // ImageUnavailable
    {L"KanadeAI models",
     L"KanadeAI 模型",
     L"KanadeAI 模型",
     L"KanadeAI モデル"}, // ModelDialogTitle
    {L"API provider, endpoint, model and reasoning effort",
     L"API 提供方、终结点、模型和推理强度",
     L"API 提供者、端點、模型與推理強度",
     L"API プロバイダー、エンドポイント、モデル、推論の強さ"}, // ModelDialogSubtitle
    {L"API base URL",
     L"API 基础 URL",
     L"API 基底 URL",
     L"API ベース URL"}, // ModelBaseUrl
    {L"API key",
     L"API 密钥",
     L"API 金鑰",
     L"API キー"}, // ModelApiKey
    {L"Model",
     L"模型",
     L"模型",
     L"モデル"}, // ModelName
    {L"Reasoning effort",
     L"推理强度",
     L"推理強度",
     L"推論の強さ"}, // ModelReasoning
    {L"Max output tokens",
     L"最大输出 Token 数",
     L"最大輸出 Token 數",
     L"最大出力トークン数"}, // ModelMaxTokens
    {L"Delete",
     L"删除",
     L"刪除",
     L"削除"}, // ModelDeleteButton
    {L"Base URL and model are required.",
     L"必须填写 Base URL 和模型。",
     L"必須填寫 Base URL 與模型。",
     L"ベース URL とモデルは必須です。"}, // ModelErrorBaseUrlModel
    {L"Could not write models.json.",
     L"无法写入 models.json。",
     L"無法寫入 models.json。",
     L"models.json を書き込めませんでした。"}, // ModelErrorWrite
    {L"At least one provider is required.",
     L"至少需要一个提供方。",
     L"至少需要一個提供者。",
     L"少なくとも 1 つのプロバイダーが必要です。"}, // ModelErrorProvider
    {L"no model",
     L"无模型",
     L"無模型",
     L"モデルなし"}, // ChatNoModel
    {L"Auto",
     L"自动",
     L"自動",
     L"自動"}, // ChatAutoModel
    {L"Could not write %s",
     L"无法写入 %s",
     L"無法寫入 %s",
     L"%s に書き込めませんでした"}, // ExtWriteFailed
    {L"Incomplete write: %s",
     L"写入不完整：%s",
     L"寫入不完整：%s",
     L"書き込みが不完全です: %s"}, // ExtIncompleteWrite
    {L"not a JSON object",
     L"不是 JSON 对象",
     L"不是 JSON 物件",
     L"JSON オブジェクトではありません"}, // ExtNotJsonObject
    {L"themes must be an array",
     L"themes 必须是数组",
     L"themes 必須是陣列",
     L"themes は配列である必要があります"}, // ExtThemesArray
    {L"each themes entry must be an object",
     L"themes 的每一项必须是对象",
     L"themes 的每一項必須是物件",
     L"themes の各要素はオブジェクトである必要があります"}, // ExtThemesEachObject
    {L"themes file is missing or points outside the extension folder",
     L"themes 的 file 缺失或指向扩展目录之外",
     L"themes 的 file 缺少或指向擴充功能資料夾之外",
     L"themes の file が見つからないか、拡張機能フォルダーの外を指しています"}, // ExtThemeFileMissing
    {L"themes uiTheme must be vs / vs-dark / hc-black / hc-light",
     L"themes 的 uiTheme 只能是 vs / vs-dark / hc-black / hc-light",
     L"themes 的 uiTheme 只能是 vs / vs-dark / hc-black / hc-light",
     L"themes の uiTheme は vs / vs-dark / hc-black / hc-light のいずれかである必要があります"}, // ExtThemeUiThemeInvalid
    {L"languages must be an array",
     L"languages 必须是数组",
     L"languages 必須是陣列",
     L"languages は配列である必要があります"}, // ExtLanguagesArray
    {L"each languages entry must be an object",
     L"languages 的每一项必须是对象",
     L"languages 的每一項必須是物件",
     L"languages の各要素はオブジェクトである必要があります"}, // ExtLanguagesEachObject
    {L"languages entry is missing id",
     L"languages 缺少 id",
     L"languages 缺少 id",
     L"languages に id がありません"}, // ExtLanguageMissingId
    {L"languages entry is missing lexer",
     L"languages 缺少 lexer",
     L"languages 缺少 lexer",
     L"languages に lexer がありません"}, // ExtLanguageMissingLexer
    {L"languages %s has neither extensions nor filenames",
     L"languages 的 %s 既没有 extensions 也没有 filenames",
     L"languages 的 %s 既沒有 extensions 也沒有 filenames",
     L"languages の %s には extensions も filenames もありません"}, // ExtLanguageNoFiles
    {L"skills must be an array",
     L"skills 必须是数组",
     L"skills 必須是陣列",
     L"skills は配列である必要があります"}, // ExtSkillsArray
    {L"each skills entry must be an object",
     L"skills 的每一项必须是对象",
     L"skills 的每一項必須是物件",
     L"skills の各要素はオブジェクトである必要があります"}, // ExtSkillsEachObject
    {L"skills entry is missing name",
     L"skills 缺少 name",
     L"skills 缺少 name",
     L"skills に name がありません"}, // ExtSkillMissingName
    {L"skills file is missing or points outside the extension folder",
     L"skills 的 file 缺失或指向扩展目录之外",
     L"skills 的 file 缺少或指向擴充功能資料夾之外",
     L"skills の file が見つからないか、拡張機能フォルダーの外を指しています"}, // ExtSkillFileMissing
    {L"manifest is not a JSON object",
     L"清单不是一个 JSON 对象",
     L"清單不是一個 JSON 物件",
     L"マニフェストが JSON オブジェクトではありません"}, // ExtManifestNotObject
    {L"manifest is missing id",
     L"清单缺少 id",
     L"清單缺少 id",
     L"マニフェストに id がありません"}, // ExtManifestMissingId
    {L"id contains invalid characters: %s",
     L"id 含非法字符：%s",
     L"id 含有無效字元：%s",
     L"id に無効な文字が含まれています: %s"}, // ExtInvalidId
    {L"manifest is missing apiVersion",
     L"清单缺少 apiVersion",
     L"清單缺少 apiVersion",
     L"マニフェストに apiVersion がありません"}, // ExtManifestMissingApiVersion
    {L"this extension requires a newer NightCode (needs API %s; this build supports %s)",
     L"需要更新的 NightCode（扩展要求 API %s，当前支持 %s）",
     L"需要更新的 NightCode（擴充功能要求 API %s，目前支援 %s）",
     L"この拡張機能には新しい NightCode が必要です (API %s が必要、このビルドは %s をサポート)"}, // ExtNeedsNewerVersion
    {L"manifest is missing version",
     L"清单缺少 version",
     L"清單缺少 version",
     L"マニフェストに version がありません"}, // ExtManifestMissingVersion
    {L"path points outside the extension folder",
     L"path 指向扩展目录之外",
     L"path 指向擴充功能資料夾之外",
     L"path が拡張機能フォルダーの外を指しています"}, // ExtPathEscapes
    {L"manifest has no contribution NightCode supports (themes / languages / skills)",
     L"清单没有 NightCode 支持的贡献点（themes / languages / skills）",
     L"清單沒有 NightCode 支援的貢獻點 (themes / languages / skills)",
     L"マニフェストに NightCode がサポートするコントリビューション (themes / languages / skills) がありません"}, // ExtNoSupportedContribution
    {L"cannot parse index.json: %s",
     L"index.json 无法解析：%s",
     L"index.json 無法解析：%s",
     L"index.json を解析できません: %s"}, // ExtIndexParseFailed
    {L"index.json is missing schemaVersion",
     L"index.json 缺少 schemaVersion",
     L"index.json 缺少 schemaVersion",
     L"index.json に schemaVersion がありません"}, // ExtIndexMissingSchemaVersion
    {L"index.json schemaVersion=%s is not supported (need 1)",
     L"index.json 的 schemaVersion=%s 不受支持（需要 1）",
     L"index.json 的 schemaVersion=%s 不受支援（需要 1）",
     L"index.json の schemaVersion=%s はサポートされていません (1 が必要です)"}, // ExtIndexUnsupportedSchemaVersion
    {L"index.json is missing the extensions array",
     L"index.json 缺少 extensions 数组",
     L"index.json 缺少 extensions 陣列",
     L"index.json に extensions 配列がありません"}, // ExtIndexMissingExtensions
    {L"index.json entry is missing path (the extension's folder in the repository)",
     L"index.json 的条目缺少 path（扩展文件在仓库中的目录）",
     L"index.json 的項目缺少 path（擴充功能檔案在存放庫中的目錄）",
     L"index.json のエントリに path がありません (リポジトリ内の拡張機能フォルダー)"}, // ExtIndexEntryMissingPath
    {L"extension manifest is incomplete",
     L"扩展清单不完整",
     L"擴充功能清單不完整",
     L"拡張機能マニフェストが不完全です"}, // ExtManifestIncomplete
    {L"could not create extension folder: %s",
     L"无法创建扩展目录：%s",
     L"無法建立擴充功能資料夾：%s",
     L"拡張機能フォルダーを作成できません: %s"}, // ExtCreateDirectoryFailed
    {L"could not create staging folder: %s",
     L"无法创建暂存目录：%s",
     L"無法建立暫存資料夾：%s",
     L"ステージング フォルダーを作成できません: %s"}, // ExtCreateStagingFailed
    {L"extension file path escapes the extension folder: %s",
     L"扩展文件路径越界：%s",
     L"擴充功能檔案路徑越界：%s",
     L"拡張機能のファイル パスが拡張機能フォルダーの外を指しています: %s"}, // ExtFilePathEscapes
    {L"could not install into %s",
     L"无法安装到 %s",
     L"無法安裝到 %s",
     L"%s にインストールできませんでした"}, // ExtInstallFailed
    {L"extension folder is empty",
     L"扩展目录为空",
     L"擴充功能資料夾是空的",
     L"拡張機能フォルダーが空です"}, // ExtEmptyDirectory
    {L"could not delete %s",
     L"无法删除 %s",
     L"無法刪除 %s",
     L"%s を削除できませんでした"}, // ExtDeleteFailed
    {L"could not enable this extension (deleting .disabled failed)",
     L"无法启用该扩展（删除 .disabled 失败）",
     L"無法啟用此擴充功能（刪除 .disabled 失敗）",
     L"この拡張機能を有効にできません (.disabled の削除に失敗しました)"}, // ExtEnableFailed
    {L"unsupported contribution point \"%s\" ignored",
     L"不支持的贡献点 \"%s\"，已忽略",
     L"不支援的貢獻點 \"%s\"，已略過",
     L"サポートされていないコントリビューション ポイント \"%s\" は無視されました"}, // ExtUnsupportedContribution
    {L"could not parse extension.json: %s",
     L"extension.json 无法解析：%s",
     L"extension.json 無法解析：%s",
     L"extension.json を解析できません: %s"}, // ExtManifestParseFailed
    {L"All Files",
     L"所有文件",
     L"所有檔案",
     L"すべてのファイル"}, // DialogAllFiles
    {L"C/C++ Source Files",
     L"C/C++ 源文件",
     L"C/C++ 原始程式檔",
     L"C/C++ ソース ファイル"}, // DialogCppSource
    {L"Text Files",
     L"文本文件",
     L"文字檔",
     L"テキスト ファイル"}, // DialogTextFiles
    {L"CreatePipe failed",
     L"CreatePipe 失败",
     L"CreatePipe 失敗",
     L"CreatePipe に失敗しました"}, // GitCreatePipeFailed
    {L"git.exe was not found on PATH",
     L"在 PATH 中找不到 git.exe",
     L"在 PATH 中找不到 git.exe",
     L"PATH に git.exe が見つかりません"}, // GitExeNotFound
    {L"could not start git.exe (error %s)",
     L"无法启动 git.exe（错误 %s）",
     L"無法啟動 git.exe（錯誤 %s）",
     L"git.exe を起動できませんでした (エラー %s)"}, // GitStartFailed
    {L"git timed out",
     L"git 执行超时",
     L"git 執行逾時",
     L"git がタイムアウトしました"}, // GitTimedOut
    {L"git is not available on PATH",
     L"PATH 中没有可用的 git",
     L"PATH 中沒有可用的 git",
     L"PATH に git がありません"}, // GitNotAvailableOnPath
    {L"git exited with code %s",
     L"git 以代码 %s 退出",
     L"git 以代碼 %s 結束",
     L"git がコード %s で終了しました"}, // GitExitedWithCode
    {L" (not a git repository?)",
     L"（不是 Git 仓库？）",
     L"（不是 Git 存放庫？）",
     L" (Git リポジトリではありません?)"}, // GitNotARepository
    {L"the commit message is empty",
     L"提交消息为空",
     L"提交訊息為空",
     L"コミット メッセージが空です"}, // GitEmptyCommitMessage
    {L"Git", L"Git", L"Git", L"Git"},
    {L"Clone", L"克隆", L"複製", L"複製"},
    {L"Clone (Recursive)", L"克隆(递归)", L"複製 (遞迴)", L"複製 (再帰)"},
    {L"Provide repository URL or local path", L"提供存储库 URL 或本地路径", L"提供存放庫 URL 或本機路徑", L"リポジトリ URL またはローカル パスを入力してください"},
    {L"Select as Repository Destination", L"选择为存储库目标", L"選取為存放庫目的地", L"リポジトリの宛先として選択"},
    {L"Cloning git repository...", L"正在克隆 Git 存储库...", L"正在複製 Git 存放庫...", L"Git リポジトリを複製しています..."},
    {L"Would you like to open the cloned repository?", L"是否要打开克隆的存储库?", L"要開啟複製的存放庫嗎?", L"複製したリポジトリを開きますか?"},
    {L"Open", L"打开", L"開啟", L"開く"},
    {L"Open in New Window", L"在新窗口中打开", L"在新視窗中開啟", L"新しいウィンドウで開く"},
    {L"Could not clone the repository.", L"无法克隆存储库。", L"無法複製存放庫。", L"リポジトリを複製できませんでした。"},
    {L"A Git operation is already running.", L"已有 Git 操作正在运行。", L"已有 Git 作業正在執行。", L"Git 操作が既に実行されています。"},
    {L"Add Remote...", L"添加远程存储库...", L"新增遠端...", L"リモートの追加..."},
    {L"Remove Remote", L"删除远程存储库", L"移除遠端", L"リモートの削除"},
    {L"Rename Remote...", L"重命名远程存储库...", L"重新命名遠端...", L"リモート名の変更..."},
    {L"Set Remote URL...", L"设置远程 URL...", L"設定遠端 URL...", L"リモート URL の設定..."},
    {L"Please provide a remote name", L"请提供远程存储库名称", L"請提供遠端名稱", L"リモート名を入力してください"},
    {L"Pick a remote", L"选择远程存储库", L"選擇遠端", L"リモートを選択してください"},
    {L"Your repository has no remotes.", L"存储库没有远程存储库。", L"存放庫沒有遠端。", L"リポジトリにリモートがありません。"},
    {L"Are you sure you want to remove this remote?", L"确定要删除此远程存储库吗?", L"確定要移除此遠端嗎?", L"このリモートを削除しますか?"},
    {L"Remote updated.", L"已更新远程存储库。", L"已更新遠端。", L"リモートを更新しました。"},
    {L"Fetch From All Remotes", L"从所有远程存储库提取", L"從所有遠端擷取", L"すべてのリモートからフェッチ"},
    {L"Fetching...", L"正在提取...", L"正在擷取...", L"フェッチしています..."},
    {L"Could not fetch from all remotes.", L"无法从所有远程存储库提取。", L"無法從所有遠端擷取。", L"すべてのリモートからフェッチできませんでした。"},
    {L"Could not open the cloned repository.", L"无法打开克隆的存储库。", L"無法開啟複製的存放庫。", L"複製したリポジトリを開けませんでした。"},
    {L"No Git repository found.", L"未找到 Git 存储库。", L"找不到 Git 存放庫。", L"Git リポジトリが見つかりません。"},
    {L"Stash", L"贮藏", L"貯藏", L"スタッシュ"},
    {L"Stash (Include Untracked)", L"贮藏(包括未跟踪的文件)", L"貯藏 (包含未追蹤的檔案)", L"スタッシュ (未追跡を含む)"},
    {L"Stash Staged", L"贮藏暂存的更改", L"貯藏已暫存的變更", L"ステージ済みの変更をスタッシュ"},
    {L"Pop Stash...", L"弹出贮藏...", L"快顯貯藏...", L"スタッシュをポップ..."},
    {L"Pop Latest Stash", L"弹出最新贮藏", L"快顯最新貯藏", L"最新のスタッシュをポップ"},
    {L"Apply Stash...", L"应用贮藏...", L"套用貯藏...", L"スタッシュの適用..."},
    {L"Apply Latest Stash", L"应用最新贮藏", L"套用最新貯藏", L"最新のスタッシュを適用"},
    {L"Drop Stash...", L"丢弃贮藏...", L"捨棄貯藏...", L"スタッシュの削除..."},
    {L"View Stash...", L"查看贮藏...", L"檢視貯藏...", L"スタッシュの表示..."},
    {L"Optionally provide a stash message", L"可选择提供贮藏消息", L"可選擇提供貯藏訊息", L"必要に応じてスタッシュ メッセージを入力してください"},
    {L"Pick a stash to pop", L"选择要弹出的贮藏", L"選取要快顯的貯藏", L"ポップするスタッシュを選択"},
    {L"Pick a stash to apply", L"选择要应用的贮藏", L"選取要套用的貯藏", L"適用するスタッシュを選択"},
    {L"Pick a stash to drop", L"选择要丢弃的贮藏", L"選取要捨棄的貯藏", L"削除するスタッシュを選択"},
    {L"Pick a stash to view", L"选择要查看的贮藏", L"選取要檢視的貯藏", L"表示するスタッシュを選択"},
    {L"There are no stashes in the repository.", L"存储库中没有贮藏。", L"存放庫中沒有貯藏。", L"リポジトリにスタッシュがありません。"},
    {L"Are you sure you want to drop the stash?", L"确定要丢弃此贮藏吗?", L"確定要捨棄此貯藏嗎?", L"スタッシュを削除しますか?"},
    {L"Drop", L"丢弃", L"捨棄", L"削除"},
    {L"Would you like to save your unsaved files before stashing?", L"是否要在贮藏之前保存未保存的文件?", L"要在貯藏之前儲存未儲存的檔案嗎?", L"スタッシュする前に未保存のファイルを保存しますか?"},
    {L"Save All & Stash", L"全部保存并贮藏", L"全部儲存並貯藏", L"すべて保存してスタッシュ"},
    {L"Stash Anyway", L"仍然贮藏", L"仍要貯藏", L"そのままスタッシュ"},
    {L"There are no changes to stash.", L"没有可贮藏的更改。", L"沒有可貯藏的變更。", L"スタッシュする変更がありません。"},
    {L"There are no staged changes to stash.", L"没有可贮藏的暂存更改。", L"沒有可貯藏的已暫存變更。", L"スタッシュするステージ済みの変更がありません。"},
    {L"lexer \"%s\" is not one of NightCode's compiled lexers (language extensions can only use an "
     L"existing lexer)",
     L"lexer \"%s\" 不在 NightCode 已编译的 lexer 里（语言扩展只能用已有的 lexer）",
     L"lexer \"%s\" 不在 NightCode 已編譯的 lexer 裡（語言擴充功能只能用現有的 lexer）",
     L"lexer \"%s\" は NightCode に組み込まれた lexer にありません (言語拡張機能は既存の lexer のみ使用できます)"}, // LanguageLexerUnknown
    {L"lexer \"%s\" has no reusable role map; add role (e.g. \"cpp\") to the manifest",
     L"lexer \"%s\" 没有可复用的角色映射，请在清单里写 role（如 \"cpp\"）",
     L"lexer \"%s\" 沒有可重複使用的角色對應，請在清單裡寫 role（如 \"cpp\"）",
     L"lexer \"%s\" に再利用可能なロール マップがありません。マニフェストに role (例: \"cpp\") を指定してください"}, // LanguageMissingRole
    {L"language id \"%s\" is already used by a built-in language",
     L"语言 id \"%s\" 已被内置语言占用",
     L"語言 id \"%s\" 已被內建語言占用",
     L"言語 id \"%s\" は組み込み言語で既に使用されています"}, // LanguageIdBuiltIn
    {L"language id \"%s\" is already used by another extension",
     L"语言 id \"%s\" 已被另一个扩展占用",
     L"語言 id \"%s\" 已被另一個擴充功能占用",
     L"言語 id \"%s\" は別の拡張機能で既に使用されています"}, // LanguageIdExtension
    {L"extension .%s is already used by another language",
     L"扩展名 .%s 已被另一个语言占用",
     L"副檔名 .%s 已被另一個語言占用",
     L"拡張子 .%s は別の言語で既に使用されています"}, // LanguageExtensionTaken
    {L"Sun",
     L"周日",
     L"週日",
     L"日"}, // WeekdaySun
    {L"Mon",
     L"周一",
     L"週一",
     L"月"}, // WeekdayMon
    {L"Tue",
     L"周二",
     L"週二",
     L"火"}, // WeekdayTue
    {L"Wed",
     L"周三",
     L"週三",
     L"水"}, // WeekdayWed
    {L"Thu",
     L"周四",
     L"週四",
     L"木"}, // WeekdayThu
    {L"Fri",
     L"周五",
     L"週五",
     L"金"}, // WeekdayFri
    {L"Sat",
     L"周六",
     L"週六",
     L"土"}, // WeekdaySat
    {L"This language server needs Node %s+; Windows 7 supports at most Node 13, so LSP is unavailable",
     L"该语言服务器需要 Node %s+，Windows 7 最高只能装 Node 13，LSP 不可用",
     L"此語言伺服器需要 Node %s+，Windows 7 最高只能安裝 Node 13，LSP 無法使用",
     L"この言語サーバーには Node %s+ が必要ですが、Windows 7 で使用できるのは Node 13 までなので LSP は利用できません"}, // WarningNodeRequired
    {L"Installing %s...",
     L"正在安装 %s...",
     L"正在安裝 %s...",
     L"%s をインストールしています..."}, // ExtensionInstalling
    {L"Failed to download %s: %s",
     L"下载 %s 失败：%s",
     L"下載 %s 失敗：%s",
     L"%s のダウンロードに失敗しました: %s"}, // ExtensionDownloadFailed
    {L"New File...", L"新建文件...", L"新增檔案...", L"新しいファイル..."},
    {L"New Folder...", L"新建文件夹...", L"新增資料夾...", L"新しいフォルダー..."},
    {L"Rename...", L"重命名...", L"重新命名...", L"名前の変更..."},
    {L"Delete", L"删除", L"刪除", L"削除"},
    {L"Move to Recycle Bin", L"移到回收站", L"移至資源回收筒", L"ごみ箱に移動"},
    {L"Are you sure you want to delete '%s'?",
     L"确定要删除“%s”吗？",
     L"確定要刪除「%s」嗎？",
     L"「%s」を削除してもよろしいですか?"},
    {L"Are you sure you want to delete '%s' and its contents?",
     L"确定要删除“%s”及其内容吗？",
     L"確定要刪除「%s」及其內容嗎？",
     L"「%s」とその内容を削除してもよろしいですか?"},
    {L"You can restore this file from the Recycle Bin.",
     L"你可以从回收站还原此文件。",
     L"您可以從資源回收筒還原此檔案。",
     L"このファイルはごみ箱から復元できます。"},
    {L"You can restore this folder from the Recycle Bin.",
     L"你可以从回收站还原此文件夹。",
     L"您可以從資源回收筒還原此資料夾。",
     L"このフォルダーはごみ箱から復元できます。"},
    {L"A file or folder name must be provided.",
     L"必须提供文件或文件夹名称。",
     L"必須提供檔案或資料夾名稱。",
     L"ファイル名またはフォルダー名を指定する必要があります。"},
    {L"A file or folder name cannot start with a slash.",
     L"文件或文件夹名称不能以斜杠开头。",
     L"檔案或資料夾名稱不能以斜線開頭。",
     L"ファイル名またはフォルダー名はスラッシュで始めることはできません。"},
    {L"A file or folder '%s' already exists at this location. Please choose a different name.",
     L"此位置已存在名为“%s”的文件或文件夹。请选择其他名称。",
     L"此位置已存在名為「%s」的檔案或資料夾。請選擇其他名稱。",
     L"この場所には '%s' という名前のファイルまたはフォルダーが既に存在します。別の名前を選択してください。"},
    {L"The name '%s' is not valid as a file or folder name. Please choose a different name.",
     L"名称“%s”不是有效的文件或文件夹名称。请选择其他名称。",
     L"名稱「%s」不是有效的檔案或資料夾名稱。請選擇其他名稱。",
     L"名前 '%s' はファイルまたはフォルダー名として無効です。別の名前を選択してください。"},
    {L"Failed to create '%s': %s",
     L"创建“%s”失败：%s",
     L"建立「%s」失敗：%s",
     L"'%s' の作成に失敗しました: %s"},
    {L"Failed to rename '%s': %s",
     L"重命名“%s”失败：%s",
     L"重新命名「%s」失敗：%s",
     L"'%s' の名前の変更に失敗しました: %s"},
    {L"Failed to delete '%s': %s",
     L"删除“%s”失败：%s",
     L"刪除「%s」失敗：%s",
     L"'%s' の削除に失敗しました: %s"},
    {L"Are you sure you want to permanently delete '%s'?",
     L"确定要永久删除“%s”吗？",
     L"確定要永久刪除「%s」嗎？",
     L"「%s」を完全に削除してもよろしいですか?"},
    {L"Are you sure you want to permanently delete '%s' and its contents?",
     L"确定要永久删除“%s”及其内容吗？",
     L"確定要永久刪除「%s」及其內容嗎？",
     L"「%s」とその内容を完全に削除してもよろしいですか?"},
    {L"This action is irreversible!", L"此操作不可撤销！", L"此操作無法復原！",
     L"この操作は元に戻せません。"},
    {L"Delete Permanently", L"永久删除", L"永久刪除", L"完全に削除"},
    {L"Outline", L"大纲", L"大綱", L"アウトライン"},
    {L"KanadeAI proposed changes", L"KanadeAI 提议的更改", L"KanadeAI 提議的變更",
     L"KanadeAI が提案した変更"},
    {L"Keep", L"保留", L"保留", L"保持"},
    {L"Undo All Edits", L"撤销所有编辑", L"復原所有編輯", L"すべての編集を元に戻す"},
    {L"Change %d", L"更改 %d", L"變更 %d", L"変更 %d"},
    {L"New file", L"新文件", L"新檔案", L"新しいファイル"},
    {L"Delete file", L"删除文件", L"刪除檔案", L"ファイルを削除"},
    {L"Binary file", L"二进制文件", L"二進位檔案", L"バイナリ ファイル"},
    {L"Undo Last AI Edit", L"撤销上一次 AI 编辑", L"復原上一次 AI 編輯",
     L"最後の AI 編集を元に戻す"},
    {L"There is no AI edit to undo.", L"没有可撤销的 AI 编辑。", L"沒有可復原的 AI 編輯。",
     L"元に戻せる AI 編集はありません。"},
    {L"AI edit undone.", L"已撤销 AI 编辑。", L"已復原 AI 編輯。", L"AI 編集を元に戻しました。"},
    {L"Could not undo AI edit: %s", L"无法撤销 AI 编辑：%s", L"無法復原 AI 編輯：%s",
     L"AI 編集を元に戻せませんでした: %s"},
    // Source Control Graph history-item hover. Same wording as the git
    // extension's fromNow()/appendShortStats()/appendContent().
    {L"now", L"刚刚", L"剛剛", L"たった今"}, // GitHoverNow
    {L"%d second ago", L"%d 秒前", L"%d 秒前", L"%d 秒前"}, // GitHoverSecondAgo
    {L"%d seconds ago", L"%d 秒前", L"%d 秒前", L"%d 秒前"}, // GitHoverSecondsAgo
    {L"%d minute ago", L"%d 分钟前", L"%d 分鐘前", L"%d 分前"}, // GitHoverMinuteAgo
    {L"%d minutes ago", L"%d 分钟前", L"%d 分鐘前", L"%d 分前"}, // GitHoverMinutesAgo
    {L"%d hour ago", L"%d 小时前", L"%d 小時前", L"%d 時間前"}, // GitHoverHourAgo
    {L"%d hours ago", L"%d 小时前", L"%d 小時前", L"%d 時間前"}, // GitHoverHoursAgo
    {L"%d day ago", L"%d 天前", L"%d 天前", L"%d 日前"}, // GitHoverDayAgo
    {L"%d days ago", L"%d 天前", L"%d 天前", L"%d 日前"}, // GitHoverDaysAgo
    {L"%d week ago", L"%d 周前", L"%d 週前", L"%d 週間前"}, // GitHoverWeekAgo
    {L"%d weeks ago", L"%d 周前", L"%d 週前", L"%d 週間前"}, // GitHoverWeeksAgo
    {L"%d month ago", L"%d 个月前", L"%d 個月前", L"%d か月前"}, // GitHoverMonthAgo
    {L"%d months ago", L"%d 个月前", L"%d 個月前", L"%d か月前"}, // GitHoverMonthsAgo
    {L"%d year ago", L"%d 年前", L"%d 年前", L"%d 年前"}, // GitHoverYearAgo
    {L"%d years ago", L"%d 年前", L"%d 年前", L"%d 年前"}, // GitHoverYearsAgo
    {L"%d file changed", L"%d 个文件已更改", L"%d 個檔案已變更",
     L"%d 個のファイルを変更"}, // GitHoverFileChanged
    {L"%d files changed", L"%d 个文件已更改", L"%d 個檔案已變更",
     L"%d 個のファイルを変更"}, // GitHoverFilesChanged
    {L"%d insertion(+)", L"%d 处插入(+)", L"%d 處插入(+)", L"%d 行の追加(+)"}, // GitHoverInsertion
    {L"%d insertions(+)", L"%d 处插入(+)", L"%d 處插入(+)", L"%d 行の追加(+)"}, // GitHoverInsertions
    {L"%d deletion(-)", L"%d 处删除(-)", L"%d 處刪除(-)", L"%d 行の削除(-)"}, // GitHoverDeletion
    {L"%d deletions(-)", L"%d 处删除(-)", L"%d 處刪除(-)", L"%d 行の削除(-)"}, // GitHoverDeletions
    // Timeline view and its short relative timestamps (date.ts fromNow()).
    {L"Timeline", L"时间线", L"時間軸", L"タイムライン"}, // Timeline
    {L"No timeline information was provided.",
     L"未提供时间线信息。",
     L"未提供時間軸資訊。",
     L"タイムライン情報が提供されませんでした。"}, // TimelineNoInfo
    {L"The active editor cannot provide timeline information.",
     L"活动编辑器无法提供时间线信息。",
     L"作用中的編輯器無法提供時間軸資訊。",
     L"アクティブなエディターはタイムライン情報を提供できません。"}, // TimelineCannotProvide
    {L"Source Control has not been configured.",
     L"尚未配置源代码管理。",
     L"尚未設定原始檔控制。",
     L"ソース管理が構成されていません。"}, // TimelineNoSourceControl
    {L"%d sec", L"%d 秒", L"%d 秒", L"%d 秒"}, // TimelineSec
    {L"%d secs", L"%d 秒", L"%d 秒", L"%d 秒"}, // TimelineSecs
    {L"%d min", L"%d 分钟", L"%d 分鐘", L"%d 分"}, // TimelineMin
    {L"%d mins", L"%d 分钟", L"%d 分鐘", L"%d 分"}, // TimelineMins
    {L"%d hr", L"%d 小时", L"%d 小時", L"%d 時間"}, // TimelineHr
    {L"%d hrs", L"%d 小时", L"%d 小時", L"%d 時間"}, // TimelineHrs
    {L"%d day", L"%d 天", L"%d 天", L"%d 日"}, // TimelineDay
    {L"%d days", L"%d 天", L"%d 天", L"%d 日"}, // TimelineDays
    {L"%d wk", L"%d 周", L"%d 週", L"%d 週間"}, // TimelineWk
    {L"%d wks", L"%d 周", L"%d 週", L"%d 週間"}, // TimelineWks
    {L"%d mo", L"%d 个月", L"%d 個月", L"%d か月"}, // TimelineMo
    {L"%d mos", L"%d 个月", L"%d 個月", L"%d か月"}, // TimelineMos
    {L"%d yr", L"%d 年", L"%d 年", L"%d 年"}, // TimelineYr
    {L"%d yrs", L"%d 年", L"%d 年", L"%d 年"}, // TimelineYrs
    {L"Close Saved",
     L"关闭已保存",
     L"關閉已儲存項目",
     L"保存済みを閉じる"}, // CloseSaved
    {L"Close All",
     L"全部关闭",
     L"全部關閉",
     L"すべて閉じる"}, // CloseAllInGroup
    {L"Merge Conflict",
     L"合并冲突",
     L"合併衝突",
     L"マージの競合"}, // MergeConflictCategory
    {L"Accept Current",
     L"采用当前更改",
     L"採用目前變更",
     L"現在の変更を採用"}, // MergeAcceptCurrent
    {L"Accept Incoming",
     L"采用传入更改",
     L"採用傳入變更",
     L"入力側の変更を採用"}, // MergeAcceptIncoming
    {L"Accept Both",
     L"保留双方更改",
     L"保留雙方變更",
     L"両方の変更を採用"}, // MergeAcceptBoth
    {L"Accept All Current",
     L"全部采用当前更改",
     L"全部採用目前變更",
     L"現在の変更をすべて採用"}, // MergeAcceptAllCurrent
    {L"Accept All Incoming",
     L"全部采用传入更改",
     L"全部採用傳入變更",
     L"入力側の変更をすべて採用"}, // MergeAcceptAllIncoming
    {L"Accept All Both",
     L"全部保留双方更改",
     L"全部保留雙方變更",
     L"両方の変更をすべて採用"}, // MergeAcceptAllBoth
    {L"Next Conflict",
     L"下一个冲突",
     L"下一個衝突",
     L"次の競合"}, // MergeNextConflict
    {L"Previous Conflict",
     L"上一个冲突",
     L"上一個衝突",
     L"前の競合"}, // MergePrevConflict
    {L"No merge conflicts found in this file.",
     L"此文件中未找到合并冲突。",
     L"此檔案中未找到合併衝突。",
     L"このファイルにマージの競合は見つかりませんでした。"}, // MergeNoConflicts
    {L"Cursor is not inside a merge conflict.",
     L"光标不在合并冲突区域内。",
     L"游標不在合併衝突區域內。",
     L"カーソルはマージの競合内にありません。"}, // MergeCursorNotInConflict
    {L"Show Line Blame",
     L"显示当前行 Blame",
     L"顯示目前行 Blame",
     L"現在行の Blame を表示"}, // GitShowLineBlame
    {L"Not Committed Yet",
     L"尚未提交",
     L"尚未提交",
     L"未コミット"}, // GitBlameUncommitted
    {L"Save the file inside a Git repository first.",
     L"请先在 Git 仓库中保存文件。",
     L"請先在 Git 儲存庫中儲存檔案。",
     L"先に Git リポジトリ内にファイルを保存してください。"}, // GitBlameNoFile
    {L"Load More Commits",
     L"加载更多提交",
     L"載入更多提交",
     L"さらにコミットを読み込む"}, // GitLoadMoreCommits
    {L"DirectWrite Mode",
     L"DirectWrite 模式",
     L"DirectWrite 模式",
     L"DirectWrite モード"}, // SettingDirectWriteLabel
    {L"Render the workbench and editor text with DirectWrite/Direct2D instead of the "
     L"lower-memory GDI pipeline. Applies immediately.",
     L"使用 DirectWrite/Direct2D 渲染工作台界面和编辑器文本，而不是内存占用更低的 GDI 管线。立即生效。",
     L"使用 DirectWrite/Direct2D 繪製工作台介面與編輯器文字，而不是記憶體佔用較低的 GDI 管線。立即生效。",
     L"より省メモリな GDI パイプラインの代わりに、DirectWrite/Direct2D でワークベンチと"
     L"エディターのテキストを描画します。すぐに反映されます。"}, // SettingDirectWriteDescription
    // Activity-bar gear menu. Labels and translations follow VS Code 1.104's
    // preferences/snippets/tasks/themes contributions; UI language packs are the
    // source for the three localisations.
    {L"Keyboard Shortcuts",
     L"键盘快捷方式",
     L"鍵盤快速鍵",
     L"キーボード ショートカット"}, // KeyboardShortcuts
    {L"Snippets", L"代码片段", L"程式碼片段", L"スニペット"}, // Snippets
    {L"Tasks", L"任务", L"工作", L"タスク"}, // Tasks
    {L"Themes", L"主题", L"主題", L"テーマ"}, // Themes
    {L"File Icon Theme",
     L"文件图标主题",
     L"檔案圖示佈景主題",
     L"ファイル アイコンのテーマ"}, // FileIconTheme
    {L"Product Icon Theme",
     L"产品图标主题",
     L"產品圖示主題",
     L"製品アイコンのテーマ"}, // ProductIconTheme
    {L"Seti (Visual Studio Code)",
     L"Seti (Visual Studio Code)",
     L"Seti (Visual Studio Code)",
     L"Seti (Visual Studio Code)"}, // SetiFileIconTheme
    {L"Default", L"默认", L"預設", L"既定"}, // DefaultTheme
    {L"New Global Snippets file...",
     L"新建全局代码片段文件...",
     L"新增全域程式碼片段檔案...",
     L"新しいグローバル スニペット ファイル..."}, // NewGlobalSnippetsFile
    {L"Select Snippets File or Create Snippets",
     L"选择代码片段文件或创建代码片段",
     L"選取程式碼片段檔案或建立程式碼片段",
     L"スニペット ファイルの選択もしくはスニペットの作成"}, // SnippetsPickPlaceholder
    {L"Type snippet file name",
     L"键入代码段文件名",
     L"鍵入程式碼片段檔案名稱",
     L"スニペット ファイル名の入力"}, // SnippetFileNamePrompt
    {L"Delete", L"删除", L"刪除", L"削除"}, // Delete
    {L"Definitions",
     L"定义",
     L"定義",
     L"定義"}, // PeekDefinitions
    {L"Loading...",
     L"正在加载...",
     L"正在載入...",
     L"読み込み中..."}, // PeekLoading
    {L"Default Profile: Windows",
     L"默认配置文件：Windows",
     L"預設設定檔：Windows",
     L"既定のプロファイル: Windows"}, // SettingTerminalDefaultProfileLabel
    {L"The default terminal profile on Windows.",
     L"Windows 上默认使用的终端配置文件。",
     L"Windows 上預設使用的終端機設定檔。",
     L"Windows で既定で使用するターミナル プロファイル。"}, // SettingTerminalDefaultProfileDescription
    {L"Shell Integration: Enabled",
     L"Shell 集成：启用",
     L"Shell 整合：啟用",
     L"シェル統合: 有効"}, // SettingTerminalShellIntegrationLabel
    {L"Automatically inject shell integration scripts into the terminal.",
     L"自动将 shell 集成脚本注入终端。",
     L"自動將 Shell 整合指令碼插入終端機。",
     L"シェル統合スクリプトをターミナルに自動的に挿入します。"}, // SettingTerminalShellIntegrationDescription
    // Explorer EmptyView (emptyView.ts "No Folder Opened" + explorerViewlet.ts
    // noFolderHelp / noFolderButEditorsHelp, 1.148.0).
    {L"No Folder Opened",
     L"无打开的文件夹",
     L"沒有開啟的資料夾",
     L"フォルダーが開かれていません"}, // EmptyViewTitle
    {L"You have not yet opened a folder.\n{0}",
     L"尚未打开文件夹。\r\n{0}",
     L"尚未開啟資料夾。\r\n{0}",
     L"フォルダーはまだ開かれていません。\n{0}"}, // EmptyNoFolderHelp
    {L"You have not yet opened a folder.\n{0}\nOpening a folder will close all currently open editors. To keep them open, {1} instead.",
     L"尚未打开文件夹。\r\n{0}\r\n打开文件夹将关闭所有当前打开的编辑器。要使其保持打开状态，请改为 {1}。",
     L"尚未開啟資料夾。\r\n{0}\r\n開啟資料夾會關閉所有目前開啟的編輯器。若要讓它們保持開啟，請改為 {1}。",
     L"フォルダーはまだ開かれていません。\n{0}\nフォルダーを開くと、現在開いているすべてのエディターが閉じられます。開いたままにするには、代わりに {1} を行ってください。"}, // EmptyNoFolderEditorsHelp
    {L"Open Folder",
     L"打开文件夹",
     L"開啟資料夾",
     L"フォルダーを開く"}, // EmptyOpenFolder
    {L"add a folder",
     L"添加文件夹",
     L"新增資料夾",
     L"フォルダーの追加"}, // EmptyAddFolder
    {L"You can clone a repository locally.\n[Clone Repository](command:git.clone 'Clone a repository once the Git extension has activated')",
     L"可以在本地克隆仓库。\r\n[克隆仓库](command:git.clone '启用 Git 扩展后立即克隆仓库')",
     L"您可以在本機複製存放庫。\r\n[複製存放庫](command:git.clone '啟用 Git 擴充功能後立即複製存放庫')",
     L"リポジトリをローカルに複製できます。\n[リポジトリの複製](command:git.clone 'Git 拡張機能がアクティブになったらリポジトリを複製します')"}, // EmptyCloneRepositoryContent
    {L"To learn more about how to use Git and source control in NightCode [read our docs](https://github.com/BSOD-MEMZ/nightcode).",
     L"若要详细了解如何在 NightCode 中使用 Git 和源代码管理[参阅我们的文档](https://github.com/BSOD-MEMZ/nightcode)。",
     L"若要深入了解如何在 NightCode 中使用 Git 和原始檔控制，[請參閱我們的文件](https://github.com/BSOD-MEMZ/nightcode)。",
     L"NightCode での Git とソース管理の使用方法の詳細については、[ドキュメント](https://github.com/BSOD-MEMZ/nightcode)をご覧ください。"}, // EmptyLearnMoreContent
    {L"You can [open a folder containing a .NET project or solution](command:vscode.openFolder), or create a new .NET project.\n[Create .NET Project](command:csdevkit.addNewProject)",
     L"可以[打开包含 .NET 项目或解决方案的文件夹](command:vscode.openFolder)，或创建新的 .NET 项目。\r\n[创建 .NET 项目](command:csdevkit.addNewProject)",
     L"您可以[開啟包含 .NET 專案或解決方案的資料夾](command:vscode.openFolder)，或建立新的 .NET 專案。\r\n[建立 .NET 專案](command:csdevkit.addNewProject)",
     L".NET プロジェクトまたはソリューションを含むフォルダーを[開く](command:vscode.openFolder)か、新しい .NET プロジェクトを作成できます。\n[.NET プロジェクトの作成](command:csdevkit.addNewProject)"}, // EmptyDotnetContent
    {L"Creating a .NET project requires the .NET SDK (dotnet) and the C# DevKit extension.",
     L"创建 .NET 项目需要 .NET SDK (dotnet) 和 C# DevKit 扩展。",
     L"建立 .NET 專案需要 .NET SDK (dotnet) 和 C# DevKit 擴充功能。",
     L".NET プロジェクトを作成するには .NET SDK (dotnet) と C# DevKit 拡張機能が必要です。"}, // EmptyDotnetMissing
    {L"Project name",
     L"项目名称",
     L"專案名稱",
     L"プロジェクト名"}, // EmptyDotnetPromptName
    {L"Creating .NET project...",
     L"正在创建 .NET 项目...",
     L"正在建立 .NET 專案...",
     L".NET プロジェクトを作成しています..."}, // EmptyDotnetCreating
    {L"Could not create the .NET project.",
     L"无法创建 .NET 项目。",
     L"無法建立 .NET 專案。",
     L".NET プロジェクトを作成できませんでした。"}, // EmptyDotnetCreateFailed
    {L"Committing Changes...",
     L"正在提交更改...",
     L"正在認可變更...",
     L"変更をコミットしています..."}, // ScmCommittingChanges
    {L"Synchronizing Changes...",
     L"正在同步更改...",
     L"正在同步變更...",
     L"変更を同期しています..."}, // ScmSynchronizingChanges
    {L"Publishing Branch \"{0}\"...",
     L"正在发布分支“{0}”...",
     L"正在發佈分支「{0}」...",
     L"ブランチ \"{0}\" を発行しています..."}, // ScmPublishingBranch
    {L"Publishing Branch...",
     L"正在发布分支...",
     L"正在發佈分支...",
     L"ブランチを発行しています..."}, // ScmPublishingBranchNoName
    {L"All",
     L"全部",
     L"全部",
     L"すべて"}, // GraphRefsAll
    {L"Auto",
     L"自动",
     L"自動",
     L"自動"}, // GraphRefsAuto
    {L"{0} Items",
     L"{0} 项",
     L"{0} 項",
     L"{0} 項目"}, // GraphRefsItems
    {L"All history item references",
     L"所有历史项引用",
     L"所有歷程項目參照",
     L"すべての履歴項目参照"}, // GraphAllHistoryItemRefs
    {L"Current history item reference(s)",
     L"当前历史项引用",
     L"目前歷程項目參照",
     L"現在の履歴項目参照"}, // GraphCurrentHistoryItemRef
    {L"Select one/more history item references to view, type to filter",
     L"选择一个或多个要查看的历史项引用，键入以过滤",
     L"選取一或多個要檢視的歷程項目參照，輸入以篩選",
     L"表示する履歴項目参照を 1 つ以上選択し、入力して絞り込む"}, // GraphRefsPlaceholder
    {L"branches",
     L"分支",
     L"分支",
     L"ブランチ"}, // GraphCategoryBranches
    {L"remote branches",
     L"远程分支",
     L"遠端分支",
     L"リモート ブランチ"}, // GraphCategoryRemoteBranches
    {L"tags",
     L"标签",
     L"標籤",
     L"タグ"}, // GraphCategoryTags
    {L"View as List",
     L"以列表查看",
     L"以清單檢視",
     L"リストとして表示"}, // GraphViewAsList
    {L"View as Tree",
     L"以树状查看",
     L"以樹狀檢視",
     L"ツリーとして表示"}, // GraphViewAsTree
    {L"This repository has no remotes configured to fetch from.",
     L"此仓库未配置可用于提取的远程。",
     L"此存放庫未設定可用於擷取的遠端。",
     L"このリポジトリにはフェッチ元のリモートが構成されていません。"}, // GraphNoRemotesToFetch
    {L"Your repository has no remotes configured to push to.",
     L"您的仓库未配置可用于推送的远程。",
     L"您的存放庫未設定可用於推送的遠端。",
     L"リポジトリにはプッシュ先のリモートが構成されていません。"}, // GraphNoRemotesToPush
    {L"Your repository has no remotes configured to publish to.",
     L"您的仓库未配置可用于发布的远程。",
     L"您的存放庫未設定可用於發佈的遠端。",
     L"リポジトリには発行先のリモートが構成されていません。"}, // GraphNoRemotesToPublish
    {L"Go to Current History Item",
     L"转到当前历史记录项",
     L"移至目前的歷程記錄項目",
     L"現在の履歴項目へ移動"}, // GraphGoToCurrentItem
    {L"Repository Picker",
     L"存储库选择器",
     L"存放庫選擇器",
     L"リポジトリの選択"}, // GraphRepositoryPicker
    {L"History Item Reference Picker",
     L"历史记录项引用选择器",
     L"歷程記錄項目參考選擇器",
     L"履歴項目参照の選択"}, // GraphRefsPickerTitle
    {L"Fetch",
     L"提取",
     L"擷取",
     L"フェッチ"}, // ScmFetch
    {L"Checkout to...",
     L"签出到...",
     L"簽出至...",
     L"チェックアウト..."}, // ScmCheckoutTo
    // editor.smoothScrolling (editorOptions.ts:1595 / zh-cn / zh-tw / ja rows).
    {L"Smooth Scrolling",
     L"平滑滚动",
     L"平滑捲動",
     L"スムーズ スクロール"}, // SettingSmoothScrollingLabel
    {L"Controls whether the editor will scroll using an animation.",
     L"控制编辑器是否使用动画进行滚动。",
     L"控制編輯器是否使用動畫進行捲動。",
     L"エディターがアニメーションを使用してスクロールするかどうかを制御します。"}, // SettingSmoothScrollingDescription
    // Text Editor > Minimap (settingsLayout.ts; appended, do not insert).
    {L"Minimap",
     L"缩略图",
     L"縮圖",
     L"ミニマップ"}, // TocMinimap
    // editor.fontFamily (editorOptions.ts:6187-6191).
    {L"Font Family",
     L"字体系列",
     L"字型系列",
     L"フォント ファミリ"}, // SettingFontFamilyLabel
    {L"Controls the font family.",
     L"控制字体系列。",
     L"控制字型系列。",
     L"フォント ファミリを制御します。"}, // SettingFontFamilyDescription
    // editor.wordWrap (editorOptions.ts:6613-6641).
    {L"Word Wrap",
     L"自动换行",
     L"自動換行",
     L"折り返し"}, // SettingWordWrapLabel
    {L"Controls how lines should wrap.",
     L"控制行的换行方式。",
     L"控制行的換行方式。",
     L"行の折り返し方法を制御します。"}, // SettingWordWrapDescription
    // editor.renderWhitespace (editorOptions.ts renderWhitespace registration).
    {L"Render Whitespace",
     L"呈现空白字符",
     L"呈現空白字元",
     L"空白文字の表示"}, // SettingRenderWhitespaceLabel
    {L"Controls how the editor should render whitespace characters.",
     L"控制编辑器应如何呈现空白字符。",
     L"控制編輯器應如何呈現空白字元。",
     L"エディターで空白文字を表示する方法を制御します。"}, // SettingRenderWhitespaceDescription
    // editor.minimap.enabled (editorOptions.ts:3366-3370).
    {L"Minimap",
     L"缩略图",
     L"縮圖",
     L"ミニマップ"}, // SettingMinimapEnabledLabel
    {L"Controls whether the minimap is shown.",
     L"控制是否显示缩略图。",
     L"控制是否顯示縮圖。",
     L"ミニマップを表示するかどうかを制御します。"}, // SettingMinimapEnabledDescription
    // editor.minimap.showSlider (editorOptions.ts:3399-3404).
    {L"Show Slider",
     L"显示滑块",
     L"顯示滑桿",
     L"スライダーの表示"}, // SettingMinimapShowSliderLabel
    {L"Controls when the minimap slider is shown.",
     L"控制何时显示缩略图滑块。",
     L"控制何時顯示縮圖滑桿。",
     L"ミニマップ スライダーを表示するタイミングを制御します。"}, // SettingMinimapShowSliderDescription
    // editor.minimap.renderCharacters (editorOptions.ts:3413-3417).
    {L"Render Characters",
     L"呈现实际字符",
     L"呈現實際字元",
     L"文字を描画"}, // SettingMinimapRenderCharactersLabel
    {L"Render the actual characters on a line as opposed to color blocks.",
     L"渲染一行上的实际字符，而不是色块。",
     L"呈現一行上的實際字元，而不是色塊。",
     L"色のブロックではなく、行の実際の文字を描画します。"}, // SettingMinimapRenderCharactersDescription
    // editor.minimap.size (editorOptions.ts:3382-3392).
    {L"Size",
     L"大小",
     L"大小",
     L"サイズ"}, // SettingMinimapSizeLabel
    {L"Controls the size of the minimap.",
     L"控制缩略图的大小。",
     L"控制縮圖的大小。",
     L"ミニマップのサイズを制御します。"}, // SettingMinimapSizeDescription
    // The four folding/whitespace rows wired up from parsed-only toggles
    // (appended, do not insert). Wording verbatim from the VS Code settings.
    // editor.foldingHighlight (editorOptions.ts:6170-6173).
    {L"Folding Highlight",
     L"折叠高亮",
     L"摺疊高亮",
     L"折りたたみの強調表示"}, // SettingFoldingHighlightLabel
    {L"Controls whether the editor should highlight folded ranges.",
     L"控制编辑器是否应突出显示已折叠的区域。",
     L"控制編輯器是否應強調顯示已摺疊的區域。",
     L"エディターが折りたたまれた範囲を強調表示するかどうかを制御します。"}, // SettingFoldingHighlightDescription
    // editor.showFoldingControls (editorOptions.ts:5750-5764).
    {L"Show Folding Controls",
     L"显示折叠控件",
     L"顯示摺疊控制項",
     L"折りたたみコントロールの表示"}, // SettingShowFoldingControlsLabel
    {L"Controls when the folding controls on the gutter are shown.",
     L"控制何时在边栏上显示折叠控件。",
     L"控制何時在邊欄顯示摺疊控制項。",
     L"ガターに折りたたみコントロールを表示するタイミングを制御します。"}, // SettingShowFoldingControlsDescription
    // editor.trimAutoWhitespace (editorConfigurationSchema.ts:56-59).
    {L"Trim Auto Whitespace",
     L"移除自动插入的尾随空白",
     L"移除自動插入的尾隨空白",
     L"自動挿入された空白をトリム"}, // SettingTrimAutoWhitespaceLabel
    {L"Remove trailing auto inserted whitespace.",
     L"移除自动插入的尾随空白。",
     L"移除自動插入的尾隨空白。",
     L"自動的に挿入された末尾の空白を削除します。"}, // SettingTrimAutoWhitespaceDescription
    // editor.bracketPairColorization.enabled (editorOptions.ts:4605-4609).
    {L"Bracket Pair Colorization",
     L"括号对着色",
     L"括號對著色",
     L"かっこペアの色付け"}, // SettingBracketColorizationLabel
    {L"Controls whether bracket pair colorization is enabled or not. Use "
     L"`#workbench.colorCustomizations#` to override the bracket highlight colors.",
     L"控制是否启用括号对着色。使用 `#workbench.colorCustomizations#` 覆盖括号高亮颜色。",
     L"控制是否啟用括號對著色。使用 `#workbench.colorCustomizations#` 覆蓋括號醒目提示色彩。",
     L"かっこペアの色付けを有効にするかどうかを制御します。`#workbench.colorCustomizations#` を使用してかっこの強調表示色をオーバーライドします。"}, // SettingBracketColorizationDescription
    // The minimap context menu (contextmenu.ts _showScrollbarContextMenu).
    {L"Minimap",
     L"缩略图",
     L"縮圖",
     L"ミニマップ"}, // MinimapMenuMinimap
    {L"Render Characters",
     L"渲染字符",
     L"轉譯字元",
     L"文字を描画"}, // MinimapMenuRenderCharacters
    {L"Vertical size",
     L"垂直大小",
     L"垂直大小",
     L"縦のサイズ"}, // MinimapMenuSize
    {L"Proportional",
     L"按比例",
     L"按比例",
     L"プロポーショナル"}, // MinimapMenuSizeProportional
    {L"Fill",
     L"填充",
     L"填滿",
     L"塗りつぶし"}, // MinimapMenuSizeFill
    {L"Fit",
     L"适应",
     L"適合",
     L"合わせる"}, // MinimapMenuSizeFit
    {L"Slider",
     L"滑块",
     L"滑桿",
     L"スライダー"}, // MinimapMenuSlider
    {L"Mouse Over",
     L"鼠标悬停",
     L"滑鼠移過",
     L"マウスオーバー"}, // MinimapMenuSliderMouseOver
    {L"Always",
     L"始终",
     L"永遠",
     L"常に"}, // MinimapMenuSliderAlways
    {L"Search: %s",
     L"搜索: %s",
     L"搜尋: %s",
     L"検索: %s"}, // SearchTitleWithQuery
    {L"No Results",
     L"无结果",
     L"無結果",
     L"結果なし"}, // SearchEditorNoResults
    {L"1 result",
     L"1 个结果",
     L"1 個結果",
     L"1 件の結果"}, // SearchEditorOneResult
    {L"%d results",
     L"%d 个结果",
     L"%d 個結果",
     L"%d 件の結果"}, // SearchEditorManyResults
    {L"1 file",
     L"1 个文件",
     L"1 個檔案",
     L"1 ファイル"}, // SearchEditorOneFile
    {L"%d files",
     L"%d 个文件",
     L"%d 個檔案",
     L"%d ファイル"}, // SearchEditorManyFiles
    {L"The result set only contains a subset of all matches. Be more specific in your search to narrow down the results.",
     L"结果集仅包含全部匹配项中的一部分。请更具体地搜索以缩小结果范围。",
     L"結果集僅包含全部相符項目中的一部分。請更精確地搜尋以縮小結果範圍。",
     L"結果セットにはすべての一致のうち一部のみが含まれています。検索をより具体的にして結果を絞り込んでください。"}, // SearchEditorLimitWarning
    {L"Max Results",
     L"最大结果数",
     L"最大結果數",
     L"最大結果数"}, // SettingSearchMaxResultsLabel
    {L"Controls the maximum number of search results, this can be set to null (empty) to return unlimited results.",
     L"控制搜索结果的最大数量，将其设为 null（空）可返回无限结果。",
     L"控制搜尋結果的最大數量，將其設為 null（空白）可傳回無限結果。",
     L"検索結果の最大数を制御します。null (空) に設定すると結果を無制限に返します。"}, // SettingSearchMaxResultsDescription
};

Language g_language = Language::English;

std::wstring lowerAscii(std::wstring text) {
    for (wchar_t &c : text) c = static_cast<wchar_t>(towlower(c));
    return text;
}

// widenUtf8 is the strconv.hpp inline definition; keeping this translation
// unit self-contained (tests/run.ps1 links it standalone) while sharing the
// single implementation with the rest of the app.

std::string narrowAscii(const wchar_t *text) {
    std::string out;
    for (const wchar_t *p = text; p && *p; ++p) out.push_back(static_cast<char>(*p));
    return out;
}

std::wstring preferencePath() {
    wchar_t appData[1024]{};
    const DWORD length = GetEnvironmentVariableW(L"APPDATA", appData, 1024);
    if (length > 0 && length < 1024) {
        return std::wstring(appData) + L"\\NightCode\\locale.json";
    }
    wchar_t module[MAX_PATH]{};
    GetModuleFileNameW(nullptr, module, MAX_PATH);
    std::wstring dir(module);
    const size_t slash = dir.find_last_of(L'\\');
    if (slash != std::wstring::npos) dir.resize(slash);
    return dir + L"\\locale.json";
}

bool readPreference(std::string *out) {
    HANDLE file = CreateFileW(preferencePath().c_str(), GENERIC_READ,
                              FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    char buffer[4096];
    DWORD read = 0;
    const BOOL ok = ReadFile(file, buffer, sizeof(buffer), &read, nullptr);
    CloseHandle(file);
    if (!ok || read == 0) return false;
    out->assign(buffer, read);
    return true;
}

}  // namespace

static_assert(std::size(kStrings) == static_cast<size_t>(Str::Count),
              "kStrings must have exactly one row per Str value");

void setLanguage(Language lang) { g_language = lang; }
Language language() { return g_language; }
bool isChinese() {
    return g_language == Language::SimplifiedChinese ||
           g_language == Language::TraditionalChinese;
}
bool isJapanese() { return g_language == Language::Japanese; }
bool isCjk() { return isChinese() || isJapanese(); }

const wchar_t *T(Str id) {
    const size_t index = static_cast<size_t>(id);
    if (index >= std::size(kStrings)) return L"";
    switch (g_language) {
        case Language::SimplifiedChinese: return kStrings[index].sc;
        case Language::TraditionalChinese: return kStrings[index].tc;
        case Language::Japanese: return kStrings[index].ja;
        default: return kStrings[index].en;
    }
}

const wchar_t *TEnglish(Str id) {
    const size_t index = static_cast<size_t>(id);
    if (index >= std::size(kStrings)) return L"";
    return kStrings[index].en;
}

const wchar_t *uiFontFamily() {
    if (isChinese()) return L"Microsoft YaHei UI";
    if (isJapanese()) return L"Yu Gothic UI";
    return L"Segoe UI";
}

std::string uiFontFamilyFromStack(const std::vector<std::string> &stack) {
    if (isJapanese()) return "Yu Gothic UI";
    if (stack.empty()) {
        const std::wstring wide = uiFontFamily();
        return std::string(wide.begin(), wide.end());  // face names are ASCII
    }
    // VS Code renders the array as a CSS font-family list; the browser walks
    // it per glyph. GDI takes one face, so the display language picks the
    // index that carries the CJK entry ("Microsoft YaHei UI" for zh).
    const size_t index = isChinese() && stack.size() > 1 ? 1 : 0;
    return stack[index];
}

const wchar_t *languageTag(Language lang) {
    switch (lang) {
        case Language::SimplifiedChinese: return L"zh-cn";
        case Language::TraditionalChinese: return L"zh-tw";
        case Language::Japanese: return L"ja";
        default: return L"en";
    }
}

Language languageFromTag(const std::wstring &tag) {
    std::wstring text = lowerAscii(tag);
    for (wchar_t &c : text) {
        if (c == L'_') c = L'-';
    }
    if (text.rfind(L"zh", 0) == 0 || text == L"sc" || text == L"tc") {
        if (text == L"tc" || text.find(L"hant") != std::wstring::npos ||
            text.find(L"-tw") != std::wstring::npos ||
            text.find(L"-hk") != std::wstring::npos ||
            text.find(L"-mo") != std::wstring::npos) {
            return Language::TraditionalChinese;
        }
        return Language::SimplifiedChinese;
    }
    if (text == L"ja" || text == L"jp" || text.rfind(L"ja-", 0) == 0) {
        return Language::Japanese;
    }
    return Language::English;
}

Language languageFromLangId(unsigned short langId) {
    const unsigned primary = langId & 0x3FFu;
    if (primary == LANG_JAPANESE) return Language::Japanese;
    if (primary == LANG_CHINESE) {
        switch (SUBLANGID(langId)) {
            case SUBLANG_CHINESE_TRADITIONAL:
            case SUBLANG_CHINESE_HONGKONG:
            case SUBLANG_CHINESE_MACAU:
                return Language::TraditionalChinese;
            default:
                return Language::SimplifiedChinese;
        }
    }
    return Language::English;
}

Language detectWindowsLanguage() {
    const LANGID ui = GetUserDefaultUILanguage();
    const unsigned primary = PRIMARYLANGID(ui);
    if (primary == LANG_JAPANESE) return Language::Japanese;
    if (primary == LANG_CHINESE) {
        // A Chinese UI language has four script variants; the locale name
        // distinguishes Hant (Taiwan/Hong Kong/Macau) from Hans even when
        // the LANGID only says "Chinese".
        wchar_t locale[LOCALE_NAME_MAX_LENGTH]{};
        if (GetUserDefaultLocaleName(locale, LOCALE_NAME_MAX_LENGTH) > 0 &&
            locale[0] != 0) {
            const Language fromLocale = languageFromTag(locale);
            if (fromLocale == Language::TraditionalChinese ||
                fromLocale == Language::SimplifiedChinese) {
                return fromLocale;
            }
        }
        return languageFromLangId(static_cast<unsigned short>(ui));
    }
    return Language::English;
}

bool loadLanguagePreference(Language *out) {
    if (!out) return false;
    std::string text;
    if (!readPreference(&text)) return false;
    const Json root = Json::parse(text);
    if (!root.isObject()) return false;
    const Json *locale = root.find("locale");
    if (!locale || !locale->isString() || locale->stringValue.empty()) return false;
    *out = languageFromTag(widenUtf8(locale->stringValue));
    return true;
}

bool saveLanguagePreference(Language lang) {
    const std::wstring path = preferencePath();
    std::error_code ec;
    const std::filesystem::path filePath(path);
    if (filePath.has_parent_path()) {
        std::filesystem::create_directories(filePath.parent_path(), ec);
    }
    Json root = Json::makeObject();
    root.set("locale", Json::makeString(narrowAscii(languageTag(lang))));
    std::string text = root.dump();
    text.push_back('\n');
    HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    const BOOL ok = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written,
                              nullptr);
    CloseHandle(file);
    return ok && written == text.size();
}

Language detectStartupLanguage() {
    Language saved = Language::English;
    if (loadLanguagePreference(&saved)) return saved;
    return detectWindowsLanguage();
}

}  // namespace nc
