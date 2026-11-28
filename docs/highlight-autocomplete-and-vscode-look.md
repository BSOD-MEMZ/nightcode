# 语法高亮、自动补全，以及"没有 CSS 怎么做 VSCode 的视觉"

> 附：已在这台机器上把 Notepad4 用 clang/LLVM-MinGW 编译成功并实测（见文末数据）。

---

## 一、语法高亮：三层，按投入递增

### 第 1 层：Lexilla（已现成，直接用）

Notepad4 直接内嵌了 Scintilla 5.x + Lexilla，**已经带了 79 个 lexer 源文件、86 个 `SCLEX_*` 语言 ID**，`src/EditLexers/` 下还有 84 个 `stl*.cpp` 风格定义文件（`stlCPP.cpp` 54KB、`stlSQL.cpp` 48KB、`stlPHP.cpp` 40KB……）。

**你什么都不用做。** 它们是纯 C++ 状态机，不是正则引擎，扫描速度是每字节几个周期的级别。`SCI_SETILEXER` 挂上去即可。

关键特性（很多人不知道）：
- **增量着色**：Scintilla 只为"变脏的行"重跑 lexer，其余从缓存来。所以 50MB 文件滚动时不会全量重扫。
- **延迟着色**：`SCI_COLOURISE(start, end)` 可以只染可视区，打开大文件时不阻塞。
- **79 个 lexer 里包括 CSS/SCSS/Less、JSON、Markdown、TS/TSX、Rust、Go、Kotlin、Swift、Zig、Typst**——覆盖面已经够 95% 的真实使用。

### 第 2 层：把 VSCode 的理念接到 Lexilla 上（关键，且不贵）

VSCode 的高亮是 **TextMate scope**（`source.cpp` → `keyword.control.cpp` → `entity.name.function`），Lexilla 给的是**数字 style ID**（`SCE_C_KEYWORD`、`SCE_C_COMMENTLINE`……）。

两者要对齐，做法是写一张**映射表**：

```
SCE_C_COMMENT      → comment
SCE_C_COMMENTDOC   → comment.block.documentation
SCE_C_KEYWORD      → keyword.control
SCE_C_GLOBALCLASS  → entity.name.type.class
SCE_C_STRING       → string.quoted.double
...
```

84 个 `stl*.cpp` 已经把 style 名字定义好了（`NP2StyleX_Keyword`、`NP2StyleX_TypeKeyword`、`NP2StyleX_DocComment`……），你只需要在它之上加一层 **style ID → TextMate scope 名** 的静态表。**这是一张几百行的表，一天能写完**，写完之后：

- **可以直接吃 VSCode 的 `tokenColors` 主题**（用户能拖一个 VSCode 主题进来就用）
- 语义粒度足够（Lexilla 的 `DocComment`、`TypeKeyword`、`VerbatimString` 等已经比 NPP 细）
- 零运行时开销（查表 + 一次 `SCI_STYLESETFORE`）

### 第 3 层（可选，别一开始做）：tree-sitter

只有当你要 **符号导航、结构选择、精确折叠、语义重命名** 时才需要。tree-sitter 是 C 库、增量解析、内存池 + 引用计数（[设计](https://deepwiki.com/tree-sitter/tree-sitter/7.3-memory-management)），嵌入成本低。

但要注意：
- 它的高亮结果需要另写 **query 文件**（`.scm`），每个语言一份，维护成本实打实；
- 每语言一个 grammar 动态库，**体积会涨**（Helix 的 Nix closure 259MB 主要就是 grammar + LSP）；
- 解析树常驻内存，50MB 文件的 AST 可能是几十 MB。

**建议**：用 Lexilla 做高亮（快、准、零成本），tree-sitter 只在"当前文件"上跑、只用于符号和大纲，用完就丢。**不要拿它当高亮引擎。**

---

## 二、自动补全：别自己写弹窗

**Scintilla 自带补全弹窗**，这是它被严重低估的能力。相关 API 全在 `SCI_AUTOC*`（40 多个）：

```c
// 显示列表：lengthEntered = 已输入的前缀长度（用来高亮匹配部分）
SCI_AUTOCSHOW(lengthEntered, "printf\0puts\0scanf\0");
SCI_AUTOCSETSEPARATOR('\n');        // 列表分隔符
SCI_AUTOCSETTYPESEPARATOR('?');     // 类型分隔符：item?1
SCI_AUTOCSETIGNORECASE(true);
SCI_AUTOCSETFILLUPS("()[]{}");      // 选中后自动补的字符
SCI_AUTOCSETMAXHEIGHT(12);          // 列表最多显示几行
SCI_AUTOCSETSTYLE(styleId);         // 弹窗自己的字体/配色
```

它的行为已经和 VSCode 很像：**前缀过滤、键盘上下选、Tab/Enter 确认、Esc 取消、点外部自动消失**。而且是原生子窗口，不占你的 UI 循环。

### 补全数据从哪来（分三级，逐级上）

| 级别 | 来源 | 成本 | 效果 |
|---|---|---|---|
| L0 | 文档内单词（Notepad4 已有：`AutoC_AddDocWord`） | 0（已实现） | 像 Notepad++ 的单词补全 |
| L1 | 语言关键字表（Notepad4 已有：`AutoC_AddKeyword` + `EditAutoC_Data0.h`） | 0（已实现） | 关键字 + API |
| L2 | **LSP `textDocument/completion`** | 中 | VSCode 级：类型信息、字段、参数、排序 |

**L2 的接法**（这是重点）：LSP 返回的是结构化 item 列表，你要把它序列化成 Scintilla 的字符串列表：

```
item.label + "?" + kind    // kind 用数字，配 icon
```

然后用 `SCI_REGISTERIMAGE` 注册一套 16×16 的类型图标（方法/字段/类/关键字/变量…），`SCI_AUTOCSETIMAGESCALE` 支持高 DPI。**这样补全列表就有 VSCode 那种带图标的样子了。**

同理，**函数签名提示用 `SCI_CALLTIPSHOW`**（`SCI_CALLTIPSETHLT` 高亮当前参数），参数说明、悬停文档都有对应的内建组件。

### 三个 Scintilla 弹窗的坑

1. **它只能在光标下方弹出**，LSP 想弹在别处（比如 hover tooltip）不行 → 那种自己用 `CreateWindowEx(WS_EX_TOOLWINDOW, WS_EX_NOACTIVATE)` 做一个无边框浮层，用 D2D 画。
2. **列表是纯文本，不能放富文本/次要信息**，VSCode 的"右侧显示类型/文档"做不到 → 需要自绘的话，走第 1 条的浮层方案，但键盘交互要自己接管。
3. **`SCI_AUTOCSHOW` 的列表用 `\0` 分隔、整体以 `\0` 结尾**，长度不用传（Scintilla 数到双 NUL）。搞错这个是最常见的"弹窗不显示"。

---

## 三、没有 CSS，怎么做出 VSCode 的感觉

### 先认清 CSS 在 VSCode 里到底给了什么

其实只有四件事，每一件在 C++ 里都有对应物：

| CSS 提供的 | 原生替代 |
|---|---|
| **级联 / 变量**（`--vscode-editor-background`） | 一个 `Theme` struct（几十个 COLORREF 字段），从 JSON 加载，全局单例 + 局部覆盖 |
| **布局**（flex、padding、gap） | 自己写一个 **~200 行的 flex 求解器**（见下） |
| **视觉**（圆角、阴影、透明度） | Direct2D1（`FillRoundedRectangle`、`DrawRoundedRectangle`、alpha blend） |
| **动画 / 过渡** | `SetTimer` + 缓动函数，或 DWM 自带的窗口动画 |

**关键判断：只要你不去和标准 Win32 控件较劲，就赢了。** 标准控件（Button、Tab、TreeView、菜单）的视觉是 comctl32 写死的，最多用 `NM_CUSTOMDRAW` 打补丁——Notepad4 的 `DarkMode.cpp` 有 1600 行、55KB，全是在干这件事（`ButtonSubclass`、`StatusBarSubclass`、`DarkMode_DrawUAHMenu`……）。**这是反面教材：能自绘就自绘，别去主题化标准控件。**

### 正确做法：无边框窗口 + 全自绘

```
WS_POPUP 主窗口（WS_EX_APPWINDOW，配合 DWM 扩展边框保留阴影/贴边）
├── 自绘标题栏（含 VSCode 的三圆点或自定按钮，用 DwmExtendFrameIntoClientArea）
├── 自绘 Tab 栏（标签、拖拽重排、关闭按钮、dirty 圆点）
├── 自绘侧栏（虚拟列表树）
├── Scintilla 子窗口（唯一一个非自绘区域，它自己画得比你好）
├── 自绘面板（搜索/终端/问题，复用同一个虚拟列表控件）
└── 自绘状态栏
```

用 **Direct2D + DirectWrite** 画外壳（不要 GDI）：
- GDI 画不出好的圆角、半透明、字形抗锯齿，而这些正是"VSCode 感"的来源；
- D2D 的 `IDWriteTextLayout` 直接给你字距、行高、省略号，和 CSS 的排版结果能对上；
- 在 4GB 机器上 D2D1 是**硬件加速但可回退**（`D2D1_RENDER_TARGET_TYPE_DEFAULT`），核显也够。

Scintilla 那边设 `SCI_SETTECHNOLOGY(SC_TECHNOLOGY_DIRECTWRITE)`，走 DirectWrite 渲染文本，字形和你的外壳一致，不会出现"控件区一种字体渲染、编辑区另一种"的割裂感。

### 那把"flex"写出来：只要两种模式

VSCode 的 workbench 布局 90% 只需要：

```
enum Axis { Row, Column };
struct Box {
    Axis axis;
    int fixed;          // 固定像素（0 表示撑满剩余）
    float grow;         // 剩余空间的权重
    int padding;
    int gap;
    std::vector<Box> children;
};
```

递归两遍：
1. **自底向上**算每个节点想要多大（`fixed` 或子节点之和 + padding）；
2. **自顶向下**分配剩余空间（按 `grow` 权重分）。

**这不是简化版的 flexbox，这是完整够用的 flexbox 子集。** 250 行代码。VSCode 的侧栏拖拽、面板折叠、分屏、迷你地图宽度，全是它的实例。

### 设计令牌（Design Tokens）：把 VSCode 主题 JSON 直接吃进来

VSCode 主题文件里有两个顶层键：

```json
{
  "colors": {
    "editor.background": "#1e1e1e",
    "sideBar.background": "#252526",
    "activityBar.foreground": "#ffffff",
    "statusBar.background": "#007acc",
    "list.hoverBackground": "#2a2d2e",
    "editor.lineHighlightBackground": "#2a2d2e80"
  },
  "tokenColors": [
    { "scope": ["keyword.control"], "settings": { "foreground": "#C586C0", "fontStyle": "italic" } }
  ]
}
```

- `colors` → 你的 `Theme` struct 字段。**注意最后那个 `#2a2d2e80` 是带 alpha 的 8 位十六进制**（ARGB），要单独处理。
- `tokenColors` → 喂给第一节说的 scope 映射表。

也就是说：**用户可以直接把 VSCode 主题扔进你的 `themes/` 目录就能用**——这是个很讨巧的体验点，而且零成本（只要 JSON 解析 + 映射表）。

### 间距与圆角的规矩（这才是"像"的原因）

CSS 的观感不来自属性名，来自**约束**。照着抄这几个常量就够了：

| 项 | VSCode 实际值 |
|---|---|
| 间距基准 | **4px 网格**：4 / 8 / 12 / 16 / 20 / 24，绝不出现 7px、13px |
| 圆角 | 控件 **2px**，浮层/菜单 **4-6px**，颜色色块 **2px** |
| 字号 | UI **12px**（System UI / Segoe UI），编辑器默认 **14px**，行高 **1.5×** |
| 侧栏宽度 | 默认 **300px**，最小 170px |
| 状态栏高度 | **22px** |
| 标签高度 | **35px** |
| 分隔线 | **1px**，颜色比背景亮 8-10%，不是纯黑 |
| 悬停 | 背景 +4% 亮度，**没有描边** |
| 焦点 | **1px 内描边**（`focusBorder`），不是系统虚线框 |
| 字体 | `Segoe UI` / `Microsoft YaHei UI`（中文），编辑器用 `Cascadia Code`→`Consolas` 回退 |
| 动效 | 120–180ms，`cubic-bezier(0.4, 0, 0.2, 1)` |

**最容易毁掉"VSCode 感"的三件事**：用了非 4 的倍数间距、用了系统默认控件外观、用了非抗锯齿的圆角。

### 高 DPI

- 清单里声明 `PerMonitorV2`；
- 所有尺寸用**逻辑像素 × `dpi/96.0`** 现算，别缓存；
- D2D 每次 `WM_DPICHANGED` 重建 `IDWriteTextFormat`（字号变了）；
- Scintilla 用 `SCI_SETZOOM` 或重设字体大小；
- 16×16 图标准备 @1x/@1.5x/@2x 三份，或直接用矢量（D2D 的 `ID2D1PathGeometry`）。

---

## 四、实测数据（这台机器，Notepad4 已编译成功）

环境：LLVM-MinGW 20261117 (clang, UCRT) + `-march=x86-64-v3` + LTO + `-static`，产物 **3.4MB 单文件 exe，零依赖**。

| 场景 | 启动到窗口出现 | 工作集 | 私有内存 |
|---|---|---|---|
| 空窗口 | 41-49 ms | 50.4 MB | 42.1 MB |
| 5MB 文本 | 33-52 ms | 64.9 MB | 53.7 MB |
| 50MB 文本 | 45-48 ms | 114.2 MB | — |

**关键读数**：**50MB 文件和 5MB 文件的打开时间几乎一样（都是 ~46ms）**，说明瓶颈不在文本加载，而在建窗口+初始化。这正是 Scintilla 的 gap buffer 该有的表现。

**内存模型**：50MB 文本 → +64MB 工作集。约等于 **文件大小 × 1.28**，比理论值（Scintilla 文本 + 每字符 style 字节 = 2×）低，因为 style 是**按行压缩分配**的（`SCI_ALLOCATELINES`）。

**给 NightCode 的基准线**：空载 ≤ 50MB、5MB ≤ 65ms、50MB ≤ 130MB 工作集。**做不到就说明比 Notepad4 差。**

---

## 五、这三块的优先级

1. **本周**：把 `SCI_SETILEXER` + 主题 JSON 的 `colors`/`tokenColors` 打通。半天工作量，立刻有 VSCode 配色。
2. **下周**：接出 `SCI_AUTOCSHOW` + 图标注册，先在文档单词层面跑通。**不要一上来就接 LSP**，先把弹窗的视觉和手感调对。
3. **然后**：flex 求解器 + 无边框窗口 + 自绘 Tab/状态栏。这一步决定"像不像"，但可以渐进做。
4. **最后**：LSP 客户端（`completion` / `hover` / `signatureHelp` / `definition`），补全数据从 L0/L1 升级到 L2。

**别做的三件事**：不要自己写文本渲染（Scintilla 更强）、不要主题化标准控件（`DarkMode.cpp` 是前车之鉴）、不要用 tree-sitter 做高亮（Lexilla 更快更省）。

---

## 附：编译复现命令

```powershell
winget install MartinStorsjo.LLVM-MinGW.UCRT

$BIN = "$env:LOCALAPPDATA\Microsoft\WinGet\Packages\MartinStorsjo.LLVM-MinGW.UCRT_Microsoft.Winget.Source_8wekyb3d8bbwe\llvm-mingw-20261117-ucrt-x86_64\bin"
$env:PATH = "$BIN;D:\Program Files\Git\bin;D:\Program Files\Git\usr\bin;$env:PATH"

cd refs\notepad4\build\mingw
mingw32-make TRIPLET=x86_64-w64-mingw32 CLANG=1 ARCH=AVX2 LTO=1 -j8 all
# → build\bin\ClangRelease_AVX2\Notepad4.exe
```

无需 MSVC，无需 MSYS2，无需管理员权限。**这套工具链可以直接作为 NightCode 的构建基础**（UCRT + 静态链接，单文件分发）。
