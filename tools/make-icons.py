"""Generates src/iconglyphs.inc from VS Code's codicon list.

NightCode no longer bakes PNG icons: src/icons.cpp rasterises assets/fonts/codicon.ttf
and seti.ttf at the requested pixel size. This script only writes the
name -> codepoint table (and the colour variant names the call sites use)
into src/iconglyphs.inc, so adding a codicon is still one table edit.

    python tools/make-icons.py
"""

import os

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "src", "iconglyphs.inc")

# UI chrome icons, with the codepoints VS Code's codicon.css assigns.
CODICONS = {

    "files": 0xEAF0,
    # SCM hover action (stage) and the Extensions generic row icon.
    "add": 0xEA60,
    "extensions-large": 0xEC48,
    # Timeline commit rows (gitTimelineProvider uses ThemeIcon('git-commit'),
    # codiconsLibrary.ts gitCommit 0xeafc) and the generic file fallback.
    "git-commit": 0xEAFC,
    "file": 0xEA7B,
    # Configure/Manage extension action in the list footer (extensionsIcons.ts:8,
    # Codicon.gear = 0xeaf8 in codiconsLibrary.ts).
    "gear": 0xEAF8,
    "folder": 0xEA83,
    "folder-opened": 0xEAF7,
    "search": 0xEA6D,
    # Settings search filter (codicon.filter, 0xEAF1 in codiconsLibrary.ts).
    "filter": 0xEAF1,
    "scm": 0xEA68,
    # Welcome page "Clone Repository" row uses the codicon's own name.
    "source-control": 0xEA68,
    "run": 0xEB2C,
    "settings": 0xEB51,
    # Activity bar: the Extensions container (codicon.css `codicon-extensions`).
    "extensions": 0xEAE6,
    "chevron-right": 0xEAB6,
    "chevron-down": 0xEAB4,
    "close": 0xEA76,
    # Pinned editor tabs (codiconsLibrary.ts:421 pinned 0xeba0, :440 pinned-dirty 0xebb2).
    "pinned": 0xEBA0,
    "pinned-dirty": 0xEBB2,
    # Find widget: preserve case toggle (codiconsLibrary.ts:299).
    "preserve-case": 0xEB2E,
    # Welcome page "Start" rows (gettingStartedContent.ts icons).
    "file-add": 0xEA7F,
    "go-to-file": 0xEA94,
    "remote": 0xEB3A,
    # Bottom panel tabs, title actions and the terminal find widget.
    "terminal": 0xEA85,
    "output": 0xEB9D,
    "debug-console": 0xEB9B,
    "warning": 0xEA6C,
    "error": 0xEA87,
    "info": 0xEA74,
    "plug": 0xEB2D,
    "plus": 0xEA60,
    # Explorer view title actions: codiconsLibrary.ts newFile 0xea7f, newFolder 0xea80.
    "new-file": 0xEA7F,
    "new-folder": 0xEA80,
    "split-horizontal": 0xEB56,
    "trash": 0xEA81,
    "clear-all": 0xEABF,
    "screen-full": 0xEB4C,
    "screen-normal": 0xEB4D,
    "more": 0xEA7C,
    "case-sensitive": 0xEAB1,
    "whole-word": 0xEB7E,
    "regex": 0xEB38,
    "replace": 0xEB3D,
    "replace-all": 0xEB3C,
    # Window controls. VS Code's own codicon names; tools/replace-vscode-logo.py and
    # the title bar both look these up by "caption-*", so the generator writes both
    # spellings from the same upstream glyph (chrome-close = 0xeab8 etc.).
    "caption-close": 0xEAB8,
    "caption-maximize": 0xEAB9,
    "caption-minimize": 0xEABA,
    "caption-restore": 0xEABB,
    "arrow-up": 0xEAA1,
    "arrow-down": 0xEA9A,
    "terminal-cmd": 0xEBC4,
    "terminal-powershell": 0xEBC7,
    "terminal-bash": 0xEBCA,
    # Copilot shell: activity bar, chat header, send button.
    "chat-sparkle": 0xEC4F,
    "copilot": 0xEC1E,
    "copilot-large": 0xEC3A,
    "send": 0xEC0F,
    "history": 0xEA82,
    # Chat message actions, composer and code-block toolbar.
    "copy": 0xEBCC,
    "attach": 0xEC34,
    "check": 0xEAB2,
    # Chat tool-row states (chatToolInvocationSubPart.ts:37-50): loading~spin is
    # the running icon, circle-slash the skipped one.
    "loading": 0xEABE,
    "circle-slash": 0xEAD0,
    "stop-circle": 0xEBA5,
    "refresh": 0xEB37,
    # Source Control Graph title actions and reference badges (scmHistory.ts /
    # historyProvider.ts use target, cloud and tag for the colored refs).
    "target": 0xEBF8,
    "cloud": 0xEBAA,
    "sparkle": 0xEC10,
    "thumbsup": 0xEB6C,
    "thumbsdown": 0xEB6B,
    "edit": 0xEA73,
    # Search view title actions and results rows (searchActionsTopBar.ts:91-206,
    # searchActionsRemoveReplace.ts:54-81) plus the SCM row actions
    # (scm.contribution.ts menus). Codepoints from codiconsLibrary.ts.
    "list-flat": 0xEB84,
    "list-tree": 0xEB86,
    "collapse-all": 0xEAC5,
    "expand-all": 0xEB95,
    "search-stop": 0xEB4E,
    "exclude": 0xEAE5,
    "discard": 0xEAE2,
    "compare-changes": 0xEAFD,
    "diff-multiple": 0xEC23,
    "git-branch": 0xEC6F,
    "tag": 0xEA66,
    "remove": 0xEB3B,
    "cloud-upload": 0xEAC3,
    "sync": 0xEA77,
    "repo": 0xEA62,
    # Title bar: navigation history and the layout control (1.104.0
    # codiconsLibrary.ts). layout-sidebar-left/right and *-off are what VS Code's
    # LayoutControl toggles swap between when the part is shown or hidden
    # (layoutActions.ts ToggleSidebarVisibilityAction appendMenuItems).
    "arrow-left": 0xEA9B,
    "arrow-right": 0xEA9C,
    "layout": 0xEBEB,
    "layout-menubar": 0xEBF6,
    "layout-activitybar-left": 0xEBEC,
    "layout-activitybar-right": 0xEBED,
    "layout-sidebar-left": 0xEBF3,
    "layout-sidebar-left-off": 0xEC02,
    "layout-sidebar-right": 0xEBF4,
    "layout-sidebar-right-off": 0xEC00,
    "layout-panel": 0xEBF2,
    "layout-panel-off": 0xEC01,
    "layout-statusbar": 0xEBF5,
    "layout-sidebar-left-dock": 0xEC4A,
    "layout-sidebar-right-dock": 0xEC4B,
    # "Customize Layout..." quick pick: the eye/eye-closed toggle buttons and the
    # check mark for single-choice rows (layoutActions.ts CreateToggleLayoutItem).
    "eye": 0xEA70,
    "eye-closed": 0xEAE7,
    "circle": 0xEABC,
    # Editor tabs and breadcrumbs.
    "symbol-file": 0xEB60,
    # Outline DocumentSymbol kinds (SymbolKinds.toIcon, languages.ts:1565-1604;
    # codepoints from codiconsLibrary.ts).
    "symbol-module": 0xEA8B,
    "symbol-namespace": 0xEA8B,
    "symbol-package": 0xEA8B,
    "symbol-class": 0xEB5B,
    "symbol-method": 0xEA8C,
    "symbol-property": 0xEB65,
    "symbol-field": 0xEB5F,
    "symbol-constructor": 0xEA8C,
    "symbol-enum": 0xEA95,
    "symbol-interface": 0xEB61,
    "symbol-function": 0xEA8C,
    "symbol-variable": 0xEA88,
    "symbol-constant": 0xEB5D,
    "symbol-string": 0xEB8D,
    "symbol-number": 0xEA90,
    "symbol-boolean": 0xEA8F,
    "symbol-array": 0xEA8A,
    "symbol-object": 0xEA8B,
    "symbol-key": 0xEA93,
    "symbol-null": 0xEA8F,
    "symbol-enum-member": 0xEB5E,
    "symbol-struct": 0xEA91,
    "symbol-event": 0xEA86,
    "symbol-operator": 0xEB64,
    "symbol-type-parameter": 0xEA92,
    "fold-down": 0xEAF3,
}

# The colour variants the old baked PNGs carried. VS Code draws chrome icons in
# the theme's icon colour; these names are still the call-site vocabulary.
CODICON_VARIANTS = {

    "normal": (133, 133, 133),
    "muted": (204, 204, 204),
    "active": (255, 255, 255),
    # Problems list severity colours: editorError/Warning/Info.foreground.
    "red": (241, 76, 76),
    "yellow": (204, 167, 0),
    "blue": (55, 148, 255),
    # Chat tool-row states: debugIcon.startForeground #89D185 is the success
    # check, errorForeground #F48771 the denied error
    # (chat.css:1957, baseColors.ts:21-23).
    "green": (137, 209, 133),
    "error": (244, 135, 113),
    # Outline symbol icons: suggestlist.cpp's symbol colours (symbolIcons.ts dark
    # registry values, also used by the suggest widget and symbol picker).
    "symbol-purple": (177, 128, 215),
    "symbol-blue": (117, 190, 255),
    "symbol-orange": (238, 157, 40),
}


def main():
    lines = []
    lines.append("// Generated by tools/make-icons.py from VS Code @vscode/codicons.")
    lines.append("// Included inside an anonymous namespace in src/icons.cpp.")
    lines.append("struct CodiconEntry { const char *name; unsigned codepoint; };")
    lines.append("static const CodiconEntry kCodiconTable[] = {")
    for name in sorted(CODICONS):
        lines.append('    {"%s", 0x%04Xu},' % (name, CODICONS[name]))
    lines.append("};")
    lines.append("")
    lines.append("// The colour variants the old baked PNGs carried.")
    lines.append("struct IconVariantEntry { const char *name; unsigned char r, g, b; };")
    lines.append("static const IconVariantEntry kIconVariants[] = {")
    for name, rgb in CODICON_VARIANTS.items():
        lines.append('    {"%s", %d, %d, %d},' % ((name,) + tuple(rgb)))
    lines.append("};")
    lines.append("")
    with open(OUT, "w", encoding="utf-8", newline="\n") as handle:
        handle.write("\n".join(lines))
    print("wrote %d codicons to %s" % (len(CODICONS), OUT))


if __name__ == "__main__":
    main()
