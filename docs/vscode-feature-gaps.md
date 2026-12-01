# VS Code 功能差距清单（1.104 基线）

这份清单回答一个问题：**和 VS Code 1.104 相比，NightCode 还缺哪些"基本编辑器就该有"的东西。**
它按用户能感知到的区域分组，每条都标了现状、差距和建议优先级。代码状态以
`docs/status.md` 和 `AGENTS.md` 的 Known limitations 为准；这里不重复已经写清楚的实现细节。

优先级：

- **P0**：没有它就不像"能日常用的编辑器"，应尽快补。
- **P1**：明显影响效率，但可以分阶段做。
- **P2**：高级能力，等前面的基础稳定后再说。
- **超出范围**：与"Windows 原生、低内存、不嵌入 Chromium"的约束冲突，暂不考虑。

## 0. 本次已经补上的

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
| Ctrl+Shift+O Go to Symbol（文件内符号） | **已有**：`textDocument/documentSymbol`（DocumentSymbol/SymbolInformation 都支持，children 已展平）→ quick input → 跳到 selectionRange.start | 没有 Outline 视图和 breadcrumbs；符号列表是平铺的，不显示嵌套层级/kind 图标 | — |
| Save All / Revert File / Save As | 已有（本次补齐） | — | — |
| Auto Save（afterDelay/onFocusChange） | 没有 | 设置 + 定时器 + 文件监听；先做 afterDelay 即可 | P1 |
| 外部修改检测（文件被别的程序改了） | 没有；再次保存会直接覆盖 | `ReadDirectoryChangesW` 或保存前 mtime 检查 + 冲突提示 | P1 |
| 编辑会话恢复（重启后恢复标签、光标、折叠） | 没有（只有 KanadeAI 聊天会话持久化） | 需要按工作区写 session JSON | P1 |
| 拖放文件到窗口 / 标签拖拽重排 / 拆分标签组 | 只能通过打开对话框；标签固定顺序；最多两组 | 标签拖拽 + 组间移动是较大的 UI 工作 | P1 |
| 最近文件、快速切换（Ctrl+Tab MRU） | Ctrl+Tab 只按数组顺序切换 | MRU 栈 | P2 |
| 文件编码 / EOL | 已有（本次补齐） | — | — |
| 文件监视下的 explorer 自动刷新 | 没有（explorer 只在打开文件夹时构建） | 目录变更通知 | P2 |

## 2. 编辑器设置与排版

VS Code 的"基本文本编辑器"体验很大一部分来自这些设置项。NightCode 目前**没有设置界面**，
大部分行为是写死的，这是最大的结构性差距之一。

| VS Code 能力 | NightCode 现状 | 差距 | 优先级 |
|---|---|---|---|
| Settings UI（Ctrl+,） / `settings.json` | 没有 | 需要设置模型、JSON 读写、设置页或至少 settings.json 编辑器 | **P1** |
| Tab size / Insert spaces / Detect indentation / Convert indentation | 状态栏固定 "Spaces: 4" | 每语言默认 + 每文件检测 + 状态栏点击切换 | **P1** |
| Trim trailing whitespace / Insert final newline / Trim final newlines | 没有 | 保存时处理，设置项控制 | P1 |
| Format on save / format on type | 没有 | 保存时调用现有 LSP formatting | P1 |
| Render whitespace / render control characters | 没有 | Scintilla 可用 `SCI_SETVIEWWS` / `SCI_SETVIEWEOL` | P2 |
| Bracket pair colorization / indent guides | 无括号着色；indent guide 颜色在主题里但未绘制 | Scintilla 的 brace highlight 可以接近，但不是 VS Code 的彩色括号 | P2 |
| Minimap | 没有 | 自绘缩略图 + 视口滑块；内存/性能要评估 | P2 |
| Sticky scroll | 没有 | 需要行高缓存和滚动锚点 | P2 |
| Breadcrumbs | 没有 | 需要符号/路径栏 | P2 |
| Folding（代码折叠） | 只有 Ctrl+K Ctrl+L 命令入口，没有折叠边栏 | Scintilla 有 folding API；需要 lexer 属性 + 边栏标记 | P1 |
| Word wrap / 列选择 / 多光标 | wrap、Ctrl+D、Ctrl+Shift+L、Alt+Shift+上下 | 缺 Alt+Click 加光标、Ctrl+Alt+上下（部分已有）、列选择模式 | P2 |
| 缩进参考线 | 没有绘制 | 可以用 `SCI_SETINDENTATIONGUIDES` | P2 |
| 行高比例设置 | `lineHeightRatio` 在 tokens 里但未应用 | Scintilla 行高限制，见 AGENTS | P2 |

## 3. 查找、替换、搜索

| VS Code 能力 | NightCode 现状 | 差距 | 优先级 |
|---|---|---|---|
| 当前文件查找/替换（正则、大小写、整词、选区、保留大小写、历史） | 已有查找/替换/跳转、全匹配高亮、`1 of N`、替换一个/全部、Scintilla 正则 | 缺 preserve case、搜索历史、Search selection、查找范围内的“在选区中查找” | P1 |
| 在文件中查找/替换（Ctrl+Shift+F） | 有工作区搜索和结果树；查询框不是真实 EDIT；模型有 include/exclude 但无 UI；没有替换 | 需要真实输入框、替换、include/exclude 控件、按文件夹分组 | **P1** |
| 搜索结果的多选/批量替换/预览 | 没有 | 需要结果模型扩展 | P2 |
| 搜索编辑器的“搜索编辑器” | 没有 | 非必要 | P2 |

## 4. 语言功能（LSP）

已有：completion（带 detail）、hover、definition/declaration/type definition/implementation/references、
rename、format document、diagnostics、HTML/XML 标签补全。缺的都是 VS Code 的日常语言能力：

| VS Code 能力 | 差距 | 优先级 |
|---|---|---|
| Code Actions / Quick Fix（灯泡、Ctrl+.） | 没有 `textDocument/codeAction` | **P1** |
| Signature Help（参数提示） | 没有 | P1 |
| Document Symbols / Outline | `textDocument/documentSymbol` 已用于 Ctrl+Shift+O；还没有 Outline 视图、breadcrumbs，列表也不显示 kind/嵌套 | P1 |
| Folding Ranges | 没有 | P1 |
| Semantic Tokens / Inlay Hints | 没有 | P2 |
| Call Hierarchy / Type Hierarchy | 没有 | P2 |
| Peek Definition / Peek References | 右键里的 Peek 目前等同 Go to Definition | P2 |
| Snippets / Emmet | 没有 | P2 |
| 多服务器并行 / 按文件缓存 diagnostics | 只保持一个语言服务器，切标签会重启 | P2 |
| 补全文档预览、kind 图标、snippet 展开 | 只显示 detail 文本 | P1 |

## 5. 工作台 / 外观

| VS Code 能力 | NightCode 现状 | 差距 | 优先级 |
|---|---|---|---|
| 主题选择器 | 只从 `themes/dark_plus.json` 加载 | 需要主题列表 + 热切换 | P1 |
| 快捷键编辑器 | 没有 | 需要 keybindings 模型和 UI | P2 |
| 扩展 / 插件 | 没有（插件架构只有文档） | 与原生/低内存目标冲突，需要单独设计 | 超出范围/后续 |
| Zen mode / 全屏 / 居中布局 | 没有 | 可以后做 | P2 |
| 面板：Problems 真实；Output/Debug Console/Ports 是占位 | 占位 | Output 可以接命令输出；Debug Console 需要调试器 | P2 |
| 编辑器标签：关闭其他/关闭右侧/固定/预览标签 | 只能逐个关闭、Ctrl+K Ctrl+W 关闭全部 | 标签右键菜单 | P1 |
| 分屏：只能两组、比例固定 50%、sash 不可拖 | 两组固定 50% | 可拖 sash、更多组 | P1 |
| 状态栏：分支、同步、错误/警告可点击 | 有文件、问题数、行列、缩进、编码、EOL、语言 | 缺少分支/同步状态；问题项不可点击 | P2 |
| 命令中心（完整版） | 静态搜索框 + 文件名 | 需要最近文件/命令建议 | P2 |
| Welcome / 空编辑器组 | 已有 | — | — |
| 通知（右下角 toast / 通知中心） | 只有状态栏消息 | 需要通知模型；不是最优先 | P2 |

## 6. 源代码管理

| VS Code 能力 | NightCode 现状 | 差距 | 优先级 |
|---|---|---|---|
| Source Control Graph | 已有（侧边栏只读） | 没有 Changes 分组、仓库选择、引用过滤、提交详情/文件列表、hover 操作、Outdated 徽章 | P1 |
| 暂存 / 取消暂存 / 提交框 / 提交 | 没有 | `git add` / `git commit` / 输入框 | **P1** |
| 更改列表与 diff 编辑器 | 模型有 `gitStatus`/`gitDiffFile`，没有 UI | 需要 diff 视图（可先做并排只读 diff） | **P1** |
| 分支操作、stash、同步、blame | 没有 | 逐个补 | P2 |
| 时间线（文件历史） | 没有 | 需要 per-file log | P2 |

## 7. 终端 / 调试 / 任务

| VS Code 能力 | NightCode 现状 | 差距 | 优先级 |
|---|---|---|---|
| 集成终端、多会话、滚动、鼠标选择、find | 已有 | — | — |
| 终端 split / shell integration / session restore / alt-screen | 没有 | 见 AGENTS 终端限制 | P2 |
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
| Diff 预览 / 逐文件接受 | 没有（Workspace Edit 直接写盘，可确认） | 需要 diff 模型 + 预览 UI | **P1** |
| 并行工具调用 / 重试 / 图片输入 | 没有 | 后端能力扩展 | P2 |
| ACP / DSH 子进程 | 没有 | 见 `docs/dsh-backend-assessment.md` | P2 |
| Ghost text 真实补全 | 仍是 deterministic mock | 需要真实 inline completion 后端 | P2 |

## 10. 建议的推进顺序

1. **Quick Open（Ctrl+P）+ Go to Symbol（Ctrl+Shift+O）**：这两个是"基本编辑器"最刺眼的缺口，
   而且复用现有命令面板/模糊匹配的成本可控。
2. **设置模型 + Settings UI（哪怕是 settings.json）+ 缩进/自动保存/trim/final newline**：
   把写死的行为变成可配置，是后面所有功能的地基。
3. **文件操作与标签管理**：新建/重命名/删除/在资源管理器中显示、关闭其他/右侧、标签拖拽。
4. **折叠 + Outline/Breadcrumbs**：同一套 documentSymbol/foldingRange 数据可以服务三个 UI。
5. **语言功能**：Code Actions、Signature Help、补全文档/图标。
6. **源代码管理**：暂存/提交/diff 视图。
7. **调试器/扩展/远程**：与"原生、低内存、不嵌入 Chromium"的硬约束冲突最大，放在最后单独设计。

## 11. 如何验证本清单

- 每补一项，在 `docs/status.md` 的 "What works" 加一行，并写清 `--demo-*` / `tests/*_test.cpp`
  的验证路径。
- UI 功能不要只看截图：优先用 `--diag` / 状态导出证明状态，截图只作辅助（见 AGENTS.md
  "How to verify UI work"）。
- 编码/EOL 这类文件边界功能，至少用 UTF-8、UTF-8 BOM、UTF-16 LE/BE、GBK 和 CRLF/CR 文件
  各跑一次打开→修改→保存→重新打开的往返。
