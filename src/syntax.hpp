// NightCode - maps Scintilla/Lexilla style ids to theme token roles.
//
// This is the seam that makes VS Code themes usable: Lexilla speaks "style id",
// VS Code themes speak "TextMate scope". Mapping style id -> TokenRole means the
// theme loader never has to know which lexer produced the text.
#pragma once

#include "SciLexer.h"
#include "theme.hpp"

namespace nc {

// Style ids for the C/C++ family of lexers (LexCPP.cxx). Other lexers reuse
// these slots for equivalent roles, so this table covers the common case.
inline TokenRole roleForCppStyle(int style) {
    switch (style) {
        case SCE_C_COMMENT:
        case SCE_C_COMMENTLINE:
        case SCE_C_TASKMARKER:
            return TokenRole::Comment;
        case SCE_C_COMMENTDOC:
        case SCE_C_COMMENTLINEDOC:
        case SCE_C_COMMENTDOCKEYWORD:
        case SCE_C_COMMENTDOCKEYWORDERROR:
            return TokenRole::DocComment;
        case SCE_C_NUMBER:
            return TokenRole::Number;
        case SCE_C_WORD:
            return TokenRole::Keyword;
        case SCE_C_WORD2:
            return TokenRole::KeywordType;
        case SCE_C_STRING:
        case SCE_C_STRINGEOL:
        case SCE_C_STRINGRAW:
        case SCE_C_CHARACTER:
        case SCE_C_VERBATIM:
        case SCE_C_TRIPLEVERBATIM:
        case SCE_C_HASHQUOTEDSTRING:
            return TokenRole::String;
        case SCE_C_ESCAPESEQUENCE:
            return TokenRole::Escape;
        case SCE_C_PREPROCESSOR:
        case SCE_C_PREPROCESSORCOMMENT:
        case SCE_C_PREPROCESSORCOMMENTDOC:
            return TokenRole::Preprocessor;
        case SCE_C_OPERATOR:
            return TokenRole::Operator;
        case SCE_C_IDENTIFIER:
            return TokenRole::Identifier;
        case SCE_C_GLOBALCLASS:
            return TokenRole::Class;
        default:
            return TokenRole::Default;
    }
}

// Every style id the lexers may emit, so the theme can be applied in one pass.
constexpr int kStyleCount = 128;

}  // namespace nc
