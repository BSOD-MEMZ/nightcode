# KanadeAI 原生后端（C++ 重写 DSH 核心循环）

> 状态：**已接入真模型**。聊天侧栏和 `Ctrl+I` 内联聊天不再返回 mock 文本；它们通过
> `src/ai.cpp` 直接调用 DeepSeek 的 OpenAI 兼容流式接口，并在同一进程的 worker 线程里
> 运行工具循环。没有 Node、没有 Electron、没有 ACP 子进程。

这份文档说明接缝、配置、工具、权限和验证方式；`docs/dsh-backend-assessment.md` 是动手前的
评估，结论仍然是“重写 loop，不移植 100 多个 Cordis 包”。

## 1. 现在真实可用的部分

| 能力 | 实现 | 验证 |
|---|---|---|
| 真模型、真流式（SSE） | `HttpStream` + `SseParser`；三种传输：Chat Completions / Responses / Anthropic | `--ai-check` |
| 多步工具循环 | `AiSession::Impl::run`：模型 → tool_calls → 执行 → 结果回填 → 再请求 | `--ai-check-tools` |
| 工作区工具 | `read_file` / `list_dir` / `grep` / `glob` / `read_image` / `edit_file` / `write_file` / `apply_patch` / `run_command` / `get_diagnostics` | `tests/ai_test.cpp` |
| 会话状态与交互 | `todo_write`（清单，渲染为任务列表）、`ask_user_question`（选项变成对话框按钮） | `tests/ai_test.cpp` |
| 后台作业 | `run_command` 的 `run_in_background` + `job_output` / `job_list` / `job_kill` | `tests/ai_test.cpp` |
| 持久终端 | `terminal_open` / `terminal_send` / `terminal_read` / `terminal_signal` / `terminal_close` / `terminal_list`（复用 `Terminal` 的 ConPTY） | `tests/ai_test.cpp` |
| 网络 | `web_search`（DeepSeek 的 Anthropic 兼容 `web_search_20250305`）与 `web_fetch`（WinHTTP GET，HTML 转文本） | 手工 + `--ai-check-tools` |

| 编辑器内编辑 | `edit_file` 先写盘，再通过 `kAiWriteDocMessage` 替换已打开的 Scintilla 缓冲（保留 undo、恢复光标） | `--ai-edit` |
| 侧栏聊天 | `ChatPanel` 订阅 `kAiEventMessage`，渲染流式文本、工具行、Stop | `--ai-chat` + `--diag` |
| 内联聊天 | `InlineChat` 无工具模式；Accept 把回答（去围栏）插入/替换选区 | `--ai-inline` / `--ai-inline-apply` |
| 模型/供应商 | 模型对话框：DeepSeek、Claude、OpenAI、GLM、Kimi、自定义；每个供应商可设 base URL、key、model、reasoning effort | `--models-dialog`、`--models-check` |
| 权限模式 | **仅查看** / **工作区修改（逐次确认）** / **完全权限（不确认）** | `--ai-edit`（Agent/Full）、手工 |
| 会话持久化 | `%APPDATA%\NightCode\sessions\*.json`（沙箱下回退到 `build\sessions\`），启动恢复最近一次 | `--ai-chat` 后重启 + `--diag` |
| @ 文件附件 | 输入 `@` 打开工作区文件选择器；选中后把文件内容放进请求的 `<attachments>` | `--mention-check`、`--mention-insert-check` |
| 上下文修剪 | 超过约 400 K 字符时裁剪旧工具结果/长消息 | 代码 |

当前 DeepSeek 模型是 `deepseek-v4-pro` 和 `deepseek-flash`（旧的 `deepseek-chat` /
`deepseek-reasoner` 已退役；如果旧配置里还有它们，加载时会映射到 `deepseek-v4-pro`）。
系统提示会按 DSH `dsh-agent-instructions` 的方式加载项目记忆：从 `.git` 标记找到项目根，
再按“宽泛 → 具体”收集根目录到当前工作目录每一级的 `AGENTS.md` / `CLAUDE.md`，以及
`AGENTS.local.md` / `CLAUDE.local.md` overlay；同一段内容去重，总预算 64 KB，超预算时先丢
宽泛文件、再截断最具体的文件，最后以 `<system-reminder>` 注入。每次 turn 都重新读取，所以
用户改完 AGENTS.md 不用重启。它不会覆盖 system prompt 或用户的直接指令。
人设写在 `prompts/kanade.md`（运行时读取，可自行编辑；加载顺序与边界见
`docs/kanade-persona-prompt.md`）。提示词文件不包含工具协议，工作区/工具/审批规则由
`buildSystemPrompt()` 动态追加。提示词还包含 NightCode 环境说明和一组“去 AI 味”规则
（不客套开场、不复述问题、不用模板过渡词、不总结收尾等）；用户消息的 `<context>` 会注入
当前时间、活动文件和选区，内联聊天同样带 `<context>`。

## 2. 与 DSH 的对应关系

没有复制 DSH 代码，也没有引入它的运行时；下面这些包是设计参考：

| DSH 包 | 这里对应的部分 |
|---|---|
| `dsh-agent-loop` | `AiSession::Impl::run`：一步一个流式请求，工具结果追加后继续，直到无工具调用；可取消；保留已流出的文本 |
| `dsh-agent-instructions` / `dsh-system-prompt` | `buildSystemPrompt()`：角色、环境、工具规则、语言、危险操作约束 |
| `dsh-tool-fs` / `dsh-tool-fs-search` / `dsh-tool-str-replace-editor` | `read_file` / `list_dir` / `grep` / `glob` / `read_image` / `edit_file` / `write_file` / `apply_patch` |
| `dsh-tool-bash` / `dsh-tool-pwsh` | `run_command`（`cmd.exe /c`，job object 杀进程树，超时/取消），以及 `run_in_background` |
| `dsh-tool-jobs` | `job_output` / `job_list` / `job_kill`（后台作业注册表，`TerminateJobObject` 杀整棵树） |
| `dsh-tool-terminal` | `terminal_*` 六个工具，复用 `src/terminal.cpp` 的 ConPTY 与 `VtScreen` |
| `dsh-tool-todo` | `todo_write`：`src/todolist.cpp` 的清单模型 + `AiEventKind::Todo` 渲染成任务列表 |
| `dsh-tool-ask-user` | `ask_user_question`：`AiHost::askChoice` → `kAiAskMessage` → 选项作为对话框按钮 |
| `dsh-tool-web` / `dsh-web-search-deepseek` / `dsh-web-fetch-http` | `web_search` / `web_fetch`（固定 DeepSeek 搜索端点，`DEEPSEEK_SEARCH_BASE_URL` 可覆盖） |
| `dsh-tool-*` 的审批流水线 | `AiHost::confirm`：写文件、打补丁、跑命令、开/发/停终端必须由用户批准 |

| `dsh-compaction-*` | `compactHistory()`：裁剪旧工具结果和超长消息（比 DSH 简化） |
| `dsh-session-persistence` | `ChatPanel::saveSession()` / `loadSessionFile()`：每轮结束写 JSON，启动恢复最近会话（不含 DSH 的日志/projection） |

## 3. 接缝与线程

```
ChatPanel / InlineChat (UI thread)
        │  prompt() / cancel() / poll()
        ▼
AiSession (worker std::thread)
        │  WinHTTP + SseParser
        ▼
DeepSeek /chat/completions  ──►  AiEvent{Text,Reasoning,ToolStart,ToolEnd,Done,Error}
        │
        │  工具需要编辑器或用户时：
        ▼
SendMessageW(g_main, kAiReadDocMessage / kAiWriteDocMessage / kAiDiagMessage / kAiConfirmMessage / kAiAskMessage)
        │
        ▼
main.cpp 的 UI 线程处理：Scintilla 读写、VS Code 对话框、clangd 诊断
```

- 所有 Scintilla 访问都在 UI 线程。worker 只发同步 `SendMessage` 或往事件队列里
  `PostMessage`。
- `EditorAiHost` 在 `wWinMain` 里 `new`，故意不释放：它必须比聊天窗口和 worker 活得久。
- 取消会 `WinHttpCloseHandle` 中断阻塞读；`run_command` 的等待循环每 200 ms 检查取消，
  命中后 `TerminateJobObject`。

## 4. 配置

主配置是 `%APPDATA%\NightCode\models.json`（沙箱/只读安装目录下回退到
`<exe>\models.json`），由 **模型对话框**（聊天模型菜单 → Manage Models…）读写：

```json
{
  "version": 1,
  "active": "deepseek",
  "providers": [
    {
      "id": "deepseek",
      "label": "DeepSeek",
      "kind": "deepseek",
      "wire": "chat",
      "baseUrl": "https://api.deepseek.com",
      "apiKey": "sk-...",
      "model": "deepseek-v4-pro",
      "effort": "high",
      "maxTokens": 8192,
      "maxSteps": 24
    }
  ]
}
```

内置模板（`AiProviderPreset`）：

| 模板 | wire | base URL | 预置模型 | effort |
|---|---|---|---|---|
| DeepSeek | `chat` | `https://api.deepseek.com` | `deepseek-v4-pro`, `deepseek-flash` | low / high / max |
| Claude | `anthropic` | `https://api.anthropic.com` | `claude-opus-5`, `claude-sonnet-5`, `claude-fable-5` | low / medium / high / max |
| OpenAI | `responses` | `https://api.openai.com/v1` | `gpt-6.2-astra`, `gpt-6-sol` | none / low / medium / high / xhigh / max |
| 智谱 GLM | `chat` | `https://open.bigmodel.cn/api/paas/v4` | `glm-5` | low / high / max |
| Kimi | `chat` | `https://api.moonshot.cn/v1` | `kimi-k3`, `kimi-k3.1-pro` | low / high / max |
| Custom | `chat` | 用户填写 | 用户填写 | none / low / medium / high / xhigh / max |

- `wire` 决定请求协议：OpenAI Chat Completions、OpenAI Responses、Anthropic Messages。
  三者都实现了流式文本、reasoning 和工具调用。
- 模型对话框的 effort 按钮只列出当前供应商支持的等级；请求时按协议映射：
  DeepSeek `reasoning_effort` + `thinking`；OpenAI `reasoning.effort`；
  Anthropic `thinking: {type:"adaptive"}` + `output_config.effort`；
  GLM `enable_thinking` + `reasoning_effort`；Kimi 顶层 `reasoning_effort`。
- 旧版 `%APPDATA%\NightCode\ai.json` 只在首次运行、`models.json` 不存在时作为 DeepSeek
  的 key/base 来源；旧模型名 `deepseek-chat` / `deepseek-reasoner` 会映射到
  `deepseek-v4-pro`。
- DeepSeek 的 key 仍可从 `$DSH_HOME/.credentials.yaml` 读取；其他供应商从
  `ANTHROPIC_API_KEY` / `OPENAI_API_KEY` / `ZHIPU_API_KEY` / `MOONSHOT_API_KEY` 读取。
- 环境变量 `KANADEAI_API_KEY` / `KANADEAI_BASE_URL` / `KANADEAI_MODEL` /
  `KANADEAI_EFFORT` / `KANADEAI_WIRE` / `KANADEAI_KIND` 会覆盖当前 provider，供测试使用。
- 密钥只进请求头，不写日志、不写 `--ai-check` 输出。

## 5. 工具与权限

| 工具 | 参数 | 仅查看 | 工作区修改 | 完全权限 |
|---|---|---|---|---|
| `read_file` | `path`, `start_line?`, `end_line?` | 允许 | 允许 | 允许 |
| `list_dir` | `path?` | 允许 | 允许 | 允许 |
| `grep` | `pattern`, `path?`, `ignore_case?`, `max_results?` | 允许 | 允许 | 允许 |
| `glob` | `pattern`, `path?` | 允许 | 允许 | 允许 |
| `read_image` | `path` | 允许 | 允许 | 允许 |
| `get_diagnostics` | `path?` | 允许 | 允许 | 允许 |
| `todo_write` | `todos[]` | 允许 | 允许 | 允许 |
| `ask_user_question` | `questions[]`（每项可带 `options[].label` / `options[].description`、`multi_select`） | 允许 | 允许 | 允许 |
| `job_output` / `job_list` | `job_id`, `wait_ms?` | 允许 | 允许 | 允许 |
| `web_fetch` | `url` | 允许 | 允许 | 允许 |
| `web_search` | `queries[]` | 允许 | 允许 | 允许 |
| `edit_file` | `path`, `old_string`, `new_string`, `replace_all?` | 拒绝 | 每次确认 | 直接执行 |
| `write_file` | `path`, `content` | 拒绝 | 每次确认 | 直接执行 |
| `apply_patch` | `input` | 拒绝 | 每次确认 | 直接执行 |
| `run_command` | `command`, `timeout_ms?`, `run_in_background?` | 拒绝 | 每次确认 | 直接执行 |
| `job_kill` | `job_id?` | 拒绝 | 每次确认 | 直接执行 |
| `terminal_open` / `terminal_send` / `terminal_signal` / `terminal_close` | 见 schema | 拒绝 | 每次确认 | 直接执行 |
| `terminal_read` / `terminal_list` | 见 schema | 允许 | 允许 | 允许 |

- 路径相对工作区根（打开文件夹优先，否则是当前文件目录）。`weakly_canonical` 之后必须
  仍在根内，`..` 逃逸会被拒绝。`glob` 的 `pattern` 里的字面前缀（如 `src/app/**`）也走同一道
  围栏，所以 `../*` 这种模式会被拒绝而不是走出工作区。
- `edit_file` 要求 `old_string` 唯一；文件是 CRLF、模型写 LF 时会自动尝试 CRLF 形式。
- `apply_patch` 的方言是 `*** Begin Patch` / `*** Add File:` / `*** Update File:` /
  `*** Move to:` / `*** Delete File:` / `*** End Patch`。**整个补丁先校验再执行**：语法、
  每一处 hunk 唯一匹配、缺失文件都会在写盘前拒绝，被拒绝的补丁一个字节都不改；开始执行后
  按顺序进行，遇到第一个失败就停，不回滚。解析器是纯模块 `src/applypatch.cpp`，
  `tests/applypatch_test.cpp` 用内存文件系统覆盖这些承诺。
- `read_file`/`edit_file`/`apply_patch` 优先读已打开的编辑器缓冲，所以模型看到的是用户眼前的
  内容；写回时同时写盘、更新缓冲并 `SCI_SAVEPOINT`（标签变干净，undo 仍可用）。
- `run_command` 的 `cwd` 是工作区根，先 `chcp 65001` 再执行，stdout/stderr 合并，
  输出截断到 60 KB，默认 120 秒超时，超时/取消杀整棵进程树。`run_in_background` 走同一个
  管道和 job object，但不等待；`job_output` 只返回上次读取之后的新输出，`job_kill` 用
  `TerminateJobObject` 杀掉整棵树。
- 持久终端复用 `src/terminal.cpp` 的 ConPTY：`terminal_send` 默认补 Enter 并等待输出静默
  （DSH 的同样的判据），`terminal_read` 只读不写，`terminal_signal` 目前只支持 Ctrl+C
  （Windows 控制台没有真正的信号通道），`terminal_close` 通过 kill-on-close job 收掉整棵树。
- `todo_write` 是会话状态：最近一次的清单存在 `ai.cpp` 的 `g_latestTodoMarkdown`，并通过
  `AiEventKind::Todo` 在聊天记录里渲染成任务列表。部署不允许并行，所以同时最多一个
  `in_progress`（DSH 的 `allowParallelInProgress: false` 分支）。
- `ask_user_question` 的 `options` 变成对话框里的复选/单选行（复选框、label、灰色
  `description`）；`multi_select: true` 时可以勾多项，点 OK 提交，工具结果里每项用逗号
  连成 `Answers: a, c`。单选时点一行就直接选中（和 VS Code 的 quick pick 一样）。
  没有 `options` 时退化成确认框；没有宿主时返回“未回答”，不报错，让无界面运行继续。
- **DSH 的 `timed` 模式没有实现**：它的语义是“超时后问题仍然可以回答”，需要把未答的
  问题留在会话事件流里、下一轮再收答案。NightCode 的工具调用是同步的、没有会话事件
  重放，硬做一个“超时自动选第一项”会改变语义，所以这里不假装支持。
- `web_search` 用 DeepSeek 的 Anthropic 兼容端点 + 原生 `web_search_20250305` server tool
  （`dsh-web-search-deepseek` 的做法），默认 `https://api.deepseek.com/anthropic/v1`，
  可用 `DEEPSEEK_SEARCH_BASE_URL` 覆盖；`web_fetch` 是 WinHTTP GET，跟随重定向，HTML 会被
  抽成纯文本。两者都和 DSH 一样被声明为**外部、不可信数据**，系统提示要求引用 Markdown 链接。
- 工具输出统一截断到 60 KB，避免一次 `read_file` 撑爆上下文。`read_image` 的图片不进
  transcript：它以 base64 挂在对应 tool result 上，按 Chat / Responses / Anthropic 各自的
  图片块格式发送，超过 8 MB 或格式不认识时直接报错。

## 6. 模式与附件

- **仅查看（View Only）**：只读工具；写/执行/命令行工具返回错误并提示切换模式。
- **工作区修改（Workspace Edit）**：全部工具；`edit_file`/`write_file`/`apply_patch`/
  `run_command`/`job_kill`/终端会话管理每次弹 VS Code 对话框确认。
- **完全权限（Full Access）**：全部工具，不确认；只在信任任务时使用。
- 模型选择器直接切换 provider/model；模型对话框可新增/删除供应商并设置 effort。
- 在输入框输入 `@` 会打开工作区文件选择器：继续输入过滤，↑/↓ 选择，Enter/Tab 插入
  `@path`（含空格时用 `@"path"`）。发送时这些文件内容会以 `<attachments>` 块附在请求前，
  单个文件截断到 24 KB，最多 5 个。

## 7. 验证

```powershell
.\build.ps1
.\tests\run.ps1                      # 单元测试（SSE、编辑语义、工具、路径逃逸、
                                     # apply_patch 方言、glob 规则、todo 清单、终端）

.\build\NightCode.exe --ai-check     # 真 API，流式 "pong"，写 build\ai-check.txt
.\build\NightCode.exe --ai-check-tools
                                     # 真 API + read_file 工具循环，退出码 3 表示没走工具

.\build\NightCode.exe --ai-chat      # 打开侧栏真实问答，Done 后写 diag 并退出
.\build\NightCode.exe --ai-inline    # 内联聊天真实生成，Done 后写 diag 并退出
.\build\NightCode.exe --ai-inline-apply
                                     # 打开一个缓冲区并执行 Accept，写 build\ai-inline-result.txt
.\build\NightCode.exe --ai-edit      # 真模型 edit_file 修改一个已打开的缓冲区，
                                     # 写 build\ai-edit-result.txt 后退出

.\build\NightCode.exe --models-dialog  # 打开模型对话框（截图/手工验收）
.\build\NightCode.exe --models-check   # 保存并重新读取 models.json，写 build\models-check.txt
.\build\NightCode.exe --sash-check     # 模拟拖动 explorer/chat 分割条，写 build\sash-check.txt
.\build\NightCode.exe --mention-check  # 输入 @ai 后检查文件选择器，写 build\mention-check.txt
.\build\NightCode.exe --mention-insert-check
                                       # 选中 @src/ai.hpp 并检查 <attachments> 请求

# 三种传输都可以拿 DeepSeek 的 key 实测（DeepSeek 同时提供三种协议）：
$env:KANADEAI_WIRE='responses';      .\build\NightCode.exe --ai-check-tools
$env:KANADEAI_WIRE='anthropic'; $env:KANADEAI_BASE_URL='https://api.deepseek.com/anthropic'
.\build\NightCode.exe --ai-check-tools
Remove-Item Env:KANADEAI_WIRE, Env:KANADEAI_BASE_URL

# 加 --ai-hold 会保留窗口 30 秒，方便截图或外部探针检查；计时器 23 随后退出。
.\build\NightCode.exe --ai-chat --ai-hold
```

会话恢复的手工验收：跑一次 `--ai-chat`，再启动 `--diag`，5 秒后
`build\nightcode-diag.txt` 里的 `chat ... messages=` 和 `ai_history=` 应大于 0。
沙箱下会话写在 `build\sessions\`（AppData 不可写时的回退），正常安装写在
`%APPDATA%\NightCode\sessions\`。

`--ai-edit` 的判定：`build\ai-edit-demo.txt` 和 `build\ai-edit-result.txt` 都必须是
`alpha / BETA / gamma`，说明模型 → 工具 → 磁盘 → Scintilla 缓冲这条链是通的。

`--diag` 里的 `chat ...` 行新增 `ai_ready`、`ai_busy`、`ai_history`、`last_len`、
`last_tools`，分别证明密钥已加载、turn 已结束、后端历史长度、回答非空、工具行数量。

## 8. 已知限制（不要假装可用）

- **没有 ACP**，不会连接或启动 `dsh --profile acp`；DSH 升级与这里无关。
- **没有并行工具调用**：模型给出的 tool_calls 串行执行。
- **diff 审核仍不是 VS Code 的并排 diff 视图**：Workspace Edit 的文件工具会先在内存中生成
  `EditReview`，用模态审核对话框按 hunk 勾选并显示紧凑文本 diff；Keep 只写勾选的 hunk。
  Full Access 直接写入。文件检查点只有最近 20 次的 Undo Last AI Edit（恢复文件内容或删除
  新建文件），没有对话回滚、Redo 或 VS Code 的 checkpoint 条。
- **`web_search` 只实现了 DeepSeek 一家**：DSH 有 `ctx.web` 的 provider seam（可换
  Tavily/Brave 等），这里固定为 DeepSeek 的 Anthropic 兼容端点；换供应商要改
  `toolWebSearch()`。`web_fetch` 只做 GET，不支持 POST、认证头或自定义 UA。
- **终端工具是 ConPTY，不是 POSIX PTY**：`terminal_signal` 只有 Ctrl+C，没有 SIGTERM/
  SIGKILL 语义；`terminal_open` 只起 `cmd.exe`（或用 `command` 指定），没有 profile 概念。
- **`ask_user_question` 没有 DSH 的 `timed` 模式**：`multi_select` 和每个选项的
  `description` 已经实现（对话框里是可勾选的行，见 §5），但“超时后仍可回答”需要非阻塞的
  问题队列和会话事件重放，NightCode 的工具循环是同步的，所以不做半套。
- **工作区修改模式是模态审核**：文件编辑走 hunk 审核对话框，命令仍单独确认；没有“本工作区
  始终允许”。完全权限模式不弹确认。
- **非 DeepSeek 供应商没有真实 key 实测**：Claude / OpenAI / GLM / Kimi 的请求体、
  认证头和流事件按各自官方文档实现，并用 DeepSeek 的 Responses/Anthropic 兼容端点验证了
  同一套传输代码；但 Claude/OpenAI 的真实账号、模型名和思考签名仍需要一次真机验证。
- **每个模板只保留一个 provider 配置**（自定义也是一个入口）；需要多个同类账号时要改
  `models.json` 或先删再加。
- **OpenAI Responses 的 reasoning item 没有回放**：工具循环会重新提交 assistant 文本与
  function_call，但不会提交加密的 reasoning item；如果真实 OpenAI 账号因此报 400，
  把 effort 设为 `none` 可绕过（Anthropic 的 thinking signature 已保存并回放）。
- **@ 附件只支持文本**：每个文件截断 24 KB、最多 5 个；没有图片/PDF。
- **会话没有数据库**：每轮结束写一个 JSON；启动恢复最近一次，历史菜单按文件列出；
  没有跨设备同步，也不会重放 DSH 的 session log/projection。
- **UTF-8 假设**：非 UTF-8 文本可能变成替换字符；尚未做代码页转换。
- **reasoning 不显示**：reasoning 只用来点亮 "Thinking"；没有展开/折叠的思维链视图。
- **没有重试**：401/429/网络错误直接显示在回答里；用户可点 Regenerate。
- **Ghost text 仍是 mock**：它不在这次后端接入范围内。
- **InlineChat 的 Accept 不做 diff**：只把第一段围栏内容替换选区；没有多段补丁。
- **人设提示词是外部文件**：`prompts/kanade.md`（`%APPDATA%` 可覆盖），修改后下一轮生效；
  如果文件缺失会退回一句最小提示，不会崩溃。
- **没有 emoji/颜文字**：提示词明确禁止；如果模型仍然输出，属于模型行为，不是 UI 过滤。
- 模型请求期间关闭窗口会取消请求；`run_command` 也会被终止（200 ms 轮询）。
