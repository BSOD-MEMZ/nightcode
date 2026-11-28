# 第二轮：从"能跑"到"能用"

> 第一轮的三个问题——语法高亮失效、没有基础编辑功能、样式是拍脑袋定的——在这里逐条解决。
> 关键结论：**高亮失效不是主题的问题，是一个 `#RRGGBB` 被当成 4 通道解析的越界 bug**；而"VSCode 的样子"根本不需要 CSS，只需要一份真实的度量表。

---

## 一、语法高亮为什么是黑底黑字

`parseColor("#D4D4D4")` 的循环写死成读 4 个通道：

```cpp
for (int k = 0; k < 4; ++k) {          // ← 错
    int hi = hexDigit(h[k * 2]);       // h[6] 越界，std::string 返回 '\0'
    int lo = hexDigit(h[k * 2 + 1]);   // hexDigit('\0') → -1 → return false
}
```

结果：**每一个颜色都解析失败**，`Theme` 保持全黑，`SCI_STYLESETFORE` 收到的就是 `0x000000`。
文字和背景都是 `#1E1E1E`，看上去就是"没有高亮"。

修法是按实际长度决定通道数（`#RRGGBB` 3 个，`#RRGGBBAA` 4 个）。

**这个 bug 是怎么被定位的**：加了一个 `--diag` 参数，把"当前挂的 lexer / 每个 style 的
fore-back / 前 12 行实际拿到的 style id"写进文件。输出一眼看出：

```
lexer=3 language=cpp        ← lexer 挂上了
line[ 7] 0 11 11 4          ← style id 分对了
style[ 5] fore=000000       ← 颜色没进来
probe set=0x0000FF get=0x0000FF   ← API 本身没问题
```

三个断言把问题锁死在"颜色值本身是黑的"，而不是 lexer 或 Scintilla。

---

## 二、设计令牌：从 VS Code 源码里量出来，不是猜

从 `github.com/microsoft/vscode` 稀疏检出（`src/vs/workbench/browser`、`src/vs/platform/theme`
等），逐条读 CSS 和 TS，把度量写成 `themes/tokens.json` + `docs/vscode-design-tokens.md`
（每条都带 `文件:行号`）。**其中三条推翻了此前的想当然：**

| 项 | 之前以为 | 实际（源码位置） |
|---|---|---|
| UI 字号 | 12px | **13px**（`style.css:59`），12px 只是状态栏 |
| 编辑器行高 | 1.5× | **1.35×**（Windows/Linux，`fontInfo.ts:14`）；1.5 是 macOS |
| 默认编辑器字体 | Cascadia Code | **Consolas**（`fontInfo.ts:239`） |
| 标签高度 | CSS `height:35px` | TS 常量 `EDITOR_TAB_HEIGHT.normal = 35` 注入 CSS 变量 |
| 侧栏宽度 | 固定 300 | `min(300, 窗口宽/4)`，最小 170 |

其它已同步的：活动栏 48px、状态栏 22px、列表行高 22px、树缩进 8px/级、控件圆角 4px、
菜单圆角 8px、井格 4px、阴影 `0 0 4/6/12/20px` 四档。

**没有 CSS 也行**——CSS 在这套 UI 里只提供了四件事，各自都有原生对应物：

| CSS | 原生 |
|---|---|
| 变量/级联 | `Theme` 结构体 + `tokens.json` |
| 布局 | 轴 + 权重的 250 行求解器（下一步） |
| 圆角/阴影/透明 | Direct2D 的 `FillRoundedRectangle` + alpha |
| 过渡动画 | 定时器插值，120–180 ms，`cubic-bezier(0.4,0,0.2,1)` |

---

## 三、补上的基础功能

对照 Notepad4 读出来的行为（`docs/notepad4-feature-spec.md`，只写规格不抄代码）实现了：

### 文档
`Ctrl+N/O/S/Shift+S`，`SCI_SETSAVEPOINT` 跟踪保存点，标题栏和标签页的未保存圆点。
`SCN_SAVEPOINTLEFT` / `SCN_SAVEPOINTREACHED` 通知驱动，不轮询。

### 撤销 / 重做
Scintilla 原生（`SCI_UNDO`/`SCI_REDO`），`Ctrl+Z`/`Ctrl+Y` 直接可用；`SCI_BEGINUNDOACTION`
把"全部替换"包成一个撤销单元——和 Notepad4 的处理一致。

### 查找 / 替换 / 跳行
自绘浮层（`src/findbar.cpp`），贴在编辑器右上角：

- `SCI_SETTARGETRANGE` + `SCI_SEARCHINTARGET`，正则走 `SCFIND_REGEXP | SCFIND_CXX11REGEX`
- 大小写 / 全词 / 正则三个开关，带状态的方块按钮
- 实时匹配计数（120 ms 防抖，避免大文件每次敲键都全量扫）
- 到末尾自动回绕，并在状态里显示 "Wrapped"
- 替换、全部替换；输入框有 1px 描边（子窗口内缩 1px 才能露出来）

### 在文件中查找
`Ctrl+Shift+F` 取光标处单词或选区，8 线程 + `mmap` + 字面量预筛，结果进侧栏列表
（`demo.cpp:13  Point add(...)`），点击跳转。样例工程 3 个命中 **1 ms**。

**这一条不是"对齐 Notepad4"，是超越它。** 读源码发现 **Notepad4 根本没有 Find in Files**——
没有对话框资源、没有菜单命令、`src/` 里一个 `FindFirstFile` 都没有，官方文档是让用户
自己去用 ripgrep 的 GUI（`doc/release.md:34`）。有它的是 Notepad++，而且 NPP 是单线程的。
所以这块我们是纯增量。

引擎单独成模块并有测试（`tests/search_test.cpp`）：字面量、大小写、全词、正则、
扩展名过滤、二进制判定、行列换算、预览裁剪，共 12 个断言。

---

## 四、踩坑记录（都写进 AGENTS.md 了）

1. **`#RRGGBB` 是 3 通道。** 任何十六进制解析都要有 6 位和 8 位的测试。
2. **`WS_EX_NOACTIVATE` 的弹层收不到焦点**，`WM_ACTIVATE` 会立刻收到 `WA_INACTIVE` 把自己关掉。
3. **子窗口会盖住父窗口画的东西**，所以 1px 描边必须让子窗口内缩 1px。
4. **`WS_EX_TOOLWINDOW` 弹层要自己判断"点外面"**：`GetActiveWindow()` 是本窗口或其子窗口时不能关。
5. **`std::regex` 在 MinGW 上可用但慢**，只在用户勾选"正则"时才走这条路。
6. **`std::ofstream` 不接受 `std::wstring`**（libc++），要显式包一层 `std::filesystem::path`。

---

## 五、下一步

1. **大文件省内存**：>20MB 时不分配全量 style 数组，目标 50MB 文件 ≤100MB 工作集。
2. **弹性布局求解器**：现在是硬编码 RECT，换成轴+权重后才能做分屏和可拖拽面板。
3. **多标签**：`SCI_SETDOCPOINTER` 共享文档，或每标签一个实例 + LRU 卸载。
4. **命令面板**：自绘浮层 + 模糊匹配，接 `keybindings.json`。
5. **LSP**：`completion` / `hover` / `definition`，异步可取消。

---

## 六、第三轮补充：大内存、资源管理器、菜单栏、欢迎页

### 大文件内存：从 153MB 到 113MB

Scintilla 每个字符存一个 style 字节，50MB 文档 = 50MB 文本 + 50MB 样式。上游其实留了口子：

```cpp
SCI_CREATEDOCUMENT(0, SC_DOCUMENTOPTION_STYLES_NONE)   // 不分配 style 数组
SCI_SETDOCPOINTER(0, doc)
```

大文件走这条路，**工作集 152.9 → 113 MB**，已经低于 Notepad4 的 114.2MB。

两个坑：

1. **`SCI_SETDOCPOINTER` 会自己接管引用**，之后只能 release 我们自己创建时那一份。
   再 release 一次旧指针就是 double free——第一次尝试直接让进程秒退。
2. **这条路径会慢**（50MB 约 300ms，原来是 100ms）。`SCI_ALLOCATE` 预分配没用，
   原因待查，已记在 README 的已知问题里。

### 资源管理器 / 菜单栏 / 欢迎页

- **打开文件夹**：`SHBrowseForFolderW`，树是"展开集合 + 每次重建"的懒加载（点目录才递归），
  带 ▸/▾ 箭头和 MDL2 图标。
- **菜单栏**：File / Edit / Selection / View / Go / Help，六组命令全部接到真实实现
  （撤销、重做、剪贴板、全选、查找替换、加入下一个出现、全部出现、自动换行、缩放、跳行）。
  弹出菜单暂时用 `TrackPopupMenu`——功能齐了，但外观还是系统浅色，下一轮换自绘。
- **图标**：用 Windows 自带的 **Segoe MDL2 Assets**，不下载字体、不带二进制资源。
  codicons 的 ttf 在 GitHub 上取不到（路径已变），这是更省事的替代。
- **欢迎页**：标题 + 口号 **「25時、Nightcodeで。」** + 四个快捷入口，无文档时显示，
  打开文件或文件夹后自动消失。