# NightCode 技术选型：几个可行方案

> 目标约束：Windows 原生、拒绝 Electron/Chromium、Qt 难接受、主力机 4GB RAM、体验仿 VSCode、尽量复用开源。

---

## 0. 先把目标拆开，看清真正的成本在哪

"体验完全仿照 VSCode"其实包含四层，成本差异是数量级的：

| 层次 | 内容 | 复刻难度 | 占比 |
|---|---|---|---|
| L1 外观布局 | 活动栏 / 侧栏 / 编辑区 / 面板 / 状态栏 + 主题配色 + 图标 | 低（1-2 人月） | 10% |
| L2 交互 | 命令面板、快捷键体系、多光标、查找替换、拖拽分屏 | 中（3-6 人月） | 15% |
| L3 编辑内核 | 大文件、语法高亮、折叠、增量解析、IME、Unicode | 中高（6+ 人月） | 25% |
| L4 扩展生态 | VS Code 扩展 API + Marketplace + 成千上万插件 | 极高（数人年） | 50% |

**关键判断：L1~L3 全都能靠开源拼出来，L4 才是真正的护城河，也是"看起来像 VSCode 但用起来不像"的分水岭。**
所以每个方案必须回答一个问题：**你打算怎么处理 L4？**
- 不兼容 VS Code 扩展，自建少量插件 → 你必须接受"像 VSCode 的编辑器"，而不是 VSCode 替代品。
- 兼容 VS Code 扩展 → 你几乎必然要养一个 Node 扩展宿主进程，那 4GB 机器上就又要多 100-200MB。

---

## 1. 可复用的开源素材清单（按"拿来就能用"排序）

| 组件 | 项目 | 许可证 | 说明 |
|---|---|---|---|
| 编辑内核（最成熟） | **Scintilla + Lexilla** | HPND（类 BSD，可商用闭源） | Notepad++ / SciTE 的引擎。C++，纯 Win32 控件，支持 DirectWrite 双向文本，几十万行文件无压力。**RAM 层面几乎没有比它更强的选择。** |
| 编辑内核（Rust） | **Lapce 的 `lapce-core` / rope** | Apache-2.0 | 基于 Rope 的文本模型，天然适合增量编辑。 |
| 语法解析 | **tree-sitter** + 官方 grammar | MIT | 增量解析，各语言 grammar 现成，比 TextMate 正则高亮更准（能拿语义 token）。 |
| 语言能力 | **clangd / rust-analyzer / gopls / pyright / TS server** | 各自开源 | LSP 是标准协议，客户端自己写一份就行，不用重造语言服务。 |
| 搜索 | **ripgrep**（可作库或子进程） | MIT | VSCode 搜索就是它，直接复用。 |
| Git | **libgit2** 或直接调 git CLI | GPL-2-with-linking-exception / 无 | 建议先用 CLI，省一堆事。 |
| 终端 | **Windows ConPTY** + 自己渲染，或嵌入 **Windows Terminal** 的 `terminal` 控件 | MIT | 别自己写 PTY。 |
| 字体渲染 | **DirectWrite** | 系统 | 不要用 GDI 默认路径，中文/连字要靠它。 |
| 2D 渲染 | **Direct2D + Direct3D 11** | 系统 | 天然 GPU 加速，D3D11 在 4GB/老核显机器上比 D3D12/Vulkan 稳。 |
| UI 框架（若不自绘） | **WinUI 3 / Windows App SDK**，或 **WPF + AvalonEdit** | MIT | WinUI3 更现代但 XAML 冷启动和内存一般；WPF 老但成熟，AvalonEdit 有已知的大文件卡顿问题。 |

---

## 2. 方案 A：Fork Zed，吃现成的 Rust 原生编辑器

**做法**：以 Zed 为底座，Windows 版已经是原生实现（DirectX 11 渲染 + DirectWrite 文本），改品牌、改布局、改快捷键，往 VSCode 的方向调。

- 2025-10-15 起 Zed 官方支持 Windows，且有全职 Windows 团队，不再是你自己啃平台适配（[Zed 博客](https://zed.dev/blog/zed-for-windows-is-here)、[Windows 进展报告](https://zed.dev/blog/windows-progress-report)）。
- 已有：tree-sitter 高亮、LSP、多光标、Vim 模式、命令面板、SSH/WSL 远程、AI 补全、协作。

**优点**
- 起步速度最快：一周内你就有一个真·原生、性能顶级的 IDE。
- 编辑体验（性能、大文件、多光标）比你自己写两年还好。
- GPU 渲染，滚动丝滑，正好满足"性能要强"。

**缺点**
- **GPL-3.0**。Zed 主程序是 GPL，你要闭源分发基本没戏；GPUI 部分许可证需逐个 crate 核对，不能想当然。
- **不是 VSCode 的 UI**。Zed 是"Vim 一派的现代编辑器"审美，要改成 VSCode 布局 = 和 GPUI 打架。
- 内存没传说中低：空载通常也在 300MB+，开 rust-analyzer 后轻松上 1GB。4GB 机器只是"能用"，不是"轻"。
- 改别人的大型 Rust 代码库，学习曲线陡；升级上游会一直冲突（你等于在维护一个 fork）。

**适合**：你想要的是"一个很强的原生编辑器"而不是"VSCode 克隆"，且不介意 GPL。

---

## 3. 方案 B：Fork Lapce，Apache-2.0 的轻量 Rust 编辑器

**做法**：以 Lapce 为底座（Apache-2.0，可闭源商用），把 Floem 写的 UI 重新按 VSCode 的布局和皮肤做一遍。

- 纯 Rust，Floem 自绘 UI + wgpu GPU 渲染；安装包约 60MB，空载约 100-200MB（[Lapce 概览](https://github.locker/lapce/lapce/README.md)、[Lapce 架构分析](https://estelledc.github.io/study/projects/lapce/)）。
- 已有：内置 LSP、远程开发（类 VSCode Remote）、WASI 沙箱插件、终端、Vim 模式。

**优点**
- **许可证最友好**：Apache-2.0，商业闭源没问题，这是它相对 Zed 的最大优势。
- 内存/启动最接近你的目标，比 Electron 系低一个数量级。
- Rust + Rope 内核，大文件表现好；插件用 WASI 隔离，安全模型清晰。

**缺点**
- UI 是自绘的，**要"完全像 VSCode"就得把 Floem 的组件库重写一遍**（滚动、树、Tab 拖拽、浮层、右键菜单），工作量不小。
- Windows 上历史遗留问题多：IME（中日韩输入）在 Floem 上出过不少 bug（[例](https://github.com/lapce/floem/issues/908)），字体渲染在不同后端有差异。中文输入法是你必须重点验证的第一件事。
- 社区和插件生态远小于 VSCode，WASM 插件写起来也不如 JS 顺手。
- 上游迭代方向未必和你的产品一致，fork 久了会分叉。

**适合**：想要"代码归自己、许可证干净、内存极低"的原生 IDE 底座，能接受 UI 层重做。

---

## 4. 方案 C：自建 Win32/C++ 外壳 + Scintilla 编辑内核（最低占用）

**做法**：C++ + Win32（或 Rust + windows-rs）写外壳，Direct2D/DirectWrite 自绘，内嵌 Scintilla 作为文本视图，自己实现 LSP 客户端、文件树、Tab、面板、命令面板。

- Scintilla 许可证是 HPND 类（[全文](https://scintilla.org/License.txt)），可商用、可闭源，只需保留版权声明；原生支持 `SC_TECHNOLOGY_DIRECTWRITE`。
- 已有 WinUI 3 的封装可参考：**WinUIEdit**（Scintilla 的 WinRT 包装，C++，早期阶段，220 star，[仓库](https://github.com/BreeceW/WinUIEdit)）。它证明了这条路可行，但也说明这类封装都还很嫩。

**优点**
- **内存下限最低**：空载 30-80MB 完全可期，启动 <200ms，4GB 机器上真正"无感"。这是唯一能正面回答"占用越低越好"的方案。
- 完全掌控渲染与交互，VSCode 的布局/配色/快捷键 100% 可复刻（因为都是你自己画）。
- 没有第三方 UI 框架的许可证和 API 束缚。

**缺点**
- **工作量最大**：编辑内核之外的 80% —— 分屏布局、拖拽、浮层、设置系统、扩展机制、终端、Git 面板、调试器 UI —— 全部自己写。
- Scintilla 只解决"文本视图"（高亮、折叠、多光标的基本形态），**LSP 客户端、符号索引、搜索结果面板都要另写**。
- C++ 的 UI 自绘代码维护成本高；团队要能写 Win32 消息循环、DPI、无障碍（UIA）。
- 一个人做，12 个月内大概只能做到"好用的 Notepad++ 级别"，做不到 VSCode 级别。

**适合**：性能/占用是硬指标，接受"先做编辑器、后做 IDE"的长期路线。

---

## 5. 方案 D（不推荐，但必须提）：WebView2 + Monaco

原理上是"原生外壳 + 只把编辑区/整个 workbench 放进 WebView2"，比 Electron 省安装包和一点内存。

- 但 **WebView2 内核仍然是 Chromium**：多进程（浏览器/渲染/GPU/utility），空载 200-300MB 起步，复杂页面轻松 500MB+。WhatsApp 从 UWP 原生版换到 WebView2 后，登录前就 300MB、同步后 1.2GB（[报道](https://windowsforum.com/threads/why-windows-apps-hog-ram-electron-and-webview2-explained.392960/)）。
- 在 4GB 机器上，这等于把系统可用内存再吃掉 1/5。
- 唯一价值是"能直接用 Monaco"（VSCode 的编辑器和语言服务全现成）。

**结论**：与你的核心目标直接冲突，排除。如果要浏览器路线，不如干脆做 **code-server 那种远端方案**（UI 在浏览器、算力在服务器，[code-server](https://coder.com/docs/code-server)），本地机器只当瘦客户端——但这已经不是"Windows 原生 IDE"了。

---

## 6. 横向对比

| 维度 | A: Fork Zed | B: Fork Lapce | C: Win32+Scintilla 自建 | D: WebView2+Monaco |
|---|---|---|---|---|
| 许可证自由度 | ✗ GPL-3 | ✓ Apache-2.0 | ✓ 最自由 | ✓ 但生态受限 |
| 空载内存 | ~300-600MB | ~100-250MB | **~30-80MB** | ~250-400MB |
| 达标 4GB 机器 | 勉强 | 好 | **极好** | 差 |
| 像 VSCode 的难度 | 高 | 中（重写 UI） | 低（自己画） | **最低（直接用）** |
| 到可用 MVP 的时间 | **1-2 周** | 1-2 月 | 3-6 月 | 2-4 周 |
| 到"VSCode 级 IDE" | 很难（生态） | 很难（生态） | 极难（全自建） | 中（可接 VS Code 扩展） |
| 长期维护风险 | 上游分叉 + GPL | 上游分叉 | 全靠自己 | Chromium 依赖 |

---

## 7. 我的建议：**B 为主干，C 的技术栈做关键模块，A 只用来抄作业**

理由：

1. **4GB 是硬约束，那就排除一切 Chromium。** A/B/C 里只有 C 能真正"轻到无感"，但 C 的工期会拖死你。B 在"轻"和"现成"之间是唯一的平衡点，而且 **Apache-2.0 是能做生意的前提**。
2. **不要为了"像 VSCode"去 fork VSCode。** 视觉层（L1）很便宜，随便哪个方案都能做到 90% 像；决定用户是否留下的 L4，任何原生方案都得自己想办法。既然都要自建，就选代码归属清晰的底座。
3. **Zed 当参考实现看，别当底座。** 它的 GPUI 在 Windows 上是 DirectX 11 + DirectWrite 的完整范例，抄它的渲染/文本布局思路很有价值；但 GPL 会锁死你的商业模式。

落地顺序建议：

1. **第 0 步（1 周）**：先用 Lapce 官方 Windows 版跑一遍你的真实项目 + 中文输入法 + 4GB 机器实测内存。若 IME 或字体不可接受，**立刻转 C**，别在 Floem 上填坑。
2. **第 1 步（1-2 月）**：把编辑器内核抽成独立 crate，UI 层按 VSCode 布局重写（活动栏/侧栏/编辑区/面板/状态栏），实现命令面板 + 快捷键映射（直接导入 `keybindings.json` 格式）。
3. **第 2 步**：LSP 客户端 + tree-sitter 高亮 + ripgrep 搜索 + ConPTY 终端 + Git 面板。做到这里，日常自用已经够了。
4. **第 3 步（可选）**：插件。要么走 WASI（Lapce 现成），要么**起一个 Node 扩展宿主进程去兼容 VS Code 扩展 API**——后者是唯一通往 L4 的路，但要额外 150MB+ 内存，建议做成可选、默认关闭。
5. **始终留后路**：UI 层和编辑内核之间保持清晰接口。如果哪天决定换 Scintilla 内核，只换一层。

---

## 附：几个容易踩的坑

- **VS Code 的 Marketplace 不能给第三方产品用。** 微软的 [Marketplace 条款](https://github.com/microsoft/vscode-docs)限制非微软产品访问；Code-OSS（MIT）也不含微软专有扩展。自建市场或走 Open VSX。
- **别用微软的 VS Code 构建产物**，其许可证只允许原样使用；要 fork 只能 fork Code-OSS 源码。
- **中文输入法**是原生自绘 UI 的头号杀手，任何方案第一周就要验证：候选窗定位、光标跟随、composition 事件、标点。
- **大文件**要有降级策略（超过 N MB 关闭高亮/折叠/LSP），VSCode 就是 50MB 起关功能。
- **DPI 缩放**：Win32 自绘要处理 125%/150% 和跨屏移动，这块坑很深。
