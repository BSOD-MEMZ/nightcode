// NightCode - HTML/XML tag helpers for completion and auto-closing.
//
// Kept free of Win32/Scintilla so the rules are unit-tested directly: given the
// text immediately before the caret, which closing tag (if any) should be
// inserted, and is the caret inside an opening tag name for suggestions.
#pragma once

#include <cstddef>
#include <string>
#include <vector>

#include "languages.hpp"

namespace nc {

// HTML void elements never get a closing tag: <br>, <img>, <input>, ...
bool isHtmlVoidElement(const std::string &name);

// The caret is just after a typed '>'. Returns "</name>" when that '>' closed a
// normal opening tag, or an empty string for closing tags, comments, doctypes,
// processing instructions, self-closing tags and HTML void elements. XML has no
// void elements, so <br> is closed there but not in HTML.
std::string closingTagFor(const std::string &textBeforeCaret, LanguageId language);

// True while the caret is in the tag-name part of an opening tag: `<`, `<di`,
// `<div` (but not `</`, `<!`, `<?`, `<div ` or after the closing `>`). On true,
// `prefix` receives the tag-name characters after `<`.
bool htmlTagContext(const std::string &textBeforeCaret, std::string *prefix);

// Richer context for completion: tag name, attribute name, or attribute value.
enum class TagContextKind {
    None,
    TagName,         // <di|          prefix = "di"
    Attribute,       // <div cl|      prefix = "cl"; <div | prefix empty
    AttributeValue,  // <input type="|  attribute = "type", quote = '"'
};

struct TagContext {
    TagContextKind kind = TagContextKind::None;
    std::string tag;        // lower-case element name
    std::string prefix;     // tag/attribute/value text already typed
    std::string attribute;  // lower-case attribute name for AttributeValue
    char quote = 0;         // quote character for AttributeValue, 0 if unquoted
};

TagContext tagContextAt(const std::string &textBeforeCaret);

// True when the caret sits just after the `=` of an attribute assignment, i.e.
// VS Code's html.autoClosingQuotes point (htmlMode.ts doAutoInsert 'autoQuote').
// The caller inserts `""` and leaves the caret between the quotes.
bool quoteAfterEquals(const std::string &textBeforeCaret);

// One tag name's byte range inside a document.
struct TagNameRange {
    size_t start = 0;
    size_t end = 0;  // exclusive
    bool valid = false;
};

// Linked editing (`editor.linkedEditing`): when `position` is inside the name of
// an opening or closing HTML/XML tag, returns that name's range and the range of
// its counterpart. `text` is the whole document (or a window around the caret);
// `maxScan` bounds how far the counterpart search walks so a keystroke can never
// stall on a huge document. Also used for the tag-name highlight.
bool linkedTagNames(const std::string &text, size_t position, TagNameRange *current,
                    TagNameRange *counterpart, size_t maxScan = 512 * 1024,
                    bool html = true);

// Attribute names for an element (global attributes + element-specific ones).
// XML has no schema, so its attribute list comes from documentAttributes().
std::vector<std::string> htmlAttributes(const std::string &tag);

// Attribute names used anywhere in the document (`name=` inside a tag).
std::vector<std::string> documentAttributes(const std::string &text);

// Enumerated values for well-known attributes (input type, form method,
// crossorigin, ...). Empty when the attribute has no useful fixed set.
std::vector<std::string> attributeValues(const std::string &tag,
                                         const std::string &attribute);

// Unclosed elements at the caret, most recent first. HTML skips void elements
// and self-closing tags; XML only skips self-closing tags. Used by `</`.
std::vector<std::string> openTags(const std::string &text, LanguageId language);

// Unique lower-case tag names used in a document, in first-seen order. XML tag
// names are document-defined, so this is the only source of XML suggestions.
std::vector<std::string> documentTags(const std::string &text);

// The HTML5 element list, lower case, alphabetical.
const std::vector<std::string> &htmlTags();

}  // namespace nc
