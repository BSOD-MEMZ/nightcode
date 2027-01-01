# NightCode

Windows 代码编辑器。界面和操作方式接近 VS Code。

![NightCode 编辑界面](docs/img/readme-main.png)

## 下载

从 [Releases](https://github.com/BSOD-MEMZ/nightcode/releases) 下载压缩包，解压后运行 `NightCode.exe`。提供 x86、x64 和 arm64 版本。x86 和 x64 支持 Windows 7 SP1 及以上，arm64 支持 Windows 10 和 Windows 11。

## 编辑

- 标签页、分屏、资源管理器、大纲、时间线、面包屑、缩略图和状态栏。
- 30 多种语言的语法高亮。安装对应语言的支持工具后，可以使用补全、跳转定义、重命名和格式化。
- 多光标、代码片段、自动闭合括号和引号。
- 界面支持英文、简体中文、繁体中文和日文，常用快捷键与 VS Code 相同。

## 查找

![在文件夹中查找](docs/img/readme-search.png)

## 终端

底部面板包含问题、输出、调试控制台、终端和端口。终端支持多个会话、查找和复制粘贴。

![终端](docs/img/readme-terminal.png)

## KanadeAI

聊天侧栏和编辑器内提问使用同一个助手。它可以读取当前文件夹、修改文件、运行命令。权限分为仅查看、工作区修改和完全权限。

![KanadeAI 聊天](docs/img/readme-chat.png)

## Markdown

![Markdown 编辑](docs/img/readme-markdown.png)

## 其他

- Git：查看更改和提交图，提交、推送和拉取。
- 二进制文件可以按十六进制查看，图片可以直接查看。
- 设置和快捷键。
- 扩展可以添加主题、语言和技能。
- 触屏滚动、双指缩放和长按菜单。

## 内存实测

同一台机器，Windows 10 x64，16 GB 内存。每个程序单独启动，打开同一个文件，等待稳定后读取三次，取任务管理器“内存”一列的数值。多进程程序按全部进程相加。NightCode 使用默认设置，VS Code 使用全新配置。

| 编辑器 | 版本 | 空闲 | 打开 5 MB 文本 | 打开 50 MB 文本 |
| --- | --- | --- | --- | --- |
| NightCode | 当前版本 | 3.2 MB | 14.4 MB | 59.0 MB |
| Notepad4 | 26.12r6496 | 25.2 MB | 32.9 MB | 82.5 MB |
| Notepad++ | 8.9.8 | 32.0 MB | 44.3 MB | 139.1 MB |
| VS Code | 1.151.1 | 1025.0 MB | 1167.0 MB | 1196.6 MB |

## 从源码构建

需要 LLVM-MinGW：

```powershell
winget install MartinStorsjo.LLVM-MinGW.UCRT
.\fetch-deps.ps1
.\build-editor.ps1
.\build.ps1
```

程序输出到 `build\NightCode.exe`。运行测试使用 `.\tests\run.ps1`。

## 许可证

见 [LICENSE](LICENSE)。
