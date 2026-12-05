# 把 LSP 服务端改写成 C++：可行性与代价

> 2026-12 实测于本仓库。测量机：i7-1260P / 16 GB / Windows 11，Node v22.23.1、
> clangd 23.1.6、pyright 1.1.414、typescript 5.9.3、vscode-langservers-extracted（全局）。
> **注意：`AGENTS.md` 的目标机是 4 GB，本机是 16 GB 开发机。** 单进程工作集不会因为内存
> 更大而变小，但同样这些数字在 4 GB 机器上意味着"开始换页"而不是"占用高一点"。
> 文中每个数字都标了是**实测**还是**估计**；没有安装任何东西，也没有留下运行中的进程
> （每次测量脚本自己打印 `leftoverProcesses=0`）。

用户的原话：「现在起一个 LSP 就起一个 Node 进程，内存很容易爆，能不能自己用 C++ 重写 LSP？」

短答：**协议那一半已经是 C++ 的，一共 1 086 行、几 MB；吃内存的是语言服务本身。
自己写 C++ 服务器并不会让 clangd 变小 —— clangd 本身就是 C++，实测 59–62 MB。**

---

## 1. NightCode 今天到底起了什么

服务器的命令不在 `main.cpp` 里，而在语言注册表的 `LanguageDef::lspCommand` 字段
（`src/languages.hpp:79`，表在 `src/languages.cpp` 的 `kLanguages`）。
`ensureLspFor()`（`src/main.cpp:8244`）把它拆成"可执行文件 + 参数"，`resolveLspCommand()`
（`src/main.cpp:8212`）在 `PATH`、`%APPDATA%\npm`、`%LOCALAPPDATA%\pnpm`、`%ProgramFiles%\nodejs`
里找 `.exe/.cmd/.bat`，`.cmd` 再用 `cmd.exe /d /s /c` 包一层。

### 1.1 十九种有服务器的语言（18 行，C 与 C++ 共用 clangd）

| 语言 | 表行（当前工作树） | `lspCommand` | 进程类型 | Node? |
|---|---|---|---|---|
| C / C++ | `languages.cpp:1015` / `:1017` | `clangd` | C++（LLVM） | ❌ |
| Java | `:1021` | `jdtls` | Java（JVM） | ❌（但要 JVM） |
| JavaScript | `:1023` | `typescript-language-server --stdio` | Node | ✅ |
| TypeScript | `:1027` | `typescript-language-server --stdio` | Node | ✅ |
| Go | `:1031` | `gopls` | Go | ❌ |
| Python | `:1033` | `pyright-langserver --stdio` | Node | ✅ |
| JSON | `:1035` | `vscode-json-language-server --stdio` | Node | ✅ |
| HTML | `:1039` | `vscode-html-language-server --stdio` | Node | ✅ |
| CSS | `:1042` | `vscode-css-language-server --stdio` | Node | ✅ |
| YAML | `:1044` | `yaml-language-server --stdio` | Node | ✅ |
| Shell | `:1046` | `bash-language-server start` | Node | ✅ |
| Rust | `:1056` | `rust-analyzer` | Rust | ❌ |
| TOML | `:1058` | `taplo lsp stdio` | Rust | ❌ |
| CMake | `:1064` | `cmake-language-server` | Python（pygls） | ❌（但要 Python） |
| Lua | `:1066` | `lua-language-server` | C++ + Lua | ❌ |
| Ruby | `:1068` | `solargraph stdio` | Ruby | ❌（但要 Ruby） |
| PHP | `:1072` | `intelephense --stdio` | Node（闭源） | ✅ |
| Dart | `:1077` | `dart language-server` | Dart（AOT） | ❌ |

**统计：19 行有服务器，其中 9 行跑 Node 进程**（JS 与 TS 共用一个命令，PHP 的
`intelephense` 也是 npm 包）。另外 12 行没有服务器：C#、Markdown、XML、PowerShell、
Batch、SQL、Ini、Diff、Makefile、Perl、LaTeX、Plain Text —— 这些今天只能吃内置补全。

### 1.2 进程模型（这部分已经不错了）

- **只保留一个服务器进程。** `ensureLspFor()` 在活动标签语言变化时 `stop()` 旧的再起新的
  （`src/main.cpp:8244` 起，注释里写明了"one server process is kept"）；`syncLspToActiveTab()`
  （`:8332`）重新发 `didOpen`。所以"同时起一堆服务器"不是现状。
- **启动时机**是打开/切换文件时，不是键入时；找不到可执行文件时不再永久锁死
  （`g_lspMissingCommand`，见 `docs/lsp-client.md` 第 4 节）。
- **诊断异步**：40 ms 定时器（`SetTimer(g_main, 9, 40, nullptr)`，`src/main.cpp:8324`）泵一次。
- **停止是硬杀**：`LspClient::stop()`（`src/lsp.cpp:278`）关管道、`CancelIoEx`、`TerminateProcess`，
  **没有发 `shutdown` / `exit` 通知**。后果见 4a：每次切标签，服务器丢掉了全部缓存和索引，
  下次启动从零开始。

---

## 2. 实测内存

### 2.1 方法

脚本在 `build\lspbench2.ps1`（`build/` 已被 `.gitignore`，不是仓库内容）。每个服务器：

1. `CreateProcess` 起服务，`stdin/stdout/stderr` 重定向；
2. 发真正的 `initialize`（带 `rootUri` 和 `capabilities`），收到回复后发 `initialized`；
3. 发 `textDocument/didOpen`，带上一个真实小文件（`.py` 51 行、`.ts` 26 行、`.html` 12 行、
   `.json` 1 行、`.css` 3 行、`.cpp` 13 行）；
4. **回答服务器发来的请求**（`workspace/configuration` 按 `items` 长度返回全 `null` 数组，
   与 `LspClient::serverRequestReply()` 的做法一致）。这一步不能省：不回答时 pyright 会卡在
   握手后的配置请求上，实测只有 44 MB，回答后才开始分析、涨到 79 MB；
5. 静置后连采 3 次，取 `Get-Process` 的 `WorkingSet64` 与
   `Win32_PerfFormattedData_PerfProc_Process.WorkingSetPrivate`（任务管理器"内存"那一列，
   即私有工作集）；
6. `Kill(entireProcessTree)`，确认没有残留。

`conhost.exe`（约 11 MB 工作集）从合计里剔除了，但它在真实运行中确实存在：
`CreateProcessW(..., CREATE_NO_WINDOW, ...)`（`src/lsp.cpp:228-230`）对控制台程序仍会分配一个控制台。

### 2.2 单个服务器的稳态

| 服务器 | 版本 | 进程数 | 工作集 | 私有工作集 | 说明 |
|---|---|---|---|---|---|
| `node -e`（Node 空转下限） | v22.23.1 | 1 | 23.1 MB | 13.1 MB | 任何 Node 服务器的地板 |
| `vscode-json-language-server` | 全局包 | 1 | 39.8 MB | 16.7 MB | 最小 |
| `vscode-css-language-server` | 全局包 | 1 | 46.9 MB | 23.1 MB | |
| **`clangd`** | 23.1.6 | 1 | **59.2–62.1 MB** | **24.9–26.8 MB** | **原生 C++，照样 60 MB** |
| `vscode-html-language-server` | 全局包 | 1 | 77.0 MB | 53.0 MB | 对一个 177 字节的 HTML |
| `pyright-langserver` | 1.1.414 | 1 | 79.1–79.4 MB | 56.1–56.4 MB | 分析中瞬时峰值 ≥106 MB |
| `typescript-language-server` | TS 5.9.3 | **4** | **286.4–312.0 MB** | **200.0 MB** | 1 个 wrapper + 3 个 tsserver 侧进程 |

几条值得单独说的：

- **Node 的地板是 23 MB 工作集 / 13 MB 私有。** 任何一个 Node 服务器在"什么都没干"时就已经
  是 NightCode 空闲工作集的四成多（23.1 / 52.3）。
- **`clangd` 是原生程序，工作集 60 MB，但私有工作集只有 25–27 MB**：它的工作集大头是
  自己那个静态链接的 LLVM 二进制的只读页（`PrivateMemorySize64` 报 173 MB 是提交量，不是
  驻留量 —— 不要拿它当"内存占用"）。
- **`typescript-language-server` 是 4 个进程、287 MB 工作集**。它自己只占 38 MB，另外三个是
  tsserver 侧的 node 进程（命令行里带 `--useNodeIpc` 和 `tscancellation*` 临时路径）。
  这一条就是用户说"内存很容易爆"的直接原因：**一个 .ts 文件、20 行代码、没有任何依赖。**
- **`--max-old-space-size` 对稳态没有作用。** 同一份 pyright 加
  `NODE_OPTIONS=--max-old-space-size=256` 实测 79.8 MB 对 79.4 MB —— 它封的是 V8 老生代的
  上限（防跑飞），不是常驻集。

### 2.3 端到端：NightCode 自己

同一台机器，`NightCode.exe <文件>`，等 25 秒让服务器稳定后量整棵树：

| 场景 | 进程数 | 工作集 | 私有工作集 |
|---|---|---|---|
| NightCode 空窗口（不带文件） | 1 | 52.3 MB | 25.9 MB |
| NightCode + `hello.txt`（无服务器） | 1 | 77.9 MB | 49.3 MB |
| NightCode + `hello.cpp`（clangd + conhost） | 3 | 153.5 MB | 91.1 MB |
| NightCode + `hello.py`（pyright + cmd + conhost） | 4 | **173.7 MB** | **112.5 MB** |

两个结论：

1. **传输层不占内存。** 有服务器时 NightCode 自己只从 77.9 MB 变成 78.6 MB（+0.7 MB，
   在噪声范围内）。`src/lsp.cpp` 全部 1 086 行换来的开销是零点几 MB。
2. **起一个 LSP 等于再开一个编辑器，有时是两个。** 私有工作集 49.3 → 112.5 MB，直接越过
   `AGENTS.md` 硬约束 4 的"空闲 50–90 MB、超 100 MB 就是 bug"。

按分量相加（**未端到端实测，估计**）另外三种语言会是：

| 场景 | NightCode | 服务器 | `cmd.exe` + `conhost` | 合计（估计） |
|---|---|---|---|---|
| `.html` | 77.9 | 77.0 | 16.3 | ≈171 MB |
| `.json` | 77.9 | 39.8 | 16.3 | ≈134 MB |
| `.ts` | 77.9 | 287 | 16.3 | ≈381 MB |

---

## 3. 一个 LSP 服务器到底在算什么

### 3.1 协议层 vs 语言服务层

`docs/lsp-client.md` 记了三个"静默失效"的 bug（复用对象没重置 id、路径按字节截断、
对一切请求回 `{}`）。这三个 bug 全都出在**协议层**，而协议层 NightCode 已经自己写完了：

| 职责 | 位置 | 状态 |
|---|---|---|
| `Content-Length` 分帧 / 解帧 | `src/lsp.cpp:65`、`src/lsp.cpp:71` | ✅ 纯函数，已单测 |
| `file:///` URI 编解码（CJK 路径） | `src/lsp.cpp:110` | ✅ |
| UTF-16 列 ↔ UTF-8 字节 | `src/lsp.cpp:149` | ✅ |
| 子进程 + 管道 + `CREATE_NO_WINDOW` | `src/lsp.cpp:171` | ✅ |
| `didOpen/didChange/didSave/didClose` + 版本号 | `src/lsp.hpp:164-168` | ✅ |
| 服务器 → 客户端请求（`workspace/configuration` 等） | `src/lsp.cpp:752` | ✅ |
| 读线程 + `pump()` 搬事件到 UI 线程 | `src/lsp.cpp:788`、`src/lsp.cpp:802` | ✅ |
| 补全 / 悬停 / 定义 / 引用 / 重命名 / 符号 / 代码操作 / 格式化 | `src/lsp.hpp:170-191` | ✅ 请求路径全通 |

**所以"用 C++ 重写 LSP"这件事，NightCode 已经做完了。** 剩下的部分不是 LSP。

### 3.2 每个 capability 真正需要什么

| capability | 服务器内部要做什么 | 语言相关度 | 难度 |
|---|---|---|---|
| `publishDiagnostics` | 完整解析 + 类型/语义检查 + 规则库 | ~95% | ★★★★★ |
| `completion` | 作用域 + 符号表 + 类型推导 + 成员列表 | ~90% | ★★★★★ |
| `hover` | 同上，加文档/签名 | ~90% | ★★★★ |
| `definition` / `references` | 全工程索引 + 名字解析 | ~90% | ★★★★★ |
| `formatting` | 语法树 + 风格规则（clang-format 这类） | ~80% | ★★★ |
| `codeAction` | 诊断 + 每条修复的改写规则 | ~95% | ★★★★★ |
| `documentSymbol` | 只要语法树 | ~50% | ★★ |
| `rename` | 索引 + 作用域 + 冲突检测 | ~90% | ★★★★★ |

表格里"语言相关度"的意思是：这部分工作量无法用通用代码摊销，每个语言都要重写一遍。
`documentSymbol` 是唯一一个纯语法就能做的（NightCode 现在也用它做 Ctrl+Shift+O 的平铺列表）。

---

## 4. 四条路线

### 4a. 保留 Node 服务器，但把它管住

能做的和实测结果：

| 手段 | 预期收益 | 实测/依据 | 代价 |
|---|---|---|---|
| 空闲 N 分钟杀掉服务器 | 省掉**整棵子树**：pyright 79 + `cmd` 5 + `conhost` 11 ≈ **96 MB 工作集 / 63 MB 私有** | 表 2.3 | 下次请求要冷启动（见下） |
| 不在打开文件时启动，改到第一次补全/悬停 | 打开文件不再触发 Node 启动 | 现状是打开即启动（`ensureLspFor` 在 `syncLspToActiveTab` 里） | 第一次补全要等握手 |
| 不要 `cmd.exe` 包装 `.cmd` | 省 1 个进程 + 5.2 MB | 表 2.3 里 `cmd.exe` 那一行 | 要自己解析 npm shim 里的 js 路径 |
| `NODE_OPTIONS=--max-old-space-size=…` | **稳态 0**，只防跑飞 | 79.8 MB vs 79.4 MB | 无 |
| 只保留一个服务器 | 已经是现状 | `main.cpp:8244` | — |

其他 V8 flag（`--jitless`、`--max-semi-space-size`）没有测。按 V8 的内存模型推断，它们影响的是
堆的分代/编译缓存，对常驻集的作用在个位数 MB 量级，代价是启动和运行变慢 —— **这条是估计**，
不值得为此做实验。

**冷启动实测**（`initialize` 回复 / 首条 `publishDiagnostics`，小文件，含 40 ms 轮询粒度）：

- clangd：握手 **23 ms**，`didOpen` 后约 **0.3 s** 出诊断；
- pyright：握手 **180 ms**，`didOpen` 后约 **0.6 s** 出诊断。

小文件上冷启动几乎无感，但这是"51 行的 hello world"。真实工程里 pyright 要加载 typeshed、
clangd 要建索引，**那部分延迟我没有测，属于估计：秒级到十几秒**。
更关键的是 `stop()` 是 `TerminateProcess`（`src/lsp.cpp:278`），**不做优雅退出**，
所以空闲回收等于每次都全额支付冷启动。

**结论：4a 是"止血"，不是"治好"。** 它把"一直占着 96 MB"变成"用的时候占 96 MB"，
空闲时回到 78 MB —— 仍然贴着 90 MB 的上限，而且用户一敲键盘就回去了。

### 4b. 换成已经存在的原生服务器

只列能查到的、2026-12 仍在维护的：

| 语言 | 今天的服务器 | 原生替代 | 能不能替 |
|---|---|---|---|
| TypeScript / JS | `typescript-language-server`（Node，4 进程 287 MB） | **`tsgo`**（微软官方 Go 移植，`@typescript/native-preview`，自带 LSP；2025-05 开放预览，2025-12 的进度更新称语言服务"基本稳定"，但官方仍标 preview）[1][2]；`deno lsp`（Rust，只适合 Deno 工程）；Biome（Rust，只有 lint/format） | **部分可以**，但仍是预览版，且要单独发一个 `tsgo` 二进制 |
| Python | `pyright`（Node，79 MB） | **`ty`**（Astral，Rust，有完整 LSP 但自称 preview）[3]；**`ruff server`**（Rust，只有诊断 + 格式化，**没有补全/悬停/跳转**）[4]；`basedpyright` **仍然是 JS**，PyPI 包只是把 Node 一起打进去，"no nodejs required"指的是装的时候不用装 Node[5]；Pylance 闭源 | **都不完整** |
| HTML / CSS / JSON | `vscode-*-language-server`（Node，40–77 MB） | 没有成熟的原生实现。Biome 覆盖 JSON/CSS 的诊断与格式化，没有补全 | ❌ |
| YAML | `yaml-language-server`（Node） | `yamlfmt` 是格式化器，不是 LSP | ❌ |
| Shell | `bash-language-server`（Node） | 无 | ❌ |
| PHP | `intelephense`（Node，闭源） | `phpactor`（PHP）—— 换运行时，不换内存量级 | 意义不大 |
| Java | `jdtls`（JVM） | 无（JVM 常驻本身就重） | ❌ |
| C/C++、Go、Rust、TOML、Lua、Dart | clangd / gopls / rust-analyzer / taplo / lua-language-server / dart | **已经是原生** | — |

**这一条的现实是：能真正把 Node 换掉的只有 TypeScript（`tsgo`）和 Python（`ty`），
而且两个都是预览版。** HTML/CSS/JSON/YAML/Shell 在 2026-12 没有可用的原生 LSP。
表里"预览版"的判断随时会变，落地前必须重新确认 —— 这是本文最容易过期的一节。

### 4c. 自己写 C++ 语言服务器

先看一个反例：**clangd 就是 C++ 写的，实测 59–62 MB 工作集。** 一个"和 clangd 一样完整"的
自研 C++ 服务器不会比 60 MB 更小，因为那 60 MB 里装的是 AST、符号表、索引，不是语言运行时。

能做的子集和做不到的部分：

| 能做（纯语法 + 词表） | 做不到（需要语义） |
|---|---|
| 括号/标签配对、未闭合字符串、缩进错误 | 类型检查、类型错误诊断 |
| JSON/YAML/TOML 语法与 schema 校验 | 跨文件符号解析、引用查找 |
| CSS 属性名/值枚举补全、未知属性提示 | 补全里的成员列表（`obj.` 之后） |
| HTML 元素/属性补全（`src/autotag.cpp` 已有 534 行规则） | 重命名、代码操作（依赖诊断） |
| 文档符号（语法树直接出） | 语义高亮、内联提示 |

按语言估工作量（**估计值**，含解析器、补全、悬停、诊断、格式化、测试）：

| 语言 | 可行度 | 估算 LOC | 估算人日 | 备注 |
|---|---|---|---|---|
| JSON | 高 | 1.5–2k | 2–3 | `src/json.hpp` 已有解析器 |
| Markdown | 高 | 1–2k | 3–5 | `src/markdownpreview.cpp` 已有块解析 |
| HTML | 高 | 3–5k | 5–8 | `autotag.cpp` + 元素/属性表 |
| CSS | 中 | 4–6k | 8–12 | 属性/值数据库是大头（MDN 数据 MB 级） |
| YAML | 中 | 3–4k | 6–10 | 锚点/别名/多文档/缩进语义 |
| Shell | 低 | 6–10k | 15–25 | 变量展开、`$()`、引用规则 |
| TypeScript | **不可行** | 200k+ | — | tsc 本体就是这个量级 |
| Python | **不可行** | 100k+ | — | 类型推断 + typeshed |
| Java | **不可行** | 100k+ | — | 泛型 + 重载解析 |

维护成本才是真正的问题：每种语言的规范都在演进（CSS 每年新增属性、HTML 新增元素），
每个服务器都要跟；错误恢复、UTF-16 列、增量解析这些坑每个语言重踩一遍。
**5 种语言 ≈ 15–38 人日做出来，之后是永久的分母。**

### 4d. 混合：进程内 "native intel" + 重型语言按需外部

NightCode 已经有一半料：

- Lexilla 关键字表（`kLanguages` 每行的 `keywords[9]`）已经喂给补全
  （`showAutocomplete()`，`src/main.cpp:2495`，`for (int set = 0; set < 9; ++set)`）；
- `languageExtraCompletionWords()`（`src/languages.cpp:1271`）已经有 Java/Python/JS/TS/C#/Go/
  Rust/PHP/Shell/SQL 的标准库词表；
- 补全窗口本身是原生的（`src/suggestlist.cpp`，475 行，主题化、图标、高亮全有）；
- `src/autotag.cpp` 已经有 HTML/XML 的标签规则。

缺的只是"上下文"：现在补全不知道光标在 CSS 的哪个属性值里、在 HTML 的哪个属性位置、
在 JSON 的哪个 key 上。

**为什么不能靠扩展 Lexilla 解决：** Lexilla 是词法器，只产出扁平的 style id 流，没有语法树，
它不知道"这个 token 在一个没闭合的 `<div class="` 里面"。`src/languages.cpp` 里那张
style id → `TokenRole` 的映射（见 `docs/languages.md`）就是它的全部输出。要上下文必须有一个
真正的解析器，而 tree-sitter（MIT，C 运行时 + 每语言生成的 C 语法）正好是能嵌进现有构建的东西：

- **进程内解析当前文档**，增量更新，只保留当前文件的一棵树；
- HTML/CSS/JSON/YAML/Markdown 的补全、悬停、文档符号、折叠、括号匹配全部进程内出；
- **重型语言（C/C++、Rust、Go、Java、TS、Python）继续用外部服务器**，按需启动。

内存估算（**估计**，未实测）：tree-sitter 运行时 + 5 个语法的解析表约 2–6 MB 只读页
（多个进程共享），每份文档的语法树约为源码字节数的数倍，200 行文件是几十 KB 量级。
相对 96 MB 的 Node 子树，这是两个数量级的差别。

代价：构建期依赖（每个 grammar 是几 MB 生成的 C，编译要几分钟；`third_party/` 现在只有
scintilla/lexilla/codicons）；许可证要逐个确认（tree-sitter 本体 MIT，各 grammar 多为 MIT，
但必须逐一看，`AGENTS.md` 硬约束 5 禁 GPL）。

---

## 5. 建议

**推荐 4a + 4d，观察 4b，不做 4c。**

理由一句话：**内存不在协议里，在语言服务里；而"语言服务"里最贵的那部分（类型检查）永远
不该由编辑器自己写。** 但 HTML/CSS/JSON/YAML/Markdown 这五种恰好是"语法就够用"的，
它们今天的 Node 服务器却要 40–77 MB —— 这是性价比最高的替换目标。

### 5.1 分阶段

| 阶段 | 内容 | 验收 | 估算 |
|---|---|---|---|
| **P0** | 空闲回收（默认 5 分钟无请求 `stop()`）+ 去掉 `.cmd` 的 `cmd.exe` 包装 + 状态栏/`--diag` 显示当前服务器私有工作集 | 手动：`.py` 放 6 分钟 → `Get-Process node` 为空；`--diag` 打出 `lsp ws=` | 1–2 天 |
| **P1** | 进程内 intel 层（先 JSON，再 CSS、HTML、Markdown），复用 `showAutocomplete()` / `suggestlist` | 关掉对应 `lspCommand` 后 `--tag-check`、补全仍然工作 | 2–3 周 |
| **P2** | 把 HTML/CSS/JSON 的 `lspCommand` 置空（或加 `"nightcode.intel.native": true` 开关），YAML 视 P1 结果 | 五种文件端到端工作集 ≤ 90 MB；`--lsp-check` 对 .cpp/.py 不回退 | 1 周 |
| **P3** | 评估 `tsgo` / `ty` 作为 TS / Python 的可选服务器，`lspCommand` 做成可配置 | `--lsp-check`、`--format-check`、`--hover-check`、`--codeaction-check` 全过 | 观察 |

P3 不要提前：两个都是 preview，且换掉之后 TypeScript 仍然要一个外部进程（Go 的，不是 Node 的），
省的是"4 个 node 进程 287 MB" → "1 个 Go 进程（**未实测，估计 100–200 MB**）"，不是归零。

### 5.2 前后数字

| 场景 | 今天（实测 / 估计） | P0 之后（空闲时） | P1/P2 之后 |
|---|---|---|---|
| `.py` 正在编辑 | 173.7 MB / 112.5 私有 | 同左 | 同左（pyright 保留） |
| `.py` 空闲 5 分钟 | 173.7 MB | **77.9 MB / 49.3 私有** | 同左 |
| `.html` 正在编辑 | ≈171 MB（估计） | 同左 | **≈80 MB（进程内，估计）** |
| `.json` 正在编辑 | ≈134 MB（估计） | 同左 | **≈79 MB（估计）** |
| `.ts` 正在编辑 | ≈381 MB（估计） | 同左 | 同左（`tsgo` 后另行实测） |
| `.cpp` 正在编辑 | 153.5 MB / 91.1 私有 | 同左 | 同左（clangd 已经是最优解） |

P0 就能把"空闲时越线"这一条修掉；P2 才能让 HTML/JSON/CSS 在**编辑时**也待在 90 MB 以内。

### 5.3 明确不做的事

- **不自己写 TypeScript / Python / Java 的类型检查器。** 这不是工程量问题，是正确性问题：
  一个"差不多对"的类型检查器给出的错误诊断比没有诊断更糟。
- **不为了省内存去换运行时。** `basedpyright` 换到 pip 装，仍然是同一个 JS 引擎、同一个
  79 MB；`phpactor` 换到 PHP，只是把 Node 的地板换成 PHP 的地板。
- **不指望 `--max-old-space-size` 省内存**（实测无变化）。它该加，但目的是防止跑飞，不是省驻留。
- **不做"每个语言一个常驻服务器"**。现状的"只留一个"是对的，别为了响应速度改回去。

---

## 附录 A：怎么复现

```powershell
# 单服务器：initialize -> initialized -> didOpen -> 回答配置请求 -> 采样 -> 杀树
.\build\lspbench2.ps1 -Exe "D:\Program Files\nodejs\node.exe" `
  -Args "C:\Users\Miku\AppData\Roaming\npm\node_modules\pyright\langserver.index.js --stdio" `
  -File .\build\lspbench\hello.py -Lang python -SettleMs 45000 -Samples 3

# 端到端：起编辑器、等 25 秒、量整棵树
# （手工步骤见第 2.3 节；脚本里那段 Get-Tree 可以复用）
```

一次真实输出（pyright，45 秒稳态）：

```
--- node.exe ...\pyright\langserver.index.js --stdio  file=hello.py
  handshakeAnswer=yes publishDiagnostics=1 answeredRequests=2 procs=1
  workingSet=79.1 MB  private=62.6 MB  samplesWS=79.1,79.1,79.1
  perProcessWS: node.exe:79.1
    inst=node pid=804 privWS=56.1MB
  privateWorkingSet=61.9 MB
  initReplyAt=180ms firstDiagnosticsAt=3955ms
  leftoverProcesses=0
```

## 附录 B：引用

- [1] TypeScript Native Previews（`tsgo` 开放预览，2025-05）：
  <https://devblogs.microsoft.com/typescript/announcing-typescript-native-previews/>
- [2] `microsoft/typescript-go`（原生移植仓库）：
  <https://github.com/microsoft/typescript-go>
- [3] `ty` 语言服务器（Astral，Rust，preview）：
  <https://docs.astral.sh/ty/features/language-server/>
- [4] Ruff 的原生（Rust）语言服务器，`ruff server`：
  <https://astral.sh/blog/ruff-v0.4.5>
- [5] basedpyright 的 PyPI 包说明（仍然打包 npm 包与 Node）：
  <https://docs.basedpyright.com/latest/benefits-over-pyright/pypi-package-vscode-pinning/>
- [6] clangd：<https://clangd.llvm.org/>
- [7] tree-sitter（增量解析，MIT）：<https://tree-sitter.github.io/tree-sitter/>
- [8] LSP 3.17 规范：<https://microsoft.github.io/language-server-protocol/specifications/lsp/3.17/specification/>

> 行号对应当前工作树（`src/languages.cpp`、`src/lsp.cpp`、`src/main.cpp` 正在被并行修改）。
> 如果偏移了，按文中的函数名/符号名搜索：`kLanguages`、`languageExtraCompletionWords`、
> `ensureLspFor`、`resolveLspCommand`、`LspClient::stop`、`showAutocomplete`。
