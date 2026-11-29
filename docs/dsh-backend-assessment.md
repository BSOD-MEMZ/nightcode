# 用 DSH 做 KanadeAI 后端？评估与建议

> 结论先行：**DSH 是 MIT 开源的，C++ 重写其核心 agent loop 是可行的；但不要一次把 100 多个
> 插件包全翻译过来。** 发布版写一个原生 agent helper，先移植 loop/prompt/工具/压缩这四块；
> 对内部/高级用户，也可以先用 ACP 连接已安装的 DSH。
>
> 上游：<https://github.com/deepseek-ai/deepseek-harness>（MIT）。
>
> **2026-11-29 状态：方案 C 的前三步已落地。** `src/ai.cpp` 实现了 OpenAI 兼容 SSE、
> 可取消的 agent loop、7 个工具、宿主审批、上下文裁剪，并接入了侧栏和内联聊天。没有引入
> Node/Electron，也没有做 ACP（方案 B 仍是可选的专家模式，未实现）。配置、工具、验证命令
> 和限制见 `docs/kanadeai.md`；本文保留为当时的评估记录。

## 1. DSH 实际是什么

本机安装的 DSH 是 `DeepSeekHarness 0.2.2-rc.5`，Electron + Node/Cordis 架构。`app.asar`
里除 Electron 壳外，还有 100 多个 `@deepseek-ai/dsh-*` 包，核心相关的包括：

| 包 | 作用 |
|---|---|
| `dsh-agent-loop` | 模型请求 → 工具调用 → 结果回填的循环 |
| `dsh-agent-instructions` / `dsh-agent-preset` | system prompt、preset、规则 |
| `dsh-agent-tool-presentation` | 工具调用如何呈现给 UI |
| `dsh-api-gateway` / `dsh-deepseek-*` | 模型网关、鉴权、流式 |
| `dsh-compaction-*` | 上下文压缩、图片卸载、工具结果裁剪 |
| `dsh-attachment*` / `dsh-file-reference*` | 附件、文件引用 |
| `dsh-acp` / `dsh-acp-app` | Agent Client Protocol 服务端/客户端 |
| `dsh-bash-*` / `dsh-fs-*` | 命令执行、文件系统、沙箱 |

这些包是 TypeScript/Node，依赖 Cordis 的插件生命周期，不是 C++ 库。把“智能”逐行重写成 C++
意味着重写 100 多个包，周期以月计，而且每版 DSH 的 prompt/协议都会变。

## 2. 三个可选方案

### A. 把 Node + DSH 打包进安装包（不推荐）

- 安装包增加 100 MB 量级；即使 helper 默认关闭，用户也可能被 Node 进程常驻拖慢。
- 与“无 Electron / 4 GB 内存机器”的项目约束冲突；`dsh` 的很多包默认带 Electron 假设。
- 许可证不是问题（MIT），但把 Node/Cordis 运行时塞进安装包仍然不值得。
- 结论：**只适合内部开发机，不适合作为 NightCode 的默认发布形态。**

### B. 用 ACP 连接用户已安装的 DSH（适合内部/高级用户）

`@deepseek-ai/dsh-acp` 已经把 DSH agent 暴露成 Agent Client Protocol。NightCode 只需要实现
一个 **ACP 客户端**（JSON-RPC over stdio），把 NightCode 的编辑器/终端作为工具执行端：

- 优点：直接复用 DSH 目前最聪明的 agent loop、prompt、工具和压缩策略；不复制代码。
- 缺点：用户必须自己安装 DSH/Node；启动慢、内存高；DSH 升级会改变协议。
- 形态：`KanadeAI: Connect to DeepSeek Harness (ACP)`，默认关闭，设置里填 `dsh` 路径。
- 这条路径可以作为“专家模式”，但不该是 KanadeAI 的默认后端。

### C. 原生小 helper，复刻 DSH 的核心循环（推荐发布版）

只实现真正让 DSH 显得聪明的部分，不实现它的 UI/插件生态：

1. **模型层**：OpenAI-compatible `POST /v1/chat/completions`，SSE 流式；可选 DeepSeek 原生
   endpoint。key 放 Credential Manager，或让用户填 endpoint + key。
2. **Agent loop**：user → system/tools → model → tool_calls → 执行 → tool result → model，
   直到无工具调用；带最大轮数、取消、超时、token 预算。
3. **工具集**（先做 6 个）：
   - `read_file(path, range)`、`list_dir(path)`、`search(pattern)`
   - `write_file(path, content)` / `apply_patch(diff)`（host 包 undo）
   - `run_command(cmd, cwd)`（ConPTY，超时杀进程树）
   - `get_diagnostics()`（clangd）
4. **权限**：每个工具在 host 侧审批；默认只读，写/执行单独授权；危险命令（`format`,
   `del`, 注册表, 网络）默认拒绝。prompt injection 不能绕过 host 的批准。
5. **上下文**：文件内容按需读取，不一次性塞满；工具结果截断；会话超过预算时压缩/摘要。
   DSH 的 `compaction` 思路可以直接借鉴，不需要它的实现。

这条路 6–10 周可以做到“能真的改代码、跑命令、看诊断”，内存只增加 helper 的常驻部分
（默认关闭时 0）。它的智能程度取决于 prompt、工具设计和模型，而不是照搬 DSH 的 100 个包。

## 3. 建议的接缝

先在 EXE 内做 `IChatBackend`：

```cpp
class IChatBackend {
public:
    virtual ~IChatBackend() = default;
    virtual void send(const ChatRequest &request, IChatSink *sink) = 0;
    virtual void cancel() = 0;
};
```

- `ChatPanel::send()/startStream()` 与 `InlineChat::send()` 只依赖这个接口。
- `MockChatBackend` 保留（`--demo-chat`、测试）。
- `NativeAgentBackend` 先在同进程 worker 线程里跑“无工具”的流式请求；工具执行再走
  `run_command`/编辑器接口。
- 等 UI/协议稳定后，再把 `NativeAgentBackend` 移到 `nightcode-agent.exe`（named pipe +
  JSON-RPC），这样崩溃/挂起不会带走编辑器。这个顺序与 `docs/plugin-architecture.md` 的
  “先 helper、后 ABI”一致。

## 4. 许可证与品牌

- DSH 上游是 **MIT**。移植/改写时保留版权和许可声明（`ThirdPartyNotices`），不要复制
  它没有版权的第三方依赖；逐字复制 prompt/工具描述不是必需，重写实现更可控。
- 产品名已改为 **KanadeAI**；不要使用 GitHub Copilot 的 logo/名称作为品牌。当前 codicon
  `copilot`/`copilot-large` 只是旧资产，新的欢迎图标已换成 `chat-sparkle`。
- 若将来接 ACP，文案写 “DeepSeek Harness (ACP)” 是事实描述，不要把它包装成 NightCode
  自带模型。

## 5. C++ 重写的建议顺序

1. `ChatBackend` 接缝 + `MockChatBackend`（当前 UI 不回归）。
2. `NativeAgentBackend`：OpenAI-compatible SSE、取消、消息/工具 schema。
3. 工具执行：`read_file`、`list_dir`、`search`、`apply_patch`、`run_command`、`get_diagnostics`。
4. host 审批与危险命令拦截；工具结果截断/压缩。
5. 最后才考虑把 helper 拆成 `nightcode-agent.exe`，以及可选的 ACP 客户端。

**不要按包名逐个翻译 Cordis 插件**；先把这 5 步做通，再按 DSH 源码补 prompt/工具细节。

## 5. 一句话

**DSH 值得学的是“会规划、会用工具、会压缩上下文”的 loop，而不是它的 Electron 壳和
Cordis 插件树。** 发布版做原生 helper；想立刻体验 DSH 的智能，用可选的 ACP 连接，不要
把它塞进 EXE。MIT 许可意味着“重写核心”没有法律障碍，但 100 多个包仍然不值得逐个移植。
