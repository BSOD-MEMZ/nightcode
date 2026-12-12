// KanadeAI context management: the DSH token estimator, the compaction policy and
// range selection, the tool-result pruner and the checkpoint framing.
#include "../src/context.hpp"

#include <cstdio>
#include <string>
#include <vector>

namespace {

int failures = 0;

void check(bool condition, const char *what) {
    if (!condition) {
        std::printf("FAIL: %s\n", what);
        ++failures;
    }
}

void checkEq(int actual, int expected, const char *what) {
    if (actual != expected) {
        std::printf("FAIL: %s (got %d, want %d)\n", what, actual, expected);
        ++failures;
    }
}

void checkStr(const std::string &actual, const std::string &expected, const char *what) {
    if (actual != expected) {
        std::printf("FAIL: %s\n  got:  [%s]\n  want: [%s]\n", what, actual.c_str(),
                    expected.c_str());
        ++failures;
    }
}

nc::PricedMessage message(const std::string &role, const std::string &text) {
    nc::PricedMessage out;
    out.role = role;
    out.blocks.push_back(nc::ContentBlock::makeText(text));
    return out;
}

nc::SurfaceNode node(const std::string &role, const std::string &text) {
    nc::SurfaceNode out;
    out.message = message(role, text);
    nc::priceSurfaceNode(out);
    return out;
}

// An assistant message with `calls` tool invocations, so the pairing delta is real.
nc::SurfaceNode toolCallNode(int calls) {
    nc::SurfaceNode out;
    out.message.role = "assistant";
    for (int i = 0; i < calls; ++i) {
        out.message.blocks.push_back(
            nc::ContentBlock::makeToolCall("read_file", "{\"path\":\"a.txt\"}"));
    }
    nc::priceSurfaceNode(out);
    return out;
}

}  // namespace

int main() {
    using namespace nc;

    // --- estimator (estimate.js:9-94) ---------------------------------------
    checkEq(estimateTextTokens(""), 0, "empty text prices zero");
    checkEq(estimateTextTokens("abcd"), 1, "4 characters price 1 token");
    checkEq(estimateTextTokens("abcde"), 2, "5 characters round up");
    {
        std::vector<ContentBlock> blocks{ContentBlock::makeText("abcd")};
        checkEq(estimateContent(blocks), 1 + 4, "text block = ceil(len/4) + 4");
    }
    {
        std::vector<ContentBlock> blocks{ContentBlock::makeToolCall("ab", "{}")};
        // ceil(2/4)=1 + ceil(2/4)=1 + 4
        checkEq(estimateContent(blocks), 1 + 1 + 4, "tool call prices name and arguments");
    }
    {
        PricedMessage system;
        system.role = "system";
        system.blocks.push_back(ContentBlock::makeText("abcdefgh"));
        // ceil(8/4)=2 + 4, and no per-block overhead
        checkEq(estimateMessage(system), 2 + 4, "system prompt has no block overhead");
    }
    {
        PricedMessage empty;
        empty.role = "system";
        checkEq(estimateMessage(empty), 0, "empty system prompt prices zero");
    }
    {
        PricedMessage user = message("user", "abcd");
        checkEq(estimateMessage(user), 1 + 4 + 4, "user message adds role overhead");
    }
    {
        Json tools = Json::makeArray();
        Json tool = Json::makeObject();
        tool.set("type", Json::makeString("function"));
        tools.push(std::move(tool));
        const std::string serialised = tools.dump();
        const int expected = static_cast<int>((serialised.size() + 3) / 4) + 4;
        checkEq(estimateToolsTokens(tools), expected, "tools schema priced from its JSON");
        checkEq(estimateToolsTokens(Json::makeArray()), 0, "empty tools price zero");
    }

    // --- measure (token-meter/lib/index.js:847-890) -------------------------
    {
        Surface surface;
        surface.append(node("system", "you are an agent"));
        surface.append(node("user", "hello there"));
        Json tools = Json::makeArray();
        Json tool = Json::makeObject();
        tool.set("name", Json::makeString("read_file"));
        tools.push(std::move(tool));

        MeasureInput input;
        input.surface = &surface;
        input.tools = &tools;
        const Measurement cold = measureContext(input);
        check(cold.baseline == Measurement::Baseline::Estimated, "cold baseline is estimated");
        checkEq(cold.totalTokens, cold.baselineTokens, "cold total is the baseline");
        checkEq(cold.surfaceDeltaTokens, 0, "cold has no surface delta");
        checkEq(cold.surfaceTokens,
                surface.nodes[0].tokens + surface.nodes[1].tokens, "surface priced per node");
        checkEq(cold.totalTokens, estimateToolsTokens(tools) + cold.surfaceTokens,
                "cold baseline is tools plus surface");
    }
    {
        // A trusted provider sample must be no lower than our own estimate.
        Surface surface;
        surface.append(node("system", "prompt"));
        surface.append(node("user", "question"));
        MeasureInput input;
        input.surface = &surface;
        input.anchorUsagePromptTokens = 5000;
        input.anchorSurfaceTokens = 100;
        input.anchorAssistantTokens = 40;
        const Measurement anchored = measureContext(input);
        check(anchored.baseline == Measurement::Baseline::Usage, "trusted sample anchors");
        checkEq(anchored.baselineTokens, 5000, "baseline is the provider count");
        checkEq(anchored.surfaceDeltaTokens,
                std::max(0, anchored.surfaceTokens - 100), "delta is surface growth");
        checkEq(anchored.totalTokens, anchored.baselineTokens + anchored.surfaceDeltaTokens,
                "total is baseline plus delta");
        checkEq(anchored.pressureTokens, anchored.totalTokens - 40,
                "gauge excludes the sampled call's output");

        // A sample below our own estimate is not trusted.
        input.anchorUsagePromptTokens = 10;
        const Measurement estimated = measureContext(input);
        check(estimated.baseline == Measurement::Baseline::Estimated,
              "low sample falls back to the estimate");
    }

    // --- balanced cuts (tool-pairing.js:9-96) -------------------------------
    {
        Surface surface;
        surface.append(node("system", "p"));
        surface.append(node("user", "u"));
        surface.append(toolCallNode(1));
        surface.append(node("tool", "result"));
        surface.append(node("assistant", "done"));
        const std::vector<bool> cuts = balancedCuts(surface);
        check(cuts.size() == surface.nodes.size() + 1, "one cut per gap");
        check(cuts[0] && cuts[1] && cuts[2], "cuts before the tool call are balanced");
        check(!cuts[3], "the cut inside the tool pair is unbalanced");
        check(cuts[4], "the cut after the result is balanced");
        check(!cutBalancedBefore(surface, 3), "balancedBefore reports the pair interior");
        check(cutBalancedAfter(surface, 3), "balancedAfter the result is balanced");
        check(!cutBalancedAfter(surface, 2), "balancedAfter the call itself is unbalanced");
    }

    // --- resolveCompactSpec (compaction-basic:125-148) ----------------------
    {
        CompactPolicy policy;
        CompactSpec spec;
        std::string error;
        // W=1,000,000 O=256,000 B=65,536 -> min(800,000, 678,464) = 678,464
        check(resolveCompactSpec(policy, 1000000, 256000, spec, error),
              "default spec resolves");
        checkEq(spec.messageBudgetTokens, 744000, "message budget is W - O");
        checkEq(spec.pressureBudgetTokens, 678464, "pressure budget is W - O - headroom");
        checkEq(spec.thresholdTokens, 678464, "threshold is min(W*ratio, pressure budget)");
        checkEq(spec.retainTokens, 119040, "retention is floor((W - O) * 0.16)");
        checkEq(spec.maxTokens, 65536, "summary cap defaults to the headroom");

        // A window large enough that the fraction is the tighter bound:
        // min(400000 * 0.8, 400000 - 8192 - 65536) = min(320000, 326272) = 320000.
        check(resolveCompactSpec(policy, 400000, 8192, spec, error),
              "fraction-bound window resolves");
        checkEq(spec.thresholdTokens, 320000, "fraction wins when headroom leaves room");
        checkEq(spec.retainTokens, 62689, "retention is floor((W - O) * 0.16)");

        // Guard order: no message budget, then no pressure budget.
        check(!resolveCompactSpec(policy, 1000, 1000, spec, error), "zero message budget rejected");
        check(error.find("no message budget") != std::string::npos, "message-budget error text");
        check(!resolveCompactSpec(policy, 65536, 0, spec, error), "zero pressure budget rejected");
        check(error.find("no pressure budget") != std::string::npos, "pressure-budget error text");
        check(!resolveCompactSpec(policy, 0, 0, spec, error), "zero window rejected");
        check(!resolveCompactSpec(policy, 100000, -1, spec, error), "negative reservation rejected");

        // An explicit retention that meets the threshold is rejected.
        CompactPolicy tight;
        tight.retainTokens = 200000;
        check(!resolveCompactSpec(tight, 200000, 8192, spec, error),
              "retention at the threshold is rejected");
    }

    // --- selectCompactableRange (:411-434) ----------------------------------
    {
        // A system prompt at node 0 is never inside the range.
        Surface surface;
        surface.append(node("system", std::string(4000, 'x')));
        surface.append(node("user", std::string(4000, 'u')));
        surface.append(node("assistant", std::string(4000, 'a')));
        std::vector<int> prices;
        for (const SurfaceNode &n : surface.nodes) prices.push_back(n.tokens);
        size_t start = 0;
        size_t end = 0;
        check(selectCompactableRange(surface, prices, 100, start, end),
              "a large surface selects a range");
        checkEq(static_cast<int>(start), 1, "the range starts after the system prompt");
        check(end < surface.nodes.size() - 1, "the recent tail is retained");

        // retainTokens = 0 keeps only the last node, i.e. the maximal head cut.
        check(selectCompactableRange(surface, prices, 0, start, end), "zero retention selects");
        checkEq(static_cast<int>(end), static_cast<int>(surface.nodes.size()) - 2,
                "zero retention keeps only the final node");

        // A surface that is entirely the retained tail has nothing to compact.
        check(!selectCompactableRange(surface, prices, 1000000, start, end),
              "a surface inside the retention budget is not compactable");

        // The cut snaps left so it never splits a tool pair.
        Surface paired;
        paired.append(node("system", "p"));
        paired.append(node("user", "u"));
        paired.append(toolCallNode(1));
        paired.append(node("tool", "big result"));
        std::vector<int> pairedPrices;
        for (const SurfaceNode &n : paired.nodes) pairedPrices.push_back(n.tokens);
        // Retention that would keep only the tool result leaves the cut inside the
        // pair; the selection must walk back to the user message.
        check(selectCompactableRange(paired, pairedPrices, pairedPrices[3], start, end),
              "paired surface selects");
        checkEq(static_cast<int>(end), 1, "the cut snaps back before the tool call");
    }

    // --- pruner (pruner/lib/index.js:9-125) ---------------------------------
    {
        checkEq(static_cast<int>(codePointLength("abc")), 3, "ASCII code points");
        // 你 = 3 bytes, so a byte count would say 6.
        checkEq(static_cast<int>(codePointLength("\xE4\xBD\xA0\xE5\xA5\xBD")), 2,
                "CJK code points count once each");
        // An emoji outside the BMP is 4 bytes and one code point.
        checkEq(static_cast<int>(codePointLength("\xF0\x9F\x98\x80")), 1, "emoji is one code point");
        checkStr(sliceCodePoints("abcdef", 1, 3), "bc", "slice keeps the middle");
        checkStr(sliceCodePoints("abcdef", 0, 2), "ab", "slice keeps the head");
        checkStr(sliceCodePoints("abcdef", 4, 6), "ef", "slice keeps the tail");

        PrunePolicy policy;
        std::string out;
        check(!pruneToolResultText(std::string(100, 'x'), policy, out),
              "a short result is not pruned");
        const std::string long_(20000, 'y');
        check(pruneToolResultText(long_, policy, out), "a long result is pruned");
        checkEq(static_cast<int>(codePointLength(out)),
                4096 + static_cast<int>(codePointLength(kPruneMarker)) + 1024,
                "pruned output is head + marker + tail");
        check(out.find(kPruneMarker) != std::string::npos, "the prune marker is present");

        // An emoji straddling the boundary must not be split.
        std::string emoji;
        for (int i = 0; i < 20000; ++i) emoji += "\xF0\x9F\x98\x80";
        check(pruneToolResultText(emoji, policy, out), "emoji-heavy result prunes");
        checkEq(static_cast<int>(codePointLength(out)),
                4096 + static_cast<int>(codePointLength(kPruneMarker)) + 1024,
                "the emoji result keeps its code-point budget");
        // No replacement characters were introduced by slicing.
        check(out.find("\xEF\xBF\xBD") == std::string::npos, "no code point was split");
    }

    // --- checkpoint framing (:235-357) --------------------------------------
    {
        const std::string framed = frameCompactedSummary("## Current Work\n- testing");
        check(framed.rfind(kCheckpointPreamble, 0) == 0, "framing starts with the preamble");
        check(framed.find(kSummaryOpenTag) != std::string::npos, "framing opens the tag");
        check(framed.find(kSummaryCloseTag) != std::string::npos, "framing closes the tag");
        check(isCompactedSummary(framed), "a framed summary is recognised");
        check(!isCompactedSummary("plain text"), "plain text is not a checkpoint");
        // The instruction lists every section the checkpoint must carry.
        static const char *const kSections[] = {
            "## Primary Request and Intent", "## Key Technical Concepts", "## Files and Code",
            "## Errors and Fixes",           "## Pending Jobs",           "## Current Work",
            "## Next Step",                  "## Critical Context"};
        for (const char *section : kSections) {
            check(std::string(kCompactionInstruction).find(section) != std::string::npos,
                  "the instruction names every section");
        }
        check(std::string(kCompactionInstruction).find("compacted-summary") != std::string::npos,
              "the instruction mentions a prior checkpoint");
    }

    // --- reporting (command-compact:19-70) ----------------------------------
    {
        checkStr(compactCommandReport(12, 3456),
                 "Compacted 12 history items (~3456 tokens).", "the /compact report");
        check(compactFailureMessage("busy").find("active compaction") != std::string::npos,
              "busy failure text");
        checkStr(compactFailureMessage("cancelled"), "Compaction cancelled.", "cancelled text");
        check(compactFailureMessage("changed").find("changed before it could be replaced") !=
                  std::string::npos,
              "changed text");
        check(compactFailureMessage("summary").find("could not produce a useful summary") !=
                  std::string::npos,
              "summary text");
        check(compactFailureMessage("commit").find("did not finish cleanly") != std::string::npos,
              "commit text");
        check(compactFailureMessage("persistence").find("could not be saved") !=
                  std::string::npos,
              "persistence text");
    }

    // --- token formatting (client formatTokens) -----------------------------
    {
        checkStr(formatTokenCount(0), "0", "zero");
        checkStr(formatTokenCount(999), "999", "below one thousand is an integer");
        checkStr(formatTokenCount(1000), "1.0k", "one thousand");
        checkStr(formatTokenCount(12400), "12.4k", "twelve thousand four hundred");
        checkStr(formatTokenCount(100000), "100k", "one hundred thousand loses the decimal");
        checkStr(formatTokenCount(1000000), "1.0m", "one million");
    }

    // --- overflow detection (error.js:113-119) ------------------------------
    {
        check(isContextWindowExceededError("context_length_exceeded"), "snake case code");
        check(isContextWindowExceededError("This model's maximum context length is 128000 tokens"),
              "maximum context length sentence");
        check(isContextWindowExceededError("The prompt is too long for this model"),
              "prompt too long");
        check(isContextWindowExceededError("input exceeds the model's context window"),
              "input exceeds the context");
        check(!isContextWindowExceededError("invalid api key"), "an auth error is not overflow");
        check(!isContextWindowExceededError("rate limit reached"), "a rate limit is not overflow");
    }

    // --- gauge state --------------------------------------------------------
    {
        ContextState state;
        checkEq(state.percent(), 0, "no capacity means no percentage");
        check(state.gaugeLabel().empty(), "no capacity means no label");
        state.contextWindow = 200000;
        state.usedTokens = 50000;
        checkEq(state.percent(), 25, "percentage rounds");
        state.usedTokens = 500000;
        checkEq(state.percent(), 100, "percentage clamps at 100");
        state.usedTokens = 12400;
        check(state.detailLabel().find("12.4k") != std::string::npos,
              "detail label formats the used count");
        check(state.detailLabel().find("200k") != std::string::npos,
              "detail label formats the window");
        checkEq(state.percent(), 6, "12400 of 200000 rounds to 6 percent");
    }

    if (failures == 0) {
        std::printf("context_test: all checks passed\n");
        return 0;
    }
    std::printf("context_test: %d failure(s)\n", failures);
    return 1;
}
