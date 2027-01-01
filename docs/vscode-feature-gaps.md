# VS Code 功能差距清单（1.104 基线）

这份清单回答一个问题：**和 VS Code 1.104 相比，NightCode 还缺哪些"基本编辑器就该有"的东西。**
它按用户能感知到的区域分组，每条都标了现状、差距和建议优先级。代码状态以
`docs/status.md` 和 `AGENTS.md` 的 Known limitations 为准；这里不重复已经写清楚的实现细节。

## 2026-12-25 更新（主分支 `c576939` + P0 收尾）

以下状态优先于后面的旧清单和推进顺序。验证方法及未完成项见 [交接记录](status.md)。

| 区域 | 已接入主程序 | 仍需完成 |
|---|---|---|
| 工程化与构建 | PS 5.1 兼容的构建/测试脚本、`PATH` 回退、`-Arch` 参数、`fetch-deps.ps1` SHA256 校验、MIT `LICENSE`、GitHub Actions CI | 发布打包与代码签名、拆分巨型 `src/main.cpp` |
| 文件与设置 | 工作区监视、Explorer 自动定位活动文件与刷新、设置热重载、工作区 `.vscode/settings.json` 覆盖层、编码损失确认、UTF-32 和无 BOM 宽字符、按语言设置编码 | 自动猜测无法可靠区分所有无 BOM 文件；工作区设置可视化编辑页 |
| 主题与面板 | `Default Light+` 浅色主题、`Output` 面板真实日志（时间/通道/滚动/清空） | `Debug Console` / `Ports`（依赖调试器）、快捷键可视化编辑器 |
| 导航与编辑 | Ctrl+P 后台增量索引及最近编辑器、Ctrl+R、组内 MRU、Close Saved/All 与恢复关闭标签、Alt+单击、列选择、状态栏 Git 分支/同步与可点击问题计数 | 两组以上及嵌套布局、拖拽复制、彩色括号、Sticky Scroll、Minimap 装饰 |
| 全局替换 | 行内预览、确认、逐项/逐文件替换、保留大小写、工作区搜索输入历史、脏缓冲保护、已打开文件按文件撤销 | 多选批量替换、仅打开/已修改文件筛选、跨文件统一撤销 |
| 语言服务 | Code Action 延迟解析与服务端命令、工作区编辑审批、输入格式化、LSP/缩进折叠、按文件缓存诊断波浪线 | 多服务器、语义高亮、Inlay Hints、真正的 Peek、灯泡、调用/类型层级、用户片段与转换 |
| Git | 克隆、远程管理、Stash、行级 Blame 命令、合并冲突高亮装饰与导航/解决命令、提交图分页加载（`Load More Commits`） | 冲突 CodeLens、三方合并视图、按块暂存、引用筛选 |

**下一步**：先跑通全量构建与回归验证，再推进 P1（`Default Light+`、Workspace 设置、`Output` 面板日志、拆分 `main.cpp` 等）。

## 旧清单的优先级说明

- **P0**：没有它就不像"能日常用的编辑器"，应尽快补。
- **P1**：明显影响效率，但可以分阶段做。
- **P2**：高级能力，等前面的基础稳定后再说。
- **超出范围**：与"Windows 原生、低内存、不嵌入 Chromium"的约束冲突，暂不考虑。

## 0. 本次已经补上的

P1 的本轮进度（2026-12-01，详见 `docs/status.md` 同名小节）：

| 能力 | 状态 |
|---|---|
| 设置模型 + `settings.json`（`editor.*` / `files.*` / `workbench.colorTheme` / `[language]` 覆盖，JSONC） | **已补**：`src/settings.*`，`--settings-check`，`tests/settings_test.cpp` |
| Tab size / Insert spaces / Detect indentation 状态栏菜单（含 Change Tab Display Size、Detect from Content、Convert to Spaces/Tabs、Trim Trailing Whitespace） | **已补**：状态栏可点击，`--diag` 可见每标签 `tabSize` |
| Trim trailing whitespace / Insert final newline / Trim final newlines / Format on save | **已补**：保存参与者，format-on-save 走 LSP 后再写盘 |
| Auto Save（afterDelay / onFocusChange / onWindowChange） | **已补**：timer 33 + `files.autoSaveDelay` |
| 外部修改检测 | **已补**：2 s 轮询 mtime+size；干净缓冲区静默重载，脏缓冲区询问 |
| 折叠（Folding） | **已补**：Lexilla fold 属性 + 行高宽度的字形边栏 + codicon 箭头，`Ctrl+K Ctrl+L/0/J` |
| 分屏 sash 可拖 + 比例可调 | **已补**：`--sash-check` 证明 0.5→0.8→双击回 0.5 |
| 编辑器标签右键菜单（关闭其他/右侧、固定、复制路径/相对路径、在资源管理器中显示） | **已补**：`--tab-check`；固定标签排在前面并显示 pin 图标 |
| 主题选择器 | **已补**：View → 颜色主题，三个 1.104 深色主题，`include` 链已解析，选择写入设置 |
| Code Actions / Quick Fix（`Ctrl+.`） | **已补**：`textDocument/codeAction`，带光标行诊断作为 context；结果进命令面板；`changes`/`documentChanges` 都会应用。仅 command 的动作会提示不支持 |
| 当前文件查找：preserve case / 搜索历史 / 在选区中查找 | **已补**：`Alt+P`、`Alt+Up/Down`、`Alt+L`，`--find-check` 验证 |

2026-12-03 触摸适配（详见 `docs/status.md` 的同名小节）：

| 能力 | 状态 |
|---|---|
| 触摸输入（`WM_TOUCH`） | **已补**：主窗口与每个 Scintilla 子窗口都 `RegisterTouchWindow`；`src/touch.cpp` 复刻 VS Code `src/vs/base/browser/touch.ts` 的 700 ms 长按、30 px 点击 slop、400 ms 双击窗口、−0.005 px/ms² 惯性摩擦 |
| 点按 / 双击 / 拖动 / 甩动 / 长按 / 双指缩放 | **已补**：点按回放成真实 `WM_LBUTTONDOWN`（命中测试只有一份），拖动滚编辑器和侧边栏列表，松手惯性由 timer 45 驱动，长按弹右键菜单，双指缩放走 `SCI_SETZOOM`；`--touch-check` + `tests/touch_test.cpp` |
| 聊天面板 / 终端 / Markdown 预览 / 十六进制 / 图片查看器 | **已补**：共享 `src/touchwin.*`；拖动滚动/平移 + 惯性、点按回放、终端双击选词、图片双指缩放 |
| 触摸选择文本 / 双指轻点当右键 | **部分已补**：长按/双指轻点在编辑器里选中光标下的词并打开右键菜单；没有选择手柄/拖动扩展选区 |

2026-12-12 之后补上：设置的可视化 UI（`Ctrl+,`，见 `docs/ref-settings-ui.md`）、数据型扩展市场与 Extensions 视图、Minimap、Breadcrumbs、缩进参考线、通知 toast、高对比主题。SCM（暂存/提交/diff/分支/推送）与搜索视图真实输入框 + 替换已在 2026-12-02 补上。

2026-12-20 补上：编辑器会话恢复、Explorer 新建/重命名/回收站删除、标签拖拽/跨组移动/文件拖放/预览标签、Outline 视图、Signature Help、补全文档 `completionItem/resolve` 与 snippet 展开、AI Workspace Edit 的 hunk 审核与文件检查点、五个子面板的触摸。

仍缺的高优先级：超过两个编辑组（VS Code 网格）、AI 审核的并排 diff 视图与对话回滚检查点、完整 snippet transform。

GitHub 登录：**不做 UI**。推送/拉取直接调 git，凭据由 Git Credential Manager 保管（浏览器登录 + Windows 凭据管理器）。不复用 VS Code 的 OAuth client_id（那是微软的 App），也不把 token 存进 settings.json。

上一轮已经补上的：

| 能力 | 状态 |
|---|---|
| 右键 → Toggle Line Comment / Toggle Block Comment 在无行注释语言（Plain Text、HTML、CSS、Markdown…）上崩溃 | **已修**：`lineCommentToken()` / `blockCommentOpen()` 返回 `nullptr` 时先判空，不再构造 `std::string(nullptr)`（崩溃点在 ucrtbase 的 `strlen`）。状态栏显示 "No line comment for this language"，C++ 文件会插入 `// `。 |
| 文件编码 | **已补**：打开时检测 UTF-8 BOM / UTF-16 LE/BE BOM / 合法 UTF-8 / 系统 ANSI；状态栏显示真实编码并可点击；File 菜单和状态栏提供 **Reopen with Encoding** 与 **Save with Encoding**。支持 UTF-8、UTF-8 with BOM、UTF-16 LE/BE、GBK、GB18030、Big5、Shift-JIS、EUC-KR、Windows-1252、System (ANSI)。 |
| 行尾序列 | **已补**：打开时检测 LF/CRLF/CR，状态栏显示并可点击切换（`SCI_CONVERTEOLS`，会标脏）。 |
| Save All / Revert File | **已补**：File 菜单与命令面板；Ctrl+K S 保存全部；Revert 会先确认未保存修改，再用当前编码重新读盘。 |
| 状态栏临时消息 | 4 秒后自动消失（timer 32），不再永久遮住编码/行尾项。 |
| Source Control Graph | 已从"覆盖编辑区"改为**左侧边栏**，按 VS Code `scmHistoryViewPane` 的 11 px 泳道、22 px 行高、`scmGraph.*` 配色、target/cloud 引用徽章绘制；见 `src/gitgraphview.*`。 |

## 1. 文件与编辑器基础

| VS Code 能力 | NightCode 现状 | 差距 | 优先级 |
|---|---|---|---|
| Ctrl+P Quick Open（按文件名模糊搜索） | **已有**：扫描工作区（5 000 文件上限，跳过 `.git`/`node_modules`/`build` 等），复用命令面板的模糊匹配；Go 菜单 / Ctrl+P | 无文件监视和持久索引，大仓库每次打开都重新扫描 | — |
| Ctrl+Shift+O Go to Symbol（文件内符号） | **已有**：`textDocument/documentSymbol`（DocumentSymbol/SymbolInformation 都支持，children 已展平）→ quick input → 跳到 selectionRange.start | quick input 列表仍是平铺的，不显示嵌套层级/kind 图标；Outline 与 breadcrumbs 已有 | — |
| Save All / Revert File / Save As | 已有（本次补齐） | — | — |
| Auto Save（afterDelay/onFocusChange） | **已有**（`files.autoSave` + `files.autoSaveDelay`，timer 33） | — | — |
| 外部修改检测（文件被别的程序改了） | **已有**：2 s 轮询 mtime+size；干净缓冲区自动重载，脏缓冲区询问 | 未用 `ReadDirectoryChangesW`，同尺寸同时间戳的改动可能漏检 | — |
| 编辑会话恢复（重启后恢复标签、光标、折叠） | **已有**：按工作区写 `workspaceState/workspace-<hash>.json`，恢复标签/分组/活动标签/光标/滚动/折叠/模式/编码/EOL/缩进/固定/预览和脏/未命名缓冲 | 不保存 diff/Settings 标签；仍只有两组 | — |
| 拖放文件到窗口 / 标签拖拽重排 / 拆分标签组 | **已有**：标签拖拽重排、跨两组拖动、文件拖入按目标组打开、资源管理器单击预览双击固定 | 仍只有两组；拖动到编辑器边缘不会新建组；Ctrl+拖动复制未做 | P1（组数） |
| 最近文件、快速切换（Ctrl+Tab MRU） | Ctrl+Tab 只按数组顺序切换 | MRU 栈 | P2 |
| 文件编码 / EOL | 已有（本次补齐） | — | — |
| 文件监视下的 explorer 自动刷新 | 没有（explorer 只在打开文件夹时构建） | 目录变更通知 | P2 |

## 2. 编辑器设置与排版

VS Code 的"基本文本编辑器"体验很大一部分来自这些设置项。NightCode 有 `Ctrl+,` 设置界面，
但仍有设置没有对应项、外部修改 `settings.json` 不会自动生效。

| VS Code 能力 | NightCode 现状 | 差距 | 优先级 |
|---|---|---|---|
| Settings UI（Ctrl+,） / `settings.json` | **已有**：VS Code 1.104 Settings Editor 布局、搜索、分类树、User scope、逐项真实控件；`settings.json` 由设置模型读写 | 没有 Workspace scope；外部改 `settings.json` 不自动生效，需要重启 | — |
| Tab size / Insert spaces / Detect indentation / Convert indentation | **已有**：每标签 tabSize/insertSpaces、内容检测、状态栏菜单 | 检测算法不是 VS Code 的逐字节移植（见 status.md） | — |
| Trim trailing whitespace / Insert final newline / Trim final newlines | **已有**：保存参与者，受设置控制 | — | — |
| Format on save / format on type | **format on save 已有**（保存等到 LSP 回复后再写盘）；format on type 仍无 | 语言服务器必须实现 `textDocument/formatting` | P2 |
| Render whitespace / render control characters | **部分**：`SCI_SETVIEWWS` 已用于 `renderWhitespace` | Scintilla 只能区分“全部/缩进后”，`trailing` 和 `selection` 都映射为 `SCWS_VISIBLEAFTERINDENT` | P2 |
| Bracket pair colorization / indent guides | 缩进参考线已有；**没有**彩色括号 | Scintilla 的 brace highlight 可以接近，但不是 VS Code 的彩色括号 | P2 |
| Minimap | **已有**：`minimap.ts` 比例宽度、1×2 px 字符图集、滑块拖拽和点击定位；分屏时隐藏 | `fill`/`fit`、section header、搜索/诊断装饰未做 | — |
| Sticky scroll | 没有 | 需要行高缓存和滚动锚点 | P2 |
| Breadcrumbs | **已有**：文件路径/符号栏 + 编辑器类型下拉，`breadcrumbs.enabled` 可切换 | 符号层级只来自 documentSymbol（平铺/路径）；Outline 树在 Explorer 下方 | — |
| Folding（代码折叠） | **已有**：Lexilla fold 属性、字形边栏（行高宽度）、codicon 箭头、Ctrl+K Ctrl+L/0/J | `editor.foldingStrategy` 未实现（没有 LSP foldingRange），折叠区间来自 lexer | — |
| Word wrap / 列选择 / 多光标 | wrap、Ctrl+D、Ctrl+Shift+L、Ctrl+Alt+上下、Alt+Shift+上下 | 缺 Alt+Click 加光标、列选择模式 | P2 |
| 缩进参考线 | **已有**：`SCI_SETINDENTATIONGUIDES`，颜色取主题 `editorIndentGuide.*` | — | — |
| 行高比例设置 | `lineHeightRatio` 在 tokens 里但未应用 | Scintilla 行高限制，见 AGENTS | P2 |

## 3. 查找、替换、搜索

| VS Code 能力 | NightCode 现状 | 差距 | 优先级 |
|---|---|---|---|
| 当前文件查找/替换（正则、大小写、整词、选区、保留大小写、历史） | **全部已有**：查找/替换/跳转、全匹配高亮、`1 of N`、替换一个/全部、Scintilla 正则、preserve case（Alt+P）、历史（Alt+Up/Down）、在选区中查找（Alt+L） | — | — |
| 在文件中查找/替换（Ctrl+Shift+F） | **已有**：真实查询输入框（Aa/ab/.*）、替换框（含 Replace All）、include/exclude 输入、350 ms 防抖实时搜索；替换支持正则 `$1` 与保留大小写 | 没有"替换预览"、没有按文件夹分组、没有搜索历史 | — |
| 搜索结果的多选/批量替换/预览 | 没有 | 需要结果模型扩展 | P2 |
| 搜索编辑器的“搜索编辑器” | 没有 | 非必要 | P2 |

## 4. 语言功能（LSP）

已有：completion（带 detail）、hover、definition/declaration/type definition/implementation/references、
rename、format document、diagnostics、HTML/XML 标签补全。缺的都是 VS Code 的日常语言能力：

| VS Code 能力 | 差距 | 优先级 |
|---|---|---|
| Code Actions / Quick Fix（灯泡、Ctrl+.） | **Ctrl+. 已有**：请求 + 命令面板选择 + `WorkspaceEdit` 应用 | 没有灯泡图标、没有 only 过滤、没有自动触发、仅 command 的动作不支持 | — |
| Signature Help（参数提示） | **已有**：触发字符 + Ctrl+Shift+Space、上/下切换重载、参数/签名文档；`--signature-check` | 外观用 HoverPanel 近似，不是 VS Code 的完整 controls 布局 | — |
| Document Symbols / Outline | **已有**：Ctrl+Shift+O、Breadcrumbs 和 Explorer 下方 Outline 树（22 px 行、SymbolKind 图标、折叠/展开、点击跳到 selectionRange.start）；`--lsp-check` diag | Outline 单击不需要 150 ms 防抖；双击/多选未做；Go to Symbol quick input 仍为平铺 | — |
| Folding Ranges | 没有 | P1 |
| Semantic Tokens / Inlay Hints | 没有 | P2 |
| Call Hierarchy / Type Hierarchy | 没有 | P2 |
| Peek Definition / Peek References | **Peek Definition 已有**：Alt+F12 / 右键打开内联 Peek（标题栏、文件路径、Definitions (N)、预览编辑器高亮、结果树、Esc / Enter / F4 / 点击标题与关闭按钮）；Peek References 尚未接入 | Peek References 仍为 P2 |
| Snippets / Emmet | Emmet 已实现 HTML 子集（`src/emmet.*`，Tab 展开）；LSP snippet 支持 tabstop/default/choice/mirror/variable 与 Tab/Shift+Tab | 不支持 `${var/regex/format}` 等 transformation；不支持用户 snippet 文件 | P2 |
| 多服务器并行 / 按文件缓存 diagnostics | 只保持一个语言服务器，切标签会重启 | P2 |
| 补全文档预览、kind 图标、snippet 展开 | **已有**：kind 图标、标签高亮、detail 列、`completionItem/resolve` 文档面板、snippet 展开；文档面板在条目有文档时即显示（没有 Show More 开关） | 仍只有一个语言服务器 | — |

## 5. 工作台 / 外观

| VS Code 能力 | NightCode 现状 | 差距 | 优先级 |
|---|---|---|---|
| 主题选择器 | **已有**：View → 颜色主题（dark_plus / dark_modern / dark_vs / hc_black / hc_light，含 include 链） | 没有普通浅色主题（Default Light+），没有主题预览缩略图 | — |
| 快捷键编辑器 | 没有 | 需要 keybindings 模型和 UI | P2 |
| 扩展 / 插件 | **已有数据型扩展市场**：主题 JSON、语言注册 + LSP 命令、Kanade 技能；`index.json` + 安装/禁用 | 没有任意代码插件；插件 DLL/ABI 与 helper 进程只是设计提案（`docs/plugin-architecture.md`） | 超出当前范围 |
| Zen mode / 全屏 / 居中布局 | 没有 | 可以后做 | P2 |
| 面板：Problems 真实；Output/Debug Console/Ports 是占位 | 占位 | Output 可以接命令输出；Debug Console 需要调试器 | P2 |
| 编辑器标签：关闭其他/关闭右侧/固定/预览标签 | **已有**：关闭其他/右侧/固定/复制路径/在资源管理器中显示；单击预览（斜体）、新预览原地替换、双击固定、拖拽重排/跨组、文件拖入 | 不能拖动到边缘新建组；Ctrl+拖动复制未做 | — |
| 编辑器分组 | 两个编辑组；sash 可拖、双击回 50%；标签可跨组移动 | 仍只有两个组，没有 VS Code 的可嵌套网格/行列布局 | P2 |
| 状态栏：分支、同步、错误/警告可点击 | 有文件、问题数、行列、缩进、编码、EOL、语言 | 缺少分支/同步状态；问题项不可点击 | P2 |
| 命令中心（完整版） | 静态搜索框 + 文件名 | 需要最近文件/命令建议 | P2 |
| Welcome / 空编辑器组 | 已有 | — | — |
| 通知（右下角 toast / 通知中心） | **toast 已有**（右下角、severe codicon、10/12/15 s 自动消失；`src/infobar.*`） | 没有通知中心/历史，也没有 toast 按钮和 hover 操作 | P2 |

## 6. 源代码管理

| VS Code 能力 | NightCode 现状 | 差距 | 优先级 |
|---|---|---|---|
| 多仓库 SCM 视图 | **已有**：每个仓库是默认展开的树节点（`RepositoryRenderer` 行：twisty、repo/repo-selected、粗体名称、分支/签出状态、同步/发布状态、commit、refresh、`…` 溢出、计数徽章），展开后拥有自己的输入框、Commit 按钮和分组；CHANGES 头部有 Collapse/Expand All Repositories；整棵树在 Changes 面板内滚动，Graph 保持分割。仓库状态按需加载（仅屏幕上可见的行触发 summary/detail，详情缓存上限 16 条并回收屏外仓库）。`runGit` 统一带 `GIT_OPTIONAL_LOCKS=0`，避免 `git status` 重写 `.git/index` 引起的监视器回环 | 仓库右键菜单（`scm/sourceControl`）与仓库行 `…` 只实现了 Pull/Push/Fetch/Checkout to…；没有仓库打开/关闭（`git.close`） | P2 |
| Source Control Graph | 已有（侧边栏只读），下面新增了 SCM 变更/提交区；点击提交打开多文件 diff 页（文件列表 + 逐文件 diff），悬停显示提交详情。标题栏已补齐 `SCMHistoryTitle` 工具条：仓库选择（多仓库时）、引用筛选（多选，All/Auto/分支/远程分支/标签，`git log … revs` 过滤）、转到当前项、Fetch From All Remotes、Pull/Push 当前引用、Publish Branch、刷新、溢出 `…`（尾部动作 + View as List/Tree）。图仅对活动仓库加载 | 没有列表布局的实际绘制（仅记录模式）、Auto 过滤缺 base ref（merge base）、可展开的提交文件树、行 hover 操作、Outdated 徽章 | P2 |
| 暂存 / 取消暂存 / 提交框 / 提交 | **已有**：每个展开仓库都有自己的输入框（占位符 `消息(Ctrl+Enter 在“main”提交)`，按分支名）+ Commit 按钮（禁用 0.4 透明度），逐文件与全部暂存/取消暂存，Ctrl+Enter 提交 | 输入框是普通 EDIT，没有引用补全、没有提交历史上下键 | — |
| 更改列表与 diff 编辑器 | **已有**：Staged Changes / Changes 两组 + 并排只读 diff 编辑器（行背景、词级高亮、同步滚动） | 没有忽略空白、逐文件折叠/跳转 | — |
| 分支操作、stash、同步、blame | **分支切换 / 推送 / 拉取已有**（凭据交给 Git Credential Manager） | 没有 stash、blame、冲突解决 UI | P2 |
| 时间线（文件历史） | **已有**：当前文件的 `git log --follow` 历史、提交图标、相对时间、作者、点击对比上一提交、暂存项 | 没有 workspace 时间线、固定/筛选来源、Compare Selected、分页加载 | P2 |

## 7. 终端 / 调试 / 任务

| VS Code 能力 | NightCode 现状 | 差距 | 优先级 |
|---|---|---|---|
| 集成终端、多会话、滚动、鼠标选择、find | 已有 | — | — |
| 终端颜色 / PSReadLine 补全与历史 / 全角与 emoji / 工作区目录 / Ctrl+Click 链接 | **已有**：真正的 ConPTY 控制台句柄、16/256/24-bit SGR、东亚宽字符双格、astral 符号字体回退、Ctrl+字母与修饰方向键转发、新终端从工作区启动、URL/文件路径链接 | 没有 Shell integration 的命令装饰、导航与 sticky scroll | — |
| 默认 profile + PowerShell shell integration | **已有**：`terminal.integrated.defaultProfile.windows`（自动：PowerShell 7 → Windows PowerShell → cmd → Git Bash）与 `terminal.integrated.shellIntegration.enabled`；PowerShell 5.1/7 自动注入 OSC 633 脚本，解析 cwd/命令/退出码 | cmd 与 Git Bash 暂不注入脚本 | P2 |
| 终端 split / session restore / alt-screen | 没有 | 见 AGENTS 终端限制 | P2 |
| 调试器（Run and Debug） | 没有；Run 菜单故意省略 | 需要 DAP 客户端、断点、变量、调用栈 | 超出当前范围 |
| 任务（Tasks）/ 问题匹配器 | 没有 | 可以后做 | P2 |
| 端口 / 调试控制台 | 占位 | 依赖调试器 | 超出当前范围 |

## 8. Markdown / 文档

| VS Code 能力 | NightCode 现状 | 差距 | 优先级 |
|---|---|---|---|
| Markdown Preview | 已有（标题、列表、任务、表格、图片、代码、引用、简单 HTML/数学） | 没有完整 KaTeX、远程图片、HTML 表格/脚本、任务勾选交互 | P2 |
| Markdown Editor（1.148 WYSIWYG） | 有原生 source+preview 分栏，比例固定 50% | 不是 contenteditable WYSIWYG，比例不可拖 | P2 |
| 链接点击 / 目录 / 滚动同步 | 链接可点，滚动按比例同步 | 没有大纲/TOC、没有精确 block 级同步 | P2 |

## 9. AI / KanadeAI

| VS Code 能力 | NightCode 现状 | 差距 | 优先级 |
|---|---|---|---|
| Chat / Inline Chat / 工具循环 / 模型切换 / 会话 | 已有（原生后端） | — | — |
| Diff 预览 / 逐文件接受 | **已有（Workspace Edit）**：`src/editreview.*` 生成 hunk；审核对话框逐 hunk/文件勾选并显示紧凑文本 diff；Keep 只写勾选项；Full Access 直接写；20 个文件快照的 Undo Last AI Edit | 不是并排 diff 编辑器；没有 chat 回滚/Redo 检查点 | **P1（并排视图）** |
| 并行工具调用 / 重试 / 图片输入 | 没有（每个请求的 `@` 附件只支持文本） | 后端能力扩展 | P2 |
| ACP / DSH 子进程 | 没有 | 见 `docs/dsh-backend-assessment.md` | P2 |
| Ghost text 真实补全 | 仍是 deterministic mock | 需要真实 inline completion 后端 | P2 |

## 10. 建议的推进顺序

1. ~~Quick Open（Ctrl+P）+ Go to Symbol（Ctrl+Shift+O）~~：已完成（见 `docs/status.md`）。
2. ~~设置模型 + `settings.json` + 缩进/自动保存/trim/final newline~~：已完成。Settings
   **UI**（Ctrl+, 的可视化设置页）也已补上；剩 Workspace scope 与外部修改监视。
3. **文件操作与标签管理**：~~Explorer 新建/重命名/删除~~、~~标签拖拽重排/跨组拖动/文件拖放/预览标签~~ 已完成；仍缺超过两个编辑组。
4. ~~折叠~~ + ~~Breadcrumbs~~ + ~~Outline 视图~~ 已完成；Outline 点击不加防抖、没有选择手柄。
5. **语言功能**：~~Code Actions~~、~~Signature Help~~、~~补全文档/snippet 展开~~、~~Outline~~、~~折叠~~ 已完成；剩 Semantic Tokens/Inlay Hints/Call Hierarchy、LSP foldingRanges、snippet transform。
6. **源代码管理**：暂存/提交/diff/多文件 commit diff/文件时间线已补上；仍缺 ref 过滤、stash、blame、冲突 UI、workspace 时间线。
7. **调试器/远程/代码插件**：与"原生、低内存、不嵌入 Chromium"的硬约束冲突最大，放在最后单独设计。
8. ~~AI diff 审核~~：Workspace Edit 现在有 hunk 审核 + 文本 diff 预览 + 文件检查点；仍缺并排 diff 编辑器和 chat 回滚。
9. ~~搜索视图的真实输入框 + 替换 + include/exclude UI~~：已完成；剩替换预览和搜索历史。

## 11. 如何验证本清单

- 每补一项，在 `docs/status.md` 的 "What works" 加一行，并写清 `--demo-*` / `tests/*_test.cpp`
  的验证路径。
- UI 功能不要只看截图：优先用 `--diag` / 状态导出证明状态，截图只作辅助（见 AGENTS.md
  "How to verify UI work"）。
- 编码/EOL 这类文件边界功能，至少用 UTF-8、UTF-8 BOM、UTF-16 LE/BE、GBK 和 CRLF/CR 文件
  各跑一次打开→修改→保存→重新打开的往返。
