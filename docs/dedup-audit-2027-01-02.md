# 重复代码 / 死代码审查报告（2027-01-02）

地毯式扫描：2 215 个函数定义、149 个 src 文件、95k 行。方法：函数体归一化哈希
（53 组完全相同）+ 行块克隆（12 行窗口）+ 全项目交叉引用 + `-Wall -Wextra` 全量
警告 + 资源级核对（tokens.json / i18n / codicon）。

**基线：`tests\run.ps1` 48 个测试文件全部通过**（注意：icons_test / theme_test
依赖 CWD=仓库根，见 §E）。工作树在审查开始时干净（README.md 是你自己的未提交改动，
未动）。

---

## A. 复制粘贴已经造成的真 bug（1 处）

**A1. `terminalpanel.cpp:287` 的 `fillRounded` 圆角是设计值的一半。**
它给 `RoundRect` 传 `radius, radius`，而 GDI 的 RoundRect 要的是**直径**——
AGENTS.md 自己的规则（"GDI RoundRect takes the corner ellipse diameter"）。
其余 7 份 fillRounded 都是 `radius * 2`。讽刺的是同一个文件 2129-2143 行已经在
用正确的 `nc::gdi::fillRounded`——上次迁移做了一半，私有版漏删并继续被 7 处调用
（终端查找框、会话行、按钮等）。修法：删私有版，7 处改调 `nc::gdi::fillRounded`。
**视觉会变**（圆角恢复正常半径，对齐 VS Code terminal find widget 的 4px），
用 `--demo-terminal-find` 前后对比确认。

## B. 真重复：工具函数簇（建议合并）

按收益排序。判定标准：VS Code 里这些是共享模块（vs/base、CSS），不是每个文件一份；
**没有**"原作故意重复"的情形。GDI/D2D 双路径是架构现实，不算重复——只查
GDI 侧互相抄的。

### B1. UTF-8 转换，15+ 份私有拷贝（最大簇）
- `widenUtf8` ×7：ai.cpp:3057（ai.hpp 声明，唯一公开的）、editorstate.cpp:16、
  extensionsview.cpp:16、gitgraphview.cpp:12、i18n.cpp:3058、icons.cpp:17、
  settingseditor.cpp:128 —— 分属 4 个哈希组，但语义全部等价
  （都是 `CP_UTF8, flags=0` 两段式，`<=0` 防御分支在实际输入上不可达）。
- `narrowUtf8` ×3（ai/editorstate/settingseditor）、`widen` ×5、`narrow` ×4、
  `utf8ToWide` ×3（settings/terminal/terminalpanel）、`wideToUtf8` ×2、
  `appendUtf16`≈`appendCodepoint` ×2（terminal/terminalpanel）。
- shellutil.cpp:24-34 的 `nc::widen/narrow` 是 AGENTS.md 约定的边界转换函数，
  但各文件没有用它，全部自己抄了一份。
- **方案**：新建 header-only 的 `src/strconv.hpp`（inline widenUtf8/narrowUtf8，
  widen/narrow 作为别名），~15 个文件删私有版改 include。header-only 保证
  i18n.cpp 的测试独立链接约束不破（run.ps1 单独链接 i18n.cpp）。
  ai.hpp:113-114 的声明改为 include。
- **风险**：低。行为等价已逐一比对；覆盖测试：i18n_test / extensions_test
  （CJK manifest）/ settings_test / editorstate_test / chatsessions_test。

### B2. GDI 圆角/混合原语，~20 份
- `fillRounded` ×8（chatpanel 435 / inlinechat 435 / modeldialog 408 /
  findbar 276 / menupopup 276 / markdownpreview 331 / terminalpanel 272(有bug) /
  gdih.hpp 331）、`frameRounded` ×4+别名 `frameRound` ×2、`frameRect` ×3、
  `blend` ×8、`blendOver` ×4（Rgba 变体）、`fillSolid` ×3、`dibPixel` ×2、
  minimap `opaqueOver`、shellutil `blendColor`。
- 变体差异只有 `radius<=0` 分支（FillRect/Rectangle 快路径）——绘制结果等价。
- **方案**：全部收敛到 gdih.hpp（已有 toColor/blend/blendRgba/fillRounded/
  frameRounded/fillSolid/offsetRect/contains）；Rgba 变体并入 blendRgba；
  gdih 的 fillRounded 顺手补上 radius<=0 的 FillRect 快路径（避免回退性能）。
- **风险**：低。A1 的半半径 bug 随之修复；`--anim-check` 的 GDI 基线对照。

### B3. `touchConfigFor` ×7，231 字节完全相同
chatpanel / diffview / hexviewer / imageviewer / markdownpreview / settingseditor /
terminalpanel 各一份。TouchConfig 在 touch.hpp，但工厂函数用 MulDiv（Win32），
不能进 touch.hpp（保持纯模型）——放 widgets.hpp。
**风险**：极低。

### B4. ChatPanel ↔ InlineChat 作曲家簇（widget 级重复，上次审查漏掉的主体）
inlinechat.cpp 从 chatpanel.cpp 整块复制了匿名命名空间 + 一组方法，逐字节相同：
- 助手：toColor / blend / fillRounded / frameRounded / trimCopy / upperCase /
  offsetRect / touchConfigFor（随 B1-B3 一起消掉）
- 方法：`markdownStyle()`（1064 字节 ×2）、`inputLineCount()`（573 ×2）、
  `paintPlaceholder()`（560 ×2）、`showPlaceholder()`（181 ×2）、
  `inputText()`（230 ×2）、`clearPlaceholder()`（89 ×2）、`ask()`（108 ×2）。
- VS Code 侧 chat 与 inline chat 共用同一个 markdown 渲染器（chatListRenderer
  + markdown renderer），共享是对齐的，不是 invention。
- **方案**：`markdownStyle` 逻辑提为 chatmarkdown.hpp 的
  `ChatMarkdownStyle chatMarkdownStyleFrom(const Theme&, int dpi)`；
  placeholder/输入行高/trim 提为共享自由函数；`ask` 提为共享。
- **风险**：中（两个活 UI）。验证：`--demo-chat` / `--demo-chat-welcome` /
  `--demo-inline` / `--ai-inline-apply`。

### B5. 内存双缓冲 paint() 前导 ×6（~30 行 × 6）
chatpanel:1656 / findbar:840 / inlinechat:658 / markdownpreview:323 /
quickpick:352 / settingseditor:976 —— memDC_/memOld_/memBitmap_/memWidth_/memHeight_
五个成员 + CreateDIBSection 逐行相同。
**方案**：gdih.hpp 加一个小 `GdiBackbuffer`（beginPaint(width,height) 返回目标
DC），六处各删 30 行 + 5 个成员。
**风险**：中低，机械替换；每迁一个跑对应 demo flag；`NIGHTCODE_FRAME_BENCH=1`
前后对照（基线 ~7 ms 全 chrome，此处影响的是面板 paint，量级远小于它）。

### B6. 杂项（低优先级，顺手做）
- search.cpp:537 `readWholeFileBytes` ≡ shellutil.cpp:174 `readWholeFile`
  （489 字节全同）——search 改调 shellutil 版即可。
- `envString` ×3（chatsessions/extensions 全同，editorstate 变体）、
  `executableDirectory` ×3、`getEnvUtf8` ×2、`trim` 系 ×6、
  `upperCase/lowerCase`（chatpanel/inlinechat/terminalpanel 全同）——
  并入 strconv.hpp / shellutil。
- FindBar() 与 CommandPalette() 构造函数 196 字节全同（owned-popup 创建样板）——
  可提 `createOwnedPopup()`，收益小。
- suggestlist.cpp:240 `paintScrollbar` 手绘滑条——颜色已读同一组主题色，
  改用 `widget::paintScrollbarThumb` 纯代码共享（行为零变化）。
- ai.cpp 内部：SSE 工具循环样板在 Chat/Responses 两个 stream 函数里大段重复
  （ai.cpp:3916/4157 附近）——可合并，但三协议字段差异需要小心，放最后。

### B7. 查过、判定为"合理各自实现"，不动
- `paint`/`handle`/`create`/`layout`/`setTheme`/`ensureFonts`/`destroyFonts`/
  `setDpi`/`reposition` 每类一份——VS Code 也是独立 widget 类各自 render
  （FindWidget / QuickInput / Dialog / Toast 互不复用 DOM）。
- `editProc` ×5——Enter/Escape 语义各绑各的面板（发送/查找/接受/发送/过滤），
  VS Code 的 InputBox 子类同样各自挂监听。上次审查已统一 main.cpp 侧边栏那批
  （createInputEdit），弹窗内这五个键处理真不同，不动。
- `decodeUtf8` ×3——links.cpp 全串向、terminal.cpp 流式(consumed)、
  context.cpp 变体，形状不同。
- `parseUrl` ×2——httpget(byte, WinINET 端口常量) vs ai(wide, 443/80)，
  输出类型不同，合并反而要转来转去。
- `popupProc` ×2（menupopup/suggestlist）、`readWholeFile` 家族其余成员
  （上限 8MB/64MB/limit、错误语义各异）——统一要逐调用者核对，收益低。
- paintHeader/paintRows 等 per-widget 行数差异大，非克隆。

## C. 死代码（约 43 处，20 个文件）

**编译器实锤（-Wunused，8 处）**：
`explorerops.cpp:18 samePath`、`extensions.cpp:33 kMaxPayloadBytes`、
`lsp.cpp:437 readPositionFields`、`markdownpreview.cpp:31 blend` + `:43 fillRounded`
（调用点已迁 gdih，私有版成孤儿）、`settingseditor.cpp:49 kCountPaddingX` +
`:71 kCheckboxRadius` + `:114 tocGroupFor`。

**交叉引用实锤（全项目仅定义处出现，22 处）**：
- 测试钩子，测试已删（8）：`settingseditor.hpp` tocRowAtForTest/searchBoxForTest/
  clearButtonForTest/filterButtonForTest；`chatpanel.hpp` scrollForTest/
  stickToBottomForTest；`markdownpreview.hpp` scrollForTest；
  `imageviewer.hpp` zoomForTest/panForTest；`hexviewer.hpp` scrollRowForTest。
- 死 getter（6）：theme.hpp `argb()`；terminal.hpp `bell()/clearBell()/
  scrollbackLimit()`（底层字段仍在被赋值，只删访问器）；findbar.hpp
  `currentMatch()`；hexviewer.hpp `hasFile()`；peekview.hpp
  `locationCount()/selectedIndex()`。
- 死函数/开关对（4）：touchwin.hpp `setInertiaEnabled()/inertiaEnabled()`；
  chatmarkdown.cpp `resetChatMarkdownCache()`（1462）。
- 未接线 token（1）：theme.hpp:431 `extensionsHeaderPadBottom`——wiring-audit
  2026-12-12 宣称归零后**新长出来的**。
- main.cpp 孤儿（9 + 4）：`g_outlineCollapseRect`、`g_outlineExpandRect`、
  `g_explorerEditRect`、`g_explorerHoverAction`（注释自己写着 reserved）、
  `g_allEditors`、`g_scmReloadGen` 全是只有声明没人写没人读；
  `g_fmtSection/g_fmtSeti/g_fmtIcons/g_fmtCodicon` 四个 constexpr 别名无人引用。

另：`terminalpanel.cpp:2420` lambda 捕获 `columns` 未使用（告警，不是死码，
删捕获即可）。

**风险**：全部纯删除。删 `*ForTest` 前先 grep tests/ 确认（我已确认零引用）；
i18n/枚举位置表不涉及。wiring-audit.md 的"-Wall -Wextra unused = 0"结论已过时，
本报告即是新的对照基线。

## D. 资源级

- **tokens.json 有 8 行加载器不读**：`scrollbar.verticalSize/horizontalSize/
  sliderRadius/minSliderSize/overlayStyle`、`fontStack.ui/editor`、
  `colors.editor.findMatchHighlightBackground`（值为 null）。数值与编译默认
  一致，无漂移——不是 bug，但"tokens.json 是 source"的承诺对这 8 行不成立。
  要么接线要么标注 informational。`source.*` 5 行是元数据，保留。
- **i18n 85 个字符串零引用**（683 中）：多数是图标按钮的未实现 tooltip 文案
  （Back/Forward/MatchCase/PreserveCase/ToggleReplace/Fold 系/Layout 系…）。
  位置表 + static_assert 约束下删除是机械但大动作；建议：保留，删一部分也行，
  你拍板。VS Code 语言包是生成物、全量，我们手维护，这批算"预留给 tooltip"。
- **codicon 表 20 个未引用名**：建议保留——它镜像 codicon.ttf 字符集，
  零运行时成本，删了以后加图标还得翻 make-icons.py。

## E. 基线发现的一个坑

run.ps1 用**当前目录**跑测试 exe，icons_test / theme_test 用相对路径读
`assets/`、`themes/`——从别的目录调用 run.ps1 会静默误报 2 个文件失败。
建议加 `Push-Location $root` / `Pop-Location`（1 行改动）。

## F. 修复顺序建议（等你拍板后执行）

1. A1+B2（terminalpanel 半径 bug + GDI 原语收敛）→ 测试 + `--demo-terminal-find`
2. B1（strconv.hpp）→ 全量测试
3. C（死代码删除）→ 全量测试
4. B3（touchConfigFor）
5. B5（GdiBackbuffer，逐 widget 迁移）
6. B4（作曲家簇，风险最高放后面）→ chat/inline 四个 demo flag
7. E（run.ps1 CWD）+ B6 顺手项
每步一个 commit；性能敏感项（B2/B5）带 NIGHTCODE_FRAME_BENCH 前后数字。
