// Standalone check for the HTML/XML tag-completion rules.
#include <algorithm>
#include <cstdio>
#include <string>

#include "autotag.hpp"

int main() {
    int failures = 0;
    auto check = [&](bool condition, const char *what) {
        if (!condition) {
            std::printf("FAIL %s\n", what);
            ++failures;
        }
    };
    auto close = [](const char *text, nc::LanguageId language = nc::LanguageId::Html) {
        return nc::closingTagFor(text, language);
    };

    check(close("<div>") == "</div>", "plain opening tag");
    check(close("<div class=\"box\">") == "</div>", "tag with attributes");
    check(close("<div title=\"a > b\">") == "</div>", "'>' inside a quoted attribute");
    check(close("<DIV>") == "</DIV>", "case preserved");
    check(close("<my-element>") == "</my-element>", "custom element");
    check(close("<div >") == "</div>", "space before the closing '>'");
    check(close("<div") .empty(), "no '>' yet");
    check(close("</div>").empty(), "closing tag does not close");
    check(close("<div/>").empty(), "self-closing tag");
    check(close("<img src=\"a.png\" />").empty(), "self-closing with attributes");
    check(close("<!-- comment -->").empty(), "comment");
    check(close("<!DOCTYPE html>").empty(), "doctype");
    check(close("<?xml version=\"1.0\"?>").empty(), "processing instruction");
    check(close("1 < 2 >").empty(), "comparison text is not a tag");
    check(close("<br>").empty(), "HTML void element");
    check(close("<br>", nc::LanguageId::Xml) == "</br>", "XML has no void elements");
    check(close("<div>", nc::LanguageId::Cpp).empty(), "only HTML/XML close tags");

    std::string prefix;
    check(nc::htmlTagContext("<", &prefix) && prefix.empty(), "context right after '<'");
    check(nc::htmlTagContext("<di", &prefix) && prefix == "di", "context in tag name");
    check(!nc::htmlTagContext("<div ", &prefix), "attribute position is not a tag name");
    check(!nc::htmlTagContext("</di", &prefix), "closing tag context");
    check(!nc::htmlTagContext("<!do", &prefix), "declaration context");
    check(!nc::htmlTagContext("<div>text", &prefix), "after a closed tag");
    check(!nc::htmlTagContext("plain text", &prefix), "plain text");

    const std::string document =
        "<root><item id=\"1\"><name>x</name></item><item></item></root>";
    const auto tags = nc::documentTags(document);
    check(tags.size() == 3, "document tag list is deduplicated");
    check(tags.size() >= 1 && tags[0] == "root", "document tags preserve first-seen order");

    // Attribute/value context.
    nc::TagContext ctx = nc::tagContextAt("<di");
    check(ctx.kind == nc::TagContextKind::TagName && ctx.prefix == "di", "tag-name context");
    ctx = nc::tagContextAt("<div ");
    check(ctx.kind == nc::TagContextKind::Attribute && ctx.prefix.empty(), "attribute start");
    ctx = nc::tagContextAt("<div cl");
    check(ctx.kind == nc::TagContextKind::Attribute && ctx.prefix == "cl" &&
              ctx.tag == "div",
          "attribute prefix");
    ctx = nc::tagContextAt("<input type=\"te");
    check(ctx.kind == nc::TagContextKind::AttributeValue && ctx.attribute == "type" &&
              ctx.prefix == "te" && ctx.quote == '"',
          "quoted attribute value");
    ctx = nc::tagContextAt("<input type=te");
    check(ctx.kind == nc::TagContextKind::AttributeValue && ctx.quote == 0 &&
              ctx.prefix == "te",
          "unquoted attribute value");
    ctx = nc::tagContextAt("<div class=\"x\">");
    check(ctx.kind == nc::TagContextKind::None, "after a closed tag");

    const auto inputAttrs = nc::htmlAttributes("input");
    check(std::find(inputAttrs.begin(), inputAttrs.end(), std::string("placeholder")) !=
              inputAttrs.end(),
          "input attributes include placeholder");
    check(std::find(inputAttrs.begin(), inputAttrs.end(), std::string("class")) !=
              inputAttrs.end(),
          "global attributes are merged");

    const auto types = nc::attributeValues("input", "type");
    check(std::find(types.begin(), types.end(), std::string("checkbox")) != types.end(),
          "input type values");
    check(nc::attributeValues("div", "class").empty(), "no enumerated values for class");

    const auto attrs = nc::documentAttributes("<a href=\"x\" data-id='1' disabled>");
    check(attrs.size() == 3 && attrs[0] == "href" && attrs[1] == "data-id" &&
              attrs[2] == "disabled",
          "document attribute scan");

    const auto open = nc::openTags("<div><span><br></span>", nc::LanguageId::Html);
    check(open.size() == 1 && open[0] == "div", "open tag stack after a close");
    const auto openXml = nc::openTags("<div><br>", nc::LanguageId::Xml);
    check(openXml.size() == 2 && openXml[0] == "br", "XML keeps void-looking tags open");
    check(nc::openTags("<div><img src=\"x\">", nc::LanguageId::Html).size() == 1,
          "void elements do not join the stack");

    check(nc::isHtmlVoidElement("BR") && !nc::isHtmlVoidElement("div"), "void element lookup");
    check(nc::htmlTags().size() > 100, "HTML element list is present");

    if (failures == 0) {
        std::printf("autotag: all checks passed\n");
        return 0;
    }
    std::printf("autotag: %d check(s) failed\n", failures);
    return 1;
}
