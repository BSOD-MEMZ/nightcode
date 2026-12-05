# LSP 客户端：三个曾经让「补全/格式化几乎不可用」的 bug

> 2026-12 实测于 clangd 23.1.6 / pyright / typescript-language-server / vscode-html-language-server。
> 三个 bug 全部**静默**：没有崩溃、没有日志、状态栏也正常，只有功能不动。

## 1. 复用对象没有重置 id —— 致命

`g_lsp` 是全局唯一的 `LspClient`，跨服务器复用。旧代码这样认 initialize 的回复：

```cpp
} else if (responseId == 1) {   // 硬编码
    sendNotification("initialized", ...);
    events.serverReady = true;
}
```

第一个服务器拿 id 1，所以第一次总是好的。`stop()` / `start()` 之后 `nextId_` 已经是 2、3、4……
于是**这个分支永远不再命中**，`g_lspReady` 恒为 false。

而所有请求路径第一行都是 `if (!g_lspReady) return;`：
补全、悬停、格式化、重命名、文档符号、代码操作 —— 全部失效。

**诊断仍然正常**，因为 `publishDiagnostics` 是 notification 不是 response，不走 id 匹配。
这就是为什么它看起来"像是服务器的问题"。

触发条件极其日常：**C 和 C++ 在 `kLanguages` 里是两行，`LanguageId` 不同**，旧的
`ensureLspFor` 按 LanguageId 比较，于是 `.c` ↔ `.cpp` 互相切换就会重启 clangd，
然后补全永久死掉。

修法（`src/lsp.cpp` / `src/lsp.hpp`）：

- `start()` 开头重置**全部** per-server 状态：`nextId_`、`initialized_`、所有 `pending*_`、
  `documentVersions_`、`openDocuments_`、`inbox_`、`queue_`。
- initialize 的回复按 `pendingInitialize_` 匹配，不再用字面量。
- `main.cpp` 用 `g_lspCommand`（服务器命令行字符串）判断是否需要重启，而不是 `LanguageId`。

回归测试：`tests/lsp_test.cpp` 的握手用例让测试程序自己当 LSP 服务器
（`--fake-server`），连续握手三次，每次都必须 `serverReady`。旧代码只会过第一次。

## 2. 路径被截断成字节 —— 中文路径全废

```cpp
std::string narrowAscii(const std::wstring &text) {
    for (wchar_t c : text) out.push_back(static_cast<char>(c));  // 0x6D4B → 'K'
}
```

`toUri()` 用它转路径。`测` 的 UTF-16 是 `0x6D4B`，`static_cast<char>` 只留低 8 位 = `'K'`。
发给服务器的是**一个不存在的路径**；回来的诊断 URI 再被反向搞坏一次，
`_wcsicmp(entry.first, g_filePath)` 永远不相等 → **诊断数恒为 0**。

含空格的 ASCII 路径反而是好的，这正是它容易被误判为"偶发"的原因。

修法：`widenAscii`/`narrowAscii` 改用 `MultiByteToWideChar` / `WideCharToMultiByte(CP_UTF8)`。
（名字是历史遗留，实际是 UTF-8 编解码。）
UNC 路径 `\\server\share` 要保留 scheme 后的两个斜杠，否则会变成根相对路径。

回归测试：`tests/lsp_test.cpp` 断言 CJK 路径往返一致，且编码里出现 `%E6%B5%8B`（测的 UTF-8）。

## 3. 对服务器的一切请求都回 `{}`

```cpp
if (const Json *id = message.find("id")) {
    response.set("result", Json::makeObject());   // 对任何 method 都回 {}
}
```

clangd 不发这些请求，所以 C/C++ 看着没问题。但 pyright、typescript-language-server、
yaml-language-server、bash-language-server 启动时会发 `workspace/configuration`，
参数是 `{items:[{section:"python"}, ...]}`，**期望一个等长数组**。
回 `{}` 会让它们握手失败或静默关闭大部分功能。

修法：`LspClient::serverRequestReply(method, params, &known)`（纯函数，已单测）

- `workspace/configuration` → 按 `items` 长度返回全 `null` 的数组（"用你自己的默认值"，
  这正是 VS Code 在未配置 section 时的回复）
- `workspace/workspaceFolders` → `null`（声明不支持多根；声称支持会让服务器去工作区外找文件）
- 其余 → `null`，并标记 `known = false` 便于追踪

另外 `didChange` 的 `version` 旧代码恒为 2，部分服务器会当成陈旧更新丢弃；现在按 URI 递增。

## 4. 服务器缺失时不该永久锁死

旧 `ensureLspFor` 在找不到可执行文件时设置 `g_lspStarted = true` 来避免每次按键都探测，
副作用是**之后装了服务器也不会生效，必须重启 NightCode**。

现在改为记住 `g_lspMissingCommand`，状态栏给出安装提示，重新打开文件即会重试。

## 验证手段

```powershell
# 补全（会在请求前把光标移到最后一个 '<' 之内，或第二个标识符字符之后）
.\build\NightCode.exe <file> --lsp-check      # -> build\nightcode-diag.txt

# 格式化（此前没有任何自动化覆盖，所以坏掉也没人发现）
.\build\NightCode.exe <messy-file> --format-check   # -> build\format-check.txt
```

`format-check.txt` 的内容：`ready= running= answered= edits= applied= changed= language=`。
用**故意写得乱**的文件测试；pyright 没有 formatter，`edits=0` 是正常的。

## 环境（不是代码问题）

这台机器上 clangd 随 LLVM-MinGW 装好；其余需要 `npm i -g`：

| 语言 | 包 | 备注 |
|---|---|---|
| Python | `pyright` | |
| JS/TS | `typescript` + `typescript-language-server` | **必须装 TypeScript 5**，TS 7 移除了 `tsserver.js` |
| HTML/CSS/JSON | `vscode-langservers-extracted` | |
| YAML | `yaml-language-server` | |
| Bash | `bash-language-server` | |

测过的实际结果（NightCode 真实路径，非直连）：

```
cpp  completion=3..23  errors=2   format edits=19
py   completion=204    errors=2   format edits=0（无 formatter）
ts   completion=999                format edits=21
html completion=116                format edits=1
```
