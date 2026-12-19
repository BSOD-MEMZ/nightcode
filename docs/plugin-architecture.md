# NightCode 插件架构设计（草案 v1）

> 状态：设计提案，尚未实现。C 标识符一律英文；`src/` 既有代码按原样引用。只回答两件事：
> 单 EXE 怎么长出插件，Copilot 外壳怎么搬家。

## 0. 结论

| 问题 | 结论 | 理由 |
|---|---|---|
| 插件是不是 DLL | **是**，仅限"原生 UI 扩展" | UI 必须同进程才能共用 HWND/HDC/D2D/DPI/`g_theme` |
| DLL 是信任边界吗 | **不是** | 同地址空间、同 token、同 UI 线程；签名只回答"谁写的、是否被改" |
| AI 后端放哪 | **可选 helper 进程**，named pipe + JSON-RPC，默认关闭 | 崩溃/挂起隔离、key 隔离、可重启、可换实现 |
| 插件能直接联网/拿 key 吗 | **不能**，走 host `nc.net`，key 只在 helper | 否则代理、证书、白名单、遥测无法统一 |
| 热卸载（`FreeLibrary`） | **v1 不做**，启用/禁用/卸载一律重启 | 窗口类不可注销、子类化与线程无法安全回收 |
| 签名算法 | `alg` 可切；v1 推荐 CNG **ECDSA P-256** | Windows CNG 没有 Ed25519（§5.2） |

**只做一件事的话**：先落地 Phase A 的 `IChatBackend` + Phase D 的 helper，ABI 晚一步（§7.6）。

## 1. 现状：能复用的与挡路的

| 现状 | 对插件的影响 |
|---|---|
| `nc::Json`（`src/json.hpp`，header-only，支持 `//` 注释） | manifest、settings、JSON-RPC 全用它，不新增依赖 |
| `nc::Theme`（`Rgba`/`std::string`/`std::vector`） | **不能跨 ABI**，必须扁平化成 `NcTheme` |
| `i18n.cpp` 位置表 + `static_assert` | 插件字符串**绝不能**进 `kStrings`（插一行全表错位）；自带 `l10n/*.json` |
| Scintilla indicator 8/9/10 已被诊断/查找占用 | 插件裸接 `HWND` 会踩；editor 接口由 host 分配资源 |
| 没有设置存储（`loadTokens()` 甚至没人调用） | Phase B 的前置任务：`settings.json` |
| `ChatPanel` 已经有 VS Code 1.104 前端与 24 ms 流式 mock（`kIdStream`），但没有 backend 接缝 | 迁移起点 |

## 2. 三层架构

```
┌────────── NightCode.exe（宿主，单进程） ──────────┐
│ main.cpp：窗口 / D2D chrome / Layout / 命令表      │
│ pluginhost.cpp（新）：manifest→签名→LoadLibraryEx  │
│                    →服务表→activate/deactivate     │
│   └── [可选] UI 插件 DLL（nightcode-assist.dll）    │
│        自绘 GDI 子窗口，只走 C ABI，不链宿主符号    │
└───────────────────┬───────────────────────────────┘
      \\.\pipe\nightcode-ai-<pid>-<rand>  NDJSON / JSON-RPC 2.0
┌───────────────────▼───────────────────────────────┐
│ [可选、默认关闭] nightcode-ai.exe：TLS/SSE、auth、 │
│ key、流式解析、工具请求；崩了只丢 AI 功能           │
└───────────────────────────────────────────────────┘
```

| 层 | 进程 | 失败模式 | 内存 |
|---|---|---|---|
| A 核心宿主 | EXE | 编辑器崩溃 | 31 MB idle（现状） |
| B UI 插件 | 同进程 | **宿主一起死**，靠 safe mode 恢复 | +1–3 MB |
| C AI helper | 独立进程 | 只有 AI 不可用 | C++ 20–60 MB；.NET 自包含 60–90 MB |

**为什么 UI 插件必须是 DLL。** 宿主用 `ID2D1DCRenderTarget` 绑 paint DC（AGENTS.md：不能用 HWND RT，会闪），`ChatPanel` 是 `WS_CHILD` 且被 `computeLayout().chat` 从 `clip` 里 `RGN_DIFF` 掉。这套"宿主布局、子窗口自绘、每次 `WM_PAINT` 对 7 ms 预算"的模式跨进程就死了：每次 hover 都要 IPC，`TrackMouseEvent(TME_LEAVE)` 的状态机无从谈起。同进程还能共享 `S()`/`D()` DPI、`tokens.json` 的 69 个 metric 与 55 个颜色、字体与图标缓存；另一个渲染进程要再付 D2D/DirectWrite 约 15–20 MB。代价是零故障隔离，所以 §4.4 的 safe mode 不是可选项。

**为什么 DLL 不是信任边界**（这句必须写进 consent）：

- 同地址空间：不用 `ReadProcessMemory`，`g_theme`、打开的文件、别的插件的 buffer 都在射程内。
- 同 token：用户能 `CreateFile` 的一切它都能读（`%APPDATA%`、SSH key、凭据管理器里同用户的条目）。
- 同 UI 线程：一次 `Sleep(30000)`、一个死循环、一次对自己的 `SendMessage` 死锁，编辑器就卡住。
- 同进程两个堆（静态 CRT）：`new`/`free` 交错、`std::string` 跨边界、异常穿过对方 frame 都是 UB；`DllMain` 里做任何事都会撞 loader lock。

签名 + 首次 consent 表达的是"来源可追溯 + 用户知情"，不是沙箱。要隔离只有进程外（下）或 WASM（宿主没有 runtime，v8/wasmtime 至少 +20 MB 且做不了原生 UI，§7.7）。

**为什么 AI 后端必须进程外。** ① TLS 握手、代理认证、大 JSON、SSE 解析、gzip 全在 helper，LLM 首 token 可能 30 s，UI 线程一秒都不能等；② key 与 prompt 不进宿主堆，也不进宿主 crash dump（上传 dump 不会带走代码）；③ pipe 断 → 杀进程 → 重启 → 重放，3 次失败后 UI 显示"AI 不可用"而非崩溃框；④ C++ helper、本机 llama.cpp、企业网关、将来的 .NET helper 都只是"另一个说同一 JSON-RPC 的程序"；⑤ helper 默认不启动，idle 仍是 31 MB，.NET 只出现在用户显式选择的 helper 里，不违反"no .NET in-process"。

## 3. C ABI 契约

### 3.1 硬规则（每条都对应一个会踩的坑）

| 规则 | 原因 |
|---|---|
| 全 `extern "C"`，显式 `NC_CALL` | 防止有人加 `/Gz` 或 32 位构建时悄悄不匹配 |
| 每个结构体第一字段 `uint32_t size`（含自身） | 唯一可靠的"对方认识多少字段"的答案，比版本号细 |
| 只用定宽类型；`int`/`long`/`bool`/`size_t` 禁止 | `bool` 在 C 里 1 字节、`BOOL` 4 字节；`size_t` 随位数变 |
| 字符串一律 UTF-8 `const char*` + 显式长度（`NcStr{p,n}`） | `wchar_t` 是 MS 私有约定；中文路径必须能过；不保证 NUL |
| 不跨边界传 STL/异常/虚类/`std::function`/`new` 出来的对象 | MinGW `libstdc++` 与 MSVC STL 是两套 ABI，异常展开与类型信息不互通 |
| 谁分配谁释放；跨模块 buffer 用服务表的 `alloc/free` | 两个堆，一边 `free` 另一边的指针直接崩 |
| 返回 `int32_t` 状态枚举（`0 == NC_OK`），不用 `HRESULT`/`BOOL` | 语义明确，跨编译器无争议 |
| 接口只追加：不重排、不改宽度、不复用旧槽位 | 老插件在新宿主、新插件在老宿主都要能跑 |

### 3.2 三个版本号，别混

- `runtime`：EXE 的 semver，manifest 的 `engines.nightcode`（`>=1.4.0 <2.0.0`）。
- `abi`：二进制契约主版本（整数），由 `NightCodePluginGetApi(host_abi_major, ...)` 协商；不等就拒绝加载并给出人读的原因。
- `struct.size`：单个结构体的字段容量；宿主接受 `size >= NC_X_V1_MIN_SIZE`，双方只碰自己 size 内的字段。

### 3.3 服务表 + query_interface

```c
int32_t NC_CALL NcHostQueryInterface(NcHostServices*, const char* iface_id,
                                     uint32_t min_version, void** out);
```

`iface_id` 是 ASCII 名字：`nc.editor`、`nc.chat`、`nc.ui`、`nc.commands`、`nc.workspace`、`nc.secrets`、`nc.net`、`nc.log`、`nc.storage`。每个接口是"函数指针表 + size + version"，按 §3.1 演进；取不到或版本不够返回 `NC_ERR_UNSUPPORTED`，插件必须降级而不是崩。

**不走 COM**：CLSID、注册表、`AddRef`/`Release` 对自用插件系统零收益；字符串 id + 显式 size 更小、更好查、跨编译器。用 `query_interface` 这个名字只为一看就懂。

### 3.4 线程规则

- `nc.ui.get_ui_thread_id()`；`nc.ui.*`、`nc.editor.*`、`nc.commands.*`、`nc.chat.*` 只能在 UI 线程调用，否则直接返回 `NC_ERR_WRONG_THREAD`（不 assert、不吊死）。
- 插件线程回 UI 用 `post_task(fn, user)`（宿主内部 `PostMessage` 到隐藏窗口）；回调里才允许碰 HWND。
- 禁止在 UI 线程做 I/O；Debug 构建测回调耗时，>200 ms 记 `plugin-slow`，Release 只记不拦。插件不得向宿主窗口 `SendMessage`。
- 流式 token：宿主每 16 ms 合并一次 `on_delta` 再 `InvalidateRect`，否则一 token 一次重绘吃光 7 ms 预算。

### 3.5 生命周期

```
LoadLibraryEx → hash 校验 → GetApi → info/abi 校验 → activate(host, info)
  → 运行（v1 不支持同进程二次 activate）→ deactivate →（退出时统一 FreeLibrary）
```

`deactivate` 返回后插件不得再持有任何 host 指针、不得残留窗口/线程/句柄，宿主之后才 `FreeLibrary`。顺序固定：隐藏窗口 → `KillTimer` → join 线程 → 注销命令/视图/图标 → `deactivate` → `FreeLibrary`。**`DllMain` 立刻 `return TRUE`**，什么都不做。`activate` 失败 → 日志 + 状态栏黄标 + 一次通知，不弹模态、不影响其他插件。

### 3.6 capability 与 activation events

manifest 声明 `capabilities`，宿主在 `query_interface` 时按**已授予**集合过滤：没声明 `secrets.read` 就拿到 `nullptr`。v1 只做粗粒度：`ui.sidebar`、`ui.statusbar`、`ui.command`、`editor.read`、`editor.write`、`workspace.read`、`workspace.write`、`chat.provider`、`secrets.read`、`net.host:<domain>`、`process.spawn`。activation events：`onStartup`、`onCommand:<id>`、`onLanguage:cpp`、`onChatOpen`、`onView:<id>`、`*`（默认拒绝）。**默认不激活**：装了不跑，点开 chat 才 `LoadLibrary`（冷加载 <5 ms）。

## 4. 加载与打包

### 4.1 磁盘布局

```
%LOCALAPPDATA%\NightCode\
  settings.json            # 用户可编辑：启用状态、AI 设置、遥测开关
  extensions.json          # 机器管理：id/version/mainSha256/previousVersion/installedAt
  trusted-publishers.json  # TOFU 公钥（首次安装写入）
  logs\host-YYYYMMDD.log, plugin-<id>.log
  extensions\<publisher>.<id>\<version>\
      extension.json, extension.json.sig, bin\*.dll, l10n\, assets\, LICENSE, files.sha256
  extensions\.staging\<id>-<ver>-<rand>\   # 下载中，永不加载
  storage\<publisher>.<id>\                # 插件数据，卸载时可选保留
```

不用 `Program Files`：per-user、免 UAC、卸载不写注册表。**不要** `%USERPROFILE%\Documents`：OneDrive/受控文件夹访问会拦写，还会把二进制同步上云。`<version>` 目录不可变：更新 = 新目录 + 原子切指针，回滚 = 改指针。

### 4.2 manifest 字段

```json
{ "manifestVersion": 1, "id": "nightcode.assist", "publisher": "nightcode",
  "name": { "en": "NightCode Assist", "zh-CN": "NightCode 助手" },
  "version": "0.1.0", "engines": { "nightcode": ">=1.4.0 <2.0.0" },
  "abi": 1, "main": "bin/nightcode-assist.dll", "channel": "stable",
  "capabilities": ["ui.sidebar", "chat.provider", "secrets.read", "net.host:api.openai.com"],
  "capabilityDescriptions": { "secrets.read": { "en": "Read your key from Credential Manager", "zh-CN": "从凭据管理器读取你的 key" } },
  "activationEvents": ["onCommand:nc.assist.openChat"],
  "contributes": { "commands": [], "views": [], "configuration": {}, "chatProviders": [] },
  "integrity": { "bin/nightcode-assist.dll": "sha256-<base64>" },
  "signature": { "alg": "ecdsa-p256-sha256", "keyId": "nc-2026", "file": "extension.json.sig" },
  "l10n": { "zh-CN": "l10n/zh-CN.json" } }
```

`name` 用对象不用字符串：i18n 是硬需求。`capabilityDescriptions` 必须有——consent 对话框直接用它，缺了就显示原始 capability id（难看但诚实）。

### 4.3 LoadLibraryEx

```c
HMODULE m = LoadLibraryExW(fullPath, NULL,
    LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
```

- `DLL_LOAD_DIR` 把插件自己目录临时加到"它自己的依赖"搜索路径 → 每插件 `bin\` 里的私有 MinGW runtime 生效（per-plugin dependency dir 就靠这个，不要用全局 `AddDllDirectory`）。
- 配 `SYSTEM32` 而不是 `DEFAULT_DIRS`：不把宿主目录与用户目录塞进搜索路径，避免"插件偷偷依赖宿主某个旧 DLL"的隐性版本耦合。
- 加载前四件事：PE machine 检查（`IMAGE_FILE_MACHINE_AMD64`，否则只有 error 193）、`files.sha256` 校验、签名校验、`extensions.json` hash 比对。加载后无法信任任何检查。
- **不调用** `SetDefaultDllDirectories`/`SetDllDirectory`：进程级全局状态会影响 `dbghelp.dll`、`windowscodecs` 等后续动态加载。`LOAD_WITH_ALTERED_SEARCH_PATH` 是旧等价物，不能与上面两个 flag 同用。

### 4.4 启用/禁用/卸载 = 重启

v1 明确不做热重载：插件可能已 `SetWindowLongPtr` 子类化宿主控件、`RegisterClassEx`（窗口类不可撤销）、创建线程；`FreeLibrary` 后残留 vtable 会在下一次 `WM_PAINT` 跳进已卸载内存。文案用 VS Code 措辞"需要重启 NightCode 才能生效" + "Restart" 按钮（`CreateProcessW(self)` 后退出）。

崩溃：`SetUnhandledExceptionFilter` 写 `crash-state.json`（已激活插件列表 + 时间）；下次启动计数 ≥2 → safe mode（不加载任何插件），并弹一次"上次启动崩溃，是否禁用 X"（`--safe-mode` / `NIGHTCODE_SAFE_MODE=1` 也可手动进）。**不要**指望 SEH 把插件调用包起来：MinGW 下跨插件帧捕获不可靠，`__try` 与非 MSVC 工具链组合会出问题；进程级崩溃 + safe mode 是诚实方案。卸载：从 `extensions.json` 移除 → 目录改名 `<version>.deleted.<rand>` → 重启后删除；`storage\` 默认保留，consent 页给"同时删除插件数据"勾选。

## 5. 信任、签名与秘密

**威胁模型（写进文档，别骗自己）**：签名回答"谁发布的、有没有被改"，**不回答**"会不会偷文件、会不会联网、会不会卡 UI"。consent 页必须同时显示 publisher、签名状态（Verified/Unsigned/Self-signed）、capabilities，以及"这是本机代码，安装即等于以你的身份运行"。

### 5.1 签名链

1. 私钥（离线，CI 里是 secret）签 `extension.json` 的**原始字节**。不要重新序列化——`nc::Json::dump()` 按 `std::map` 重排 key，签完就废。
2. `integrity` 覆盖每个文件（`main` 必须在内），`sha256-<base64>` 比 hex 短 1/3。
3. 公钥进 `trusted-publishers.json`（TOFU：首次安装写入并显示指纹前 8 字节；之后 `keyId` 不匹配 = 拒绝）。
4. 加载顺序：验签名 → 验 `main` hash → 对 `extensions.json` 记录的 hash（防降级、替换、半截更新）。

### 5.2 算法（Windows 上 Ed25519 不顺，必须拍板）

- Windows CNG（`bcrypt.lib`）**没有 Ed25519**，只有 ECDSA P-256/P-384、RSA、DSA；若目标 SDK 将来提供 `BCRYPT_ED25519_ALGORITHM` 则优先用，所以 `alg` 从第一天就写成可切换值。也不以 Authenticode 作唯一信任：它绑 Windows 信任链与证书成本，适合给 EXE 签，但插件更新频繁、发布者可能是个人；两者可并存。
- **方案 A（推荐 v1）**：`BCRYPT_ECDSA_P256_ALGORITHM` + `BCryptVerifySignature`，零新代码零内存；签名是 DER 编码，不是 raw 64 字节。
- **方案 B（一定要 Ed25519）**：编译一份 verify-only 的 public-domain/zlib 实现（TweetNaCl 或 orlp/ed25519，约 6–10 KB），只用 `crypto_sign_verify_detached`。**选之前看 LICENSE**，某些 Ed25519 实现是 GPL/AGPL。

### 5.3 秘密（API key）

- **绝不**放 manifest、`settings.json`、命令行、日志。
- 首选 Credential Manager：`CredWriteW`/`CredReadW`，`CRED_TYPE_GENERIC`，`TargetName = L"NightCode/<publisher>.<id>/<key>"`，`CRED_PERSIST_LOCAL_MACHINE`。用户能在"凭据管理器"里看见、能删——被低估的可用性优势。
- 兜底 DPAPI：`CryptProtectData(..., CRYPTPROTECT_UI_FORBIDDEN)` + 额外 entropy（`"NightCode/v1/<plugin id>"`）写 `storage\<id>\secret.bin`，适合 >2560 字节的 refresh token 链。
- 两者都**不是用户间强隔离**（同 token 进程可读）。真正的隔离是"key 只活在 helper 里"+"helper 不回传 key"：插件只调 `chat.send(prompt)`，helper 自己按约定 target 读 key。登出 = 删凭据 + 通知 helper 重读 + `SecureZeroMemory` 清缓冲。

### 5.4 prompt injection 与工具权限

- 模型输出是不可信输入。铁律：**模型永远不能直接执行工具**，只能请求。
- 执行器在 host（不在插件、不在 helper）：`nc.tools.invoke` 由 host 校验 `tool` ∈ 白名单，`sideEffect` ∈ `read|write|exec|network`。
- 策略：`read` 可 `allow-session`；`write` 必须 diff 预览 + 显式批准；`exec` 永远 ask（可配命令前缀 allowlist，默认空）；`network` 走 `net.host` 白名单。批准框由 host 画：保证 1:1 视觉，也防止插件伪造"已批准"。
- 上下文：`workspace.contextForPrompt(selection_only)`；consent 明示"会把打开的 C/C++ 片段发送到 api.openai.com"；默认只发选中文本或当前文件，不发整个工作区。

## 6. 分发、更新、诊断

### 6.1 包格式与更新

- `.ncz` = 普通 zip：无安装器、`Expand-Archive` 就能检查、可离线拷贝、差分更新容易。不用 MSIX（签名/Store 流程、注册表与文件虚拟化，且我们要写 `%LOCALAPPDATA%` 会被重定向）；不用自解压 EXE（多一层要签名的二进制，零收益）。
- 频道 `stable`/`insider`（宿主只自动接受同频道插件），索引是静态文件：`GET https://<cdn>/<channel>/<publisher>.<id>/latest.json`（`version`、`url`、`sha256`、`size`、`minEngine`、`notes`）。CDN 足够，不要服务端。
- 流程：下载到 `.staging\` → 验 size/sha256 → 离线验签 → `MoveFileEx(MOVEFILE_WRITE_THROUGH)` 原子改名 → `ReplaceFileW` 原子写 `extensions.json` → 提示重启。
- 回滚：保留 `N-1` 目录 + `previousVersion`，只改指针。降级默认拒绝（防"推旧版 + 已公开漏洞"），签名有效 + 用户确认才允许。
- semver `MAJOR.MINOR.PATCH`，预发布 `-insider.N`；插件的 MAJOR 与 ABI 无关（ABI 是独立整数）。ABI 政策：`abi=1` 至少维护 12 个月或跨 2 个 minor；破坏性变更 → `abi=2`，宿主一段时间同时接受 1/2，加载 abi=1 时记 deprecation。

### 6.2 日志、`--diag`、遥测

- `writeDiagnostics()`（`--diag` → `build\nightcode-diag.txt`）加一段：`plugins=2 enabled=1 activated=1`，每行 `plugin id=nightcode.assist ver=0.1.0 abi=1 active=1 load_ms=4 rss_delta_kb=1100`。
- 环形日志 `host-YYYYMMDD.log`，单文件 2 MB、保留 7 天；插件行前缀 `[plugin:<id>]`；Help 菜单"打开日志文件夹"。日志不写 prompt、不写文件内容、不写 key，路径只写 basename。
- 遥测默认 **off**：首次启动问一次、可永久拒绝、`settings.json` 的 `telemetry.enabled`、`NIGHTCODE_TELEMETRY=0` 强制关。白名单事件 `startup_ms`/`plugin_load_ms`/`plugin_activate_fail`/`crash`/`chat_request_ok|fail`（只带 HTTP 状态类）；不含 prompt、文件名、路径、代码片段。批量 POST，有事件才联网，无后台常驻（4 GB 机器不做心跳）。

## 7. 迁移路线（Copilot 外壳 → 插件）

两条总原则：**先有接缝，再有 ABI**（`IChatBackend` 是 C++ 接口，零成本、可单测；ABI 是承诺，改一次养一年）；**AI 的价值在 helper 不在 DLL**（把 UI 搬进 DLL 是纯重构，用户看不见）。

| 阶段 | 产出 | 工作量 | 验收 |
|---|---|---|---|
| (a) 进程内接缝 | `IChatBackend` + `MockBackend` | 4–6 天 | `--demo-chat` 行为不变 |
| (b) ABI + loader | `nightcode-plugin-api.h`、`pluginhost.cpp`、sample | 8–12 天 | `--diag` 有 plugins 段；坏 manifest/hash/abi 各有可读错误 |
| (c) chat UI 进插件 | 主题/布局/图标/字符串四处解耦 | 12–18 天 | 装/卸插件后 chat 行为一致 |
| (d) helper 进程 | `nightcode-ai.exe` + NDJSON | 15–25 天 | kill helper 时编辑器不卡 |
| (e) 签名/分发 | `ncplug`、索引、回滚 | 12–20 天 | 离线安装 + 拒绝篡改包 |

合计 **51–81 人日**（≈ 单人 3–4 个月，含测试与返工）；只做 (a)+(d)+最小签名可 4–6 周出可用 AI。

### 7.1 (a) 抽出 `IChatBackend`

```cpp
struct ChatRequest { std::wstring prompt, filePath, context; };
struct ChatDelta { std::wstring text; bool done = false; int error = 0; };
struct IChatBackend {
    virtual ~IChatBackend() = default;
    virtual void send(const ChatRequest&, std::function<void(const ChatDelta&)>) = 0;
    virtual void cancel() = 0;
};
```

新增 `src/chatbackend.hpp`（纯 C++，不是 ABI）。`ChatPanel::send()`/`startStream()` 把 `mockReply()` + `kIdStream` 24 ms 定时器换成 `backend_->send(...)`；`InlineChat::send()` 同理；`GhostText::mockCompletion` 换成可替换的 `ICompletionSource`。保留 `MockBackend`（确定性 24 ms 流式，`--demo-chat` 与 `tests/chat_backend_test.cpp` 依赖它）。验收：`--demo-chat` 视觉不变；新单测证明"cancel 后不再回调"。

### 7.2 (b) ABI + loader + sample

新增 `include/nightcode/nightcode-plugin-api.h`（§8）、`src/pluginhost.cpp`、`tests/plugin_abi_test.cpp`（假 `NcHostServices` 直接调 `NightCodePluginGetApi`，不需要真 DLL）。sample 放 `samples/plugins/status-clock/`：用 `nc.commands` 加"Insert timestamp"、用 `nc.ui` 在状态栏加一格；MinGW 与 `clang-cl` 各编译一次。前置是 `settings.json`（`nc::Json` 读写 + 原子落盘）——项目现在**没有设置存储**，这是所有后续工作的地基。

### 7.3 (c) 把 chat 前端搬进插件（最难：主题/布局/图标/字符串四处解耦）

- **主题**：`nc::Theme` 有 `std::string`/`std::vector`，不能跨 ABI。新增扁平 `NcTheme { uint32_t color[NC_COLOR_COUNT]; int32_t metric[NC_METRIC_COUNT]; char uiFont[64]; int32_t uiFontSizePx; int32_t dpi; }`（颜色 ARGB）；插件用 `nc.ui.theme()`，变更推 `NC_EVENT_THEME`。
- **布局**：不给插件 `computeLayout()`。新增 `nc.ui.register_sidebar_view(id, title, create_fn, width_logical)`，host 在 `computeLayout()` 里把 `l.chat` 改成按注册宽度分配，再发 `NC_EVENT_RESIZE`；1:1 的边界仍由 `tokens.json` 决定。
- **图标/字符串**：图标走 `nc.ui.draw_icon("chat-sparkle", "muted", rect)`（host 的 `src/icons.cpp` 从 `assets/fonts/` 的 codicon/Seti 字体栅格化，无 PNG）；字符串走插件 `l10n/en.json`/`l10n/zh-CN.json`，`nc.i18n.locale()` 返回 `"zh-CN"`/`"en"`。绝不动 `kStrings`。
- `ChatPanel::window_` 变成插件自己的 `WS_CHILD`，父窗口由 `create_fn` 参数给定（`SetParent` 到 `g_main` 会让 `clip` 排除算错）。验收：`--demo-chat` 仍能复现；插件禁用时 `Ctrl+Alt+I` 显示"AI 功能未安装"而非空面板。

### 7.4 (d) helper 进程

- `nightcode-ai.exe`（C++ 首选，.NET 版作为可选下载，见 §2 内存账）。
- pipe：`\\.\pipe\nightcode-ai-<pid>-<rand>`，`PIPE_ACCESS_DUPLEX | FILE_FLAG_OVERLAPPED`，`PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_REJECT_REMOTE_CLIENTS`，SDDL `D:(A;;GA;;;<当前用户 SID>)`；不监听 TCP、`bInheritHandles=FALSE`（只显式传 pipe 端点）。
- 协议用 **NDJSON**（一行一个 JSON-RPC 2.0），不用 `Content-Length`：一 token 一行，分帧不用数字节；`nc::Json` 直接解析一行；`type` 一眼看清。代价：单行上限 8 MB（工具结果截断）。方法 `chat/create`、`chat/send`、`chat/cancel`、`chat/list_models`、`auth/status`、`auth/login`（device-code 或 localhost 回调）；notification `chat/delta`、`chat/tool_request`、`chat/done`、`chat/error`。
- 生命周期：首次 `chat/send` 启动；空闲 5 分钟退出；崩溃指数退避重启最多 3 次后降级；`TerminateProcess` 前先 `chat/cancel`。超时：首 token 30 s，token 间隔 60 s 视为挂起（kill + 重启 + 显示"已重连"）。

### 7.5 (e) 签名与分发

`tools/ncplug`：`pack`/`sign`/`verify`/`install`。私钥离线，CI 用 secret，`keyId` 写进 manifest。索引与 CDN 用静态 JSON；v1 一个 `NightCode.exe --install <url|path>` + 设置页列表就够，不做市场 Web UI。明确：**不能用 VS Code Marketplace**（微软条款限制非 VS Code 产品，`docs/architecture-options.md` 附录已记）。

### 7.6 阶段顺序建议

- 目标是**发布 AI 功能**：`a → d → b(最小) → c(可选) → e(仅签名)`，4–6 周就有真回答；插件化留到真的有人想写第二个插件时（YAGNI）。
- 目标是**发布插件平台**：`a → b → c → d → e`。别两个目标同时开工：ABI 一发布就要养兼容层，而 AI 后端需求还在变（工具调用、模型选择、计费）。

### 7.7 不要做

| 不要 | 后果 |
|---|---|
| 现在就把 `chatpanel.cpp` 改成导出 DLL | 没有 `IChatBackend` 先切 ABI = 把 UI 细节焊死在 ABI 上 |
| 做 VS Code 扩展 API 兼容 / Node 宿主 | +150 MB 常驻进程；Marketplace 条款也不允许 |
| 用 COM/ATL/注册表做插件注册 | CLSID + refcount + 注册表写入，零收益 |
| 支持热卸载/热重载（v1） | 窗口类不可注销、子类化残留、线程无法安全 join |
| 在 `DllMain` 里初始化 | loader lock 死锁（MinGW 静态 CRT 初始化也在里面） |
| 让插件画菜单栏/tab/状态栏主体 | 1:1 视觉保真立刻崩；只允许 statusbar item 与 view slot |
| 给插件裸 `Scintilla HWND` | 踩 indicator 8/9/10、破坏 undo 组、绕过 `SCI_SETTEXT` 的 NUL 终止规则 |
| 让插件自己发 HTTP / key 进 `settings.json` | 代理与白名单无法统一；明文落盘会被同步或贴进 issue |
| 插件字符串进 `kStrings` | 位置表插入即全表错位（"保存→已替换"那类事故） |

## 8. 最小 API 草图（契约，不保证编译）

```c
/* include/nightcode/nightcode-plugin-api.h —— C99，无 C++ 依赖，无 STL */
#ifndef NIGHTCODE_PLUGIN_API_H
#define NIGHTCODE_PLUGIN_API_H
#include <stdint.h>

#define NC_ABI_MAJOR 1
#define NC_ABI_MINOR 0
#define NC_CALL __cdecl    /* x64 上是空宏；显式写是为 32 位与未来编译器 */

typedef struct NcStr { const char* p; uint32_t n; } NcStr;  /* UTF-8，不保证 NUL */
typedef enum NcStatus { NC_OK = 0, NC_ERR_UNSUPPORTED = -1, NC_ERR_WRONG_THREAD = -2,
    NC_ERR_CAPABILITY = -3, NC_ERR_INVALID_ARG = -4, NC_ERR_NOT_FOUND = -5,
    NC_ERR_CANCELLED = -6, NC_ERR_INTERNAL = -100 } NcStatus;
typedef struct NcPluginInfo {              /* 第一字段 size = sizeof，下同 */
    uint32_t size, abi_major, abi_minor;
    NcStr    id, name, version, publisher; /* id="publisher.id"；name 已本地化 */
    uint32_t capabilities;                 /* 位掩码，必须与 manifest 一致 */
} NcPluginInfo;
typedef enum NcEvent { NC_EVENT_ACTIVATE = 1, NC_EVENT_DEACTIVATE, NC_EVENT_THEME,
    NC_EVENT_RESIZE, NC_EVENT_CHAT_OPEN, NC_EVENT_COMMAND } NcEvent;
typedef struct NcHostServices NcHostServices;

typedef struct NcPluginV1 {
    uint32_t size;
    NcStatus (NC_CALL* activate)(const NcHostServices*, const NcPluginInfo*, void** user);
    void     (NC_CALL* deactivate)(void* user);
    void     (NC_CALL* on_event)(void* user, NcEvent ev, const void* payload);
} NcPluginV1;

__declspec(dllexport) NcStatus NC_CALL NightCodePluginGetApi(  /* 唯一导出符号 */
    uint32_t host_abi_major, uint32_t host_abi_minor, const NcHostServices* host,
    NcPluginV1* out_plugin, NcPluginInfo* out_info);

/* host 服务：按 iface_id（"nc.ui"/"nc.editor"/"nc.chat"/"nc.secrets"/…）取表 */
int32_t NC_CALL NcHostQueryInterface(NcHostServices*, const char* iface_id,
                                     uint32_t min_version, void** out);

typedef struct NcUiV1 {                    /* host 决定 rect；create 在 UI 线程调用 */
    uint32_t size, version;
    int32_t (NC_CALL* dpi_scale)(const NcHostServices*, int32_t logical);
    void    (NC_CALL* draw_icon)(const NcHostServices*, HDC target, const char* name,
                                 const char* variant, const RECT* rect);
    int32_t (NC_CALL* register_sidebar_view)(const NcHostServices*, NcStr id, NcStr title,
                                             HWND (NC_CALL* create)(HWND parent),
                                             int32_t width_logical);
} NcUiV1;

/* chat provider：插件实现，host 经 nc.chat 取用；sink 由 host 填，delta 每 16 ms 合并 */
typedef struct NcChatSinkV1 {
    uint32_t size, version; void* user;
    void (NC_CALL* on_delta)(void* user, NcStr utf8_text);
    void (NC_CALL* on_tool_request)(void* user, NcStr tool, NcStr args_json);
    void (NC_CALL* on_done)(void* user, int32_t status);
} NcChatSinkV1;
typedef struct NcChatProviderV1 {
    uint32_t size, version;
    NcStatus (NC_CALL* send)(void* self, NcChatSinkV1* sink, NcStr prompt, NcStr context);
    void     (NC_CALL* cancel)(void* self);
} NcChatProviderV1;
#endif
```

`sink` 由 host 提供函数指针、插件调用，避免跨模块 `std::function`。`NcEditorV1`（`get_text`/`set_selection`/`replace_range`）故意不在草图里——它比看上去大（undo 组、indicator 分配），等 (b) 落地时单独定。

## 9. 品牌与法律

`GitHub Copilot` / `Copilot` 是 GitHub（Microsoft）的商标，在开发工具语境里已强绑定该产品，其商标指南禁止暗示背书。

**此风险已经取消**：旧的 `assets/icons/copilot-*.png` 已删除，图标不再预烘成 PNG；代码中 Copilot 品牌的旧 codicon（`U+EC1E` / `U+EC3A`）也不要再加入 `src/iconglyphs.inc`。codicon 字体本身是 MIT，但那个 glyph 画的是 Copilot 品牌标识；发布前：

- 名字：**NightCode Assist**（`nightcode.assist`）；备选 `NightCode AI`、`Inline Assist`。
- 图标换 `sparkle`（`U+EC10`）或自有标记，不再生成 `copilot`/`copilot-large` 的产物。
- 文案只做事实陈述："Bring your own model — OpenAI-compatible, Azure OpenAI, or local (llama.cpp)"。**不要**写 "Copilot-compatible"，除非真的实现了 Copilot 的某个协议；即使那样也不该把它放进名字（"兼容 X"是描述，不是身份）。
- About/README 加："NightCode is not affiliated with GitHub, Inc. or Microsoft. Copilot is a trademark of GitHub, Inc."；商店标题/描述不要用 Codex、ChatGPT、Claude、Gemini 等商标词做前缀或 Logo。
- 许可证：插件 SDK 头文件用 MIT/BSD-3；宿主不分发 GPL；签名流程不审代码，所以 consent 必须写"未审核代码"。

## 10. 未决问题（需要拍板）

1. `editor.write` 给不给插件？建议 v1 只给 `editor.read` + `editor.replace_range`（host 包 undo 组）。
2. helper 语言：C++（内存/启动最好，要自己写 TLS/SSE）vs .NET 自包含（快，+40–60 MB，但"默认关闭"使其可接受）；建议先 C++ 最小实现。
3. 签名最终选 ECDSA P-256 还是自带 Ed25519（§5.2）：`alg` 两者都留，只实现一个。
4. unsigned 插件默认允不允许？建议只在 `--dev`/`NIGHTCODE_DEV=1` 下允许，并永久黄标。

**一句话**：DLL 用来做 UI（它必须和宿主同进程共享 HWND/D2D/主题），helper 用来做 AI（它必须能崩、能有秘密、能重启）；两者之间是一张 C 服务表加一条 NDJSON pipe。先把 `IChatBackend` 和 helper 做出来，ABI 与签名晚一步——别反过来。
