// Standalone check for the HTML path-completion rules (vscode-html-languageservice
// services/pathCompletion.ts + languageFacts/dataManager.ts).
#include <cstdio>
#include <string>
#include <vector>

#include "htmlpath.hpp"

int main() {
    int failures = 0;
    auto check = [&](bool condition, const char *what) {
        if (!condition) {
            std::printf("FAIL %s\n", what);
            ++failures;
        }
    };

    // isPathAttribute: src/href anywhere, plus the tag table.
    check(nc::isPathAttribute("img", "src"), "img src");
    check(nc::isPathAttribute("a", "href"), "a href");
    check(nc::isPathAttribute("div", "href"), "href on any element");
    check(nc::isPathAttribute("div", "SRC"), "attribute names are case-insensitive");
    check(nc::isPathAttribute("video", "poster"), "video poster");
    check(nc::isPathAttribute("object", "data"), "object data");
    check(!nc::isPathAttribute("img", "alt"), "img alt is not a path");
    check(!nc::isPathAttribute("div", "class"), "class is not a path");
    check(!nc::isPathAttribute("input", "value"), "input value is not a path");

    // isCompletablePath.
    check(nc::isCompletablePath("images/"), "relative path completes");
    check(nc::isCompletablePath("../icons/i"), "parent-relative path completes");
    check(!nc::isCompletablePath("https://example.com/a"), "https is not completed");
    check(!nc::isCompletablePath("http://example.com"), "http is not completed");
    check(!nc::isCompletablePath("//cdn.example.com/a.png"), "protocol-relative is not completed");

    // Directory / file-name split.
    check(nc::pathDirectoryPart("images/ic") == "images/", "directory part keeps the slash");
    check(nc::pathFileNamePart("images/ic") == "ic", "file part after the slash");
    check(nc::pathDirectoryPart("ic").empty(), "no directory before the first slash");
    check(nc::pathFileNamePart("ic") == "ic", "file part without a slash");
    check(nc::pathDirectoryPart("a/b/") == "a/b/", "trailing slash is the directory");
    check(nc::pathFileNamePart("a/b/").empty(), "empty file part after a trailing slash");
    check(nc::pathDirectoryPart("../x") == "../", "parent reference directory");

    // Extension priority.
    const auto images = nc::pathExtensionPriority("img", "src", "");
    check(!images.empty() && images[0] == ".png", "img src prefers images");
    check(nc::hasExtension("icon.PNG", images), "extension match is case-insensitive");
    check(!nc::hasExtension("icon.css", images), "css is not an image");
    const auto scripts = nc::pathExtensionPriority("script", "src", "");
    check(!scripts.empty() && scripts[0] == ".js", "script src prefers js");
    const auto styles = nc::pathExtensionPriority("link", "href", "stylesheet");
    check(!styles.empty() && styles[0] == ".css", "link rel=stylesheet prefers css");
    const auto quoted = nc::pathExtensionPriority("link", "href", "\"stylesheet\"");
    check(!quoted.empty() && quoted[0] == ".css", "quoted rel value is unwrapped");
    check(nc::pathExtensionPriority("a", "href", "").empty(), "a href has no priority");

    if (failures == 0) {
        std::printf("htmlpath: all checks passed\n");
        return 0;
    }
    std::printf("htmlpath: %d check(s) failed\n", failures);
    return 1;
}
