// deps: fileencoding.cpp
#include "lspmodel.hpp"
#include <cassert>
#include <cstdio>

int main() {
    std::string text = "a😀b\r\n中文\rthird\n";
    std::vector<nc::ModelChange> edits;
    assert(nc::planModelChanges(text, {{0, 1, 0, 3, "x"}, {1, 0, 1, 2, "test"},
                                    {2, 0, 2, 0, "1"}, {2, 0, 2, 0, "2"}}, edits));
    for (const auto &e : edits) text.replace(e.start, e.end - e.start, e.text);
    assert(text == "axb\r\ntest\r12third\n");
    assert(!nc::planModelChanges("😀", {{0, 0, 0, 1, ""}}, edits) && edits.empty());
    assert(!nc::planModelChanges(text, {{0, 0, 1, 2, ""}, {1, 1, 1, 2, ""}}, edits) && edits.empty());
    assert(!nc::planModelChanges(text, {{0, 1, 0, 4, ""}}, edits));
    assert(!nc::planModelChanges(text, {{10, 0, 10, 0, ""}}, edits));
    const auto levels = nc::modelFolds(8, {{4, 7}, {2, 4}, {0, 6}, {0, 5}, {5, 6}, {6, 9}});
    assert(levels.size() == 8 && levels[0].header && levels[0].depth == 0);
    assert(levels[2].header && levels[2].depth == 1 && levels[4].depth == 2 && !levels[4].header);
    assert(levels[5].header && levels[5].depth == 1 && levels[6].depth == 2 && levels[7].depth == 0);
    assert(nc::modelFolds(4, {{0, 9}, {1, 1}, {-1, 3}}).empty());
    std::puts("lspmodel: all checks passed");
}
