// NightCode - KanadeAI context management.
//
// A C++ restatement of DeepSeek Harness's context accounting and condensation:
//
//   * `dsh-token-meter`            -> the fixed-density estimator and `measure()`
//   * `dsh-compaction-basic`       -> the pressure threshold, retained tail, range
//                                     selection, the summarization request and the
//                                     checkpoint framing
//   * `dsh-compaction-tool-result-pruner` -> deterministic head/middle/tail pruning
//   * `dsh-compaction`             -> tool-pairing balanced cuts
//
// Nothing here touches Win32 or the network, so tests/context_test.cpp can exercise
// every rule directly. The numbers are the shipped DSH defaults and every constant
// carries the source it came from; see docs/ref-dsh-context.md for the extraction.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "json.hpp"

namespace nc {

// ---------------------------------------------------------------- estimator
//
// dsh-token-meter/lib/types/estimate.js:9,11,13 — DSH never tokenizes; every
// non-provider number comes from one heuristic shared by the meter and the
// projections, so identical content always prices identically.
constexpr int kCharsPerToken = 4;    // CHARS_PER_TOKEN
constexpr int kBlockOverhead = 4;    // BLOCK_OVERHEAD
constexpr int kRoleOverhead = 4;     // ROLE_OVERHEAD

enum class BlockKind {
    Text,       // text / reasoning blocks
    ToolCall,   // a tool invocation: name + raw JSON arguments
    Other,      // structural: priced as JSON
};

struct ContentBlock {
    BlockKind kind = BlockKind::Text;
    std::string text;
    std::string name;       // ToolCall only
    std::string arguments;  // ToolCall only, the raw JSON string
    std::string raw;        // Other only: the serialised block

    static ContentBlock makeText(std::string text) {
        ContentBlock block;
        block.kind = BlockKind::Text;
        block.text = std::move(text);
        return block;
    }
    static ContentBlock makeToolCall(std::string name, std::string arguments) {
        ContentBlock block;
        block.kind = BlockKind::ToolCall;
        block.name = std::move(name);
        block.arguments = std::move(arguments);
        return block;
    }
};

// One model-visible message. `role` is "system" / "user" / "assistant" / "tool".
struct PricedMessage {
    std::string role;
    std::vector<ContentBlock> blocks;

    bool system() const { return role == "system"; }
};

int estimateContent(const std::vector<ContentBlock> &blocks);   // estimate.js:34
int estimateSystemMessage(const PricedMessage &message);        // estimate.js:64
int estimateMessage(const PricedMessage &message);              // estimate.js:79
int estimateToolsTokens(const Json &tools);                     // estimate.js:90
// Number of tokens in `text` at the fixed density (no overhead).
int estimateTextTokens(const std::string &text);

// ---------------------------------------------------------------- surface
//
// token-meter's "surface": the messages the model would see, in order, each
// priced both route-independently (`heuristicTokens`, the shadow price the
// compaction reports) and route-priced (`tokens`, the shrink check).
struct SurfaceNode {
    int seq = 0;              // stable identity, DSH's session sequence number
    PricedMessage message;
    int heuristicTokens = 0;
    int tokens = 0;
    bool toolResult = false;
    // Tool pairing: how many unanswered tool calls this node opens (+n) or
    // closes (-1). dsh-compaction/lib/types/tool-pairing.js:9-18.
    int pairingDelta = 0;
};

struct Surface {
    std::vector<SurfaceNode> nodes;
    // Bumped whenever a node is replaced in place (compaction/prune). The
    // balance cache is keyed on it (tool-pairing.js:50).
    int replaceGeneration = 0;
    int nextSeq = 1;

    bool empty() const { return nodes.empty(); }
    size_t size() const { return nodes.size(); }
    // Appends and returns the new node's seq.
    int append(SurfaceNode node);
    // Replaces the node at `index` in place and bumps replaceGeneration.
    void replace(size_t index, SurfaceNode node);
    int indexOfSeq(int seq) const;  // -1 when absent
};

// Fills `heuristicTokens`, `tokens`, `toolResult` and `pairingDelta` for one node
// from its message. DSH prices a node when it joins the surface
// (token-meter/lib/index.js:562, tool-pairing.js:9-18); this is that step.
void priceSurfaceNode(SurfaceNode &node);

struct Measurement {
    enum class Baseline { None, Usage, Estimated };
    Baseline baseline = Baseline::None;
    int baselineTokens = 0;
    int surfaceDeltaTokens = 0;
    int totalTokens = 0;      // the number compaction compares to the threshold
    int surfaceTokens = 0;    // the surface alone, no baseline
    int pressureTokens = 0;   // prompt side only: what the gauge shows
    // Per-node prices, parallel to Surface::nodes.
    std::vector<int> nodeTokens;
};

// dsh-token-meter/lib/index.js:847-890. `tools` is the request's tool schema
// array (may be null); `anchorUsagePromptTokens` is the provider-reported prompt
// token count of the last successful request against this exact envelope, and
// `anchorAssistantTokens` the priced assistant content of that call. Both zero
// means "no anchor", i.e. the cold baseline.
struct MeasureInput {
    const Surface *surface = nullptr;
    const Json *tools = nullptr;
    int anchorUsagePromptTokens = 0;
    int anchorAssistantTokens = 0;
    int anchorSurfaceTokens = 0;
};
Measurement measureContext(const MeasureInput &input);

// Usage accounting for one request, as the provider reports it.
struct UsageTokens {
    int input = 0;
    int cacheRead = 0;
    int cacheWrite = 0;
    int output = 0;
    int billedInput() const { return input + cacheRead + cacheWrite; }
    int total() const { return billedInput() + output; }
};

// ---------------------------------------------------------------- balancing
//
// A compaction edge is safe only when no assistant tool call crosses it without
// its result. `cutBalanced[i]` describes the gap *before* node i.
std::vector<bool> balancedCuts(const Surface &surface);
bool cutBalancedBefore(const Surface &surface, size_t index);
bool cutBalancedAfter(const Surface &surface, size_t index);

// ---------------------------------------------------------------- policy
//
// dsh-compaction-basic/lib/index.js:60-88 (defaults) and :125-148 (the spec).
struct CompactPolicy {
    double thresholdRatio = 0.8;     // DEFAULT_THRESHOLD_RATIO
    int headroomTokens = 65536;      // headroomTokens default
    double retainRatio = 0.16;       // DEFAULT_RETAIN_RATIO
    int retainTokens = -1;           // -1 = unset, mutually exclusive with the ratio
    int maxTokens = 65536;           // summary output cap
    int compactionRetries = 1;
    int maxOverflowRetries = 1;
    bool autoCompact = true;
};

struct CompactSpec {
    int contextWindow = 0;
    int messageBudgetTokens = 0;   // W - O
    int pressureBudgetTokens = 0;  // W - O - headroom
    int thresholdTokens = 0;       // floor(min(W * ratio, pressure budget))
    int retainTokens = 0;          // floor((W - O) * retainRatio)
    int maxTokens = 65536;
    int compactionRetries = 1;
    int maxOverflowRetries = 1;
};

// Resolves the trigger and retention budgets for one route. Returns false and
// fills `error` for every configuration the shipped backend rejects, in its order
// (compaction-basic/lib/index.js:127-135).
bool resolveCompactSpec(const CompactPolicy &policy, int contextWindow,
                        int reservedCompletionTokens, CompactSpec &out, std::string &error);

// dsh-compaction-basic/lib/index.js:411-434. Returns false when nothing can be
// compacted safely (the whole surface is inside the retained tail, or the only
// selectable span would split a tool pair).
bool selectCompactableRange(const Surface &surface, const std::vector<int> &nodeTokens,
                            int retainTokens, size_t &startIndex, size_t &endIndex);

// ---------------------------------------------------------------- pruner
//
// dsh-compaction-tool-result-pruner/lib/index.js:9-15.
constexpr int kPruneThresholdChars = 8192;
constexpr int kPruneHeadChars = 4096;
constexpr int kPruneTailChars = 1024;
extern const char *const kPruneMarker;  // "\n\n[... tool result middle pruned ...]\n\n"

struct PrunePolicy {
    int thresholdChars = kPruneThresholdChars;
    int headChars = kPruneHeadChars;
    int tailChars = kPruneTailChars;
};

// Unicode code-point count and slicing, so a retained boundary never splits a
// surrogate pair (the pruner counts code points, not bytes: :26-28).
size_t codePointLength(const std::string &utf8);
std::string sliceCodePoints(const std::string &utf8, size_t from, size_t to);

// Returns true and fills `out` when `text` exceeded the threshold; false when the
// text is within budget (pruner/lib/index.js:92-125).
bool pruneToolResultText(const std::string &text, const PrunePolicy &policy, std::string &out);

// ---------------------------------------------------------------- summary
//
// The summarization directive and the checkpoint framing, verbatim from
// dsh-compaction-basic/lib/index.js:235-281. Both are model-facing text, so they
// are reproduced exactly rather than paraphrased.
extern const char *const kSummaryOpenTag;   // "<compacted-summary>"
extern const char *const kSummaryCloseTag;  // "</compacted-summary>"
extern const char *const kCompactionInstruction;
extern const char *const kCheckpointPreamble;

// frameSummary: preamble, blank line, open tag, summary, close tag (:345-357).
std::string frameCompactedSummary(const std::string &summary);
// True when `text` already carries a prior checkpoint (the instruction tells the
// model to merge rather than copy it forward).
bool isCompactedSummary(const std::string &text);

// ---------------------------------------------------------------- reporting
//
// The user-visible strings, taken from the DSH packages so the wording matches:
// command-compact/lib/index.js:57-70 and the client's compaction row.
std::string compactCommandReport(size_t items, int tokens);
// Maps a manual-compaction failure code to DSH's message
// (command-compact/lib/index.js:19-48).
std::string compactFailureMessage(const std::string &code);

// Context-window composition, for the status bar's hover card
// (breakdown-projection.js:112-153): the system prompt is priced separately,
// the tool definitions come from the request's schemas, and the messages are
// whatever remains of the surface. `systemTokens` is node 0 when the surface
// starts with a system message — only the caller can see that.
struct ContextBreakdown {
    int systemTokens = 0;
    int toolsTokens = 0;
    int messageTokens = 0;
    int total() const { return systemTokens + toolsTokens + messageTokens; }
};
ContextBreakdown contextBreakdown(const Measurement &measurement, int toolsTokens,
                                  int systemTokens);

// DSH's number format for the gauge (client.js `formatTokens`): "<1k" as an
// integer, "<1e6" as thousands (>=100 rounded, else one decimal), else millions.
std::string formatTokenCount(long long tokens);

// isContextWindowExceededError (dsh-llm/lib/types/error.js:113-119): the five
// matchers DSH ORs over the provider's error text.
bool isContextWindowExceededError(const std::string &detail);

// ---------------------------------------------------------------- state
//
// The per-session bookkeeping the agent loop and the status bar share: the last
// measurement, the route's capacity and the compaction counters. This mirrors what
// DSH derives from its projections, reduced to what a native editor displays.
struct ContextState {
    int contextWindow = 0;         // 0 = unknown, so no gauge and no compaction
    int reservedCompletionTokens = 0;
    int thresholdTokens = 0;
    int retainTokens = 0;
    int usedTokens = 0;            // projected prompt-side pressure
    int surfaceTokens = 0;
    int sampledSurfaceTokens = 0;  // surface size when the sample was taken
    int pressureTokens = 0;        // provider sample, prompt side only
    int systemTokens = 0;
    int toolsTokens = 0;
    int messageTokens = 0;
    int compactions = 0;           // successful condensations this session
    int lastCompactedItems = 0;
    int lastCompactedTokens = 0;
    bool hasSample = false;

    // Percentage used, clamped to 100, rounded like the client gauge.
    int percent() const;
    // The label the status bar draws: "42%", or empty when there is no capacity.
    // Both labels stay UTF-8 so this module needs no Win32; callers widen.
    std::string gaugeLabel() const;
    // "~12.4k / 200k" detail for the tooltip.
    std::string detailLabel() const;
};

}  // namespace nc
