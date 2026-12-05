// NightCode - HTML/XML tag completion rules (no Win32 here, unit tested).
#include "autotag.hpp"

#include <algorithm>
#include <cctype>
#include <unordered_map>
#include <unordered_set>

namespace nc {
namespace {

bool isNameStart(char c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '_';
}

bool isNameChar(char c) {
    return isNameStart(c) || (c >= '0' && c <= '9') || c == ':' || c == '-' || c == '.';
}

bool isSpace(char c) {
    return c == ' ' || c == '\t' || c == '\r' || c == '\n' || c == '\f' || c == '\v';
}

std::string lowerAscii(std::string text) {
    std::transform(text.begin(), text.end(), text.begin(),
                   [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return text;
}

// Parses the name immediately after '<' at `start`, stopping at a delimiter.
// Returns false when there is no valid name (e.g. "< div", "<!").
bool readTagName(const std::string &text, size_t start, std::string *name, size_t *end) {
    if (start >= text.size() || !isNameStart(text[start])) return false;
    size_t p = start;
    while (p < text.size() && isNameChar(text[p])) ++p;
    if (p == start) return false;
    *name = text.substr(start, p - start);
    *end = p;
    return true;
}

}  // namespace

bool isHtmlVoidElement(const std::string &name) {
    static const std::unordered_set<std::string> kVoid = {
        "area", "base", "br",   "col",   "embed", "hr",   "img", "input",
        "link", "meta", "param", "source", "track", "wbr",
    };
    return kVoid.count(lowerAscii(name)) != 0;
}

std::string closingTagFor(const std::string &textBeforeCaret, LanguageId language) {
    if (language != LanguageId::Html && language != LanguageId::Xml) return {};
    if (textBeforeCaret.empty() || textBeforeCaret.back() != '>') return {};

    const size_t close = textBeforeCaret.size() - 1;
    const size_t open = textBeforeCaret.rfind('<');
    if (open == std::string::npos || open >= close) return {};

    // A '>' outside quotes between '<' and the caret means this was not a simple
    // single tag (nested markup/comment). '>' inside an attribute value is legal.
    char quote = 0;
    for (size_t i = open + 1; i < close; ++i) {
        const char c = textBeforeCaret[i];
        if (quote) {
            if (c == quote) quote = 0;
        } else if (c == '"' || c == '\'') {
            quote = c;
        } else if (c == '>') {
            return {};
        }
    }
    if (quote) return {};  // unterminated attribute value, don't guess

    // Closing tags, comments, doctypes and processing instructions.
    const char next = textBeforeCaret[open + 1];
    if (next == '/' || next == '!' || next == '?') return {};

    std::string name;
    size_t nameEnd = 0;
    if (!readTagName(textBeforeCaret, open + 1, &name, &nameEnd)) return {};
    if (nameEnd > close) return {};

    // The name must be followed by whitespace, '/' or the closing '>'.
    const char after = textBeforeCaret[nameEnd];
    if (!isSpace(after) && after != '/' && after != '>') return {};

    size_t last = close;
    while (last > open && isSpace(textBeforeCaret[last - 1])) --last;
    if (last > open && textBeforeCaret[last - 1] == '/') return {};  // <img />

    if (language == LanguageId::Html && isHtmlVoidElement(name)) return {};
    return "</" + name + ">";
}

bool htmlTagContext(const std::string &textBeforeCaret, std::string *prefix) {
    const size_t open = textBeforeCaret.rfind('<');
    if (open == std::string::npos) return false;
    if (textBeforeCaret.find('>', open) != std::string::npos) return false;

    if (open + 1 < textBeforeCaret.size()) {
        const char next = textBeforeCaret[open + 1];
        if (next == '/' || next == '!' || next == '?') return false;
    }

    std::string name;
    size_t nameEnd = 0;
    if (!readTagName(textBeforeCaret, open + 1, &name, &nameEnd)) {
        // Still in the tag name before the first character: "<" or "<d".
        if (open + 1 < textBeforeCaret.size() && !isNameChar(textBeforeCaret[open + 1])) {
            return false;
        }
        if (open + 1 < textBeforeCaret.size()) return false;  // invalid first char
        if (prefix) prefix->clear();
        return true;
    }
    if (nameEnd != textBeforeCaret.size()) return false;  // inside attributes, not the name
    if (prefix) *prefix = name;
    return true;
}

namespace {

bool isAttrNameChar(char c) {
    return isNameChar(c) || c == '@';
}

// Finds the '<' of the tag the caret is inside, if any. Quote-aware so a '>'
// inside an attribute value does not close the tag early.
bool findOpenTagStart(const std::string &text, size_t *open) {
    size_t current = std::string::npos;
    char quote = 0;
    for (size_t i = 0; i < text.size(); ++i) {
        if (current != std::string::npos) {
            const char c = text[i];
            if (quote) {
                if (c == quote) quote = 0;
            } else if (c == '"' || c == '\'') {
                quote = c;
            } else if (c == '>') {
                current = std::string::npos;
            }
            continue;
        }
        if (text[i] != '<') continue;
        if (i + 3 < text.size() && text.compare(i, 4, "<!--") == 0) {
            const size_t end = text.find("-->", i + 4);
            if (end == std::string::npos) return false;
            i = end + 2;
            continue;
        }
        if (i + 1 < text.size() && (text[i + 1] == '!' || text[i + 1] == '?')) {
            const size_t end = text.find('>', i + 2);
            if (end == std::string::npos) return false;
            i = end;
            continue;
        }
        current = i;
    }
    if (current == std::string::npos) return false;
    if (current + 1 < text.size() && text[current + 1] == '/') return false;
    *open = current;
    return true;
}

// Finds the '>' ending the tag at `open`; reports a trailing '/'.
bool findTagEnd(const std::string &text, size_t open, size_t *end, bool *selfClosing) {
    char quote = 0;
    for (size_t i = open + 1; i < text.size(); ++i) {
        const char c = text[i];
        if (quote) {
            if (c == quote) quote = 0;
            continue;
        }
        if (c == '"' || c == '\'') {
            quote = c;
            continue;
        }
        if (c != '>') continue;
        *end = i;
        size_t p = i;
        while (p > open && isSpace(text[p - 1])) --p;
        *selfClosing = p > open && text[p - 1] == '/';
        return true;
    }
    return false;
}

}  // namespace

TagContext tagContextAt(const std::string &textBeforeCaret) {
    TagContext ctx;
    size_t open = 0;
    if (!findOpenTagStart(textBeforeCaret, &open)) return ctx;

    std::string name;
    size_t nameEnd = 0;
    if (!readTagName(textBeforeCaret, open + 1, &name, &nameEnd)) return ctx;
    ctx.tag = lowerAscii(name);

    if (nameEnd >= textBeforeCaret.size()) {
        ctx.kind = TagContextKind::TagName;
        ctx.prefix = name;
        return ctx;
    }
    if (!isSpace(textBeforeCaret[nameEnd])) return ctx;

    size_t p = nameEnd;
    while (p < textBeforeCaret.size() && isSpace(textBeforeCaret[p])) ++p;
    if (p >= textBeforeCaret.size()) {
        ctx.kind = TagContextKind::Attribute;
        return ctx;
    }

    while (p < textBeforeCaret.size()) {
        if (textBeforeCaret[p] == '/') return ctx;  // self-closing slash
        const size_t attrStart = p;
        while (p < textBeforeCaret.size() && isAttrNameChar(textBeforeCaret[p])) ++p;
        if (p == attrStart) return ctx;
        const std::string attribute = textBeforeCaret.substr(attrStart, p - attrStart);
        if (p >= textBeforeCaret.size()) {
            ctx.kind = TagContextKind::Attribute;
            ctx.prefix = attribute;
            return ctx;
        }

        size_t q = p;
        while (q < textBeforeCaret.size() && isSpace(textBeforeCaret[q])) ++q;
        if (q >= textBeforeCaret.size()) {
            ctx.kind = TagContextKind::Attribute;
            return ctx;
        }
        if (textBeforeCaret[q] == '/') return ctx;
        if (textBeforeCaret[q] != '=') {
            p = q;  // a following boolean attribute; parse it next
            continue;
        }

        size_t value = q + 1;
        while (value < textBeforeCaret.size() && isSpace(textBeforeCaret[value])) ++value;
        ctx.kind = TagContextKind::AttributeValue;
        ctx.attribute = lowerAscii(attribute);
        if (value >= textBeforeCaret.size()) return ctx;
        if (textBeforeCaret[value] == '"' || textBeforeCaret[value] == '\'') {
            ctx.quote = textBeforeCaret[value];
            ctx.prefix = textBeforeCaret.substr(value + 1);
        } else {
            ctx.prefix = textBeforeCaret.substr(value);
        }
        return ctx;
    }
    return ctx;
}

std::vector<std::string> openTags(const std::string &text, LanguageId language) {
    std::vector<std::string> stack;
    size_t i = 0;
    while (i < text.size()) {
        if (i + 3 < text.size() && text.compare(i, 4, "<!--") == 0) {
            const size_t end = text.find("-->", i + 4);
            if (end == std::string::npos) break;
            i = end + 3;
            continue;
        }
        if (text[i] != '<') {
            ++i;
            continue;
        }
        if (i + 1 < text.size() && (text[i + 1] == '!' || text[i + 1] == '?')) {
            const size_t end = text.find('>', i + 2);
            if (end == std::string::npos) break;
            i = end + 1;
            continue;
        }
        if (i + 1 < text.size() && text[i + 1] == '/') {
            std::string name;
            size_t end = 0;
            if (readTagName(text, i + 2, &name, &end)) {
                const std::string lower = lowerAscii(name);
                for (size_t j = stack.size(); j > 0; --j) {
                    if (stack[j - 1] == lower) {
                        stack.erase(stack.begin() + static_cast<std::ptrdiff_t>(j - 1));
                        break;
                    }
                }
            }
            const size_t close = text.find('>', end);
            if (close == std::string::npos) break;
            i = close + 1;
            continue;
        }
        std::string name;
        size_t nameEnd = 0;
        if (!readTagName(text, i + 1, &name, &nameEnd)) {
            ++i;
            continue;
        }
        size_t end = 0;
        bool selfClosing = false;
        if (!findTagEnd(text, i, &end, &selfClosing)) break;
        const std::string lower = lowerAscii(name);
        const bool voidElement = language == LanguageId::Html && isHtmlVoidElement(lower);
        if (!selfClosing && !voidElement) stack.push_back(lower);
        i = end + 1;
    }

    std::reverse(stack.begin(), stack.end());
    stack.erase(std::unique(stack.begin(), stack.end()), stack.end());
    return stack;
}

std::vector<std::string> documentAttributes(const std::string &text) {
    std::vector<std::string> attributes;
    std::unordered_set<std::string> seen;
    size_t i = 0;
    while (i < text.size()) {
        const size_t open = text.find('<', i);
        if (open == std::string::npos) break;
        size_t end = 0;
        bool selfClosing = false;
        if (!findTagEnd(text, open, &end, &selfClosing)) break;

        std::string name;
        size_t p = 0;
        if (!readTagName(text, open + 1, &name, &p)) {
            i = end + 1;
            continue;
        }
        while (p < end) {
            while (p < end && isSpace(text[p])) ++p;
            if (p >= end || text[p] == '/') break;
            const size_t start = p;
            while (p < end && isAttrNameChar(text[p])) ++p;
            if (p == start) {
                ++p;
                continue;
            }
            const std::string attribute = lowerAscii(text.substr(start, p - start));
            // Boolean attributes (disabled, checked, ...) have no '=', so collect
            // the name before looking for a value.
            if (seen.insert(attribute).second) attributes.push_back(attribute);
            size_t q = p;
            while (q < end && isSpace(text[q])) ++q;
            if (q < end && text[q] == '=') {
                ++q;
                while (q < end && isSpace(text[q])) ++q;
                if (q < end && (text[q] == '"' || text[q] == '\'')) {
                    const char quote = text[q++];
                    while (q < end && text[q] != quote) ++q;
                    if (q < end) ++q;
                } else {
                    while (q < end && !isSpace(text[q]) && text[q] != '/') ++q;
                }
                p = q;
            }
        }
        i = end + 1;
    }
    return attributes;
}

std::vector<std::string> htmlAttributes(const std::string &tag) {
    static const std::vector<std::string> kGlobal = {
        "accesskey", "aria-describedby", "aria-expanded", "aria-hidden", "aria-label",
        "aria-labelledby", "autocapitalize", "autofocus", "class", "contenteditable",
        "data-",     "dir",              "draggable",    "enterkeyhint", "hidden",
        "id",        "inert",            "inputmode",    "is",           "itemprop",
        "lang",      "nonce",            "part",         "popover",      "role",
        "slot",      "spellcheck",       "style",        "tabindex",     "title",
        "translate",
    };
    static const std::unordered_map<std::string, std::vector<std::string>> kByTag = {
        {"a", {"download", "href", "hreflang", "ping", "referrerpolicy", "rel", "target", "type"}},
        {"audio", {"autoplay", "controls", "crossorigin", "loop", "muted", "preload", "src"}},
        {"body", {"onblur", "onload", "onresize"}},
        {"button", {"disabled", "form", "formaction", "formenctype", "formmethod",
                    "formnovalidate", "formtarget", "name", "popovertarget", "type", "value"}},
        {"form", {"accept-charset", "action", "autocomplete", "enctype", "method", "name",
                  "novalidate", "target"}},
        {"html", {"lang", "xmlns"}},
        {"iframe", {"allow", "allowfullscreen", "height", "loading", "name", "referrerpolicy",
                    "sandbox", "src", "srcdoc", "width"}},
        {"img", {"alt", "crossorigin", "decoding", "fetchpriority", "height", "ismap",
                 "loading", "referrerpolicy", "sizes", "src", "srcset", "usemap", "width"}},
        {"input", {"accept", "alt", "autocomplete", "capture", "checked", "dirname", "disabled",
                   "form", "formaction", "height", "list", "max", "maxlength", "min",
                   "minlength", "multiple", "name", "pattern", "placeholder", "readonly",
                   "required", "size", "src", "step", "type", "value", "width"}},
        {"label", {"for", "form"}},
        {"li", {"value"}},
        {"link", {"as", "crossorigin", "disabled", "href", "hreflang", "integrity", "media",
                  "referrerpolicy", "rel", "sizes", "type"}},
        {"meta", {"charset", "content", "http-equiv", "media", "name", "property"}},
        {"ol", {"reversed", "start", "type"}},
        {"option", {"disabled", "label", "selected", "value"}},
        {"script", {"async", "crossorigin", "defer", "integrity", "nomodule", "referrerpolicy",
                    "src", "type"}},
        {"select", {"disabled", "form", "multiple", "name", "required", "size"}},
        {"source", {"media", "sizes", "src", "srcset", "type"}},
        {"table", {"border", "cellpadding", "cellspacing", "summary"}},
        {"td", {"colspan", "headers", "rowspan"}},
        {"textarea", {"cols", "dirname", "disabled", "form", "maxlength", "minlength", "name",
                      "placeholder", "readonly", "required", "rows", "wrap"}},
        {"th", {"abbr", "colspan", "headers", "rowspan", "scope"}},
        {"track", {"default", "kind", "label", "src", "srclang"}},
        {"video", {"autoplay", "controls", "crossorigin", "height", "loop", "muted", "poster",
                   "preload", "src", "width"}},
    };

    std::vector<std::string> attributes = kGlobal;
    const auto it = kByTag.find(lowerAscii(tag));
    if (it != kByTag.end()) {
        attributes.insert(attributes.end(), it->second.begin(), it->second.end());
    }
    std::sort(attributes.begin(), attributes.end());
    attributes.erase(std::unique(attributes.begin(), attributes.end()), attributes.end());
    return attributes;
}

std::vector<std::string> attributeValues(const std::string &tag,
                                         const std::string &attribute) {
    const std::string name = lowerAscii(attribute);
    const std::string element = lowerAscii(tag);

    if (name == "type") {
        if (element == "input") {
            return {"button", "checkbox", "color", "date", "datetime-local", "email", "file",
                    "hidden", "image", "month", "number", "password", "radio", "range",
                    "reset", "search", "submit", "tel", "text", "time", "url", "week"};
        }
        if (element == "button") return {"button", "reset", "submit"};
        if (element == "script") {
            return {"application/json", "importmap", "module", "text/javascript"};
        }
        if (element == "link") return {"text/css", "text/html", "image/png", "image/svg+xml"};
        if (element == "ol") return {"1", "a", "A", "i", "I"};
        return {};
    }
    if (name == "method") return {"dialog", "get", "post"};
    if (name == "target") return {"_blank", "_parent", "_self", "_top"};
    if (name == "rel") {
        return {"alternate", "canonical", "dns-prefetch", "icon", "manifest", "modulepreload",
                "nofollow", "noopener", "noreferrer", "preconnect", "prefetch", "preload",
                "stylesheet"};
    }
    if (name == "loading") return {"eager", "lazy"};
    if (name == "decoding") return {"async", "auto", "sync"};
    if (name == "crossorigin") return {"anonymous", "use-credentials"};
    if (name == "referrerpolicy") {
        return {"no-referrer", "no-referrer-when-downgrade", "origin",
                "origin-when-cross-origin", "same-origin", "strict-origin",
                "strict-origin-when-cross-origin", "unsafe-url"};
    }
    if (name == "autocomplete") return {"off", "on"};
    if (name == "dir") return {"auto", "ltr", "rtl"};
    if (name == "draggable") return {"false", "true"};
    if (name == "contenteditable") return {"false", "plaintext-only", "true"};
    if (name == "spellcheck") return {"false", "true"};
    if (name == "translate") return {"no", "yes"};
    if (name == "preload") return {"auto", "metadata", "none"};
    if (name == "wrap") return {"hard", "soft"};
    if (name == "scope") return {"col", "colgroup", "row", "rowgroup"};
    if (name == "enctype") {
        return {"application/x-www-form-urlencoded", "multipart/form-data", "text/plain"};
    }
    if (name == "kind") return {"captions", "chapters", "descriptions", "metadata", "subtitles"};
    if (name == "popover") return {"auto", "manual"};
    if (name == "fetchpriority") return {"auto", "high", "low"};
    if (name == "as") return {"audio", "document", "fetch", "font", "image", "script", "style",
                              "track", "video", "worker"};
    if (name == "inputmode") {
        return {"decimal", "email", "none", "numeric", "search", "tel", "text", "url"};
    }
    if (name == "enterkeyhint") {
        return {"done", "enter", "go", "next", "previous", "search", "send"};
    }
    if (name == "autocapitalize") return {"characters", "none", "off", "on", "sentences", "words"};
    if (name == "charset") return {"utf-8"};
    if (name == "http-equiv") return {"content-type", "refresh", "x-ua-compatible"};
    return {};
}

std::vector<std::string> documentTags(const std::string &text) {
    std::vector<std::string> tags;
    std::unordered_set<std::string> seen;
    for (size_t i = 0; i + 1 < text.size(); ++i) {
        if (text[i] != '<') continue;
        const char next = text[i + 1];
        if (next == '/' || next == '!' || next == '?') continue;
        std::string name;
        size_t end = 0;
        if (!readTagName(text, i + 1, &name, &end)) continue;
        const std::string lower = lowerAscii(name);
        if (seen.insert(lower).second) tags.push_back(lower);
    }
    return tags;
}

const std::vector<std::string> &htmlTags() {
    static const std::vector<std::string> kTags = {
        "a",          "abbr",       "address",    "area",       "article",
        "aside",      "audio",      "b",          "base",       "bdi",
        "bdo",        "blockquote", "body",       "br",         "button",
        "canvas",     "caption",    "cite",       "code",       "col",
        "colgroup",   "data",       "datalist",   "dd",         "del",
        "details",    "dfn",        "dialog",     "div",        "dl",
        "dt",         "em",         "embed",      "fieldset",   "figcaption",
        "figure",     "footer",     "form",       "h1",         "h2",
        "h3",         "h4",         "h5",         "h6",         "head",
        "header",     "hgroup",     "hr",         "html",       "i",
        "iframe",     "img",        "input",      "ins",        "kbd",
        "label",      "legend",     "li",         "link",       "main",
        "map",        "mark",       "menu",       "meta",       "meter",
        "nav",        "noscript",   "object",     "ol",         "optgroup",
        "option",     "output",     "p",          "param",      "picture",
        "pre",        "progress",   "q",          "rp",         "rt",
        "ruby",       "s",          "samp",       "script",     "search",
        "section",    "select",     "slot",       "small",      "source",
        "span",       "strong",     "style",      "sub",        "summary",
        "sup",        "table",      "tbody",      "td",         "template",
        "textarea",   "tfoot",      "th",         "thead",      "time",
        "title",      "tr",         "track",      "u",          "ul",
        "var",        "video",      "wbr",
    };
    return kTags;
}

bool quoteAfterEquals(const std::string &textBeforeCaret) {
    if (textBeforeCaret.empty() || textBeforeCaret.back() != '=') return false;
    const TagContext ctx = tagContextAt(textBeforeCaret);
    return ctx.kind == TagContextKind::AttributeValue && ctx.quote == 0 && ctx.prefix.empty();
}

namespace {

struct TagToken {
    size_t open = 0;       // offset of '<'
    size_t nameStart = 0;
    size_t nameEnd = 0;    // exclusive
    size_t end = 0;        // offset just past '>'
    bool closing = false;
    bool selfClosing = false;
};

bool nextTagToken(const std::string &text, size_t from, TagToken *token) {
    size_t i = from;
    while (i < text.size()) {
        const size_t open = text.find('<', i);
        if (open == std::string::npos) return false;
        if (open + 3 < text.size() && text.compare(open, 4, "<!--") == 0) {
            const size_t close = text.find("-->", open + 4);
            if (close == std::string::npos) return false;
            i = close + 3;
            continue;
        }
        if (open + 1 < text.size() && (text[open + 1] == '!' || text[open + 1] == '?')) {
            const size_t close = text.find('>', open + 2);
            if (close == std::string::npos) return false;
            i = close + 1;
            continue;
        }
        bool closing = false;
        size_t p = open + 1;
        if (p < text.size() && text[p] == '/') {
            closing = true;
            ++p;
        }
        const size_t nameStart = p;
        while (p < text.size() && isNameChar(text[p])) ++p;
        if (p == nameStart) {
            i = open + 1;
            continue;
        }
        const size_t nameEnd = p;
        char quote = 0;
        size_t q = p;
        for (; q < text.size(); ++q) {
            const char c = text[q];
            if (quote) {
                if (c == quote) quote = 0;
            } else if (c == '"' || c == '\'') {
                quote = c;
            } else if (c == '>') {
                break;
            }
        }
        if (q >= text.size()) return false;
        size_t r = q;
        while (r > nameStart && isSpace(text[r - 1])) --r;
        token->open = open;
        token->nameStart = nameStart;
        token->nameEnd = nameEnd;
        token->end = q + 1;
        token->closing = closing;
        token->selfClosing = r > nameStart && text[r - 1] == '/';
        return true;
    }
    return false;
}

bool prevTagToken(const std::string &text, size_t before, TagToken *token) {
    size_t searchEnd = std::min(before, text.size());
    while (searchEnd > 0) {
        const size_t gt = text.rfind('>', searchEnd - 1);
        if (gt == std::string::npos) return false;
        if (gt >= 2 && text.compare(gt - 2, 3, "-->") == 0) {
            const size_t open = text.rfind("<!--", gt - 3);
            if (open == std::string::npos || open == 0) return false;
            searchEnd = open;
            continue;
        }
        const size_t lt = text.rfind('<', gt);
        if (lt == std::string::npos) return false;
        bool closing = false;
        size_t p = lt + 1;
        if (p < gt && text[p] == '/') {
            closing = true;
            ++p;
        }
        const size_t nameStart = p;
        while (p < gt && isNameChar(text[p])) ++p;
        if (p == nameStart) {
            searchEnd = lt;
            continue;
        }
        const size_t nameEnd = p;
        char quote = 0;
        bool quotedGt = false;
        for (size_t k = p; k < gt; ++k) {
            const char c = text[k];
            if (quote) {
                if (c == quote) quote = 0;
            } else if (c == '"' || c == '\'') {
                quote = c;
            } else if (c == '>') {
                quotedGt = true;
                break;
            }
        }
        if (quotedGt) {
            searchEnd = lt;
            continue;
        }
        size_t r = gt;
        while (r > nameStart && isSpace(text[r - 1])) --r;
        token->open = lt;
        token->nameStart = nameStart;
        token->nameEnd = nameEnd;
        token->end = gt + 1;
        token->closing = closing;
        token->selfClosing = r > nameStart && text[r - 1] == '/';
        return true;
    }
    return false;
}

}  // namespace

bool linkedTagNames(const std::string &text, size_t position, TagNameRange *current,
                    TagNameRange *counterpart, size_t maxScan, bool html) {
    if (current) *current = TagNameRange{};
    if (counterpart) *counterpart = TagNameRange{};
    if (position >= text.size()) return false;

    // The tag around the caret: the nearest '<' before it, with no '>' between.
    const size_t lt = text.rfind('<', position);
    if (lt == std::string::npos) return false;
    const size_t gt = text.find('>', lt);
    if (gt != std::string::npos && gt < position) return false;

    TagToken token;
    if (!nextTagToken(text, lt, &token) || token.open != lt) return false;
    if (position < token.nameStart || position > token.nameEnd) return false;

    TagToken other;
    bool found = false;
    if (token.closing) {
        int depth = 1;
        size_t cursor = token.open;
        while (cursor > 0) {
            if (token.open - cursor > maxScan) break;
            TagToken previous;
            if (!prevTagToken(text, cursor, &previous)) break;
            if (previous.closing) {
                ++depth;
            } else if (!previous.selfClosing &&
                       !(html && isHtmlVoidElement(text.substr(previous.nameStart,
                                                               previous.nameEnd -
                                                                   previous.nameStart)))) {
                --depth;
                if (depth == 0) {
                    other = previous;
                    found = true;
                    break;
                }
            }
            cursor = previous.open;
        }
    } else {
        int depth = 1;
        size_t cursor = token.end;
        while (cursor < text.size()) {
            if (cursor - token.open > maxScan) break;
            TagToken next;
            if (!nextTagToken(text, cursor, &next)) break;
            if (next.closing) {
                --depth;
                if (depth == 0) {
                    other = next;
                    found = true;
                    break;
                }
            } else if (!next.selfClosing &&
                       !(html && isHtmlVoidElement(text.substr(next.nameStart,
                                                               next.nameEnd - next.nameStart)))) {
                ++depth;
            }
            cursor = next.end;
        }
    }
    if (!found) return false;
    if (current) {
        current->start = token.nameStart;
        current->end = token.nameEnd;
        current->valid = true;
    }
    if (counterpart) {
        counterpart->start = other.nameStart;
        counterpart->end = other.nameEnd;
        counterpart->valid = true;
    }
    return true;
}

}  // namespace nc
