# 为各语言配置开发环境和语言服务器

这份文档给 NightCode 的**使用者**看：你想让某个语言拥有补全、跳转、悬停、格式化和错误提示，
需要装什么、放哪里、怎么确认它真的在工作。

想看代码怎么实现（改语言表、加新语言），看 [`languages.md`](languages.md)；
想看 LSP 客户端踩过的坑，看 [`lsp-client.md`](lsp-client.md)。

---

## 1. 先理解 NightCode 的 LSP 是怎么工作的

**语言服务器不在 NightCode 里。** NightCode 自带的是一个 LSP **客户端**，它不含任何语言
服务器的代码，也不下载、不升级它们。服务器需要你自己装。

分清两件事：

| | 谁负责 | 没配好会怎样 |
|---|---|---|
| 语法高亮、括号匹配、自动缩进、代码折叠 | NightCode 内的 Lexilla（编译进 exe 的 125 个 lexer） | 不会受影响，永远可用 |
| 补全、跳转、悬停、格式化、错误波浪线 | 你装的**语言服务器** | 退化成「文档里出现过的词 + 该语言关键字」补全，其余功能不可用 |

所以**不装服务器不是错误**，编辑器照常能用来写代码——只是少了「语义」功能。
NightCode 的语言表里 30 种语言只有 19 种配了服务器，其余 11 种（C#、Markdown、XML、
PowerShell、Batch、SQL、Ini、Diff、Makefile、Perl、LaTeX）**本来就没有服务器可装**，
它们只提供高亮。

### 工作流程

打开文件时 NightCode 做这几件事：

1. 按扩展名或文件名认出语言（`languageIdForPath()`，`src/languages.cpp`）；
2. 查这个语言在表里有没有 `lspCommand`（`src/languages.hpp` 第 79 行的
   `LanguageDef::lspCommand`）——没有就到此为止；
3. 有的话，把命令拆成「可执行名 + 参数」，去 `PATH` 和几个固定目录里找它
   （`resolveLspCommand()`，`src/main.cpp:8521`）；
4. 找到就起一个子进程，用标准输入输出跑 LSP 握手（`LspClient::start()`，
   `src/lsp.cpp:171`）；
5. 握手完成（`g_lspReady`）之后，补全/悬停/格式化等方法才会真正发请求。

**第 5 步是理解「为什么第一次打开文件没有补全」的关键**：握手是异步的，服务器还要先
索引你的项目。在这之前所有请求都会被直接丢弃，所以刚打开文件的前一两秒没有补全是正常的。

---

## 2. 通用原理（每条都影响你怎么装）

### 2.1 服务器从哪找

`findLspExecutable()`（`src/main.cpp:8485`）的查找顺序：

1. **`PATH`**：用 `SearchPathW` 依次试 `.exe`、`.cmd`、`.bat`；
2. **四个固定目录**，每个里面同样试这三种扩展名：

   | 目录 | 通常是谁 |
   |---|---|
   | `%APPDATA%\npm\` | `npm install -g` 的默认位置 |
   | `%LOCALAPPDATA%\pnpm\` | pnpm 全局 bin |
   | `%ProgramFiles%\nodejs\` | Node 官方安装 |
   | `%LOCALAPPDATA%\Programs\` | 一些安装器放全局 bin 的地方 |

三个由此推出的结论：

- **`npm install -g` 装的东西一般不用改 `PATH`**，因为 `%APPDATA%\npm` 已经在后备列表里。
- **装在项目本地的 `node_modules` 里没用**（`npm i -D pyright` 这种）；pip 的 `Scripts`
  目录、`%USERPROFILE%\.cargo\bin`、`go\bin`、`C:\Program Files\LLVM\bin`
  **也都不在列表里**——这些必须自己加进 `PATH`。
- **只认 `.exe` / `.cmd` / `.bat`**。`.ps1` 不会被使用。npm 在 Windows 上会同时生成
  `.cmd` 和 `.ps1`，NightCode 用 `.cmd`，所以正常；但如果你手工只有一个 `.ps1`，
  就会报找不到。

`.cmd` / `.bat` 会包进 `cmd.exe /d /s /c "..."` 启动（`resolveLspCommand()`，
`src/main.cpp:8521`）——这是 npm 的 shim 能在 Windows 上跑起来的原因。

### 2.2 C 和 C++ 共用 clangd

语言表里 C 和 C++ 是**两行**（`src/languages.cpp:1015` 和 `:1017`），但 `lspCommand` 都是
`"clangd"`。

NightCode 判断「要不要重启服务器」比的是**命令字符串**，不是语言 id
（`if (g_lspCommand == command)`，`src/main.cpp:8571`）。所以在 `.c` 和 `.cpp` 之间来回切
标签页**不会**重启 clangd，只是重新 `didOpen` 一遍——这是有意的，否则切一次就要重建整个
索引。

### 2.3 同一时间只跑一个服务器

`syncLspToActiveTab()`（`src/main.cpp:8641`）在切换到另一种语言的标签页时，会先停掉旧
服务器再启动新的。这意味着：

- 同时开着 `.py` 和 `.cpp`，每次切换标签页都要付一次冷启动成本；
- 停服务器用的是 `TerminateProcess`（`src/lsp.cpp:283`），**不是 LSP 的优雅退出**，
  所以服务器不会保存自己的缓存。

### 2.4 切换标签页会重启服务器

接上一条。一个实际后果：**切换标签页后，新语言的服务器要重新握手**，那几百毫秒到几秒
里补全和跳转不可用。`--lsp-check` 探针最多等 30 秒就是为了覆盖这种冷启动。

---

## 3. 每种语言

下面按语言表里**真实配置了 `lspCommand` 的 19 行**逐个说明。每节的三件事：装什么、
NightCode 找的可执行名是什么、需要什么项目侧配置。

> **统一提醒**：装完服务器后，**必须重新打开那个文件**（或切走再切回该标签页）才会
> 重新探测。`ensureLspFor()` 对同一语言只探测一次，装完不重开是不生效的。

### 3.1 C / C++ —— clangd

**命令**：`clangd`（无参数，`src/languages.cpp:1016`、`:1018`）

注意：**clangd 不加 `--stdio`**。LLVM-MinGW 的 clangd 会拒绝这个参数，因为上游默认就走
stdio。表里其它服务器都带 `--stdio`，只有 clangd 例外。

**安装**：

```powershell
# 方式一：winget（推荐）
winget install LLVM.LLVM
```

装完在 `C:\Program Files\LLVM\bin\clangd.exe`。这个目录**不在** §2.1 的四个后备目录里，
所以要二选一：

- 安装时勾选「Add LLVM to the system PATH for all users」；
- 或自己把 `C:\Program Files\LLVM\bin` 加进 `PATH`。

验证（**新开终端**，旧终端读不到刚改的 `PATH`）：

```powershell
clangd --version
```

**项目侧配置——`compile_commands.json`**：

clangd 靠这个文件知道每个源文件的编译参数（`-I`、`-D`、`-std=`）。没有它，头文件路径和
宏都不对，你会看到大量**假的**「找不到头文件」错误。

| 构建系统 | 做法 |
|---|---|
| CMake | 配置时加 `-DCMAKE_EXPORT_COMPILE_COMMANDS=ON`，产物在 build 目录，复制到源码根目录 |
| Makefile | 用 [Bear](https://github.com/rizsotto/Bear) 或 `compiledb` 生成 |
| MSBuild / VS | 没有官方支持，需要 `compiledb` 之类的第三方工具 |
| 单个文件 / 小项目 | 可以不生成。要补头文件路径就在源码根放 `.clangd` 文件写 `CompileFlags: { Add: [-I...] }` |

与 VS Code 不同，clangd 还会读 `.clang-format`（`LspClient::requestFormatting()` 的注释
明确说了这一点，`src/lsp.hpp:186`），所以格式化风格由 `.clang-format` 决定。

**验证**：

- `F12` 跳到定义
- `Ctrl+Space` 打开补全
- `Ctrl+K` `Ctrl+I` 悬停
- `Shift+Alt+F` 格式化

**内存**：clangd 是原生 C++ 程序，实测工作集约 59–62 MB
（`docs/lsp-cpp-analysis.md`）。

**常见故障**：

| 现象 | 原因 |
|---|---|
| 满屏「找不到 xxx.h」 | 没有 `compile_commands.json` |
| 「语言服务器未找到: clangd」 | `LLVM\bin` 不在 `PATH` |
| 能找到但一启动就退出 | 装的是 LLVM-MinGW 的 clangd 且被传了 `--stdio`（本仓库不会，但手工改过表就会） |

### 3.2 Python —— pyright

**命令**：`pyright-langserver --stdio`（`src/languages.cpp:1034`）

**安装**：

```powershell
npm install -g pyright
```

装完 `%APPDATA%\npm\` 里会有 `pyright-langserver.cmd`，NightCode 直接就能找到
（这个目录在 §2.1 的后备列表里）。

**别用 pip 装的版本**：`pip install pyright` 会装到 `%APPDATA%\Python\Python3xx\Scripts`，
那个目录不在查找列表里，NightCode 找不到。如果只能用 pip，就把那个 `Scripts` 目录加进
`PATH`。

**项目侧配置——虚拟环境**：

pyright 需要在**工作区根目录**找到你的虚拟环境才能解析第三方包。NightCode 传给服务器的
`rootUri` 是：Open Folder 打开的目录；**没有打开目录时，用当前文件所在目录**
（`src/main.cpp:8618`）。这一点很重要——如果你只是单独打开了一个 `.py` 文件，
根目录就是那个文件所在目录。

在根目录放 `pyrightconfig.json` 可以显式指定：

```json
{
  "venvPath": ".",
  "venv": ".venv"
}
```

或者项目里直接用 `.venv/`、`venv/` 这种约定名，pyright 会自动认。

**验证**：`Ctrl+Space`、`F12`、`Ctrl+K` `Ctrl+I`。

**常见故障**：

| 现象 | 原因 |
|---|---|
| 找不到第三方包，但代码能跑 | pyright 用的不是你的虚拟环境，见上面的 `venvPath` |
| 「语言服务器未找到」 | 装到了 pip 的 `Scripts`，或 npm 全局前缀被改过 |
| 启动很慢 / 内存高 | pyright 是 Node 程序，实测工作集 79–84 MB，分析时峰值可到 106 MB |

### 3.3 JavaScript / TypeScript

**命令**：`typescript-language-server --stdio`（`src/languages.cpp:1026`、`:1030`）

两者**共用同一个服务器**，所以 `.js` 和 `.ts` 标签页互相切换不会重启服务器。

**安装**：

```powershell
npm install -g typescript typescript-language-server
```

`typescript` 是语言服务本体，`typescript-language-server` 只是协议包装，**两个都要装**。
只装后者会缺功能甚至启动失败。

**项目侧配置——`tsconfig.json` / `jsconfig.json`**：

服务器依赖项目里的这两个文件来决定编译选项和模块解析。项目根目录有 `tsconfig.json`
体验最好；没有的话单文件也能用，但导入解析可能不准。

### 3.4 Go —— gopls

**命令**：`gopls`（`src/languages.cpp:1032`）

**安装**：

```powershell
go install golang.org/x/tools/gopls@latest
```

装到 `%USERPROFILE%\go\bin\`。**这个目录不在后备列表里**，必须自己加进 `PATH`
（用 `go env GOPATH` 确认前缀）。前提是先装好 Go 工具链。

**项目侧配置**：`go.mod`。没有模块时 gopls 会抱怨，建议在建工程时先 `go mod init`。

### 3.5 Rust —— rust-analyzer

**命令**：`rust-analyzer`（`src/languages.cpp:1057`）

**安装**（已装 rustup 的情况）：

```powershell
rustup component add rust-analyzer
```

装到 `%USERPROFILE%\.cargo\bin\`，这个目录**不在后备列表里**，需要在 `PATH` 上
（装 rustup 时一般会自动加）。

**项目侧配置**：`Cargo.toml`。打开 Cargo 项目的根目录再打开 `.rs` 文件，索引才完整。

### 3.6 Java —— jdtls

**命令**：`jdtls`（无参数，`src/languages.cpp:1022`）

**安装**：需要 JDK 17 以上，加上 Eclipse JDT Language Server 本体。

```powershell
winget install Microsoft.OpenJDK.21
```

然后从 <https://github.com/eclipse-jdtls/eclipse.jdt.ls> 下载 release 包，解压后把
`bin\jdtls.cmd` 所在目录放进 `PATH`。

**已知限制**：语言表里 `jdtls` 只有命令名、没有参数。而 jdtls 通常需要
`-data <workspace>` 之类的参数才能正常工作。由于 `lspCommand` 是硬编码在源码里的
（§6），**当前版本没办法通过界面或配置文件给 jdtls 补参数**。如果你的 jdtls 必须带参
启动，它会在这个版本里用不了。

### 3.7 其他有服务器的语言

| 语言 | 命令（源码位置） | 安装 | 目录是否在 PATH |
|---|---|---|---|
| JSON | `vscode-json-language-server --stdio`（`:1036`） | `npm install -g vscode-langservers-extracted` | ✅ 自动找到 |
| HTML | `vscode-html-language-server --stdio`（`:1040`） | 同上 | ✅ |
| CSS | `vscode-css-language-server --stdio`（`:1043`） | 同上 | ✅ |
| YAML | `yaml-language-server --stdio`（`:1045`） | `npm install -g yaml-language-server` | ✅ |
| Shell | `bash-language-server start`（`:1047`） | `npm install -g bash-language-server` | ✅ |
| TOML | `taplo lsp stdio`（`:1059`） | 装 [taplo](https://taplo.tamasfe.dev/) | 看安装方式 |
| CMake | `cmake-language-server`（`:1065`） | `pip install cmake-language-server`（需 `Scripts` 在 `PATH`）或 `npm i -g cmake-language-server` | ⚠️ pip 装要手动加 |
| Lua | `lua-language-server`（`:1067`） | 从 [LuaLS release](https://github.com/LuaLS/lua-language-server/releases) 解压，把 `bin` 加进 `PATH` | ⚠️ 手动 |
| Ruby | `solargraph stdio`（`:1069`） | `gem install solargraph` | ⚠️ 手动 |
| PHP | `intelephense --stdio`（`:1074`） | `npm install -g intelephense` | ✅ |
| Dart | `dart language-server`（`:1079`） | 装 Flutter 或 Dart SDK | ⚠️ 要把 SDK 的 `bin` 加进 PATH |

### 3.8 没有服务器的语言

以下 11 种在语言表里 `lspCommand` 为空，请求语义功能时会提示：

| 语言 | 扩展名 / 文件名 |
|---|---|
| C# | `.cs .csx` |
| Markdown | `.md .markdown .mdown .mkd .mdx` |
| XML | `.xml .xsl .xslt .xsd .svg .plist .csproj .vcxproj .props .targets` |
| PowerShell | `.ps1 .psm1 .psd1` |
| Batch | `.bat .cmd` |
| SQL | `.sql` |
| Ini | `.ini .cfg .conf .properties .editorconfig` |
| Diff | `.diff .patch` |
| Makefile | `Makefile` `.mk .mak` |
| Perl | `.pl .pm .pod .t` |
| LaTeX | `.tex .sty .cls .bib .ltx` |

提示语要分两种情况看，别混了：

| 你的语言表里**有**服务器 | 提示 |
|---|---|
| 没有 `lspCommand`（上面的 11 种），请求格式化 | `此文件没有可用的格式化程序` |
| 没有 `lspCommand`，请求跳转/悬停/补全 | `该语言没有配置语言服务器` |
| 有 `lspCommand`，但进程还没起来或还没握手完 | `语言服务器不可用` |
| 有 `lspCommand`，但可执行文件找不到 | `语言服务器未找到: <命令>（安装后重新打开文件）` |

前两行是这类语言**本来就没有服务器**，是预期行为，不是你装漏了。后两行才是真的需要处理，
见 §5.1。这些语言仍有高亮、括号配对、部分语言的自动缩进，HTML/XML 还有 Emmet。

---

## 4. `settings.json`

### 4.1 放在哪

`Settings::settingsPath()`（`src/settings.cpp:349`）按顺序探测，取第一个**可写**的：

1. `%APPDATA%\NightCode\settings.json`
2. `<NightCode.exe 所在目录>\settings.json`
3. 当前工作目录下的 `settings.json`

注意判断条件是「文件存在」**或**「在那建一个探测文件能成功」——也就是说它选的是**能写的**
那个，不是「已存在的」那个。正常 Windows 用户会落在第 1 个。如果 NightCode 被放在只读
目录（比如 `C:\Program Files` 下），它会回退到 exe 目录失败、再用当前目录。

打开方式：菜单 **文件 → 首选项：打开设置(JSON)**（英文 UI 是
`Preferences: Open Settings (JSON)`）。文件不存在时会先创建。

### 4.2 真正支持的键

下表是代码里真实解析的键（`applyEditorSection()`，`src/settings.cpp:182`；`saveTo()`，
`:380`）。**不在这里的键写了也不会生效**——写到别的键不会被删除，但没有任何作用。

| 键 | 类型 | 默认 | 说明 |
|---|---|---|---|
| `editor.tabSize` | 数字 1–16 | `4` | 缩进宽度 |
| `editor.insertSpaces` | 布尔 | `true` | 用空格而不是制表符 |
| `editor.detectIndentation` | 布尔 | `true` | 按文件内容猜测缩进 |
| `editor.trimAutoWhitespace` | 布尔 | `true` | — |
| `editor.trimTrailingWhitespace` | 布尔 | `false` | 保存时删行尾空白 |
| `editor.insertFinalNewline` | 布尔 | `false` | 保存时补末行换行 |
| `editor.trimFinalNewlines` | 布尔 | `false` | 保存时只留一个末尾换行 |
| `editor.formatOnSave` | 布尔 | `false` | 保存时先格式化（异步，格式化回来后才写盘） |
| `editor.formatOnType` | 布尔 | `false` | — |
| `editor.renderWhitespace` | 字符串 | `"selection"` | `"none"` / `"boundary"` / `"selection"` / `"trailing"` / `"all"` |
| `editor.folding` | 布尔 | `true` | — |
| `editor.foldingHighlight` | 布尔 | `true` | — |
| `editor.showFoldingControls` | 字符串 | `"mouseover"` | `"mouseover"` 或 `"always"` |
| `editor.guides.indentation` | 布尔 | `true` | 缩进参考线 |
| `editor.bracketPairColorization.enabled` | 布尔 | `true` | 括号对着色 |
| `editor.suggest.preview` | 布尔 | `false` | 补全时在光标处预览 |
| `files.autoSave` | 字符串 | `"off"` | `"off"` / `"afterDelay"` / `"onFocusChange"` / `"onWindowChange"` |
| `files.autoSaveDelay` | 数字 | `1000` | 毫秒 |
| `files.saveConflictResolution` | 字符串 | `"askUser"` | `"askUser"` 或 `"overwriteFileOnDisk"` |
| `workbench.colorTheme` | 字符串 | `"Default Dark+"` | 主题 label 或文件名 |

**这里没有任何 `lsp.*` 或语言服务器相关的键。** 服务器命令不可配置，见 §6。

### 4.3 完整示例

```json
{
  "editor": {
    "tabSize": 4,
    "insertSpaces": true,
    "detectIndentation": true,
    "trimTrailingWhitespace": true,
    "insertFinalNewline": true,
    "trimFinalNewlines": false,
    "formatOnSave": false,
    "renderWhitespace": "selection",
    "folding": true,
    "foldingHighlight": true,
    "showFoldingControls": "mouseover",
    "guides": { "indentation": true },
    "bracketPairColorization": { "enabled": true }
  },
  "files": {
    "autoSave": "off",
    "autoSaveDelay": 1000,
    "saveConflictResolution": "askUser"
  },
  "workbench": {
    "colorTheme": "Default Dark+"
  }
}
```

### 4.4 `[language]` 覆盖段

按 VS Code 的写法，语言 id 用方括号包起来。**只写你要覆盖的键**，没写的继承全局
`editor`（`Settings::forLanguage()`，`src/settings.cpp:261`）：

```json
{
  "editor": { "tabSize": 4 },
  "[python]": {
    "editor.tabSize": 2,
    "editor.insertSpaces": true
  },
  "[cpp]": {
    "editor.tabSize": 8
  },
  "[markdown]": {
    "editor.trimTrailingWhitespace": false
  }
}
```

语言 id 用的是 VS Code 的 id（`LanguageDef::vscodeId`），例如 `c`、`cpp`、`python`、
`javascript`、`typescript`、`go`、`rust`、`json`、`html`、`css`、`yaml`、`shellscript`、
`cmake`、`lua`、`ruby`、`php`、`latex`、`dart`、`markdown`、`plaintext`。完整对照见
`src/languages.cpp:1012` 起的语言表第二列。

覆盖段最多支持**两层嵌套**（比如 `editor.guides.indentation`），再深不会生效
（`forLanguage()` 里的注释说明了这个限制）。

另外，`editor.detectIndentation` 为 `true` 时，打开文件会先按内容猜缩进
（`guessIndentation()`，只读前 1000 行），猜出来的值**优先于** `tabSize` 设置。
想让设置说了算，把它设成 `false`。

---

## 5. 排错

### 5.1 服务器没起来，按这个顺序查

**第一步：看状态栏。** 这几种消息含义不同：

| 状态栏 | 含义 | 怎么办 |
|---|---|---|
| `语言服务器未找到: <命令>（安装后重新打开文件）` | 文件系统里没找到这个可执行文件 | 装到 §2.1 的位置，或加 `PATH`，然后**重新打开文件** |
| `无法启动 <语言名>` | 找到了、但进程起不来 | 在命令行手动跑一次那个命令，看它自己的报错 |
| `语言服务器不可用` | 进程起了但还没握手完成，或已经退出 | 等一会儿；一直这样就看 `--diag` |

**第二步：跑 `--diag`。** 它会写 `build\nightcode-diag.txt`，里面有一行：

```
lsp started=1 running=1 language=python errors=0 warnings=0 completion=0 server=<完整路径> root=<根目录>
```

这一行信息量最大：

- `running=1` → 进程活着；
- `server=` → **实际解析到的完整路径**，一眼看出找的是不是你想要的；
- `root=` → 传给服务器的根目录。如果是空的或者不对，多半是没 Open Folder，
  服务器索引不到你的项目，补全自然不准。

判断组合：

| `started` | `running` | 说明 |
|---|---|---|
| `0` | `0` | 没探测，或这个语言表里没有 `lspCommand` |
| `1` | `0` | 解析成功了但进程退了——状态栏会显示「无法启动」 |
| `1` | `1` | 进程在跑。若仍没功能，看 `--lsp-check` 能否拿到补全 |

还有一行可能出现的错误：`lsp error=<服务器返回的原文>`——服务器自己的错误消息，原样显示。

**第三步：跑 `--lsp-check`。**

```powershell
# 换成你实际在配的那个文件
.\build\NightCode.exe path\to\your_file.py --lsp-check
```

它会：每 1 秒轮询一次是否握手完成（**最多 30 次**，所以最坏等 30 秒）、把光标移到有
意义的位置（优先扎进一个没写完的标签里，否则停在第二个标识符字符后）、请求一次补全，
再等 4 秒把结果写进 `build\nightcode-diag.txt` 的 `completion=` 字段。

一个成功的样子（本机 pyright 实测）：

```
lsp started=1 running=1 language=python errors=0 warnings=0 completion=19 server=C:\Users\...\AppData\Roaming\npm\pyright-langserver.cmd root=build
```

`completion=19` 就是拿到了 19 个补全项。`completion=0` 说明服务器**回了但没给任何补全
项**——通常不是客户端坏了，而是那个位置本来就没有补全（比如文件末尾、注释里，或者服务器
还没索引完）。换一个真的能用补全的位置再试。

### 5.2 为什么第一次打开文件常常没有补全

因为补全是**你要才给**，而且前置条件有三层：

1. `LspClient::start()` 发的是 `initialize`，服务器回 `initialize` 结果之后 NightCode
   才发 `initialized`。这中间是**异步**的（`src/lsp.cpp:171` 起）。
2. `g_lspReady` 变成 `true` 之前，`requestLspCompletion()` 第一行就直接返回
   （`src/main.cpp:8852`）——请求**连发都不会发出去**。
3. 服务器自己还要索引：clangd 要读编译数据库、pyright 要加载 typeshed。小文件握手
   只要几十到几百毫秒，大工程索引是**秒级到十几秒**。

实测握手时间：clangd 约 23 ms，pyright 约 180 ms；`didOpen` 后出诊断 clangd 约 0.3 秒、
pyright 约 0.6 秒（`docs/lsp-cpp-analysis.md`，小文件）。真实工程里索引时间没测过，
属于估计。

所以刚打开文件的前几秒没有补全、没有波浪线，是正常的。等它索引完，或者按 `Ctrl+Space`
手动催一次。

### 5.3 诊断什么时候会被清空

`ensureLspFor()` 在**切换服务器**时会主动清空上一份结果
（`src/main.cpp:8584` 起）：清掉指示器 8/9 的波浪线、把错误/警告计数归零、清空问题列表。

也就是说：从 `.py` 切到一个 `.cpp` 文件，Python 的错误会立刻消失——不是修好了，是服务器
换了。切回来需要重新索引。

### 5.4 常用自检快捷键

这些都能在装好服务器后立刻验证（`editorSubclass` 与 `executeCommand()`）：

| 操作 | 快捷键 |
|---|---|
| 触发补全 | `Ctrl+Space`，或输入两个标识符字符 |
| 跳到定义 | `F12` |
| 悬停 | `Ctrl+K` `Ctrl+I`（先 Ctrl+K 再按 I，不用一直按住 Ctrl），或鼠标停留 |
| 重命名符号 | `F2` |
| 格式化整个文件 | `Shift+Alt+F` |
| 格式化选区 | `Ctrl+K` `Ctrl+F` |
| 快速修复（代码操作） | `Ctrl+.` |
| 查找所有引用 | `Shift+F12` |
| 跳到实现 | `Ctrl+F12` |
| 窥视定义 | `Alt+F12` |

其中 `Ctrl+.` 有个前提：它会把**当前行已有的诊断**一起发给服务器当上下文
（`context.diagnostics`），所以光标不在有诊断的行上时，服务器多半回空列表——这不是坏了。

### 5.5 一份快速排查清单

1. 状态栏有消息吗？（未找到 / 无法启动）
2. `--diag` 的 `running=` 是 1 吗？`server=` 路径对吗？
3. `root=` 是你想要的工程根目录吗？不对就 Open Folder 再打开文件。
4. C/C++：有 `compile_commands.json` 吗？
5. Python：`pyrightconfig.json` 指的虚拟环境对吗？
6. 装完服务器后，**重新打开文件**了吗？
7. 是不是刚切换过标签页、服务器还在重新握手？

---

## 6. 当前实现的边界（如实列出）

这些不是配置问题，是这一版的能力边界：

1. **服务器命令写死在源码里。** `lspCommand` 是 `LanguageDef` 的字段
   （`src/languages.hpp:79`），值在 `src/languages.cpp` 的语言表里。
   `settings.json` **没有**任何覆盖命令或追加参数的键。所以：
   - 想用 `basedpyright`、`ty` 等替代实现——不行，只能改代码重编译；
   - jdtls 这类必须带参数的服务器——大概率用不了（§3.6）。
2. **只保留一个服务器进程。** 跨语言切换是 stop/start（`syncLspToActiveTab()`，
   `src/main.cpp:8641`），每次都要付冷启动成本。
3. **停止用 `TerminateProcess`，没有 `shutdown`/`exit` 握手**（`src/lsp.cpp:283`）。
   服务器不会优雅清理自己的缓存，下次还得重建。
4. **客户端能力只覆盖一部分协议。** 握手时只声明了 `completionItem`
   （含 `commitCharactersSupport`）和 `hover.contentFormat`
   （`src/lsp.cpp` 的 `clientCapabilities`）。实现的功能是：诊断、补全、悬停、
   定义/声明/实现/类型定义/引用、重命名、文档符号、格式化、代码操作。
   **没有**：内联提示（inlay hints）、语义高亮、自动导入、下拉式签名帮助。
5. **`settings.json` 不是 LSP 配置。** 它只管 NightCode 自己的编辑器行为，
   **不会转发给服务器**。给服务器看的配置是各自工具的格式：clangd 用
   `compile_commands.json` / `.clangd` / `.clang-format`，pyright 用
   `pyrightconfig.json`，TypeScript 用 `tsconfig.json`。

---

## 7. 装哪些、先装哪些

想少折腾，按这个来：

| 你在写 | 装这个 | 记得 |
|---|---|---|
| C / C++ | `winget install LLVM.LLVM` | 把 `C:\Program Files\LLVM\bin` 加进 `PATH`；生成 `compile_commands.json` |
| Python | `npm install -g pyright` | 根目录有 `.venv` 或 `pyrightconfig.json` |
| JS / TS | `npm install -g typescript typescript-language-server` | 两个都装；项目有 `tsconfig.json` |
| Go | `go install golang.org/x/tools/gopls@latest` | 把 `%USERPROFILE%\go\bin` 加进 `PATH` |
| Rust | `rustup component add rust-analyzer` | `.cargo\bin` 在 `PATH` 上 |
| JSON/CSS/HTML | `npm install -g vscode-langservers-extracted` | 单文件就能用 |

其余语言建议**先不装**。高亮本来就正常，等真的需要语义功能再按 §3 单个补，免得为了偶尔
编辑一个 JSON 就常驻一个 77 MB 的 Node 进程（`vscode-html-language-server` 处理一个
177 字节的 HTML 实测就是这个量级，见 `docs/lsp-cpp-analysis.md`）。
