#include "mergeconflict.hpp"

#include <cstdio>

namespace {
int failures = 0;
void check(bool condition, const char *message) {
    if (!condition) {
        std::printf("FAIL %s\n", message);
        ++failures;
    }
}
} // namespace

int main() {
    using nc::MergeChoice;
    const std::string prefix = "前文\r\n";
    const std::string body = "<<<<<<< HEAD\r\n本地\r\n||||||| base 1\r\n原文\n"
                             "||||||| base 2\n旧文\r=======\n传入\n>>>>>>> origin/feature\r\n";
    const std::string suffix = "后文";
    const auto text = prefix + body + suffix;
    auto blocks = nc::parseMergeConflicts(text);
    check(blocks.size() == 1, "parse mixed-EOL diff3 conflict");
    if (blocks.size() == 1) {
        const auto &b = blocks.front();
        check(b.start == prefix.size() && b.end == prefix.size() + body.size(),
              "half-open byte range includes exactly the footer and its terminator");
        check(b.currentName == "HEAD" && b.incomingName == "origin/feature", "side labels");
        check(b.ancestors.size() == 2 && b.ancestors[0].name == "base 1" &&
                  b.ancestors[1].name == "base 2", "multiple common ancestors");
        if (b.ancestors.size() == 2) {
            const auto &first = b.ancestors[0], &second = b.ancestors[1];
            check(text.substr(first.start, first.end - first.start) == "原文\n" &&
                      text.substr(second.start, second.end - second.start) == "旧文\r" &&
                      second.end == b.splitter, "base ranges exclude marker lines");
        }
        check(nc::mergeReplacement(text, b, MergeChoice::Current) == "本地\r\n", "exact current range");
        check(nc::mergeReplacement(text, b, MergeChoice::Incoming) == "传入\n", "exact incoming range");
        check(nc::mergeReplacement(text, b, MergeChoice::Both) == "本地\r\n传入\n", "no extra separator");
    }
    const std::string finalBlock = "<<<<<<<\n=======\nend\n>>>>>>>";
    const std::string multi = prefix + body + finalBlock;
    check(nc::resolveMergeConflicts(multi, MergeChoice::Current) == prefix + "本地\r\n",
          "adjacent conflicts, last empty current side and no footer EOL");
    check(nc::resolveMergeConflicts(multi, MergeChoice::Incoming) == prefix + "传入\nend\n",
          "accept incoming in document order");
    check(nc::resolveMergeConflicts(text, MergeChoice::Both) == prefix + "本地\r\n传入\n" + suffix,
          "outside bytes untouched");
    const std::string blank = "<<<<<<< a\r\n\r\n=======\n\n>>>>>>> b\n";
    check(nc::resolveMergeConflicts(blank, MergeChoice::Current).empty() &&
              nc::resolveMergeConflicts(blank, MergeChoice::Incoming).empty() &&
              nc::resolveMergeConflicts(blank, MergeChoice::Both) == "\r\n\n",
          "single newline only removed for single-side accept, not both");
    for (const std::string malformed : {"<<<<<<< a\nmissing separator\n>>>>>>> b\n",
                                        "<<<<<<< a\n=======\nmissing footer\n",
                                        " <<<<<<< a\n=======\n>>>>>>> b\n",
                                        "<<<<<<< a\n======= suffix\n>>>>>>> b\n",
                                        "<<<<<<< a\n<<<<<<< nested\n=======\n>>>>>>> b\n"}) {
        check(nc::parseMergeConflicts(malformed).empty() &&
                  nc::resolveMergeConflicts(malformed, MergeChoice::Both) == malformed,
              "incomplete, indented or nested conflicts are not edited");
    }
    const std::string broken = "<<<<<<< nested\n<<<<<<< inner\n" + body;
    check(nc::resolveMergeConflicts(body + broken, MergeChoice::Incoming) == "传入\n" + broken,
          "stop on nested header but keep earlier complete conflicts");
    if (!failures) std::printf("all merge conflict tests passed\n");
    return failures ? 1 : 0;
}
