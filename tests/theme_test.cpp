// Standalone check for the theme pipeline: verifies that a VS Code theme JSON
// actually produces distinct token colours.
#include <cstdio>
#include <string>

#include "theme.hpp"

int main(int argc, char **argv) {
    nc::Theme theme;
    std::printf("defaults:\n");
    for (int role = 0; role < static_cast<int>(nc::TokenRole::Count); ++role) {
        const nc::TokenStyle &t = theme.tokens[static_cast<size_t>(role)];
        std::printf("  role[%2d] fg=%s\n", role, nc::toHex(t.foreground).c_str());
    }

    if (argc > 1) {
        std::string error;
        bool ok = theme.loadFromFile(argv[1], &error);
        std::printf("load ok=%d error=%s name=%s\n", ok ? 1 : 0, error.c_str(),
                    theme.name.c_str());
        for (int role = 0; role < static_cast<int>(nc::TokenRole::Count); ++role) {
            const nc::TokenStyle &t = theme.tokens[static_cast<size_t>(role)];
            std::printf("  role[%2d] fg=%s\n", role, nc::toHex(t.foreground).c_str());
        }
    }

    // Scope mapping sanity check.
    const char *scopes[] = {"keyword.control", "entity.name.function", "string.quoted",
                            "comment.line", "variable.parameter", "constant.numeric"};
    for (const char *s : scopes) {
        std::printf("scope %-24s -> role %d\n", s, static_cast<int>(nc::roleFromScope(s)));
    }
    return 0;
}
