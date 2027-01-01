// Explorer EmptyView content: linked-text parsing, placeholders and the block
// order VS Code 1.148.0 produces (emptyView.ts + ext:git viewsWelcome).
#include <cstdio>
#include <string>
#include <vector>

#include "emptyview.hpp"

namespace {

int failures = 0;

void check(bool condition, const char *what) {
    if (!condition) {
        std::printf("FAIL %s\n", what);
        ++failures;
    }
}

}  // namespace

int main() {
    // parseLinkedText: plain text, link with and without a title, unbalanced brackets.
    {
        const auto nodes = nc::parseLinkedText(L"See [the docs](https://example.com) now");
        check(nodes.size() == 3, "three nodes around an inline link");
        check(!nodes[0].link && nodes[0].text == L"See ", "leading text is plain");
        check(nodes[1].link && nodes[1].text == L"the docs" && nodes[1].href == L"https://example.com",
              "the labelled link keeps its href");
        check(!nodes[2].link && nodes[2].text == L" now", "trailing text is plain");
    }
    {
        const auto nodes =
            nc::parseLinkedText(L"[Clone](command:git.clone 'Clone a repository')");
        check(nodes.size() == 1 && nodes[0].link, "a lone link is one node");
        check(nodes[0].href == L"command:git.clone", "the title is split from the href");
        check(nodes[0].title == L"Clone a repository", "the quoted title is parsed");
    }
    {
        const auto nodes = nc::parseLinkedText(L"open [broken (text");
        check(nodes.size() == 1 && !nodes[0].link && nodes[0].text == L"open [broken (text",
              "unbalanced brackets stay literal");
    }
    // expandPlaceholders replaces {0}/{1} once each.
    {
        const std::wstring text =
            nc::expandPlaceholders(L"A {0} B {1}", {L"[x](y)", L"z"});
        check(text == L"A [x](y) B z", "both placeholders expand");
    }
    // No editor open: noFolderHelp, then git clone + learn more + .NET.
    {
        auto items = nc::explorerEmptyWelcome(false, false);
        // core: paragraph, button; git: paragraph, button, paragraph; dotnet: paragraph, button
        check(items.size() == 7, "seven lines for the no-editor welcome");
        check(items[0].kind == nc::WelcomeItemKind::Paragraph &&
                  items[0].nodes.size() == 1 &&
                  items[0].nodes[0].text == L"You have not yet opened a folder.",
              "first line is the no-folder sentence");
        check(items[1].kind == nc::WelcomeItemKind::Button &&
                  items[1].label == L"Open Folder" &&
                  items[1].href == L"command:vscode.openFolder",
              "second line is the Open Folder button");
        check(items[2].kind == nc::WelcomeItemKind::Paragraph &&
                  items[2].nodes.size() == 1 &&
                  items[2].nodes[0].text == L"You can clone a repository locally.",
              "the clone sentence is its own paragraph");
        check(items[3].kind == nc::WelcomeItemKind::Button && items[3].label == L"Clone Repository",
              "Clone Repository is a button");
        check(items[4].kind == nc::WelcomeItemKind::Paragraph &&
                  items[4].nodes.size() == 3 && items[4].nodes[1].link &&
                  items[4].nodes[1].text == L"read our docs",
              "learn more paragraph keeps its inline link");
        check(items[5].kind == nc::WelcomeItemKind::Paragraph &&
                  items[5].nodes.size() == 3 && items[5].nodes[1].link &&
                  items[5].nodes[1].text ==
                      L"open a folder containing a .NET project or solution",
              "the .NET paragraph has its folder link");
        check(items[6].kind == nc::WelcomeItemKind::Button &&
                  items[6].label == L"Create .NET Project" &&
                  items[6].href == L"command:csdevkit.addNewProject",
              "Create .NET Project is the last button");
    }
    // Editors open (the welcome page counts): noFolderButEditorsHelp adds the
    // "add a folder" inline link on a third paragraph line.
    {
        auto items = nc::explorerEmptyWelcome(true, false);
        check(items.size() == 8, "editors open adds the keep-open sentence");
        check(items[2].kind == nc::WelcomeItemKind::Paragraph &&
                  items[2].nodes.size() == 3 && items[2].nodes[1].link &&
                  items[2].nodes[1].text == L"add a folder",
              "the long variant links to add a folder");
        check(items[1].label == L"Open Folder", "the button is still second");
    }
    // A repository open: the welcome content only has the core lines.
    {
        auto items = nc::explorerEmptyWelcome(true, true);
        check(items.size() == 3, "a repo suppresses the git/.NET blocks");
    }

    if (failures == 0) {
        std::printf("all emptyview tests passed\n");
        return 0;
    }
    std::printf("%d emptyview test(s) failed\n", failures);
    return 1;
}
