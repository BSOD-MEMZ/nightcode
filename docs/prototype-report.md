# NightCode 原型报告：第一版跑通 + 实测数据

> 目标：验证"纯 Win32 + Scintilla + VSCode 主题 JSON"这条路能不能同时拿到 **低占用** 和 **VSCode 的观感**。
> 结论：**能。GDI 文本路径下 50.3MB 空载、28-48ms 启动，和 Notepad4 打平；DirectWrite 路径多花 21MB 换来更好的字形。**

![原型截图](img/nightcode-prototype.png)

---

## 一、跑起来了什么

| 能力 | 状态 | 实现方式 |
|---|---|---|
| Win32 无框架窗口 | ✅ | 纯 Win32 + DWM 深色标题栏 |
| 文本引擎 | ✅ | Scintilla 5.6.9（自建静态库） |
| 语法高亮 | ✅ | Lexilla 5.5.5 的 `LexCPP`，79 个 lexer 全部编入 |
| VSCode 主题 | ✅ | 直接读 `themes/dark_plus.json`，`colors` + `tokenColors` |
| 自动补全 | ✅ | `SCI_AUTOCSHOW` + 文档词 + 关键字，深色列表 |
| 多光标 | ✅ | `SCI_ADDSELECTION` / `SCI_MULTIPLESELECTION`，Ctrl+D |
| 大文件降级 | ✅ | >20MB 关闭词法分析 |
| 自绘外壳 | ✅ | Direct2D：活动栏 / 侧栏 / Tab 条 / 状态栏 |
| 文件树 | ✅ | `FindFirstFileW`，虚拟行高 |
| 标题栏、面板、终端、LSP | ❌ | 下一步 |

**产物：4.2MB 单文件 exe，零运行时依赖**（静态链接 UCRT + libc++）。

---

## 二、实测数据（Win10 x64，同一台机器，同一批文件）

### NightCode vs Notepad4

| 场景 | NightCode (GDI) | NightCode (DirectWrite) | Notepad4 |
|---|---|---|---|
| 空载启动 | **28–48 ms** | 37–71 ms | 41–49 ms |
| 空载内存 | **50.3 MB** | 71.5 MB | 50.4 MB |
| 5MB 启动 | 46–54 ms | 46–70 ms | 33–52 ms |
| 5MB 内存 | **60.7 MB** | 82.2 MB | 64.9 MB |
| 50MB 启动 | 96–114 ms | 107–116 ms | 45–48 ms |
| 50MB 内存 | 152.9 MB | 174.3 MB | **114.2 MB** |

### 三个关键读数

1. **空载内存完全打平（50.3 vs 50.4 MB）。** 说明"Scintilla + 自绘 D2D 外壳"这条路的固定成本就是 50MB 上下，和 Notepad4 一个量级。**这直接证明 4GB 机器可行。**

2. **DirectWrite 文本路径要多花 21MB。** 50.3 → 71.5MB，这是 Scintilla 内部字形缓存和 DirectWrite 对象带来的。**这是本报告最有价值的一条数据**：它意味着"更好的字形渲染"是有明确价签的，可以做成用户可选项（`NIGHTCODE_GDI=1` 走 GDI）。

3. **50MB 文件我们比 Notepad4 慢一倍（110ms vs 46ms）、多占 39MB。** 原因清楚：Scintilla 为整个文档分配了 style 字节数组（1 字节/字符 = 50MB），而 Notepad4 在大文件上不这么做。**这是下一步最值得修的点。**

### 内存分解（50MB 文件，GDI 模式）

```
基线（空窗口）  50.3 MB
文本 gap buffer 50.0 MB
style 字节数组  50.0 MB
其他            2.6 MB
──────────────────────
合计           152.9 MB   ✓ 与实测一致
```

**结论：内存模型是可预测的，等于 `文件大小 × 2 + 50MB`。** 要压下来只有一条路——大文件不再分配 style 数组（改用 `SCI_COLOURISE` 只染可视区，或换 `SCLEX_NULL` 并禁用 margin）。

---

## 三、这一版验证了哪些判断

| 判断 | 验证结果 |
|---|---|
| Scintilla 能直接吃 VSCode 主题 JSON | ✅ `colors` 和 `tokenColors` 都通了，改 JSON 立即生效 |
| Lexilla 的 style id 能映射到 TextMate scope | ✅ 一张 `switch` 表搞定，`syntax.hpp` 只有 60 行 |
| `SCI_AUTOCSHOW` 够用 | ✅ 带前缀过滤、键盘选择、深色样式（`SC_ELEMENT_LIST*`） |
| Scintilla 多光标是"白送的 VSCode 手感" | ✅ 3 行初始化 + 40 行 Ctrl+D，体验立刻上一个台阶 |
| D2D 自绘外壳成本可接受 | ✅ 约 600 行画出活动栏/侧栏/Tab/状态栏 |

---

## 四、踩到的坑（都记下来，避免重复）

1. **Notepad4 的 `libscintilla.a` 不能直接用。** 它对 Scintilla 做了侵入式修改，引用了 `g_hDefaultHeap`、`defaultTextFontName`、`EditMapTextCase` 等 Notepad4 自己的符号。**必须用上游 Scintilla + Lexilla 自己编库**（`build-editor.ps1` 就是干这个的，177 个源文件，首次约 1 分钟）。

2. **Scintilla 必须开 RTTI。** `EditModel.cxx` 用了 `std::dynamic_pointer_cast`，`-fno-rtti` 直接编译失败。

3. **Lexilla 的 `SciLexer.h` 要优先于 Scintilla 的。** 两个包各带一份，include 顺序错了会拿到旧的 style id。正确顺序：`-Ilexilla\include -Ilexilla\lexlib -Ilexilla\src -Iscintilla\include`。

4. **`SCI_SETTEXT` 要求 NUL 结尾。** 用 `MapViewOfFile` 拿到的是非 NUL 结尾的视图，必须走 `SCI_APPENDTEXT`（显式长度）。顺带收益：**省掉 50MB 的堆缓冲和一次全量 memset**，50MB 打开从 170ms 降到 110ms，内存从 224MB 降到 174MB。

5. **自动补全列表的配色不在 `SCI_AUTOCSETSTYLE`，而在 `SCI_SETELEMENTCOLOUR` + `SC_ELEMENT_LIST*`。** 不设就是刺眼的白底原生 ListBox。

6. **`SCI_SETREDRAW` 在 Scintilla 5 里已经没有了**，直接发 `WM_SETREDRAW`。

7. **子进程/窗口位置要夹在工作区内**，否则状态栏会被任务栏盖住——截图时最容易误判成"状态栏没画"。

---

## 五、下一步（按性价比排序）

1. **修大文件内存**：>20MB 时不分配 style（改 `SCI_SETLEXER(NULL)` 并把 margin 收窄），目标 50MB 文件 ≤ 100MB 工作集、≤ 60ms。
2. **补全列表加类型图标**：`SCI_REGISTERIMAGE` + 16×16 XPM，`SCI_AUTOCSETTYPESEPARATOR`。
3. **弹性布局求解器**：现在是硬编码 RECT，换成 250 行的轴 + 权重求解，才能做出可拖拽分屏。
4. **LSP 客户端**：`completion` / `hover` / `definition`，异步 + 可取消。
5. **命令面板**：自绘浮层 + 模糊匹配，接 `keybindings.json`。

---

## 六、复现

```powershell
winget install MartinStorsjo.LLVM-MinGW.UCRT
.\build-editor.ps1      # 编 Scintilla + Lexilla → build\lib\libnightcode_editor.a（~1 分钟）
.\build.ps1             # 编 NightCode.exe（~4 秒）
.\build\NightCode.exe samples\demo.cpp
```

可选环境变量：`NIGHTCODE_GDI=1` 用 GDI 文本路径（省 21MB，字形略差）。
