# 图标与高 DPI：矢量字体方案（已实现）

最初 `tools/make-icons.py` 把 `assets/fonts/codicon.ttf`（VS Code `@vscode/codicons`）和
`assets/fonts/seti.ttf`（`extensions/theme-seti`）在构建期栅格化成
`assets/icons/<name>-<variant>-<16|32>.png`。这套固定档位 PNG 有两个问题：

1. **非整数 DPI 发虚。** 150% 下 16 DIP = 24 px，没有 24 px 资源，只能把 32 px 缩到 24 px；
   125%（20 px）、175%（28 px）同理。
2. **资源数量 × 变体 × 尺寸。** 最终仓库里是 1 592 个 codicon PNG + 384 个 Seti PNG，
   1 976 个文件、1.82 MB，每个颜色变体都要单独生成。

现在改为运行时从字体栅格化（`docs/icons-hidpi.md` 里的方案 B），**没有改动理念**：磁盘上反而
更小，内存占用不增加。

## 现状

- `assets/icons/` 根目录已没有任何 PNG（只剩 `KanadeAI/` 的 4 张头像）；1 976 个图标 PNG
  加旧的 `letterpress-dark-normal-260.png` 均已删除，约 −1.82 MB、−1 976 个文件。
- 空编辑器组的水印不再是图片：`assets/svg/logo.svg` 是唯一源文件，由
  `loadMonochromeSvgPremultiplied()` 在运行时用 4x 扫描线填充（even-odd，路径只有 M/L/Z），
  并染成旧 `letterpress` PNG 的颜色——黑色、30% 不透明度（实心 alpha 77）。
- `assets/fonts/codicon.ttf`（149.5 KB）和 `seti.ttf`（56.6 KB）本来就在包里，并在启动时由
  `loadPrivateFont()` 读入内存；现在 `src/icons.cpp` 用
  `AddFontResourceExW(FR_PRIVATE)` + GDI `TextOutW` 按请求尺寸绘制它们：
  - `renderGlyphMask()` 在 4 倍尺寸下渲染成灰度 DIB，裁出墨迹、夹到 `(size-2)*4`、居中，
    再 box-filter 到目标像素尺寸。这与旧生成器的 4x 超采样规则一致，直接 16 px 绘制会
    缩小 replace/replace-all 并裁边，**不能**省掉这一步。GDI 的 `TextOutW` 单元高度约
    1.05–1.1 em，所以画布是 **3× work** 而不是 2×；2× 会把 `files`/`scm` 这类到达 em 底部
    的字形底边裁掉（用户报告的“图标底边被轻微裁切”）。
  - 颜色不再预烘成变体 PNG：codicon 的 `normal/muted/active/red/yellow/blue/green/error`
    映射在 `src/iconglyphs.inc` 的 `kIconVariants` 中（保持调用点不变）；Seti 每个定义的
    `fontColor` 在启动时由 `loadSetiGlyphs()` 从 `vs-seti-icon-theme.json` 读取。
  - 按 (字体, 码点, 像素尺寸, 颜色) 缓存一张 premultiplied BGRA DIB；同事物的 RGBA
    非预乘缓冲区供 Scintilla 折叠标记（`loadAssetRgba`）使用，同一份缓存。
  - 文件类型图标仍按 VS Code 的 **extension → language id → icon** 解析（`setiDefinitionFor`），
    只是最后一步从字体取字形，而不是读 PNG。
- 主界面 Direct2D 外壳通过 `loadIconPremultiplied()` 拿到 BGRA 像素，再
  `ID2D1RenderTarget::CreateBitmap` 成位图。**按请求的 `sizeDip` 原尺寸栅格化，不再选
  16/32 档**：20 px 欢迎页图标以前是 16 px 位图放大（发虚），24 px 活动栏图标是 32 px
  位图缩小；现在 96 DPI 位图与 `drawIconVariant()` 的 `D()` 缩放配合，1:1 映射到设备像素。
  `discardRenderTarget()` 同时释放 `g_iconCache`，避免持有旧目标的位图。
- GDI 子窗口（聊天、查找条、设置页、终端、对话框/通知、补全列表）继续调用
  `drawAssetIcon()` / `drawCodiconGlyph()`，函数签名不变，内部换成了向量栅格化。

## 包体与内存

| 项目 | 之前 | 现在 |
|---|---|---|
| assets 总大小 | 11.52 MB（2 100 文件） | 9.69 MB（113 文件） |
| 图标 PNG | 1 976 个 / 1.82 MB | 0 |
| 图标字体 | 206 KB（已随包、已载入内存） | 同左（不新增） |
| 每个图标的位图缓存 | 16/32 px PNG 解码后的 DIB | 16/32/… px 的 8-bit mask + BGRA 缓存 |

字体是单色轮廓字体（`codicon.ttf` 631 个字形，`seti.ttf` 162 个，无 COLR/CPAL/位图表），
因此“Seti 是双色”的旧判断不成立：它的颜色本来就来自主题 JSON 的 `fontColor`。
运行时缓存只在首次请求某 (字形, 尺寸, 颜色) 时生成一次，量级是几十 KB；已绘制的图标
数量远小于旧的 1 976 个文件。

## 文件位置

- `src/icons.cpp` / `src/icons.hpp` — `drawAssetIcon`、`drawCodiconGlyph`、`loadAssetRgba`、
  `loadIconPremultiplied`、`loadMonochromeSvgPremultiplied`、`loadSetiGlyphs`、4x 超采样缓存。
- `assets/svg/logo.svg` — 空编辑器组水印的唯一源文件（`paintEmptyEditorGroup` 以
  `loadIconBitmap("logo", false, 260)` 使用）。
- `src/iconglyphs.inc` — 由 `tools/make-icons.py` 生成的 codicon 名字 → 码点表与变体色表。
- `tools/make-icons.py` — 只生成上面的 `.inc`；加一个 codicon 时改 `CODICONS` 后重跑。
- `src/main.cpp` — `loadSetiTheme()` 调用 `loadSetiGlyphs()`；`loadIconBitmapVariant()` 走
  `loadIconPremultiplied()`（`logo` 走 SVG 栅格化），按 `sizeDip` 精确栅格化；
  `discardRenderTarget()` 释放图标缓存。
- `src/terminalpanel.cpp` — `drawIcon()` 直接调 `nc::drawAssetIcon()`，删掉了自己的 WIC 加载器。
- `tests/icons_test.cpp` — 断言 16/20/24/32 px 字形盒与底边留白、Seti 主题色、未预乘 RGBA、
  `logo.svg` 的黑色 30% 水印、GDI 混合路径。
