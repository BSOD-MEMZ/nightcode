// NightCode - bracket pair colourization (editor.bracketPairColorization.enabled).
//
// VS Code colours bracket pairs by nesting depth from its token tree
// (bracketPairColorizer: editorBracketHighlight.foreground1..6, one shared
// colour pool by default — `independentColorPoolPerBracketType` false). The
// native equivalent walks the styled text Scintilla just lexed and assigns each
// ()[]{} the depth colour; brackets inside comments and strings are skipped,
// like the upstream AST-based version.
//
// This module is the pure part: given a styled buffer and the depth at its
// start it emits the bracket positions and their depths. The shell owns the
// per-document depth cache and applies the colours with an INDIC_TEXTFORE
// indicator, which never touches the lexer's style bytes.
#pragma once

#include <cstddef>
#include <vector>

#include "languages.hpp"

namespace nc {

struct BracketSpan {
    long long position;  // offset into the scanned buffer
    int depth;           // 1-based nesting depth of the opener
};

// Scans `length` bytes of styled text (`text` chars + `styles` style ids,
// parallel arrays like SCI_GETSTYLEDTEXTFULL returns) that starts at document
// depth `depthAtBegin`. Appends one BracketSpan per coloured opener to `out`
// (pass nullptr to only track depth) and returns the depth at the buffer end.
long long collectBracketSpans(LanguageId language, const char *text,
                              const unsigned char *styles, size_t length,
                              long long depthAtBegin,
                              std::vector<BracketSpan> *out);

}  // namespace nc
