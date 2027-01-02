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

    // Verify bundled Default Light+ theme loads with expected light palette.
    {
        nc::Theme light;
        std::string error;
        const bool ok = light.loadFromFile("themes/light_plus.json", &error);
        const bool nameOk = light.name == "Default Light+";
        const bool bgOk = nc::toHex(light.editorBackground) == "#FFFFFF";
        const bool kwOk = nc::toHex(light.token(nc::TokenRole::Keyword).foreground) == "#0000FF";
        const bool strOk = nc::toHex(light.token(nc::TokenRole::String).foreground) == "#A31515";
        const bool cmtOk = nc::toHex(light.token(nc::TokenRole::Comment).foreground) == "#008000";
        if (!ok || !nameOk || !bgOk || !kwOk || !strOk || !cmtOk) {
            std::printf("FAIL light_plus ok=%d err=%s name=%s bg=%s kw=%s str=%s cmt=%s\n",
                        ok ? 1 : 0, error.c_str(), light.name.c_str(),
                        nc::toHex(light.editorBackground).c_str(),
                        nc::toHex(light.token(nc::TokenRole::Keyword).foreground).c_str(),
                        nc::toHex(light.token(nc::TokenRole::String).foreground).c_str(),
                        nc::toHex(light.token(nc::TokenRole::Comment).foreground).c_str());
            return 1;
        }
        // Search Editor match colour: default transparent(editor.findMatchHighlight, .66).
        if (nc::toHex(light.searchEditorFindMatch) != "#EA5C0038") {
            std::printf("FAIL searchEditor.findMatchBackground=%s\n",
                        nc::toHex(light.searchEditorFindMatch).c_str());
            return 1;
        }
        std::printf("ok   light_plus theme verified\n");
    }
    return 0;
}
