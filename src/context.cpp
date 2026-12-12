// NightCode - KanadeAI context management (see context.hpp).
//
// Every rule here is a restatement of a DeepSeek Harness module; the citation in
// each function names the file and line the rule came from. Nothing in this file
// touches Win32, so tests/context_test.cpp exercises it directly.
#include "context.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <string>

namespace nc {

// ---------------------------------------------------------------- estimator

int estimateTextTokens(const std::string &text) {
    if (text.empty()) return 0;
    return static_cast<int>((text.size() + kCharsPerToken - 1) / kCharsPerToken);
}

int estimateContent(const std::vector<ContentBlock> &blocks) {
    // estimate.js:34-55
    int tokens = 0;
    for (const ContentBlock &block : blocks) {
        switch (block.kind) {
            case BlockKind::Text:
                tokens += estimateTextTokens(block.text) + kBlockOverhead;
                break;
            case BlockKind::ToolCall:
                // :43-45 — name and arguments are priced as two separate texts.
                tokens += estimateTextTokens(block.name) + estimateTextTokens(block.arguments) +
                          kBlockOverhead;
                break;
            case BlockKind::Other:
                tokens += kBlockOverhead + estimateTextTokens(block.raw);
                break;
        }
    }
    return tokens;
}

int estimateSystemMessage(const PricedMessage &message) {
    // estimate.js:64-72 — no per-block overhead, and an empty prompt costs nothing.
    size_t characters = 0;
    for (const ContentBlock &block : message.blocks) {
        characters += block.kind == BlockKind::Text ? block.text.size() : block.raw.size();
    }
    if (characters == 0) return 0;
    return static_cast<int>((characters + kCharsPerToken - 1) / kCharsPerToken) + kRoleOverhead;
}

int estimateMessage(const PricedMessage &message) {
    // estimate.js:79-83
    if (message.system()) return estimateSystemMessage(message);
    return estimateContent(message.blocks) + kRoleOverhead;
}

int estimateToolsTokens(const Json &tools) {
    // estimate.js:90-94 — the whole array stringified once.
    if (!tools.isArray() || tools.arrayValue.empty()) return 0;
    const std::string serialised = tools.dump();
    return static_cast<int>((serialised.size() + kCharsPerToken - 1) / kCharsPerToken) +
           kBlockOverhead;
}

// ---------------------------------------------------------------- surface

int Surface::append(SurfaceNode node) {
    node.seq = nextSeq++;
    nodes.push_back(std::move(node));
    return nodes.back().seq;
}

void Surface::replace(size_t index, SurfaceNode node) {
    if (index >= nodes.size()) return;
    node.seq = nodes[index].seq;  // identity survives a replacement
    nodes[index] = std::move(node);
    ++replaceGeneration;
}

int Surface::indexOfSeq(int seq) const {
    for (size_t i = 0; i < nodes.size(); ++i) {
        if (nodes[i].seq == seq) return static_cast<int>(i);
    }
    return -1;
}

// Prices one message the way the route-independent heuristic does, and fills the
// tool-pairing delta. DSH prices both numbers per node at append time; a native
// session can reprice on demand because the surface is small.
void priceSurfaceNode(SurfaceNode &node) {
    node.heuristicTokens = estimateMessage(node.message);
    node.tokens = node.heuristicTokens;  // no route pricing: text-only routes agree
    node.toolResult = node.message.role == "tool";
    // tool-pairing.js:9-18 — an assistant message opens one pairing per tool call,
    // a tool result closes exactly one.
    int opens = 0;
    for (const ContentBlock &block : node.message.blocks) {
        if (block.kind == BlockKind::ToolCall) ++opens;
    }
    if (opens > 0) {
        node.pairingDelta = opens;
    } else if (node.toolResult) {
        node.pairingDelta = -1;
    } else {
        node.pairingDelta = 0;
    }
}

Measurement measureContext(const MeasureInput &input) {
    // token-meter/lib/index.js:847-890 with the three baselines of
    // lib/types/index.js:105-130.
    Measurement out;
    if (!input.surface || input.surface->nodes.empty()) {
        out.baseline = Measurement::Baseline::None;
        if (input.tools) out.baselineTokens = estimateToolsTokens(*input.tools);
        out.totalTokens = out.baselineTokens;
        return out;
    }

    const Surface &surface = *input.surface;
    out.nodeTokens.resize(surface.nodes.size());
    int surfaceTotal = 0;
    for (size_t i = 0; i < surface.nodes.size(); ++i) {
        const int price = surface.nodes[i].tokens;
        out.nodeTokens[i] = price;
        surfaceTotal += price;
    }
    out.surfaceTokens = surfaceTotal;

    const int toolsTokens = input.tools ? estimateToolsTokens(*input.tools) : 0;

    if (input.anchorUsagePromptTokens > 0) {
        // Anchored: trust the provider's prompt count when it is no lower than our
        // own estimate of that same call (:860), then correct for surface growth.
        const int estimatedAnchor = toolsTokens + input.anchorSurfaceTokens +
                                    input.anchorAssistantTokens;
        if (input.anchorUsagePromptTokens >= estimatedAnchor) {
            out.baseline = Measurement::Baseline::Usage;
            out.baselineTokens = input.anchorUsagePromptTokens;
            out.surfaceDeltaTokens = surfaceTotal - input.anchorSurfaceTokens;
            if (out.surfaceDeltaTokens < 0) out.surfaceDeltaTokens = 0;
        } else {
            out.baseline = Measurement::Baseline::Estimated;
            out.baselineTokens = toolsTokens + input.anchorSurfaceTokens;
            out.surfaceDeltaTokens = surfaceTotal - input.anchorSurfaceTokens;
            if (out.surfaceDeltaTokens < 0) out.surfaceDeltaTokens = 0;
        }
    } else {
        // Cold: tools plus the whole surface, no delta.
        out.baseline = Measurement::Baseline::Estimated;
        out.baselineTokens = toolsTokens + surfaceTotal;
        out.surfaceDeltaTokens = 0;
    }

    out.totalTokens = out.baselineTokens + out.surfaceDeltaTokens;
    if (out.totalTokens < 0) out.totalTokens = 0;
    // The gauge numerator excludes output (usage-projection.js:58): with an
    // anchored baseline the provider figure already includes the last call's
    // output, so the prompt side is the total minus that call's assistant price.
    out.pressureTokens = out.totalTokens;
    if (out.baseline == Measurement::Baseline::Usage && input.anchorAssistantTokens > 0) {
        out.pressureTokens = std::max(0, out.totalTokens - input.anchorAssistantTokens);
    }
    return out;
}

// ---------------------------------------------------------------- balancing

std::vector<bool> balancedCuts(const Surface &surface) {
    // tool-pairing.js:45-65 — one boolean per cut, seeded balanced.
    std::vector<bool> cuts(surface.nodes.size() + 1, true);
    int open = 0;
    for (size_t i = 0; i < surface.nodes.size(); ++i) {
        open += surface.nodes[i].pairingDelta;
        if (open < 0) open = 0;  // an orphan result is corrupt state, not a negative
        cuts[i + 1] = open == 0;
    }
    return cuts;
}

bool cutBalancedBefore(const Surface &surface, size_t index) {
    if (index == 0) return true;
    if (index > surface.nodes.size()) return false;
    const std::vector<bool> cuts = balancedCuts(surface);
    return cuts[index];
}

bool cutBalancedAfter(const Surface &surface, size_t index) {
    if (index >= surface.nodes.size()) return false;
    const std::vector<bool> cuts = balancedCuts(surface);
    return cuts[index + 1];
}

// ---------------------------------------------------------------- policy

bool resolveCompactSpec(const CompactPolicy &policy, int contextWindow,
                        int reservedCompletionTokens, CompactSpec &out, std::string &error) {
    // compaction-basic/lib/index.js:125-148, guard order preserved.
    error.clear();
    if (contextWindow <= 0) {
        error = "contextWindow (" + std::to_string(contextWindow) +
                ") must be a positive integer";
        return false;
    }
    if (reservedCompletionTokens < 0) {
        error = "reservedCompletionTokens (" + std::to_string(reservedCompletionTokens) +
                ") must be a non-negative integer";
        return false;
    }
    const int messageBudget = contextWindow - reservedCompletionTokens;
    if (messageBudget <= 0) {
        error = "reserves " + std::to_string(reservedCompletionTokens) +
                " completion tokens of its " + std::to_string(contextWindow) +
                "-token context window, leaving no message budget";
        return false;
    }
    const int pressureBudget = messageBudget - policy.headroomTokens;
    if (pressureBudget <= 0) {
        error = "reserves " + std::to_string(reservedCompletionTokens) + " completion tokens and " +
                std::to_string(policy.headroomTokens) +
                " headroom tokens of its " + std::to_string(contextWindow) +
                "-token context window, leaving no pressure budget";
        return false;
    }
    // thresholdTokens = floor(min(W * ratio, W - O - B))
    const int ratioThreshold = static_cast<int>(
        std::floor(static_cast<double>(contextWindow) * policy.thresholdRatio));
    const int threshold = std::min(ratioThreshold, pressureBudget);
    // retainTokens = explicit, else floor((W - O) * retainRatio)
    const int retain =
        policy.retainTokens >= 0
            ? policy.retainTokens
            : static_cast<int>(std::floor(static_cast<double>(messageBudget) *
                                          policy.retainRatio));
    if (retain >= threshold) {
        error = "retainTokens (" + std::to_string(retain) +
                ") must be less than threshold tokens " + std::to_string(threshold);
        return false;
    }
    out.contextWindow = contextWindow;
    out.messageBudgetTokens = messageBudget;
    out.pressureBudgetTokens = pressureBudget;
    out.thresholdTokens = threshold;
    out.retainTokens = retain;
    out.maxTokens = policy.maxTokens;
    out.compactionRetries = policy.compactionRetries;
    out.maxOverflowRetries = policy.maxOverflowRetries;
    return true;
}

bool selectCompactableRange(const Surface &surface, const std::vector<int> &nodeTokens,
                            int retainTokens, size_t &startIndex, size_t &endIndex) {
    // compaction-basic/lib/index.js:411-434.
    if (surface.nodes.empty() || nodeTokens.size() != surface.nodes.size()) return false;
    // A system/message at node 0 is never shadowed.
    const size_t first = surface.nodes.front().message.system() ? 1 : 0;
    if (first >= surface.nodes.size()) return false;

    int accumulated = 0;
    size_t keepFrom = surface.nodes.size();
    for (size_t i = surface.nodes.size(); i-- > 0;) {
        accumulated += nodeTokens[i];
        keepFrom = i;
        if (accumulated >= retainTokens) break;
    }
    if (keepFrom <= first) return false;

    const std::vector<bool> cuts = balancedCuts(surface);
    while (keepFrom > first) {
        if (cuts[keepFrom]) break;
        --keepFrom;
    }
    if (keepFrom <= first) return false;

    startIndex = first;
    endIndex = keepFrom - 1;
    return true;
}

// ---------------------------------------------------------------- pruner

const char *const kPruneMarker = "\n\n[... tool result middle pruned ...]\n\n";

namespace {

// Decodes one UTF-8 sequence at `i`, returning the code point and advancing `i`
// past it. Malformed input consumes one byte and yields U+FFFD.
uint32_t decodeUtf8(const std::string &text, size_t &i) {
    const unsigned char lead = static_cast<unsigned char>(text[i]);
    auto continuation = [&text](size_t index) {
        if (index >= text.size()) return false;
        const unsigned char byte = static_cast<unsigned char>(text[index]);
        return (byte & 0xC0) == 0x80;
    };
    if (lead < 0x80) {
        ++i;
        return lead;
    }
    if ((lead & 0xE0) == 0xC0 && continuation(i + 1)) {
        const uint32_t cp = ((lead & 0x1Fu) << 6) |
                            (static_cast<unsigned char>(text[i + 1]) & 0x3Fu);
        i += 2;
        return cp;
    }
    if ((lead & 0xF0) == 0xE0 && continuation(i + 1) && continuation(i + 2)) {
        const uint32_t cp = ((lead & 0x0Fu) << 12) |
                            ((static_cast<unsigned char>(text[i + 1]) & 0x3Fu) << 6) |
                            (static_cast<unsigned char>(text[i + 2]) & 0x3Fu);
        i += 3;
        return cp;
    }
    if ((lead & 0xF8) == 0xF0 && continuation(i + 1) && continuation(i + 2) &&
        continuation(i + 3)) {
        const uint32_t cp = ((lead & 0x07u) << 18) |
                            ((static_cast<unsigned char>(text[i + 1]) & 0x3Fu) << 12) |
                            ((static_cast<unsigned char>(text[i + 2]) & 0x3Fu) << 6) |
                            (static_cast<unsigned char>(text[i + 3]) & 0x3Fu);
        i += 4;
        return cp;
    }
    ++i;
    return 0xFFFD;
}

}  // namespace

size_t codePointLength(const std::string &utf8) {
    size_t count = 0;
    size_t i = 0;
    while (i < utf8.size()) {
        decodeUtf8(utf8, i);
        ++count;
    }
    return count;
}

std::string sliceCodePoints(const std::string &utf8, size_t from, size_t to) {
    if (from >= to) return {};
    size_t i = 0;
    size_t index = 0;
    const size_t start = utf8.size();
    (void)start;
    size_t byteFrom = utf8.size();
    size_t byteTo = utf8.size();
    while (i < utf8.size()) {
        if (index == from) byteFrom = i;
        if (index == to) {
            byteTo = i;
            break;
        }
        decodeUtf8(utf8, i);
        ++index;
    }
    if (byteFrom > utf8.size()) byteFrom = utf8.size();
    if (byteTo > utf8.size()) byteTo = utf8.size();
    if (byteTo <= byteFrom) return {};
    return utf8.substr(byteFrom, byteTo - byteFrom);
}

bool pruneToolResultText(const std::string &text, const PrunePolicy &policy, std::string &out) {
    // pruner/lib/index.js:92-125.
    const size_t total = codePointLength(text);
    if (static_cast<int>(total) <= policy.thresholdChars) return false;
    const size_t removedStart = static_cast<size_t>(policy.headChars);
    const size_t removedEnd = total - static_cast<size_t>(policy.tailChars);
    out.clear();
    out.reserve(text.size());
    out += sliceCodePoints(text, 0, std::min(removedStart, total));
    if (removedEnd > removedStart) out += kPruneMarker;
    out += sliceCodePoints(text, std::min(removedEnd, total), total);
    return true;
}

// ---------------------------------------------------------------- summary

const char *const kSummaryOpenTag = "<compacted-summary>";
const char *const kSummaryCloseTag = "</compacted-summary>";

// compaction-basic/lib/index.js:244-279, joined with '\n', no trailing newline.
const char *const kCompactionInstruction =
    "You are now acting as a compaction engine for this AI coding assistant. Condense the "
    "conversation ABOVE into a structured checkpoint that lets another model resume the work "
    "with no loss of essential context.\n"
    "\n"
    "Output EXACTLY the Markdown structure below: keep every section, in order. Use terse "
    "bullets, not prose paragraphs. Write \"(none)\" for an empty section \xE2\x80\x94 never "
    "drop a section.\n"
    "\n"
    "## Primary Request and Intent\n"
    "- [the user's original and evolving goals; quote verbatim where the exact wording matters]\n"
    "\n"
    "## Key Technical Concepts\n"
    "- [technologies, frameworks, patterns, and conventions in play]\n"
    "\n"
    "## Files and Code\n"
    "- [exact path: why it matters, key changes or snippets]\n"
    "\n"
    "## Errors and Fixes\n"
    "- [error: how it was resolved, plus any related user feedback]\n"
    "\n"
    "## Pending Jobs\n"
    "- [explicitly requested work not yet completed]\n"
    "\n"
    "## Current Work\n"
    "- [precisely what was in progress at this checkpoint]\n"
    "\n"
    "## Next Step\n"
    "- [the single next action, directly in line with the most recent request, or \"(none)\"]\n"
    "\n"
    "## Critical Context\n"
    "- [decisions and their rationale, constraints, user preferences, open questions, data "
    "needed to continue]\n"
    "\n"
    "Rules:\n"
    "- Write concise English engineering prose. Preserve exact file paths, commands, error "
    "strings, identifiers, numeric values, function signatures, and syntax fragments.\n"
    "- Capture user feedback and explicit instructions faithfully, especially corrections.\n"
    "- Do NOT mention this summarization request or that the context was compacted.\n"
    "- Output only the checkpoint text: do not call any tool or take any other action.\n"
    "- If the conversation already contains a <compacted-summary> block, it is a PRIOR "
    "checkpoint. Do not copy it forward verbatim: preserve still-true facts, drop stale ones, "
    "and merge newer information into a single consolidated summary under the same structure.";

// compaction-basic/lib/index.js:281.
const char *const kCheckpointPreamble =
    "This is an automatically generated checkpoint condensing an earlier span of the "
    "conversation to free up context. Treat the captured context as established background and "
    "build on it without restating it. Continue the task directly from the messages that "
    "follow, without acknowledging this checkpoint.";

std::string frameCompactedSummary(const std::string &summary) {
    // frameSummary (:345-357): preamble, blank line, open tag, summary, close tag.
    std::string out = kCheckpointPreamble;
    out += "\n\n";
    out += kSummaryOpenTag;
    out += "\n";
    out += summary;
    out += "\n";
    out += kSummaryCloseTag;
    return out;
}

bool isCompactedSummary(const std::string &text) {
    return text.find(kSummaryOpenTag) != std::string::npos;
}

// ---------------------------------------------------------------- reporting

std::string compactCommandReport(size_t items, int tokens) {
    // command-compact/lib/index.js:61-65.
    return "Compacted " + std::to_string(items) + " history items (~" + std::to_string(tokens) +
           " tokens).";
}

std::string compactFailureMessage(const std::string &code) {
    // command-compact/lib/index.js:19-48, verbatim.
    if (code == "busy") {
        return "Compaction is unavailable because this process has an active compaction, or the "
               "agent is not idle.";
    }
    if (code == "cancelled") return "Compaction cancelled.";
    if (code == "changed") {
        return "The history selected for compaction changed before it could be replaced. The "
               "attempt is recorded in the session log.";
    }
    if (code == "summary") {
        return "Compaction could not produce a useful summary. The attempt is recorded in the "
               "session log.";
    }
    if (code == "commit") {
        return "Compaction did not finish cleanly; some session history may have changed. "
               "Inspect the current session state before retrying.";
    }
    if (code == "persistence") return "Compaction finished, but the session could not be saved.";
    return code;
}

ContextBreakdown contextBreakdown(const Measurement &measurement, int toolsTokens,
                                  int systemTokens) {
    // breakdown-projection.js:112-153: the system prompt is priced on its own and
    // the messages are whatever remains.
    ContextBreakdown out;
    out.toolsTokens = std::max(0, toolsTokens);
    out.systemTokens = std::clamp(systemTokens, 0, std::max(0, measurement.surfaceTokens));
    out.messageTokens = std::max(0, measurement.surfaceTokens - out.systemTokens);
    return out;
}

std::string formatTokenCount(long long tokens) {
    // client.js `formatTokens`: <1000 integer; <1e6 thousands (>=100 rounded,
    // else one decimal); otherwise millions.
    if (tokens < 0) tokens = 0;
    char buffer[64];
    if (tokens < 1000) {
        std::snprintf(buffer, sizeof(buffer), "%lld", tokens);
        return buffer;
    }
    if (tokens < 1000000) {
        const double thousands = static_cast<double>(tokens) / 1000.0;
        if (thousands >= 100.0) {
            std::snprintf(buffer, sizeof(buffer), "%lldk", tokens / 1000);
        } else {
            std::snprintf(buffer, sizeof(buffer), "%.1fk", thousands);
        }
        return buffer;
    }
    const double millions = static_cast<double>(tokens) / 1000000.0;
    if (millions >= 100.0) {
        std::snprintf(buffer, sizeof(buffer), "%lldm", tokens / 1000000);
    } else {
        std::snprintf(buffer, sizeof(buffer), "%.1fm", millions);
    }
    return buffer;
}

bool isContextWindowExceededError(const std::string &detail) {
    // error.js:113-119 — five matchers ORed over one lower-cased string. The
    // regexes are restated as the substring/shape tests they actually accept.
    std::string text;
    text.reserve(detail.size());
    for (char c : detail) {
        text.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    auto has = [&text](const char *needle) { return text.find(needle) != std::string::npos; };
    // (context[_-](length|window)[_-](exceed(ed|s)?|overflow(ed)?|limit[_-]exceeded))
    static const char *const kPrefixes[] = {"context_length", "context_window", "context-length",
                                            "context-window"};
    static const char *const kSuffixes[] = {"exceed", "overflow", "limit_exceeded",
                                            "limit-exceeded"};
    for (const char *prefix : kPrefixes) {
        const size_t at = text.find(prefix);
        if (at == std::string::npos) continue;
        const std::string tail = text.substr(at + std::string(prefix).size());
        for (const char *suffix : kSuffixes) {
            if (tail.rfind(suffix, 0) == 0 || tail.find(std::string("_") + suffix) == 0 ||
                tail.find(std::string("-") + suffix) == 0) {
                return true;
            }
        }
    }
    // \b(maximum|max)\s+(allowed|supported)?\s+context\s+(length|window)\b
    if (has("maximum context length") || has("maximum context window") ||
        has("max context length") || has("max context window") ||
        has("maximum allowed context") || has("max supported context")) {
        return true;
    }
    // (request|prompt|input|messages?)\s+(is|are)?\s+too\s+(large|long)\s+for\s+(this|the)?\s+(model's)?\s+context(\s+window)?
    static const char *const kSubjects[] = {"request", "prompt", "input", "message"};
    static const char *const kBig[] = {"too large", "too long"};
    for (const char *subject : kSubjects) {
        const size_t at = text.find(subject);
        if (at == std::string::npos) continue;
        const std::string tail = text.substr(at);
        for (const char *big : kBig) {
            const size_t bigAt = tail.find(big);
            if (bigAt == std::string::npos || bigAt > 64) continue;
            const std::string after = tail.substr(bigAt);
            if (after.find("for this model") != std::string::npos ||
                after.find("for the model") != std::string::npos ||
                after.find("for this context") != std::string::npos ||
                after.find("for the context") != std::string::npos ||
                after.find("context window") != std::string::npos ||
                after.find("context length") != std::string::npos) {
                return true;
            }
        }
    }
    // \b(input|prompt|request)\s+(is\s+)?too\s+(long|large)\s+for\s+(this|the)\s+model\b
    if (has("too long for this model") || has("too large for this model") ||
        has("too long for the model") || has("too large for the model")) {
        return true;
    }
    // \b(input|prompt|request|messages?)\b.{0,40}\b(exceed(s|ed)?|overflows?|is larger than)\b.{0,40}\b(the\s+)?(model's)?\s+context
    static const char *const kVerbs[] = {"exceed", "overflow", "is larger than"};
    for (const char *subject : kSubjects) {
        const size_t at = text.find(subject);
        if (at == std::string::npos) continue;
        const size_t limit = std::min(text.size(), at + 40 + 64);
        const std::string window = text.substr(at, limit - at);
        for (const char *verb : kVerbs) {
            if (window.find(verb) != std::string::npos &&
                window.find("context") != std::string::npos) {
                return true;
            }
        }
    }
    return false;
}

// ---------------------------------------------------------------- state

int ContextState::percent() const {
    if (contextWindow <= 0) return 0;
    const long long used = usedTokens > 0 ? usedTokens : 0;
    long long value = (used * 100 + contextWindow / 2) / contextWindow;
    if (value > 100) value = 100;
    return static_cast<int>(value);
}

std::string ContextState::gaugeLabel() const {
    if (contextWindow <= 0) return {};
    return std::to_string(percent()) + "%";
}

std::string ContextState::detailLabel() const {
    if (contextWindow <= 0) return {};
    return "~" + formatTokenCount(usedTokens) + " / " + formatTokenCount(contextWindow);
}

}  // namespace nc
