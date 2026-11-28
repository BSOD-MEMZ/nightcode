# 比 NPP 更好：可选的开源编辑器底座

> 结论：**Notepad4** 是唯一同时满足"比 NPP 快、许可证还能给你用、纯 C++ Win32"的项目。
> 更关键的一点是：**NPP「手感差」不是 Scintilla 的问题，是 NPP 没把 Scintilla 的能力接出来。** 多光标、多重选区在 Scintilla 5 里原生就有，NPP 只是没用。

---

## 一、先拆清"手感"到底是什么

用户说的"手感"，其实是四件互不相干的事，来源完全不同：

| 维度 | 具体表现 | 靠什么解决 |
|---|---|---|
| **输入延迟** | 按键到字形上屏的 ms 数 | 渲染路径（DirectWrite 字形缓存）+ 输入法集成 + 不做同步 IO |
| **编辑模型** | 多光标、列选择、多重选区、跳转 | 编辑器内核 API |
| **结构感知** | 符号跳转、重命名、括号匹配、折叠 | LSP / tree-sitter |
| **命令层** | 命令面板、模糊跳转、快捷键可配 | UI 外壳 |

NPP 在 1 上不差（Scintilla 已经很快），在 **2、3、4 上落后**。所以"换个编辑器手感更好"往往意味着"换掉了 1"，代价是内存。**要同时拿到，只能是在 Scintilla 之上把 2/3/4 补上。**

---

## 二、候选逐个看

### ★ Notepad4 —— 最值得看的一个

[zufuliu/notepad4](https://github.com/zufuliu/notepad4)，基于 Notepad2 / Notepad2-mod 用**现代 C++ 重写**的 Scintilla 编辑器。

- **许可证 BSD-3-Clause**（[winget 记录](https://winget.tech/app/notepad4)、[License 提交](https://github.com/zufuliu/notepad4/commit/3bed2c2)）—— **这是决定性的**。NPP 是 GPL-3.0，你一行都不能拿；Notepad4 是 BSD，你可以 fork、改名、闭源商用，只保留版权声明。
- **官方按 CPU 指令集分发 SSE2 / AVX2 / AVX512 三个版本**，针对大文件扫描做了专门优化（[中文介绍](https://gitee.com/anydev/notepad4)）。这正是你在意的"性能"。
- 纯 Win32 Native C++，无 Qt / 无 .NET、无 Chromium；体积比 NPP 还小。
- 编码处理是它的强项：默认 UTF-8，自动检测 GB2312 / Big5 / Shift-JIS。
- 自带 matepath 文件浏览器（对应 NPP 的工程面板缺失）。
- 活跃维护，是目前 Notepad2 生态唯一长期维护的分支。

**短板**：功能刻意做得极简，没有插件系统、没有 LSP、没有多标签的工程视图（标签是有的）。定位介于系统记事本和 Notepad3 之间。

**对你的意义**：这就是"现成的、许可证干净的、性能更强的 NPP"。你 fork 它，等于跳过了 NPP 那条路的所有法律风险，直接从更快的起点出发。

---

### SciTE —— 引擎性能的绝对上限，但没法用

Scintilla 作者的参考实现，纯 Win32 + Scintilla。社区里公认"处理超大文件最快的就是 SciTE"（[讨论](https://www.heise.de/forum/heise-Developer/News-Kommentare/Editor-Sublime-Text-schneller-mit-ueberarbeitetem-Interface-und-Erweiterungen/Re-Open-Source-Alternativen/posting-31039808/show/)）。

但是它"除此之外简陋到不能忍"。**它的价值是当作"性能基准线"**：如果你做的东西比 SciTE 打开同一文件还慢，说明你的壳写错了，不是引擎的问题。许可证 HPND，同样可商用。

---

### CudaText —— 功能强，但语言选错了

[Alexey-T/CudaText](https://github.com/Alexey-T/CudaText)，Lazarus / Free Pascal 写的，Scintilla 内核，功能比 NPP 丰富（多光标、列编辑、代码树、插件 Python 化）。

**但它是 Pascal / Lazarus，不是 C++ Win32。** LCL 的 Win32 后端会有额外抽象层和内存开销，启动也不如原生快。你明确要求"纯 C++ Win32"，它直接出局。仅作功能参考。

---

### Kate —— 手感好，但 Qt

KDE Advanced Text Editor，LSP 内置、正则替换强、大文件表现不错，Windows 版是原生构建（[评测](https://www.makeuseof.com/best-apps-open-large-files-windows/)）。但 **Qt**，你上一轮已经排除了。而且 Qt 的 Windows 部署体积和内存开销都不符合 4GB 目标。

---

### Helix / Kakoune / Neovide —— 另一条路的诱惑

Terminal 系，或者 Rust/Neovim GUI。启动快、内存低（Helix 二进制 16KB 级），但：
- 模态编辑，和"仿 VSCode"目标正面冲突；
- Helix 没有 GUI，官方只提到"未来可能做 WebGPU 前端"（[说明](https://pcnmobile.com/tools/helix/)）；
- 安装体积反而不小（Helix 的 Nix closure 259MB，主要是 grammar 和 LSP，[数据](https://github.com/orbsh/wiki/commit/572fbf5e90c504e73e3f761b2f94a2cb1063016d)）。

**唯一有价值的变体**：Neovim 当**无头内核**，你自己写 Win32 GUI 前端去接它的 UI 协议（[nvim_ui_attach / msgpack-rpc](https://neovim.io/doc/user/api-ui-events/)）。这样你白拿了 Neovim 的编辑模型、LSP、tree-sitter、生态，自己只负责画。**但**：Neovim 的编辑模型是模态的，要包成 VSCode 手感等于给它套一层假的命令层，体验会很别扭。不推荐，除非你想做 Vim 系产品。

---

### BowPad —— 提一下但不建议

Windows 上的 Scintilla 小编辑器，Ribbon UI。⚠️ 它的一些分发渠道标注"个人及非商业使用"限制，许可证状况需要你亲自核实，**不要直接当底座**。

---

## 三、横向对比

| 项目 | 语言/栈 | 许可证 | 大文件 | 手感 | 能否作底座 |
|---|---|---|---|---|---|
| **Notepad4** | C++ / Win32 / Scintilla | **BSD-3** | ★★★★★ (AVX2/512) | ★★☆ | ✅ **最佳** |
| Notepad++ | C++ / Win32 / Scintilla | GPL-3 ✗ | ★★★★ | ★★☆ | ✗ 法律风险 |
| SciTE | C++ / Win32 / Scintilla | HPND | ★★★★★ | ★☆ | ⚠️ 只能当基准 |
| CudaText | Pascal / LCL | MPL-2.0 | ★★★☆ | ★★★☆ | ✗ 不是 C++ |
| Kate | C++ / Qt | LGPL/GPL | ★★★★ | ★★★★ | ✗ Qt |
| Helix | Rust | MPL-2.0 | ★★★★ | ★★★★ | ✗ 无 GUI |
| BowPad | C++ / Win32 | 待核实 | ★★★ | ★★☆ | ⚠️ |

---

## 四、最关键的一个技术发现

**NPP 手感差的根因，不是 Scintilla 不行，是 NPP 没接 Scintilla 的能力。**

Scintilla 5 原生支持：
- **多重选区**：`SCI_SETMULTIPLESELECTION`、`SCI_ADDSELECTION`、`SCI_MULTIPLESELECTADDNEXT`（= VSCode 的 Ctrl+D 选中下一个相同词）
- **列选择 / 矩形选区**：`SCI_SETRECTANGULARSELECTIONANCHOR`
- **虚拟空格**（光标可以停在行尾之外）
- **多光标独立撤销组**
- **按行的样式缓冲**（大文件时只保留可视区的 style）

也就是说：**你要的"VSCode 手感"，Scintilla 内核层面已经全都有了，缺的只是外壳去接线。** 这大幅降低了你的工程量——不用自己实现编辑内核，只需要写命令层。

同理，`SCI_SETILEXER` + 延迟着色能解决大文件卡顿；`SCI_GETTEXTRANGE` 按可视区取文本能做精确的 minimap。

---

## 五、建议的路线

**Fork Notepad4，而不是从零写，也不是 fork NPP。**

1. **第 1 周**：clone Notepad4，编译（VS2022，选 AVX2 配置），跑通。它的代码量比 NPP 小一个数量级，两天能看完主干。
2. **第 2 周**：接出 Scintilla 的多重选区 API，做 Ctrl+D / Ctrl+Shift+L / 列选择。**这是单位投入产出比最高的"手感升级"**——半天工作量，体验质变。
3. **第 3 周**：加 command palette（一个自绘浮层 + 字符串模糊匹配，200 行）+ 快捷键表导入。
4. **第 4 周起**：多线程搜索（fork 自 NPP 的搜索代码不行，GPL；照我上一份文档的思路自己写）、文件树、LSP 客户端。

**收益**：你从一个 BSD 的、已经比 NPP 快、代码量小得多的基座出发，不用碰任何 GPL 代码，还白拿了编码检测、matepath 文件浏览器、多语言词法定义。

---

## 六、注意

- **Notepad4 的 BSD-3 只覆盖 zufuliu 自己的代码**；它内嵌的 Scintilla / Lexilla 是 HPND，两者都要保留版权声明。这是唯一义务，很容易满足。
- **不要从 NPP 抄任何代码**，包括搜索结果排序、编码检测、"在文件中查找"逻辑——它是 GPL-3.0，传染性很强，抄一次你的整个产品就得开源。
- **AVX512 版本有降频风险**，分发给用户时默认用 AVX2（2013 年后的 x64 CPU 基本都有）。
- Notepad4 的 UI 是极简风，改成 VSCode 布局要动的地方不少（菜单、工具栏、状态栏、Tab 栏），但这层是可选的、渐进式的。
