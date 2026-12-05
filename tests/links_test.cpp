// Standalone check for the editor link scanner (VS Code linkComputer.ts plus the
// HTML/Markdown document links the editor underlines).
// deps: htmlpath.cpp
#include <cstdio>
#include <string>
#include <vector>

#include "links.hpp"

int main() {
    int failures = 0;
    auto check = [&](bool condition, const char *what) {
        if (!condition) {
            std::printf("FAIL %s\n", what);
            ++failures;
        }
    };
    auto urls = [](const std::string &line) { return nc::computeUrlLinks(line); };

    {
        const auto links = urls("see https://example.com/x for details");
        check(links.size() == 1, "one https link");
        if (links.size() == 1) {
            check(links[0].target == "https://example.com/x", "https target");
            check(links[0].start == 4 && links[0].end == 25, "https range");
        }
    }
    check(urls("no link here").empty(), "plain text has no links");
    check(urls("ftp://example.com").empty(), "ftp is not a link");
    {
        const auto links = urls("open http://a.example/b.");
        check(links.size() == 1 && links[0].target == "http://a.example/b",
              "trailing '.' is not part of the link");
    }
    {
        const auto links = urls("(https://example.com/a)");
        check(links.size() == 1 && links[0].target == "https://example.com/a",
              "closing paren is not part of the link");
    }
    {
        const auto links = urls("\"https://example.com/q?x=1&y=2\"");
        check(links.size() == 1 && links[0].target == "https://example.com/q?x=1&y=2",
              "quotes terminate the link");
    }
    {
        const auto links = urls("file:///C:/temp/a.txt");
        check(links.size() == 1 && links[0].target == "file:///C:/temp/a.txt", "file URL");
    }
    {
        const auto links = urls("HTTPS://EXAMPLE.COM/A");
        check(links.size() == 1 && links[0].target == "HTTPS://EXAMPLE.COM/A",
              "scheme match is case-insensitive");
    }
    {
        const auto links = urls("two https://a.example and https://b.example");
        check(links.size() == 2, "two links on one line");
    }

    // HTML attribute paths.
    {
        const auto links = nc::computeHtmlLinks("<img src=\"icon.png\" alt=\"i\">");
        check(links.size() == 1, "img src is a document link");
        if (links.size() == 1) {
            check(links[0].target == "icon.png", "src value is the target");
            check(links[0].start == 10 && links[0].end == 18, "src value range");
        }
    }
    {
        const auto links = nc::computeHtmlLinks("<a href='docs/a.md'>x</a>");
        check(links.size() == 1 && links[0].target == "docs/a.md", "single-quoted href");
    }
    check(nc::computeHtmlLinks("<a href=\"https://example.com\">").empty(),
          "absolute URLs are left to the URL scanner");
    check(nc::computeHtmlLinks("<a href=\"#top\">").empty(), "fragment is not a file link");
    check(nc::computeHtmlLinks("<div class=\"a\">").empty(), "class is not a document link");
    check(nc::computeHtmlLinks("<img src=\"data:image/png;base64,AA\">").empty(),
          "data URI is not a document link");
    {
        const auto links = nc::computeHtmlLinks("<video src=\"a.mp4\" poster=\"p.png\"></video>");
        check(links.size() == 2, "src and poster are both links");
    }

    // Markdown inline links.
    {
        const auto links = nc::computeMarkdownLinks("see [docs](docs/a.md) now");
        check(links.size() == 1 && links[0].target == "docs/a.md", "markdown link target");
    }
    {
        const auto links = nc::computeMarkdownLinks("[x](<docs/a b.md>)");
        check(links.size() == 1 && links[0].target == "docs/a b.md", "angle-bracket target");
    }
    check(nc::computeMarkdownLinks("plain text").empty(), "no markdown link");

    if (failures == 0) {
        std::printf("links: all checks passed\n");
        return 0;
    }
    std::printf("links: %d check(s) failed\n", failures);
    return 1;
}
