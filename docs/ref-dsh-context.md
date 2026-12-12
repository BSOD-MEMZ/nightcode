# DSH context management — behavioural specification

Source: the installed `app.asar` at `D:\Program Files\DSH\resources\app.asar`, unpacked to
`%TEMP%\dsh-asar\out\dsh\node_modules\@deepseek-ai\`. Citation form `package/file.js:LINE`,
line numbers from the extracted files; `inferred` marks anything not readable from code.

Two citation quirks: most `lib/index.js` are esbuild roll-ups whose `//#region
lib/types/x.js` markers name the original module, so a pure function often exists twice
(both cited, numbers agree); and `dsh-client-ui-*/lib/client.js` are minified single-line
bundles, cited `client.js:LINE col BYTE`.

---

## 1. Token metering (`dsh-token-meter`)

### 1.1 The fixed-density estimator

DSH never tokenizes. Every non-provider number comes from one heuristic shared by the
service and the pure projections so both price identical content identically
(`lib/types/estimate.js:2-7`).

| constant | value | citation |
|---|---|---|
| `CHARS_PER_TOKEN` | **4** | `estimate.js:9`; `lib/index.js:17` |
| `BLOCK_OVERHEAD` | **4** | `estimate.js:11`; `lib/index.js:19` |
| `ROLE_OVERHEAD` | **4** | `estimate.js:13`; inlined `+ 4` at `lib/index.js:66,76` |

`estimateContent` (`estimate.js:34-55`) prices `text`/`reasoning` as
`ceil(len(text)/4) + 4` (`:40`), a `tool-call` as `ceil(len(name)/4) +
ceil(len(arguments)/4) + 4` (`:43-45`), and anything else as `4 +
ceil(len(JSON.stringify(block))/4)` (`:51`). `arguments` is the raw JSON **string** of the
call, priced as text (`:44`). `estimateStructuralBlock` (`:22-28`) strips `offloaded`
before stringifying an image (`:24`), so an offload decision never changes the heuristic
price (`:16-19`).

`estimateMessage` (`:79-83`): non-system → `estimateContent + 4`; system →
`estimateSystemMessage` (`:64-72`) = `ceil(totalChars/4) + 4` with **no per-block
overhead**, non-text blocks contributing `JSON.stringify(block).length` (`:69`), and **0**
for empty content, i.e. "no system prompt" (`:65-66`) — an asymmetry that drives the
breakdown row. `estimateToolsTokens` (`:90-94`) = `0` when `header.tools` is absent/empty,
else `ceil(len(JSON.stringify(header.tools))/4) + 4`: the whole array stringified once.

### 1.2 `measure()` — how a request is priced

`TokenMeter.measure(session, requestHeader?)` (`lib/index.js:847-890`; pure copy
`lib/types/index.js:94-139`) returns `logRevision, baseline{kind,tokens,usage?},
surfaceDeltaTokens, totalTokens, surfaceTokens, nodes[]` with
`totalTokens = max(0, baseline.tokens + surfaceDeltaTokens)` (`lib/index.js:886`).
Baseline (`lib/types/index.js:105-130`):

1. **Anchored** — latest successful `assistant/message` whose canonical header equals the
   measured one (`optionalHeaderEquals`, `:105`): `estimatedAnchorTokens =
   estimateToolsTokens(header) + routePriced(anchorNodes) + anchor.assistantTokens`
   (`:109-111`); if `anchor.usage != null && usageTokens(usage) >= estimatedAnchorTokens` →
   `{kind:'usage'}`, else `{kind:'estimated'}` (`:115-117`); `surfaceDeltaTokens =
   currentSurface - anchorSurface` (`:118`). **Empty** — no header, zero surface →
   `{kind:'none', tokens:0}` (`:120-122`). **Cold** — `estimateToolsTokens(header) +
   surface.surfaceTokens`, delta 0 (`:124-130`).

`usageTokens` (`lib/index.js:781-783`; `lib/types/index.js:17-22`) is the billed total:
`inputTokens + cacheReadTokens + cacheWriteTokens + outputTokens`. Provider usage is
trusted only when the canonical envelope matches byte-for-byte (`headerEquals`,
`lib/index.js:787`) **and** the reported total is no lower than DSH's own full estimate of
that same call (`:860`); otherwise everything is re-estimated. `anchor.assistantTokens` is
the *stream* content priced `estimateContent(content) + 4`, or 0 when empty
(`lib/index.js:562`). The anchor is captured **before** the assistant message joins the
surface (`lib/index.js:974-977`), so it describes exactly the surface its request saw.

### 1.3 Route pricing: images and files

`priceSurface` (`lib/types/route-pricing.js:17-55`; `lib/index.js:721-772`) replaces
attachment heuristics with the representation actually sent: files swap
`fileStructuralTokens` for `estimateContent([{text: fileText(file)}])` (`:36-41`); images
swap `imageStructuralTokens` for `price.visualTokens + estimateContent([{text:
price.text}])` (`:42-50`); a pricing answer of the wrong occurrence count throws (`:30`).
DeepSeek's image price (`dsh-llm-deepseek/lib/index.js`): `PATCH_SIZE` 14 px (`:123`),
`DOWNSAMPLE_RATIO` 3 (`:125`), `MAX_IMAGE_TOKENS` 1024 (`:127`), `MIN_PIXELS` `544*544` —
smaller images are scaled **up** (`:129`), `CELL_SIZE` 42 (`:131`), `gridTokens(gh,gw) =
gh*(gw+1)+2` (`:135-137`), `gridCells(p) = ceil(floor(p/14)/3)` (`:139-141`);
`deepSeekImageTokens` iterates scale-pad-project to a fixpoint, ≤10 passes (`:237-247`). A
text-only route prices every image `{visualTokens:0, text: textOnlyImageText(...)}`
(`:305-310`, `:327`), an offloaded one `{visualTokens:0, text: offloadedImageText(...)}`
(`:328-332`), exposed via `imageRequestPricing` (`:2174-2175`). Files are priced by the
exact handle text the adapter would send (`dsh-llm/lib/index.js:2178-2180`).

### 1.4 Declaring a context window per model

1. **Adapter metadata** — `resolveModelInfo(provider, model)` returns
   `context: {contextWindow}`, validated as a positive integer else
   `INVALID_MODEL_CONTEXT` (`dsh-llm/lib/index.js:2222-2234`, `:2248`). DeepSeek sets it in
   `modelInfo` as `configured?.contextWindow ?? connection.defaultContextWindow`
   (`dsh-llm-deepseek/lib/index.js:576-588`), with `OFFICIAL_CONTEXT_WINDOW = 1048576`
   (`:68`), `DEFAULT_CONTEXT_WINDOW = 1e6` (`:89`), `DEFAULT_MAX_TOKENS = 256e3` (`:91`).
2. **Durable record** — the loop appends `request/context {provider, model, contextWindow?,
   systemPromptUpdate?}` only when it differs from the previous one
   (`dsh-agent-loop/lib/index.js:1080-1089`); this is the UI denominator.
3. **Consumers** — compaction calls `resolveModelInfo` (`compaction-basic/lib/index.js:956`);
   the meter itself never knows capacity (`token-meter/README.md:29`).

### 1.5 Usage projections after a real response

`contextPressure` (`lib/types/usage-projection.js:141-189`; `lib/index.js:450-498`) keeps
four independent last-wins slots: `contextWindow` ← newest `request/context` (`:149-160`);
`pressureTokens` ← newest sample, **prompt side only** = `inputTokens + cacheReadTokens +
cacheWriteTokens`, no output (`pressureFrom`, `:58`); `sampledSurfaceTokens` ← the surface
total when the sample was stamped (`:165`); `projectedTokens = max(0, pressureTokens +
surfaceTokens - sampledSurfaceTokens)` (`:185`) — the sample corrected for surface movement
since it was taken, so a compaction shows up immediately instead of one request later
(`:129-139`). `tokenUsage` (`:86-119`) keeps `{uncachedInputTokens, outputTokens,
cacheReadTokens, cacheWriteTokens}`; a final `assistant/message` sample replaces the
streaming one from the same attempt (`addReplacing`, `:24-29`) and `llm/retry-started`
closes that slot so the retry adds (`:92-96`). `contextBreakdown`
(`lib/types/breakdown-projection.js:112-153`) publishes `{systemTokens, toolsTokens,
messageTokens}`: `systemTokens` = the **last nonempty surviving** `system/message`
(`withTotals`, `:87-95`), `messageTokens = max(0, surfaceTokens - systemTokens)` (`:90`),
`toolsTokens` from the latest `request/header` (`:136-141`) — approximate composition,
never billing (`token-meter/README.md:54,69`). `deriveTurnTokenUsage` (`turn-usage.js:115-228`)
returns `undefined` unless the whole attempt lifecycle is intact — unsafe counts,
`reasoningTokens > outputTokens`, a `totalTokens` below the known prompt sum, or a missing
boundary all invalidate it (`:21-68`, `:130-227`); optional aggregates are omitted unless
every attempt reports them (`:77-92`).

### 1.6 What counts toward the window

`measure().totalTokens` includes tool schemas, every surface message (system, user,
assistant, tool results), route-priced images and file handles, **and** the anchored call's
output tokens when provider usage is trusted. The UI gauge uses `projectedTokens`, which
excludes output (`usage-projection.js:58`); compaction uses `totalTokens`, which includes
it. Two numerators by design (`token-meter/README.md:69`).

---

## 2. Triggers and thresholds (`dsh-compaction-basic`)

### 2.1 Defaults — `resolveConfig` (`lib/index.js:60-88`)

`thresholdRatio` **0.8** (`DEFAULT_THRESHOLD_RATIO`, `:16`, used `:67`) · `headroomTokens`
**65536** (`:64`) · `retainRatio` **0.16** (`DEFAULT_RETAIN_RATIO`, `:18`, used `:68`) ·
`retainTokens` unset and mutually exclusive with `retainRatio` (`:151-152`, `:193`) ·
`maxTokens = config.maxTokens ?? headroomTokens` → **65536** (`:65`) ·
`compactionRetries` **1** (`:83`) · `maxOverflowRetries` **1** (`:84`) · `auto` **true**
(`:86`) · `summarizationProvider`/`Model` `''`, must be set as a pair (`:80-81`, `:206`) ·
`modelPolicies` `[]` (`:70`). Load-time rejects: unknown keys (`:210`), `retainRatio >=
thresholdRatio` (`:156-158`), both retention forms together (`:193`), non-positive-integer
`maxTokens` (`:66`).

### 2.2 The threshold — `resolveCompactSpec` (`lib/index.js:125-148`)

With `W = contextWindow`, `O = reservedCompletionTokens`, `B = headroomTokens`:

```js
messageBudgetTokens  = W - O                                                   // :129
pressureBudgetTokens = messageBudgetTokens - B                                 // :131
thresholdTokens = Math.floor(Math.min(W * thresholdRatio, pressureBudgetTokens))    // :133
retainTokens    = policy.retainTokens ?? Math.floor(messageBudgetTokens * retainRatio)  // :134
```

i.e. exactly `floor(min(W × 0.8, W − O − 65536))` (`README.md:65`). Guards throw
`TargetPressureConfigError` (`:44-54`) in this order: `W` not a positive integer (`:127`);
`O` not a non-negative integer (`:128`); `W − O <= 0` → "leaving no message budget"
(`:130`); `W − O − B <= 0` → "leaving no pressure budget" (`:132`); `retainTokens >=
thresholdTokens` (`:135`). `O` comes from `reservedCompletionTokens(header,
defaultMaxTokens) = header.config.maxTokens ?? defaultMaxTokens ?? 0` (`:758-760`) with the
adapter default from `resolveModelInfo` (`:960`). Note the asymmetry: the threshold is a
fraction of `W`, retention of `W − O` (`README.md:65`).

### 2.3 The retained tail — `selectCompactableRange` (`lib/index.js:411-434`)

```js
if (nodes.length === 0) return null;                                   // :413
if (surfaceSeqList !== nodeSeqs) throw ...                             // :415
firstIdx = (node0 is system/message) ? 1 : 0;                          // :416
accumulated = 0; keepFromIdx = nodes.length;
for (i = nodes.length - 1; i >= 0; --i) {                              // :419
    accumulated += nodes[i].tokens; keepFromIdx = i;                   // :420-421
    if (accumulated >= retainTokens) break;                            // :422
}
if (keepFromIdx <= firstIdx) return null;                              // :424
while (keepFromIdx > firstIdx && !toolPairingBalancedBefore(nodes[keepFromIdx])) --keepFromIdx;  // :425-428
if (keepFromIdx <= firstIdx) return null;                              // :429
return { start: nodes[firstIdx], end: nodes[keepFromIdx - 1] };        // :430-433
```

Consequences to reproduce: the range **always starts at the first non-system node**
(`:416`), so a `system/message` at surface node 0 is never shadowed; the tail is
accumulated **backwards by route-priced tokens** and stops at the first index where the sum
reaches `retainTokens`, so `end = keepFromIdx − 1`; `retainTokens = 0` (overflow recovery
`:941`, `/compact` `:1010`) selects the maximal head reduction; the cut is then snapped
**leftwards** until balanced.

### 2.4 Balanced spans

`dsh-compaction/lib/types/tool-pairing.js` (inlined at `dsh-compaction/lib/index.js:13-95`):
`eventDelta` adds the `tool-call` block count of an `assistant/message`, subtracts 1 for a
`tool/result`, else 0 (`:9-18`). `balanceCache` folds the surface into one boolean per
**cut** (the gap before a node), seeded `[true]` (`:45-65`, `:53-58`), rebuilt when
`surface.replaceGeneration` changes (`:50`); `cutBalanced[i] === true` means no unanswered
tool call crosses that cut (`:37`). `toolPairingBalancedBefore(seq)` reads cut `i`
(`:83-85`), `...After(seq)` reads cut `i+1` (`:94-96`). An orphan `tool/result` (`:35`) or
unknown seq (`:31`, `:70`) **throws** — a corrupt surface must not silently compact.
`validateSurfaceRegion` (`compaction-basic/lib/index.js:551-567`) enforces both edges plus
ordering before any async work (`:555-559`).

### 2.5 Triggers and the retry loop

Registered only when `auto` (`lib/index.js:828`, `:835-907`):

| listener | behaviour | line |
|---|---|---|
| `agent/pre-step` | `compactIfNeeded(agent,"pressure")`; a `TargetPressureConfigError` warns **once per target** and the turn continues; any other error logs `step compaction failed: …; continuing the turn` | 840-853 |
| `agent/status` idle | clears the overflow retry counter | 854-856 |
| `agent/request` (prepended) | on a **model switch**, price the proposed header against the destination and compact before committing; failure throws `MODEL_SWITCH_COMPACTION_FAILED` — "The previous request model is preserved; retry or select a model with a larger context window." | 857-874, 871 |
| `session/event` `assistant/message` | clears the overflow counter | 875-879 |
| `agent/request-error` | overflow recovery, §6 | 880-906 |

`compactPressure` (`:950-979`): `measurement = meter.measure(session, header)` (`:954`) →
`info = await llm.resolveModelInfo(...)` (`:956`) → `assertNoActiveCompaction` (`:957`) →
missing capacity throws (`:959`) → `spec = resolveCompactSpec(policy,
info.context.contextWindow, reservedCompletionTokens(header, info.defaultMaxTokens))`
(`:960`) → `if (totalTokens < thresholdTokens) return null` (`:961`) → prune and re-measure
(`:962-965`) → return `null` when the prune sufficed (`:966`) → `for (attempt = 0; attempt
<= spec.compactionRetries; ++attempt)` (`:968`) select with `spec.retainTokens` (`:969`),
throw `"no safe compaction range can reduce context below threshold"` when nothing is
selectable (`:970-973`), `compactRegion` (`:974`), re-measure (`:975`), return when below
threshold (`:976`); otherwise throw `compaction still above threshold after ${retries+1}
compaction attempts` (`:978`). With `compactionRetries: 1` that is **at most 2
summarization attempts per trigger**.

---

## 3. The summarization request

### 3.1 Compaction instruction (final user message) — verbatim

`COMPACTION_INSTRUCTION`, `compaction-basic/lib/index.js:244-279`, joined with `\n`
(`:279`), no trailing newline; the last line interpolates `SUMMARY_OPEN_TAG` (`:235`).

```
You are now acting as a compaction engine for this AI coding assistant. Condense the conversation ABOVE into a structured checkpoint that lets another model resume the work with no loss of essential context.

Output EXACTLY the Markdown structure below: keep every section, in order. Use terse bullets, not prose paragraphs. Write "(none)" for an empty section — never drop a section.

## Primary Request and Intent
- [the user's original and evolving goals; quote verbatim where the exact wording matters]

## Key Technical Concepts
- [technologies, frameworks, patterns, and conventions in play]

## Files and Code
- [exact path: why it matters, key changes or snippets]

## Errors and Fixes
- [error: how it was resolved, plus any related user feedback]

## Pending Jobs
- [explicitly requested work not yet completed]

## Current Work
- [precisely what was in progress at this checkpoint]

## Next Step
- [the single next action, directly in line with the most recent request, or "(none)"]

## Critical Context
- [decisions and their rationale, constraints, user preferences, open questions, data needed to continue]

Rules:
- Write concise English engineering prose. Preserve exact file paths, commands, error strings, identifiers, numeric values, function signatures, and syntax fragments.
- Capture user feedback and explicit instructions faithfully, especially corrections.
- Do NOT mention this summarization request or that the context was compacted.
- Output only the checkpoint text: do not call any tool or take any other action.
- If the conversation already contains a <compacted-summary> block, it is a PRIOR checkpoint. Do not copy it forward verbatim: preserve still-true facts, drop stale ones, and merge newer information into a single consolidated summary under the same structure.
```

### 3.2 Preamble and `<compacted-summary>` framing — verbatim

`SUMMARY_OPEN_TAG = "<compacted-summary>"`, `SUMMARY_CLOSE_TAG = "</compacted-summary>"`
(`lib/index.js:235-236`). `CHECKPOINT_PREAMBLE` (`:281`):

```
This is an automatically generated checkpoint condensing an earlier span of the conversation to free up context. Treat the captured context as established background and build on it without restating it. Continue the task directly from the messages that follow, without acknowledging this checkpoint.
```

`frameSummary` (`:345-357`) builds **three content blocks**:

```js
[{type:'text', text: `${CHECKPOINT_PREAMBLE}\n\n${SUMMARY_OPEN_TAG}`},  // :346-350
 ...summary,                                                           // :351  text blocks only
 {type:'text', text: SUMMARY_CLOSE_TAG}]                               // :352-355
```

so the model sees: preamble, blank line, `<compacted-summary>`, summary,
`</compacted-summary>` (`README.md:179`). The replacement message's source is
`compactCheckpointSource(compactionId, sourceCommandId)` = `{kind:'compact-checkpoint',
compactionId, sourceCommandId?}` (`:597-600`; `dsh-compaction/lib/types/checkpoint.js:14-27`),
recognised by `isCompactCheckpointSource` testing `source.kind === 'compact-checkpoint'`
(`checkpoint.js:33-35`) — the backend-independent marker.

### 3.3 Request shape — `summarizeWithLlm` (`lib/index.js:293-339`)

**Target** (`:294-304`): configured `summarizationProvider/Model` if non-empty, else the
latest `session.requestHeader().config`, else `agent.options.provider/model`; none →
`"no provider/model available for summarization: set both BasicCompactionConfig summarization fields, route one request, or set both AgentOptions fields"`.
**Messages** (`:306-312`): `[...input.messages, {role:'user', content:[{type:'text', text:
COMPACTION_INSTRUCTION}]}]` — the **final user message**, not a separate summarizer system
prompt, so the call stays a genuine prefix of the last routed request and the provider's KV
cache is reused (`:237-243`). **Replayed prefix** — `buildSummarizationInput` (`:696-705`):
`tools: header.tools` when present (`:702`); `messages: [systemMessage?, ...regionMessages]`
where `systemMessage` is the `system/message` at **surface node 0** (omitted when absent or
projecting to null) and `regionMessages` are the shadowed nodes' derived messages in surface
order (`:698-703`) — a shadowed in-history `system/message` keeps its position. **Options**
(`:313-323`): `provider`, `model`, `messages`, `toolHistory: agent.session.toolHistory()`,
`tools` (copied when present), `maxTokens: config.maxTokens` (**default 65536**),
`sessionId`, **`purpose: "compaction"`**, `signal?`; then
`for await (const chunk of ctx.llm.stream(options)) assembler.push(chunk)` (`:324`).
**Output filter** — `summaryText` (`:372-375`): image output is fatal
(`LlmError("compaction summary cannot contain image output","UNSUPPORTED_CONTENT")`), only
`text` blocks survive so reasoning and tool calls are dropped, empty text is fatal
(`:329`). **Terminal finishes** — `finishError` (`:359-370`): `error`/`aborted` →
`LlmError.fromFailure`; `max-tokens` → `code = "MAX_TOKENS"`, `"summarization truncated at
the token cap (incomplete checkpoint)"`. Result `{summary, rawOutput, llmStreamCall:true,
provider, model, maxTokens, usage?}` (`:330-338`); `rawOutput` is kept on the durable
`compaction/summary` (`:631-634`).

### 3.4 Shrink check and the summary retry loop — `summarizeCompaction` (`:583-608`)

Loop (`:585`) calling `summarize`; on error: rethrow when aborted (`:591`), `assertStable`
(`:592`), then `dependencies.recover(...)` on the `compaction/summary-error` waterfall —
rethrow when it declines (`:593`), else re-prepare and re-price the region (`:594`). Then
build the checkpoint message (`:597-600`), price it (`:601`), and throw when
`framedSummaryTokenCount >= prepared.shadowedRouteTokenCount` (`:602`): the **framed**
replacement (preamble + tags + summary) must be strictly smaller than the route-priced
price of the shadowed range. `prepareCompaction` (`:569-581`) computes both prices —
`shadowedTokenCount` = Σ `heuristicTokens` (route-independent: the shadow price and the
reported number) and `shadowedRouteTokenCount` = Σ `tokens` (route-priced: the shrink
check) (`:577-578`).

### 3.5 The durable transaction — `compactSurfaceRegion` (`:451-523`)

1. `validateSurfaceRegion` (`:453`), `inspectCompactionEntryState` (`:454`),
   `assertCompactionInactive` (`:455`): a live unmatched `compaction/start` newer than the
   latest `session/end-seed` throws `ManualCompactionError("busy", …)` (`:537-540`).
2. Owner: manual requires **no open turn** (else `busy`, `:458`); automatic requires one
   (`:461`).
3. Append `compaction/start {compactionId, sourceCommandId?, turn}` **synchronously**
   (`:464-470`) — this is the lock.
4. Summarize; re-validate (automatic = whole surface `:610-612`; manual = selected span
   `:618-627`).
5. `commitCompactionBody` (`:629-676`) appends `compaction/summary` `{compactionId,
   sourceCommandId?, summary, rawOutput, shadowedRange{start,end}, shadowedSeqs[],
   shadowedTokenCount, provider, model, maxTokens?, usage?}` (`:635-650`), then the
   replacement `user/message` with `surfaceOp:{op:'replace', startSeq, endSeq}` and
   `sourceEventSeqs:[startEvent.seq, summaryEvent.seq, ...shadowedSeqs]` (`:651-662`).
6. Append `compaction/end` exactly once (`:485`), carrying `error: errorChain(error)` on
   failure (`:496-499`); a failed close deliberately leaves the orphan start as the blocking
   signal (`dsh-compaction/README.md:74,112`).

**Shadow-price contract**: a `compaction/summary` or `compaction/prune` event immediately
precedes its replacement and states `{shadowedRange, shadowedTokenCount}`; the pure fold
arms a claim only the very next event may consume
(`token-meter/lib/types/surface-projection.js:37-70`, `breakdown-projection.js:122-133`). A
replace with no adjacent claim folds at **zero delta** (`surface-projection.js:53-56`).

---

## 4. Tool-result pruner (`dsh-compaction-tool-result-pruner`)

Model-free, deterministic, replay-safe (`lib/index.js:56-60`). `PRUNE_MARKER = "\n\n[...
tool result middle pruned ...]\n\n"` (`:9`); `DEFAULTS = {thresholdChars: 8192, headChars:
4096, tailChars: 1024}` (`:11-15`). Budgets are **Unicode code points**
(`codePointLength`, `:26-28`), not tokens; validation requires `headChars +
len(PRUNE_MARKER) + tailChars <= thresholdChars` (`:44-45`), so every emitted result is
strictly smaller than its trigger and a second pass is a no-op.

`pruneContent(blocks)` (`:92-125`): total text chars `<= threshold` → `null` (`:94`);
`removedStart = headChars`, `removedEnd = totalChars − tailChars` (`:95-96`); walk blocks
accumulating a **global** code-point cursor across all text blocks (`consumed`), so the
budget is per message, not per block; non-text blocks pass through unchanged in order
(`:101-104`); per text block keep `points.slice(0, headEnd)`, then the marker **once** if
the block straddles the removed span, then `points.slice(tailStart)` (`:105-116`); throws if
no marker was inserted (`:120`) or if the result is not `<= threshold` and strictly smaller
(`:121-123`). `measureContent` counts text blocks only (`:80-84`).

`pruneSession(session)` (`:138-192`): snapshot every current-surface `tool/result`
(`:140-147`); per candidate derive the message and `pruneContent`, skip `null` (`:151-153`);
append `compaction/prune {shadowedRange:{start:seq,end:seq}, shadowedSeqs:[seq],
shadowedTokenCount: meter.estimateMessage(original)}` (`:160-167`) — priced on the
**route-independent** heuristic; append a new `tool/result` `{...event.data, message}` with
`surfaceOp:{op:'replace', startSeq:seq, endSeq:seq}` and `sourceEventSeqs:[seq]`
(`:168-178`), preserving everything except `content` (call id, step, errors, metadata,
image-offload marks). Returns `{pruned[], charsRemoved}`; earlier replacements stay durable
if a later one throws (`README.md:83`). **When it runs**: only after a trigger qualifies and
**before** range selection — the pressure path prunes, re-measures and returns `null` when
the pruned conversation now fits, so **no summarization call happens at all** (`:962-966`);
the overflow path prunes then selects with `retainTokens = 0` (`:938-943`); below pressure
it never runs (`README.md:61`).

---

## 5. `/compact` (`dsh-command-compact`)

Registered as `compact`, description `"Compact older conversation history"`, definition id
`@deepseek-ai/dsh-command-compact` (`lib/index.js:94-99`). `executeCompact` (`:50-74`):

| situation | outcome | citation |
|---|---|---|
| any argument | error, `Usage: /compact (no arguments)` (`USAGE`, `:11`) | `:51-54` |
| nothing compactable | success, `No compactable history yet.` | `:57-60` |
| success | success, `` `Compacted ${shadowedSeqs.length} history items (~${shadowedTokenCount} tokens).` ``, plus `sourceEventSeq: summarySeq` | `:61-65` |
| cancellation | error, `Compaction cancelled.` | `:67-70` |
| other `ManualCompactionError` | mapped by `expectedFailure` | `:71` |

`expectedFailure` (`:19-48`), keyed on the error code:

```
busy        Compaction is unavailable because this process has an active compaction, or the agent is not idle.
cancelled   Compaction cancelled.
changed     The history selected for compaction changed before it could be replaced. The attempt is recorded in the session log.
summary     Compaction could not produce a useful summary. The attempt is recorded in the session log.
commit      Compaction did not finish cleanly; some session history may have changed. Inspect the current session state before retrying.
persistence Compaction finished, but the session could not be saved.
```

Any other error is rethrown, not converted (`:72`). It reports **two numbers**: the count
of shadowed surface nodes and the estimated (heuristic) tokens they held.
`compactNow` (`compaction-basic/lib/index.js:1003-1029`) runs inside
`agent.runMaintenance(...)` so it **reserves idle admission**, failing with
`ManualCompactionError("busy","manual compaction requires an idle agent with no waking queued work")`
(`:1027`); it selects with `retainTokens = 0` (maximal head, `:1010-1011`), uses `owner:null`
(no open turn) and `stability:"selected-span"`, and awaits `ctx.sessions.flush(session)` so
the result is durable before it reports (`:1012-1019`); cancellation →
`("cancelled","manual compaction was cancelled")` (`:1021`). `throwManualFailure`
(`:525-529`) maps stages: commit stage → `commit`, `SurfaceChangedError` → `changed`, else
`summary`; a failed flush → `persistence` (`:519`).

---

## 6. Context-overflow recovery

### 6.1 Detection

Canonical code `CONTEXT_WINDOW_EXCEEDED` (`dsh-llm/lib/types/error.js:72`, listed `:21`).
Adapters classify via `isContextWindowExceededError(detail)` (`:113-119`), ORing five
matchers over one joined string:

```
(context[_-](length|window)[_-](exceed(ed|s)?|overflow(ed)?|limit[_-]exceeded)) with non-alnum boundaries, /i   (:96-97)
\b(maximum|max)\s+(allowed|supported)?\s+context\s+(length|window)\b                                            (:115)
(request|prompt|input|messages?)\s+(is|are)?\s+too\s+(large|long)\s+for\s+(this|the)?\s+(model's)?\s+context(\s+window)?\b  (:99-101)
\b(input|prompt|request)\s+(is\s+)?too\s+(long|large)\s+for\s+(this|the)\s+model\b                               (:117)
\b(input|prompt|request|messages?)\b.{0,40}\b(exceed(s|ed)?|overflows?|is\s+larger\s+than)\b.{0,40}\b(the\s+)?(model's)?\s+context(\s+(length|window))?\b  (:103-105)
```

`detail` is `type + " " + code + " " + message` from the provider envelope
(`dsh-llm-deepseek/lib/index.js:1821-1825`); classification order puts auth, quota and rate
limit **before** context overflow and `INVALID_REQUEST` after (`:1826-1833`, overflow at
`:1830`). Both shipped DeepSeek adapters normalise this way (`compaction-basic/README.md:256`).

### 6.2 What the retry does — `agent/request-error` (`compaction-basic/lib/index.js:880-906`)

```js
if (failure.code !== CONTEXT_WINDOW_EXCEEDED_CODE || signal.aborted) return next();   // :881
overflowAgents.set(session, agent);                                                   // :882
if (routedTarget(session) === undefined) return next();                               // :883-884
policy = resolveTargetPolicy(this.config, target);                                    // :885
retries = this.overflowRetries.get(agent) ?? 0;                                        // :886
if (retries >= policy.maxOverflowRetries) return next();                               // :887
generation = session.surface.replaceGeneration;                                        // :888
result = await this.compactIfNeeded(agent, "context-overflow", signal);                 // :891
// throw + surface advanced → count a retry, return {kind:'retry'}    (:894-898)
// throw + no progress     → preserve the original error, next()     (:899-900)
if (signal.aborted || surface.replaceGeneration <= generation) return next();           // :902
overflowRetries.set(agent, retries + 1);                                                // :904
return { kind: "retry" };                                                              // :905
```

The overflow path of `compactIfNeeded` (`:938-944`) **bypasses threshold and retention
entirely**: prune tool results, re-measure, `selectCompactableRange(..., 0)`, one
`compactRegion`. A retry is authorised **only if the durable replacement generation
actually advanced** (`:902`), so a no-op compaction cannot loop; the loop honours it with
`if (action?.kind !== "retry") throw …; continue;` (`dsh-agent-loop/lib/index.js:943-953`).

### 6.3 How many times

`maxOverflowRetries`, default **1** (`:84`), tested with `>=` before attempting (`:887`),
incremented only on an authorised retry (`:896`, `:904`), cleared on agent idle (`:854-856`)
and on any landed `assistant/message` (`:875-879`) — at most **one** compaction-and-retry
cycle per turn. `IMAGE_OFFLOAD_REQUIRED` is handled separately by
`dsh-compaction-image-offload`, which records an `image/offload` selection of the oldest
retained occurrences and returns `{kind:"retry"}` without spending provider retry budget
(`lib/index.js:142-146`), and registers the same recovery on the synchronous
`compaction/summary-error` waterfall (`:147-152`).

---

## 7. What the user sees

### 7.1 Context-occupancy gauge (`dsh-client-ui-conversation`)

Below the input card, after the session statistics; hidden until both usage and capacity
exist; the row keeps one reading's height when empty so the composer never jumps
(`README.md:92`); radius follows the statistics-control scale (`README.md:82`).
`contextOccupancy` (`lib/client.js:27 col 7123`) computes
`used = pressure?.projectedTokens ?? pressure?.pressureTokens`, returns `null` unless both
`used` and `pressure.contextWindow` are defined, and
`percent = Math.min(100, Math.round(used / pressure.contextWindow * 100))`.
`ContextMeter` (`col 12959`) reads the `contextPressure` and `contextBreakdown` projections:

* **Trigger** — 14×14 SVG ring + `"{percent}%"`. `RADIUS = 5.5` (`col 12294`),
  `CIRCUMFERENCE = 2π·RADIUS`, fill arc `strokeDasharray="{C*percent/100} {C}"` with
  `rotate(-90 7 7)` (starts at 12 o'clock); track `--dsw-alias-border-l3`, fill
  `--dsw-alias-label-tertiary`, both 2 px, `stroke-linecap:round`; 13 px text, `gap:6px`,
  `padding:1px 8px`, tabular numerals, `aria-haspopup="dialog"`.
* **Tooltip / aria** — `context.aria` = `"{percent} of context used"` (en `client.js:25 col
  37167`; zh `"上下文已用 {percent}"` `col 23330`), split on a NUL placeholder into
  `headBefore`/`headAfter` so the number can be styled separately (`col 13835-13916`).
* **Panel** — portalled, `role="dialog"`, `aria-label` = `context.used` = "of context used"
  / "上下文已用": header `headBefore · percent · headAfter · "~{used} / {window}"`; a 4 px
  bar (`border-radius:999px`, `gap:1px`, `margin:10px 0 12px`) segmented by `percent *
  breakdown[key] / breakdownTotal` for system/tools/messages (single segment at `percent`
  when no breakdown; `width <= 0` dropped); three rows each with an 8×8 swatch, label and
  `~{tokens}` — `context.system` "System prompt" / 系统提示词, `context.tools` "Tool
  definitions" / 工具定义, `context.messages` "Messages" / 对话消息. Segment tints
  `--dsw-alias-chart-{system,tools,messages}` (`col 8312`). Box `width:min(264px,100vw -
  24px)`, `padding:12px`, `font-size:12px`, `line-height:20px`, `z-index:1100`,
  `background:var(--dsw-specific-menu)`, `border-radius:var(--dsw-radius-lg)`, anchored
  above the trigger via CSS `position-anchor` + `position-try-fallbacks`.
* **Number format** `formatTokens` (`col 12372`) — `< 1000` → integer; `< 1e6` →
  `number.thousand` with `v/1000` (≥100 → rounded integer, else one decimal); else
  `number.million` with `v/1e6`. The `~` prefix is literal.

**No percentage threshold changes colour or label.** Verified by absence: `percent>=`,
`percent >`, `>=80`, `data-level` each occur 0 times in the bundle; ring, segments and
swatches use fixed design tokens, only arc length and segment widths depend on the
percentage, and nothing in the harness decides anything from this figure
(`token-meter/README.md:69`). `dsh-client-ui-settings-agent-loop` exposes **no** context or
compaction setting — its only field is `maxParallelToolCalls` (`lib/client.js`,
`AgentLoopCard`), so compaction thresholds are deployment configuration, not user settings.

### 7.2 Compaction notice (`dsh-client-ui-chat`)

Two renderers, both one collapsed row: `CompactionNodeView` → `CompactionItem`
(`lib/client.js:13 col 78873`, definition `col 42132`) for the durable checkpoint, and
`CompactionCommandCard` inside `ManualCompactionNodeView` (`client.js:19 col 1733`) for
`/compact` — the latter falls back to a generic card with `message.compaction.running` when
no checkpoint is attached yet (`col 2022`). `CompactionItem`: leading `context` icon that
swaps to a chevron on hover/focus (down expanded, right collapsed); title
`message.compaction` = **"Context compacted"** / `上下文已压缩` (`col 91445` zh, `col 101124`
en); a 2×2 px dot separator (`--dsw-alias-label-caption`, `margin:0 8px`); summary text in
priority order — (1) both counts present → `message.compaction.completed` = **"Compacted
{items} history items (~{tokens} tokens)"** / `已压缩 {items} 条历史记录（约 {tokens}
tokens）`; (2) a caller `fallbackSummary`; (3) `message.compaction.expand` "View compaction
summary"; (4) `message.compaction.unavailable` "Compaction summary unavailable". The button
is disabled when `node.summary === null`; otherwise it expands a Markdown body and the
header becomes `position:sticky; top:0` with `--dsh-compaction-header-height: calc(24px +
var(--dsh-content-font-delta,0px))`, code banners sticking below it (`client.js:13 col
34908`). `message.compaction.commandTitle` = `"compact"` (`col 101124`) labels the command
row. The node is built from durable events (`client.js:19 col 92453`): `summary` is the
concatenation of the `text` blocks of `compaction/summary.data.summary` (null when blank),
`shadowedItemCount = data.shadowedSeqs.length`, `shadowedTokenCount` copied when it is a
safe non-negative integer — which is why the notice shows exactly what `/compact` reports.

### 7.3 Per-turn token usage (chat)

`UsagePill` (`lib/client.js:19 col 43137`) reads `tokenUsage`: `billedInputTokens =
uncachedInputTokens + cacheReadTokens + cacheWriteTokens`, `total = billedInputTokens +
outputTokens` shown as `message.turnUsage.count` (`"{count} tok"`), with cache-hit %
alongside. `compact` performance mode shows **only** the cache-hit percentage; `detailed`
adds a dialog with `message.turnUsage.{input,cacheRead,cacheWrite,output,cacheHit}` rows.
`TurnUsagePanel` is gated on `detailed && data.tokenUsage !== undefined` (`col 22502`), and
`tokenUsage` comes from `deriveTurnTokenUsage(...)` (`col 138522`), so a turn with
incomplete lifecycle evidence shows nothing.

---

## 8. Reimplementation plan for a C++ agent loop

Build in this order; each step is testable before the next needs it. All integer/string
work, reusing `src/json.hpp` — no Node, no new dependency.

1. **`src/ctxestimate.cpp`** (pure, no Win32) — the three `/4` constants (`estimate.js:9,11,13`),
   the five estimators (`:22-94`), and the types `BlockKind{Text,Reasoning,ToolCall,Image,
   File,Other}`, `ContentBlock{kind,text,name,arguments,offloaded,raw}`,
   `ChatMessage{role,content[]}`. Integer `ceil(n/4)` only; reuse the request-body
   serializer for `tools` so the priced length is the sent length (`inferred`).
2. **`src/ctxsurface.cpp`** — `SurfaceNode{seq,msg,heuristicTokens,tokens,
   imageStructuralTokens,fileStructuralTokens}`, `Surface{nodes[],replaceGeneration}`,
   `Measurement{baselineKind,baselineTokens,surfaceDeltaTokens,totalTokens,surfaceTokens,
   nodes[]}`; port `measure()` (`token-meter/lib/index.js:847-890`) with the three baselines
   and anchor rule (`lib/types/index.js:105-130`), `usageTokens` (`:17-22`), `priceSurface`
   (`route-pricing.js:17-55`).
3. **`src/ctxbalance.cpp`** — `BalanceCache{generation,cutBalanced[0]=1,indexBySeq,
   inProgressToolCalls}`, `eventDelta` (`tool-pairing.js:9-18`), `extendBalanceCache`,
   `toolPairingBalancedBefore/After` (`:45-96`); rebuild on generation change or shrink,
   extend on growth, throw on unknown seq or orphan `tool/result` (`:31,35,70`).
4. **`src/ctxpolicy.cpp`** — `CompactPolicy` (§2.1 defaults), `CompactSpec`,
   `resolveCompactSpec` (`compaction-basic/lib/index.js:125-148`) with §2.2's guard order,
   `reservedCompletionTokens` (`:758-760`), plus `TargetPressureConfigError` so the pre-step
   path warns once per route and continues (`:845-848`). Then `src/ctxrange.cpp`:
   `selectCompactableRange` (`:411-434`) as §2.3 and `validateSurfaceRegion` (`:551-567`).
5. **`src/ctxsummarize.cpp`** — `SummarizeInput{tools,messages[]}`,
   `buildSummarizationInput` (`:696-705`), `summarizeWithLlm` (`:293-339`) with §3.1/§3.2 as
   raw literals (`R"DSH(...)DSH"`, em dash and the ASCII quotes around `"(none)"` preserved,
   `\n`-joined, no trailing newline), `frameSummary` (`:345-357`), §3.3's terminal mapping.
6. **`src/ctxcompact.cpp`** — `CompactionResult`; `compactSurfaceRegion` (`:451-523`) in
   §3.5's order; `compactPressure` (`:950-979`) with the retry loop; `compactNow`
   (`:1003-1029`); the `agent/pre-step`, `agent/request`, `agent/request-error` handlers
   (`:835-907`).
7. **`src/ctxprune.cpp`** — the four constants (`pruner/lib/index.js:9-15`),
   `codePointLength`, `measureContentChars`, `pruneContent` (`:92-125`), `pruneSession`
   (`:138-192`); decode UTF-8 for counting **and** slicing (`:88-90`).
8. **`src/ctxcompactcmd.cpp`** — `runCompactCommand` (`command-compact/lib/index.js:50-74`)
   with §5's six exact strings. **`src/ctxoverflow.cpp`** — `isContextWindowExceededError`
   (`error.js:113-119`) and §6.2's handler with the generation check.
9. **UI** — the gauge (§7.1), the 24 px compaction row (§7.2), the `{total} tok` pill
   (§7.3); no colour change at any percentage.

Test hooks per the repo's `--*-check` convention: `--ctx-check` writing
`build\ctx-check.txt` with `percent= used= window= segments= rows=`, plus assertions for
`W=1e6, O=256000, B=65536 → min(800000, 678464) = 678464`, a pruned 20 000-code-point result
emitting exactly `4096 + marker + 1024` without splitting an emoji, a cut inside a tool pair
being rejected, and all six `/compact` strings.

---

## 9. Constant summary

| constant | value | source |
|---|---|---|
| chars per token / block overhead / role overhead | 4 / 4 / 4 | `estimate.js:9,11,13` |
| thresholdRatio / retainRatio | 0.8 / 0.16 | `compaction-basic/lib/index.js:16,18` |
| headroomTokens / maxTokens default | 65536 / 65536 | `:64,65` |
| compactionRetries / maxOverflowRetries / auto | 1 / 1 / true | `:83,84,86` |
| prune threshold / head / tail | 8192 / 4096 / 1024 code points | `pruner/lib/index.js:12-14` |
| prune marker | `\n\n[... tool result middle pruned ...]\n\n` | `pruner/lib/index.js:9` |
| summary tags | `<compacted-summary>` / `</compacted-summary>` | `compaction-basic/lib/index.js:235-236` |
| checkpoint source kind | `compact-checkpoint` | `compaction/lib/types/checkpoint.js:14` |
| overflow code | `CONTEXT_WINDOW_EXCEEDED` | `dsh-llm/lib/types/error.js:72` |
| official DeepSeek window | 1048576 | `dsh-llm-deepseek/lib/index.js:68` |
| adapter default window / maxTokens | 1e6 / 256000 | `:89,91` |
| image patch / downsample / cap / floor | 14 px / 3 / 1024 tok / 544² px | `:123,125,127,129` |
| image grid tokens | `gh*(gw+1)+2` | `:135-137` |
| gauge ring radius | 5.5 (14×14 viewBox) | `conversation/lib/client.js:27 col 12294` |
| gauge panel width / padding | 264 px / 12 px | same CSS block |
