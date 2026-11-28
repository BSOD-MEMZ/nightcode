# Notepad++ 的技术栈，以及 NightCode 如何在同等占用下做得更快

> 结论先行：**NPP ≈ 「纯 Win32 + STL 的外壳」+ 「Scintilla 文本引擎」+ 「Boost.Regex(PCRE) 做正则」+ 「pugixml 读配置/高亮定义」**。
> 这套组合没有一行 UI 框架代码，所以它能做到 5MB 就占 5MB。你要的东西，就是把 NPP 的架构"拆开重装"：**Scintilla 白拿（许可证允许商用闭源），外壳自己写，搜索自己用多线程重写——NPP 在这里恰恰是短板。**

---

## 一、NPP 到底用了什么

| 层 | 技术 | 许可证 | 说明 |
|---|---|---|---|
| 语言/工具链 | C++ / MSVC v143 (VS2022) | — | 一个 sln 产出 3 个目标：`notepad++.exe`、`libScintilla.lib`、`libLexilla.lib` |
| UI | **纯 Win32 API + STL**，无任何 UI 框架 | — | 就是消息循环 + 子窗口 HWND，官方描述："uses pure Win32 API and STL which ensures a higher execution speed and smaller program size" |
| 编辑内核 | **Scintilla 5.x**（静态链入） | HPND（类 BSD） | 文本存在 gap buffer，行首偏移是另一个带 step 的 gap buffer，**每字符还有一个 style 字节** → 内存约为文件大小的 2 倍 |
| 语法高亮 | **Lexilla**（原 SciLexer） | HPND | 按语言一个 lexer，纯 C++ 状态机，不依赖正则引擎 |
| 正则 | **Boost.Regex（PCRE 语义）** | Boost（宽松） | NPP 始终用 Boost 版构建，而非 Scintilla 自带的 C++11 ECMAScript |
| 配置/高亮定义 | **pugixml** | MIT | 8.9.3 起从 TinyXML 换到 pugixml（[更新日志](https://www.neowin.net/software/notepad-893/)） |
| 文本渲染 | Scintilla 的 GDI 路径，可选 `SC_TECHNOLOGY_DIRECTWRITE` | — | DirectWrite 支持双向文本/复杂脚本 |
| 主程序许可证 | **GPL-3.0** | — | 这是关键：**NPP 的代码你不能拿，但它的依赖你全都能拿** |

参考资料：[BUILD.md](https://github.com/notepad-plus-plus/notepad-plus-plus/blob/master/BUILD.md)、[Scintilla License](https://scintilla.org/License.txt)、[Scintilla 作者关于 gap buffer 的说明](https://lists.geany.org/pipermail/github-comments/2017-August/010400.html)。

### 由此得到的三条推论

1. **NPP 的"低占用"不是黑科技，是"什么都不加"**。没有 Chromium、没有 Qt、没有 .NET 运行时，进程就是 exe + 几个堆分配。**你也能做到，甚至做得更低**，因为 NPP 已经背了一些历史包袱（一堆全局状态、`_stricmp` 时代的老代码）。
2. **Scintilla 就是这个赛道的天花板级内核**，20 多年打磨。自己在 4GB 机器上重写一个更好的，不现实。**必须复用。**
3. **NPP 的短板正好是你的机会**：Find in Files 是**单线程**的，社区提了多年的多线程 issue 一直没落地（[#3562](https://github.com/notepad-plus-plus/notepad-plus-plus/issues/3562)、[#8329](https://github.com/notepad-plus-plus/notepad-plus-plus/issues/8329)）。有用户自己改的多线程版本在同等条件下快 2-3 倍（[实测贴](https://community.notepad-plus-plus.org/topic/27663/improving-find-in-files-performance/14)）。**你从第一天就做对，起跑就赢。**

---

## 二、可以直接拿的开源（按许可证安全性排序）

| 组件 | 项目 | 许可证 | 能不能闭源商用 |
|---|---|---|---|
| 文本引擎 | Scintilla 5.x | HPND | ✅ 只需保留版权声明 |
| 词法高亮 | Lexilla | HPND | ✅ |
| 正则 | **PCRE2**（JIT）→ 建议用它替代 Boost.Regex | BSD-3 | ✅ 比 Boost 更全、有 JIT、API 干净 |
| 配置解析 | pugixml / rapidjson | MIT | ✅ |
| 搜索核心 | **ripgrep 的 `memchr` + `grep-searcher` 思路**（Rust crate，不可直接链） | MIT/Unlicense | ⚠️ 思路可抄，代码不能直链 → 用等价的 C++ SIMD 实现 |
| SIMD 字面量匹配 | 自己写 SSE2/AVX2 的 `memchr` / Teddy | — | ✅ 几百行的事 |
| Git | libgit2 或直接调 git CLI | GPL-2+LE / — | ✅ 前者带链接例外 |
| 终端 | Windows ConPTY | 系统 API | ✅ |
| UI 骨架 | **WTL**（可选） | MS-PL | ✅ 头文件级 Win32 封装，很多老牌 Win32 软件在用 |

⚠️ **不能碰的**：NPP 主程序代码（GPL-3.0）、VS Code 的 Marketplace 与官方构建产物。

---

## 三、目标架构：NightCode

```
nightcode.exe  (Win32, ~1-2 MB, 空载 ~25-40 MB)
├── UI 外壳 (自写 Win32)
│   ├── 主窗口：自定义标题栏、菜单、状态栏
│   ├── 布局：CSplitter（自绘）、Tab 栏（自绘 + 拖拽重排）
│   ├── 侧栏：文件树（虚拟列表，只渲染可见行）
│   ├── 面板：搜索结果 / 终端 / 问题列表（同一套虚拟列表控件复用）
│   └── 主题：VSCode 配色，JSON 解析，运行时热切换
├── 编辑器视图 = Scintilla 子 HWND
│   └── 每个 Tab 一个 Scintilla 实例（复用 SCI_SETDOCPOINTER 共享文档）
├── 后台服务 (std::thread 池)
│   ├── 搜索服务：多线程 + mmap + SIMD 预筛 + PCRE2 JIT
│   ├── 文件监视：ReadDirectoryChangesW（不是轮询）
│   ├── LSP 客户端：异步 JSON-RPC，独立进程
│   └── Git：独立进程 + 异步取状态
└── 三方静态库：Scintilla / Lexilla / PCRE2 / pugixml
```

**关键设计原则：UI 线程永不阻塞。** 所有 IO、搜索、解析都在工作线程，结果通过 `PostMessage` 分批投递（每 16ms 一批，避免消息洪水）。

---

## 四、秒开几 MB 文档：怎么做

NPP 打开 5MB 文件基本是瞬间的，但**超过 ~50MB 会明显卡**，原因是 Scintilla 要把整份文本复制进 gap buffer、逐字符算行首、再给每个字符分配 style 字节。你要做的是：

| 手段 | 做法 | 收益 |
|---|---|---|
| **单次大块写入** | `VirtualAlloc` 一块 + `ReadFile`（或 `MapViewOfFile` 读）→ 一次 `SCI_SETTEXT`/`SCI_APPENDTEXT` | 避免逐行插入的 O(n²) |
| **挂起重绘** | 打开期间 `WM_SETREDRAW(FALSE)` + `SCI_SETUNDOCOLLECTION(0)`，完成后恢复 | 省掉大量无效排版 |
| **延迟词法分析** | `SCI_SETILEXER` 后只对可视区做 styler；或先设 `SCI_SETLEXER(SCLEX_NULL)`，idle 时再 `SCI_COLOURISE` 全文 | 打开时间从"随文件大小线性"变成"随屏幕高度" |
| **超大文件降级** | >20MB：关高亮/折叠/自动换行；>100MB：转只读 + 关 LSP | 保证 100MB+ 也不卡 |
| **UTF-8 零转码** | Scintilla 原生 UTF-8 存储，`SCI_SETCODEPAGE(SC_CP_UTF8)`，检测 BOM | 省一次 5MB 的 wide→utf8 转换 |
| **行号/折叠按需** | `SCI_SETMARGINWIDTHN` 在超大文件隐藏折叠边栏 | 省行首扫描 |

**硬指标**：5MB 文本 < 120ms 可编辑，50MB < 800ms 可滚动，200MB < 3s 可看（只读）。用 `QueryPerformanceCounter` 打点，写进 CI 的基准测试。

---

## 五、搜索几百份代码：怎么做才真的快

这是你能**稳压 NPP 一个数量级**的地方。NPP 单线程扫盘，你的目标是吃满 SSD 和全部核心。

### 5.1 执行模型

```
搜索请求
  → 目录遍历线程 (std::filesystem + 扩展名过滤 / 大小过滤 / 二进制检测)
  → 任务队列（每个文件一个任务，按大小降序排 → 大文件先启动，负载均衡）
  → N 个 worker = min(hardware_concurrency, 8)   // 超过 8 线程对 SSD 无益
  → 每 worker：mmap 整个文件 → 扫描 → 命中写入线程局部结果
  → 每 16ms 汇总一次 → PostMessage 给 UI 增量渲染
  → 支持随时取消（atomic<bool>，每个 chunk 检查一次）
```

### 5.2 扫描内核（决定成败的三层）

1. **字面量快速路径（覆盖 90% 的实际搜索）**
   - 用 SIMD `memchr`/`memmem` 找首字节 → 校验比 → 跳过。
   - 大小写不敏感时用 SSSE3 `pshufb` 做 32 路并行比较，或把 needle 的两种大小写都建表。
   - 多关键字（`foo|bar|baz`）用 **Teddy** 算法：把每个 needle 的前两字节预烘进 nibble 表，一次 shuffle 同时筛所有 needle，块成本是**常数**而非随关键字数线性增长。
   - 实测参考：ripgrep 的字面量搜索能跑 **数 GB/s**（内存热态），普通 SSD 的顺序读上限通常 0.5-3 GB/s——**所以你多半是 IO 瓶颈而不是 CPU 瓶颈**。
2. **正则路径**：PCRE2 + JIT，`pcre2_jit_compile`。单文件 < 4KB 时不 JIT（编译开销不划算）。
3. **二进制/大文件跳过**：前 8KB 里有 `\0` → 判定二进制直接跳过；超过阈值的文件默认跳过但可配。

### 5.3 省下真正的钱

| 优化 | 说明 |
|---|---|
| **mmap 而非 read** | 零拷贝，内核页缓存直接映射；重复搜索同一目录时几乎全在内存里 |
| **不做行切分** | 只在命中点附近向前回溯 `\n` 算行号；不要为每个文件建行索引 |
| **不建索引** | 元数据索引（文件大小+mtime）缓存，文件没变就跳过——增量搜索从"秒"降到"毫秒" |
| **按扩展名预过滤** | 在打开文件之前就排除 `*.obj/*.pdb/node_modules/.git` |
| **线程数限制在 8** | NVMe 上更多线程收益递减，反而增加争抢 |
| **结果不一次性喂 UI** | 命中 10 万条时，先只存 `(文件, 偏移)`，UI 只渲染可见的 20 行 |

**硬指标**：1000 个文件 / 50MB 总量、字面量搜索、冷缓存 **< 300ms**；热缓存 **< 50ms**。同样条件 NPP 约 1.5-3s。

---

## 六、和 NPP 的定位差异（你要守住的东西）

| 维度 | NPP | NightCode 目标 |
|---|---|---|
| 空载内存 | ~20-30 MB | **≤ 40 MB** |
| 冷启动 | ~150-300 ms | **< 150 ms** |
| 大文件 | 50MB 开始卡 | **200MB 只读可流畅** |
| 多文件搜索 | 单线程 | **8 线程 + SIMD** |
| 终端 | 无（插件） | **内置 ConPTY** |
| LSP | 无（插件） | **内置异步客户端** |
| 工程视图 | 无（插件） | **内置 + ReadDirectoryChangesW** |

也就是说：**占用和 NPP 同档，但把它缺的工程能力补上**——这是唯一能在 4GB 机器上跑、又不像 NPP 那样"少半个 IDE"的位置。

---

## 七、落地步骤

1. **D1-D3**：搭 Win32 空壳，把一个 Scintilla 子窗口塞进去，验证中文输入法、DPI、DirectWrite 渲染。**这一步不通过，后面全是白干。**
2. **D1 周**：Tab 管理 + 打开/保存 + 编码检测（UTF-8/GBK/UTF-16）+ 大文件降级。
3. **D2 周**：多线程搜索引擎跑通，做基准测试（对比 NPP 和 ripgrep）。
4. **D3-4 周**：文件树 + 监听 + 命令面板 + 快捷键导入（`keybindings.json` 格式）。
5. **之后**：LSP、终端、Git、插件。

建议从第 3 项开始验证性地写，因为它最容易量出"我们比 NPP 快多少"，也最能建立信心。

---

## 附：几个容易翻车的地方

- **`SCI_SETTEXT` 的入参是 `const char*` + 长度**，NUL 字符要走 `SCI_ADDTEXT` 的字节长度版本，否则截断。
- **每个 Tab 一个 Scintilla 实例**内存不便宜（每实例有样式表、边栏、滚动条）；超过 ~20 个 Tab 考虑 `SCI_SETDOCPOINTER` 共享或做 LRU 卸载。
- **style 字节是 1:1 存储的**，5MB 文件至少 5MB 额外内存。超大文件要主动关掉 styling。
- **ReadDirectoryChangesW 的 buffer 要 > 4KB**，否则递归监视大目录会丢事件。
- **PCRE2 的 JIT 在 Windows 上要开 `PCRE2_JIT_COMPLETE`**，并且栈大小（`pcre2_jit_stack_create`）默认 32KB 对复杂模式不够。
- **不要用 `std::regex`**，比 PCRE2 慢 10-50 倍。
