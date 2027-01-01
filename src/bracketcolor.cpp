// NightCode - bracket pair colourization runs (see bracketcolor.hpp).
#include "bracketcolor.hpp"

#include "syntax.hpp"

namespace nc {

long long collectBracketSpans(LanguageId language, const char *text,
                              const unsigned char *styles, size_t length,
                              long long depthAtBegin,
                              std::vector<BracketSpan> *out) {
    long long depth = depthAtBegin;
    if (out) out->clear();
    for (size_t i = 0; i < length; ++i) {
        const char c = text[i];
        // Unbalanced closers stay at depth 0 like VS Code's colorizer, which
        // colours them as "unexpected" instead of going negative.
        bool opener = c == '(' || c == '[' || c == '{';
        bool closer = c == ')' || c == ']' || c == '}';
        if (!opener && !closer) continue;
        // VS Code colourizes through its token tree, so brackets inside
        // comments and strings keep their token colour. The style -> role map
        // is the same seam the theme uses.
        const TokenRole role = roleForStyle(language, static_cast<int>(styles[i]));
        if (role == TokenRole::Comment || role == TokenRole::DocComment ||
            role == TokenRole::String || role == TokenRole::Escape) {
            continue;
        }
        if (closer) {
            if (depth > 0) --depth;
            continue;
        }
        ++depth;
        if (out) out->push_back({static_cast<long long>(i), static_cast<int>(depth)});
    }
    return depth;
}

}  // namespace nc
