# nightcode-plugin-index — 目录模板

把本目录的内容复制到 `BSOD-MEMZ/nightcode-plugin-index` 仓库的**根目录**，NightCode
就会从 `https://raw.githubusercontent.com/BSOD-MEMZ/nightcode-plugin-index/main/index.json`
读取市场。

```
index.json                              ← 市场里有什么
extensions/<id>/extension.json          ← 该扩展的清单（与 index.json 里的条目同形）
extensions/<id>/themes/*.json           ← 配色方案（VS Code theme JSON）
extensions/<id>/skills/*.md             ← Kanade 技能（Markdown）
```

客户端下载的 URL 是 `rawRoot + "/" + path + "/" + file`，所以目录结构必须和清单里的
`path` / `file` 对得上；`rawRoot` 也写在 `index.json` 里，换镜像只改这一行。

## 三条规则

1. **`apiVersion` 必填。** 客户端只认 `1.0.0`；高于它的条目会被拒绝，并在扩展行上显示
   原因。漏写的条目会**整条不出现**——这正是 ClassIsland 的索引踩过的坑，所以这里的
   解析器把它做成显式错误。
2. **`path` 必填，且不能含 `..`。** 文件路径越界会被拒绝，不会写到扩展目录之外。
3. **`version` 用 `a.b.c` / `a.b.c.d`。** 客户端按它显示，不做"最新版本"推断；升级就是
   改这个字段加上对应的文件。

## 允许的贡献点

| 键 | 载体 | 说明 |
|---|---|---|
| `themes` | VS Code theme JSON | `label` 缺省为文件名，`uiTheme` 缺省为 `vs-dark`（与 `colorThemeData.ts:683-689` 一致） |
| `languages` | 清单内联 | `lexer` 必须是 NightCode 已编译的 Lexilla lexer；`role` 复用内置的样式映射 |
| `skills` | Markdown | 装好后拼进 Kanade 的系统提示词，**需要重启** |

其它结构化的键（`iconThemes`、`grammars`、`commands`……）目前不支持，但不会被静默丢弃：
扩展行上会显示"不支持的贡献点 X，已忽略"。只贡献这些的扩展会被整体拒绝。

## 语言扩展的边界

`lexer` 只能填 `languages.cpp` 里已经出现过的名字（`cpp`、`python`、`json`、`html`、
`css`、`yaml`、`shell`、`powershell`、`batch`、`sql`、`rust`、`toml`、`ini`、`diff`、
`makefile`、`cmake`、`lua`、`ruby`、`perl`、`latex`、`dart`、`markdown`、`hypertext`、
`xml`）。Lexilla 是静态链进 exe 的，加一个**新** lexer 是 C++ 改动，不是清单字段。

`role` 可填 `plain` / `cpp` / `python` / `json` / `markdown` / `html` / `css` / `yaml` /
`shell` / `powershell` / `batch` / `sql` / `rust` / `toml` / `ini` / `diff` / `makefile` /
`cmake` / `lua` / `ruby` / `perl` / `php` / `latex` / `dart`。不填就沿用同 lexer 的内置语言。

`node` 写语言服务器要求的最低 Node 大版本。Windows 7 最高只能装 Node 13.14，所以一个
`node: "18"` 的服务器在 Win7 上会在扩展行上显示"LSP 不可用"，而不是启动时才报找不到。

## 本地验证

```
NightCode.exe --ext-check
```

写 `build\ext-check.txt`：装了什么、每个清单贡献了什么、被拒的原因、动态语言注册表里
实际有什么、以及每一行的高度和 y 坐标（证明列表从 41 px 的搜索框下面开始、扩展行是
72 px）。市场那一段是**同步拉取**的，所以 dump 里的 `HTTP 404` 之类的错误是真实回复。

用 `NIGHTCODE_EXTENSION_INDEX=<url>` 可以让客户端指向别的索引（校内镜像、本地调试），
不需要重新编译。
