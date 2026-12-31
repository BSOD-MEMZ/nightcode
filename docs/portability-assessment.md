# 跨架构 / 跨平台可行性评估

> 评估对象：NightCode（`D:\Dev\nightcode`，2026-12-31 工作树，`35b07b8`）
> 结论先行：**x86-64 → arm64 的 Windows 原生版是"工程活"（天级）；跨到非 Windows 平台是"重写 UI 外壳"（人月级），不是移植。**
> HaikuOS、HarmonyOS 不推荐按现有代码路径迁移。

---

## 1. 现状量化（结论的依据，非拍脑袋）

| 指标 | 数值 | 说明 |
|---|---|---|
| 源码规模 | 86,245 行（67 `.cpp` + 70 `.hpp` + 3 `.inc`） | `main.cpp` 单文件 29,349 行，578 个函数，40 个 `paint*` |
| 平台无关代码 | 19 个 `.cpp`，6,636 行（**8%**） | 无 `windows.h`、无 Win32 类型：`theme / autotag / context / snippet / applypatch / diff / autoindent / links / emmet / touch / glob / editreview / autopair / scmview / htmlpath / palette / todolist / mergeconflict / lspmodel` |
| Win32 耦合代码 | 48 个 `.cpp`，70,206 行（**81%**） | 其中真正"贴壳"的 UI 代码（shell + 20 个面板）约 6 万行 |
| 平台条件编译 | **4 处**，且全是 `WIN32_LEAN_AND_MEAN` / `_WIN32_WINNT` 定义 | 没有任何 `#ifdef __linux__` / `_WIN32` 分支 → **目前不存在平台抽象层** |
| UTF-16 耦合 | `std::wstring` 2,304 处（93/137 文件）、`L"..."` 5,231 处、`MultiByteToWideChar`/`WideCharToMultiByte` 85 处 | Windows `wchar_t`=2 字节；macOS/Linux/BSD/OHOS 上 `wchar_t`=4 字节 |
| Scintilla 交互 | 219 种 `SCI_*` 消息，1,253 处调用（18 个文件），全部经 `SendMessageW`（全项目 1,420 处） | 把 Scintilla 当 **HWND 子窗口** + Win32 消息直接用 |
| 窗口消息 | 65 种 `WM_*` | 全部自绘：`WS_OVERLAPPEDWINDOW & ~WS_CAPTION` 自绘标题栏、`WM_NCHITTEST` 拖拽、`WM_NCPAINT` 自己吞掉 |
| 渲染 | GDI（`SelectObject` 433、`DrawTextW` 95、`CreateDIBSection` 21、`BeginPaint` 23）+ 可选 Direct2D/DirectWrite（`D2D1` 85 处） | `ShellRenderer` 只有 Gdi / Direct2D 两个后端，都是 Windows 专属 |
| 路径/Shell API | `PathRemoveFileSpecW` 84、`shlwapi` 14 文件 | `PathKey`/`PathField` 是项目自己的函数，其余 `Path*W` 是 Win32 |
| 进程/终端 | ConPTY（动态 `CreatePseudoConsole`）+ `CreateProcessW` + `CreatePipe` | LSP 子进程、AI 工具、底部终端三处 |
| 网络 | WinHTTP（`ai.cpp` 315–436、`httpget.cpp`） | 无跨平台 HTTP 层 |
| 图像 | WIC 解码（`imageviewer.cpp`） | |
| 系统集成 | 注册表写文件关联（`fileassociation.cpp` 21–202）、`ReadDirectoryChangesW`（`workspacewatch.cpp` 86）、`GetUserDefaultUILanguage`（`i18n.cpp` 2846）、`SHFileOperationW` 回收站 3 处、`DragAcceptFiles`/`WM_DROPFILES` 拖放 | |
| 构建 | `build.ps1` / `build-editor.ps1` / `tests/run.ps1` 三处硬编码 `x86_64-w64-mingw32-clang++` + `-march=x86-64`，仅 LLVM-MinGW 一条路 | 无 CMake，PowerShell 脚本专用 |
| 测试 | 43 个测试文件；`run.ps1` 链接 `gdi32 user32 msimg32 shlwapi windowscodecs ole32 winhttp`；18 个测试文件出现 Win32 类型 | 单元测试也没脱离 Win32 |

**唯一一处 CPU 架构相关代码**：`src/search.cpp:15` 的 `#ifdef __SSE2__` + `<emmintrin.h>`（`findFirstEither` 的字面量扫描向量化）。它已经用宏包住 → **arm64 能编译，只是自动退回标量尾部**，搜索热路径会慢一截（当初 SSE2 版把 `style` 大小写不敏感搜索从 31.7ms 压到 25.6ms，标量版本该回到 30ms 上下）。补一个 NEON 版本即可对齐。

---

## 2. 架构维度：x86-64 → arm64

### 2.1 Windows on ARM（`aarch64-w64-mingw32`）

**可行性：高。** 这是所有目标里唯一"改构建脚本就能出包"的。

- LLVM-MinGW **同一套工具链**内含 `aarch64-w64-mingw32-clang++`（i686/x86_64/armv7/aarch64 四目标），只需把三个脚本里的三元组与 `-march` 参数化，`windres` 对 arm64 同样可用，`build-editor.ps1` 编译的 Scintilla/Lexilla 也是目标无关的 C++。
- 用到的 Win32 能力（D2D/DWrite/WIC/WinHTTP/ConPTY/`ReadDirectoryChangesW`/UCRT）在 Windows 10 ARM64 与 Windows 11 ARM64 上都存在（ConPTY 自 1809 起）。
- 必须做原生包的现实理由：**现在的 `NightCode.exe` 是 x86-64，只能靠 Win11 的 x64 模拟（Prism）跑，Win10 ARM64 上根本跑不起来**；且模拟层有性能损失，违背"4GB 机器上要轻快"的立项前提。
- 真正的成本不在代码，在**验证**：x64 开发机上无法执行 arm64 PE（Win11 的模拟是 x64→arm64 单方向），需要一台 ARM64 机器或 Windows Dev Kit / ARM64 CI runner（GitHub Actions 已有原生 Windows ARM64 runner）。
- 潜在踩坑点（可提前排查，量级都很小）：
  - `search.cpp` 的 SSE2 → 加 NEON 分支或接受标量（功能不受影响）。
  - 指针宽度不变（LLP64 在 arm64 上仍是指针 8 字节、`long` 4 字节），`reinterpret_cast<long>` 只出现在坐标传参（`main.cpp:9044` 一带），不会坏。
  - 壳层第三方依赖为 0（`7.1 MB` 单 exe、`-static`），交叉链接只要 `windres` 产出 COFF 资源即可，没有 arm64 专属的链接器问题。
  - arm64 上若想混用 x64 原生代码有 ARM64EC，但对纯自研单 exe 完全不需要。

**工期**：构建脚本参数化 + 一次冒烟 ≈ 1–2 天；NEON 版搜索 ≈ 半天（含 benchmark 对照，按 AGENTS.md 第 7 条要留前后数据）；其余是拿机器跑 `--tag-check` / `--ui-check` 那一堆探针。

### 2.2 非 Windows 的 arm64（Linux/macOS/BSD）

arm64 本身不再是问题，问题全部落到下一节的跨平台 UI 上——和 x86-64 版本的工作量一样，没有额外架构成本。

### 2.3 其他架构

- **32 位 x86（i686）**：LLVM-MinGW 支持，但 50–90 MB 工作集目标下地址空间不是问题、需求也存疑；`intptr_t` 相关性未审计，不建议做。
- **RISC-V / LoongArch**：Windows 上无原生支持；若走 Linux 移植则随工具链顺带，不属于本轮范围。

---

## 3. 平台维度

先明确一个判断：**"跨平台"的 90% 成本不在架构、不在系统 API，而在 6 万行的自绘 UI 外壳。**
`ShellRenderer` 抽象的是"GDI 还是 D2D"，两者都是 Windows；真正的壳是 `main.cpp` 里 29,349 行 Win32 消息泵 + 40 个 `paint*` + 20 个面板文件（chatpanel 2702、terminalpanel 2695、peekview 1351、findbar 1134、diffview 1020、inlinechat 988、menupopup 941、suggestlist 871、icons 711……）。这部分换平台 = 重写，不是改 `#ifdef`。

| 平台 | 可行性 | 判断依据 | 主要缺口 |
|---|---|---|---|
| **Windows x86-64** | 已实现 | — | — |
| **Windows arm64** | **高** | 见 §2.1 | 工具链参数化 + 实机验证 |
| **macOS（arm64 / x64）** | **低–中（需数月）** | Scintilla 有官方 Cocoa 后端（不会白手写编辑器）；但整个外壳、20 个面板、菜单、剪贴板、触摸、IME、文件关联、图标栅格化都要用 Cocoa/AppKit 重写；`wchar_t` 变 4 字节 | ① 自绘壳 → AppKit/CoreGraphics/CoreText ② 1,253 处 `SendMessageW(SCI_*)` 要换成 Scintilla 的方法调用 ③ WIC→ImageIO、WinHTTP→NSURLSession、ConPTY→`openpty`、`ReadDirectoryChangesW`→FSEvents、注册表→`Info.plist`/LaunchServices ④ 分发要签名+公证 ⑤ 中文/日文 IME 走 Cocoa 输入法体系，与 `WM_IME_*` 语义完全不同 |
| **Linux（x64 / arm64）** | **低–中（需数月）** | Scintilla 有 GTK 后端可复用编辑器控件；但其余同 macOS | ① 同上外壳 ② X11/Wayland 双路径 ③ IME（fcitx/ibus 走 GTK IM 上下文）④ GTK+Cairo/Pango/fontconfig 依赖会打破"7.1 MB 单 exe、无外部依赖"的项目身份，静态链接后体积与工作集双双上扬（工作集 50–90 MB 的红线有风险）⑤ `wchar_t` 4 字节、路径编码从 UTF-16 转 UTF-8 |
| **BSD（FreeBSD/OpenBSD/NetBSD）** | **≈ Linux + 小修补** | 有 Linux 版后增量很小 | `kqueue` 替代 `ReadDirectoryChangesW`、`/dev/ptmx`、GTK 栈在 BSD 上齐全 |
| **HaikuOS** | **很低（不建议）** | 关键前提不成立：**Scintilla 官方平台只有 Win32 / GTK / Cocoa / Qt / wx，没有 Haiku 后端**。要跑就得自己写一份 `PlatHaiku`（Scintilla 的分层文档里明确说有 portability library，可写但约千行量级，且跟上游 Scintilla 5.6.9 持续 diff），外壳还要用 BeAPI（BView/BWindow）重写 | 用户基数极小、生态残缺，投入产出比最差 |
| **HarmonyOS（NEXT / 5.x）** | **低（本质是重写产品）** | 不是 POSIX 桌面：应用是 HAP 包（ArkTS/ArkUI 或 NDK 原生 + XComponent），有 Ability 生命周期、签名与上架审核；已有的先例（Meld 移植为 MeldNext）是 **ArkTS 重写 UI + C++ 核心（Scintilla/Lexilla 经 OpenGL ES 渲染进 XComponent）+ NAPI 桥接**，只复用了核心引擎 | ① 必须放弃这套外壳，UI 全用 ArkUI 重来，或者自建 OpenGL ES/Vulkan 渲染器 ② 文件系统受沙箱/用户授权约束，桌面式"打开任意目录"要适配文件管理器 ③ WinHTTP/ConPTY/WIC/注册表全部无对应，换 OHOS 网络/沙箱/图像 API ④ 应用商店分发与"零收集、自由共享"的立场需要重新对齐 ⑤ 若真要做，合理形态是"分享同一 C++ 内核的另一个前端"（手机/PC 2in1），不是这个仓库的移植 |

### 3.1 所有非 Windows 平台共有的前置改造（按依赖顺序）

1. **`wchar_t` 语义问题（最先做，影响所有文件）**——93 个文件、2,304 处 `wstring`、5,231 处 `L""`。非 Windows 的 `wchar_t` 是 4 字节（UTF-32），现在代码是把它当 UTF-16 用的（代理对、`MultiByteToWideChar` 转换、和 Scintilla 的 UTF-8 互转）。要么全仓换成 `char16_t`/`std::u16string`（机械但量大），要么统一走 UTF-8 `std::string`（更彻底，但要动 i18n 表与所有 `T(Str)` 调用点）。**这一步与平台无关，先做完对 Windows 端零影响，是后面一切的地基。**
2. **抽出 `platform/` 层**——文件 I/O（`shellutil` 里的 `readTextFile`/`writeFileAtomic`）、进程与 PTY、HTTP、文件监视、配置目录、剪贴板、文件关联、图标与字体加载、回收站、单实例。现状里这些直接散在 `shellutil.cpp`、`workspacewatch.cpp`、`httpget.cpp`、`terminal.cpp`、`lsp.cpp`、`ai.cpp`、`fileassociation.cpp` 中，每处都先要接口化。
3. **Scintilla 调用面收口**——219 种 `SCI_*` / 1,253 处 `SendMessageW` 封成一个 `Editor` 适配器（Windows 后端继续 `SendMessageW`，Cocoa/GTK 后端调对应类的方法），顺带把 `suggestlist.cpp` 里"子类化 `ListBoxX` 窗口"这种 Win32 专属技巧标为"仅 Windows 后端实现"。
4. **渲染层加第三个后端**——`ShellRenderer` 现在是 Gdi / Direct2D。若走 Linux，应扩成一张 2D canvas 接口（矩形/圆角/文本/位图/裁剪），GDI/D2D/Cairo(CoreGraphics) 各自实现；`icons.cpp` 的字体栅格化（codicon/seti 4× 超采样 + 裁剪）和 40 个 `paint*` 要迁到该接口上。**这是最重的一块，也是唯一没有"现成开源件直接替换"的部分。**
5. **IME 与文本输入**——`WM_IME_*` / `VK_*` / `ToUnicode` 那套要换成 Cocoa `NSTextInputClient` 或 GTK `GtkIMContext`；中文日文输入法在这个项目里是刚需（i18n 四语）。

---

## 4. 结论与建议

**一句话**：`arm64` 是"改一改就能上"的真选项，`跨平台` 是"另起一个壳"的大工程；两者不要捆在一起决策。

### 推荐路线

- **必做（收益明确、成本低）**：**Windows x86-64 + Windows arm64 双架构**。把 `build.ps1` / `build-editor.ps1` / `tests/run.ps1` 的 `Arch` 参数打通到 `aarch64-w64-mingw32`（脚本里 `$Arch` 参数已经存在但只用于 `-march`，没有切三元组），`search.cpp` 补 NEON 分支，找一台 ARM64 机器跑一遍探针。预计 1–2 天工程量 + 验证。这也顺带补上"如何在 ARM Windows 上跑"这个用户真实痛点。
- **可做（不改变产品形态的地基）**：把 `wchar_t → char16_t`（或 UTF-8）和 `platform/` 接口化作为**独立重构**推进。它让 Windows 端代码更干净、为将来留门，但**不要**以"要跨平台了"为名一上来就动壳层。
- **不建议现在做**：Linux/macOS 的完整移植（6 万行自绘壳重写、数月全职、且 GTK 依赖会破坏"单 exe + 50–90 MB 工作集"的立项约束、没有主力机验证）。若将来真做，顺序是 **Linux 先行（Scintilla GTK 可省掉编辑器控件）→ macOS → BSD**，且应先做第 3.1 节的 1–4 步，避免两套壳分叉。
- **HaikuOS**：不建议。没有 Scintilla 后端，等于同时重写编辑器控件和外壳，受众几乎为零。
- **HarmonyOS**：不建议按移植理解。若要做，是"同一 C++ 内核 + ArkUI 新前端"的另一个产品（参考 MeldNext 的形态），本仓库的 29k 行 `main.cpp` 一行都不会复用。

### 如果一定要给一个数字

| 目标 | 级别 | 粗估（单人） |
|---|---|---|
| Windows arm64 原生 | 工程 | 1–2 天 + 实机验证 |
| Windows arm64 + NEON 搜索 | 工程 | +0.5 天 |
| ①`wchar_t` 统一 + ②`platform/` 抽层 | 重构 | 2–4 周（对 Windows 零回归，需测试兜底） |
| ③Scintilla 适配器 + ④渲染层第三后端 + ⑤IME | 重写 | 2–3 人月（Linux 首个平台） |
| macOS 追加 | 重写 | +1–2 人月 |
| BSD 追加 | 小增量 | +0.5–1 周 |
| Haiku | 重写 Scintilla 后端 + 外壳 | 2–4 人月，且无生态 |
| HarmonyOS | 另一个前端 | 不可按本表估算 |
