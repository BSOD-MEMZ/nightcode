// Standalone check for the Emmet subset (src/emmet.cpp).
#include <cstdio>
#include <string>

#include "emmet.hpp"

int main() {
    int failures = 0;
    auto check = [&](bool condition, const char *what) {
        if (!condition) {
            std::printf("FAIL %s\n", what);
            ++failures;
        }
    };
    auto expand = [](const char *abbreviation, const char *indent = "") {
        return nc::expandEmmet(abbreviation, indent, 4, true);
    };

    {
        const nc::EmmetExpansion e = expand("div");
        check(e.ok && e.text == "<div></div>", "div expands");
        check(e.caret == 5, "div caret inside the element");
    }
    {
        const nc::EmmetExpansion e = expand("div.card#main");
        check(e.ok && e.text == "<div id=\"main\" class=\"card\"></div>",
              "id and class");
        check(e.caret == e.text.size() - 6, "caret before </div>");
    }
    {
        const nc::EmmetExpansion e = expand("ul>li*3");
        check(e.ok &&
                  e.text ==
                      "<ul>\n    <li></li>\n    <li></li>\n    <li></li>\n</ul>",
              "nested list repeats");
        check(e.caret == e.text.rfind("</li>"), "caret inside the last item");
    }
    {
        const nc::EmmetExpansion e = expand("div>p+span");
        check(e.ok && e.text == "<div>\n    <p></p>\n    <span></span>\n</div>",
              "sibling operator");
    }
    {
        const nc::EmmetExpansion e = expand("a[href=\"/x\"]");
        check(e.ok && e.text == "<a href=\"/x\"></a>", "attribute value");
    }
    {
        const nc::EmmetExpansion e = expand("a");
        check(e.ok && e.text == "<a href=\"\"></a>", "anchor default href");
    }
    {
        const nc::EmmetExpansion e = expand("img");
        check(e.ok && e.text == "<img src=\"\" alt=\"\">", "img defaults, void tag");
        check(e.caret == e.text.size(), "void tag caret at the end");
    }
    {
        const nc::EmmetExpansion e = expand("input");
        check(e.ok && e.text == "<input type=\"text\">", "input default type");
    }
    {
        const nc::EmmetExpansion e = expand("p{hello}");
        check(e.ok && e.text == "<p>hello</p>", "text content");
        check(e.caret == e.text.size(), "text caret at the end");
    }
    {
        const nc::EmmetExpansion e = expand("div", "  ");
        check(e.ok && e.text == "<div></div>", "base indent does not touch one line");
    }
    {
        const nc::EmmetExpansion e = expand("div>p", "  ");
        check(e.ok && e.text == "<div>\n      <p></p>\n  </div>",
              "nested lines use the base indent");
    }
    {
        const nc::EmmetExpansion e = expand("!");
        check(e.ok && e.text.find("<!DOCTYPE html>") == 0, "boilerplate starts with doctype");
        check(e.text.find("<html lang=\"en\">") != std::string::npos, "boilerplate html tag");
        check(e.caret < e.text.size() && e.text.find("<body>") < e.caret,
              "boilerplate caret inside body");
    }
    check(!expand("").ok, "empty abbreviation is rejected");
    check(!expand(">>>").ok, "operators without items are rejected");
    check(!expand("div>").ok, "trailing operator is rejected");
    check(nc::looksLikeEmmetAbbreviation("div"), "looksLike: div");
    check(nc::looksLikeEmmetAbbreviation(".card"), "looksLike: .card");
    check(!nc::looksLikeEmmetAbbreviation("123"), "looksLike: digits are not an abbreviation");
    check(!nc::looksLikeEmmetAbbreviation("a b"), "looksLike: spaces are not an abbreviation");

    if (failures == 0) {
        std::printf("emmet: all checks passed\n");
        return 0;
    }
    std::printf("emmet: %d check(s) failed\n", failures);
    return 1;
}
