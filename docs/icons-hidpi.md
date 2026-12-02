# 图标与高 DPI：现状与几个可选方案

本文回答"现在用 PNG 做图标不利于高 DPI 适配，有哪些替代方案"。所有现状描述都对应仓库里的
代码位置，方案部分给出取舍与建议顺序，未实现的部分明确标注。

## 现状

- `tools/make-icons.py` 把 `assets/fonts/codicon.ttf`（VS Code `@vscode/codicons`）和
  `assets/fonts/seti.ttf`（`extensions/theme-seti`）在构建期栅格化成
  `assets/icons/<name>-<variant>-<16|32>.png`，先 4 倍超采样再降采样（避免 FreeType 在
  16 px 直接 hinting 把 close/plus/Aa 缩到 9–10 px）。
- `src/icons.cpp` 的 `drawAssetIcon()` 按**请求尺寸**选资源：`sizeDip >= 24` 用 32 px，
  否则 16 px，然后用 `AlphaBlend` 缩放到目标像素尺寸。
- 文件类型图标来自 `vs-seti-icon-theme.json`，同样是 16/32 两档 PNG。

这带来两个已知问题：

1. **非整数 DPI 一定发虚。** 96 DPI 下 16 DIP = 16 px，用 16 px PNG，清晰；144 DPI（150%）
   下 16 DIP = 24 px，没有 24 px 资源，只能把 32 px 缩到 24 px，边缘被插值。125%（20 px）、
   175%（28 px）同样没有正好对应的栅格。
2. **资源数量 × 变体 × 尺寸。** 现在 1 115 个 PNG（每个 codicon 5 个颜色变体 × 2 档尺寸）。
   再往上加档位是线性膨胀，且每个变体都要重新生成。

## 方案

### 方案 A：多档栅格阶梯（最小改动）

生成 16/20/24/32/40/48 六档，`drawAssetIcon()` 选"大于等于目标像素的最小档"再缩，
纯 GDI 不需要新依赖。

- 优点：改动局限在生成脚本 + 选档函数；渲染路径不变；可控。
- 缺点：仍不是"任意 DPI 精确"；175%、225% 这类档位依然要缩；资源数 ×3；每加一个图标都要
  重新跑生成器。
- 适合：只想尽快消掉 150% 下的模糊。

### 方案 B：运行时按需栅格化字形（推荐，已有一半）

不再依赖 PNG：把 `codicon.ttf` / `seti.ttf` 用 `AddFontResourceExW(FR_PRIVATE)` 注册，
按 (glyph, 设备像素尺寸, 颜色) 缓存一张 DIB，需要时 `TextOutW` 画一次。`src/icons.cpp` 里
新加的 `drawCodiconGlyph()` 已经是这条路径的最小实现（对话框 48 px 图标、通知条图标都在用），
`assets/icons` 里的 PNG 可以逐步退化成"启动预热缓存"。

- 优点：任意 DPI 精确；颜色用 `SetTextColor` 直接给，`-normal/-muted/-red` 这些变体 PNG 全
  可以删掉（变体只剩"颜色"一个参数）；资源体积和文件数大幅下降。
- 缺点：小尺寸（≤16 px）直接 hinting 会变形，需要保留生成器里"4 倍超采样再降采样"的做法
  —— 在运行时做同样的事（画到 4 倍 DIB 再 box-filter，和 `minimap.cpp` 的字符图集一样），
  代价是首次使用某个尺寸时多花不到 1 ms。
- 迁移成本：`drawAssetIcon()` 的调用点改成传 codepoint（或保留名字 → codepoint 表，脚本里
  已有）；Seti 文件图标同理，但 Seti 是双色图标，单色字形做不到，见方案 C。
- **建议**：界面 chrome（activity bar、标题栏、面板标签、通知、对话框）全部走这条；Seti 文件
  图标保留 PNG。

### 方案 C：Seti 文件图标保留矢量源

Seti 图标是双色 SVG，不能退化成单色字形。两条路：

1. 用 Windows 10 1703+ 的 `ID2D1SvgDocument`（Direct2D 1.7）直接渲染 SVG。仓库现在用的是
   `ID2D1DCRenderTarget`（`ensureRenderTarget()`），要开 SVG 还得建
   `ID2D1DeviceContext`/`ID2D1Device`，属于新的渲染管线，改动不小。
2. 引入 `lunasvg`/`nanosvg` 之类的小型 SVG 解析器，栅格化到 DIB，缓存 (filetype, size, dpi)。

- 优点：一套矢量源，任意 DPI；Seti 主题更新时不用重跑栅格。
- 缺点：新依赖（仓库约束是尽量不引第三方；`third_party/` 只有 Scintilla/Lexilla）；
  SVG 渲染器体量从几十 KB 到几百 KB 不等。
- 折中：文件图标按方案 A 加 24/48 两档（文件树 16/22 px 行高，125%/150% 正好用到），
  不引 SVG。

### 方案 D：多分辨率 `.ico`

把每个图标打成含 16/24/32/48 帧的 `.ico`，`LoadImage(..., LR_DEFAULTSIZE)` 让 Windows 选帧。
本质还是方案 A 的栅格阶梯，只是封装换了；Windows 的选帧规则不保证"不小于目标"，
150% 下也常见 32→24 的缩放。不建议单独采用。

### 方案 E：整窗离屏位图 + 按 DPI 重绘（渲染层）

与图标正交：`docs/status.md` 已记录"没有 back buffer / 没有脏矩形"。如果以后做动画或
整窗缓存，图标也应跟着按 `g_dpi` 重新栅格化（`WM_DPICHANGED` 里已有 `setDpi()` 的钩子，
`icons.cpp` 的缓存键目前是 `name-variant-size`，需要把 DPI 也并进键，否则跨屏拖动会拿到
旧尺寸的位图）。

## 建议顺序

1. 方案 B 覆盖 chrome 图标（已经开工，`drawCodiconGlyph` 可用），删掉对应变体 PNG；
2. 文件图标按方案 A 补 24/48 两档，`drawAssetIcon()` 改成"不小于目标的最小档"；
3. 需要 1:1 还原 Seti 双色图标时再评估方案 C，并把渲染器体量和许可证写进 `AGENTS.md`
   的约束清单。

## 相关代码位置

- `tools/make-icons.py` — 构建期栅格化（4× 超采样、1 px guard、Seti `fit=True`）。
- `src/icons.cpp:drawAssetIcon()` — 按请求尺寸选 16/32 档并 `AlphaBlend` 缩放。
- `src/icons.cpp:drawCodiconGlyph()` — 方案 B 的运行时字形路径（任意像素尺寸 + 颜色）。
- `src/main.cpp:WM_DPICHANGED` — 各子窗口 `setDpi()`；图标缓存键需包含 DPI。
- `src/minimap.cpp:ensureAtlas()` — 运行时 4× 超采样 + box-filter 的现成实现，可复用到图标。
