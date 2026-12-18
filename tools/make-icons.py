"""Rasterises VS Code's own icon fonts into PNGs.

DirectWrite does not enumerate fonts registered with AddFontMemResourceEx, so the
glyphs are rendered here, at build time, straight from the upstream fonts:

  * assets/fonts/codicon.ttf  (npm @vscode/codicons)      -> UI chrome icons
  * assets/fonts/seti.ttf     (extensions/theme-seti)     -> file type icons

Nothing is drawn by hand: every pixel comes from the upstream font, and the file
type list comes from VS Code's own vs-seti-icon-theme.json.

    python tools/make-icons.py
"""

import json
import os
import sys

from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONTS = os.path.join(ROOT, "assets", "fonts")
OUT = os.path.join(ROOT, "assets", "icons")
SIZES = (16, 32)

# UI chrome icons, with the codepoints VS Code's codicon.css assigns.
CODICONS = {
    "files": 0xEAF0,
    "folder": 0xEA83,
    "folder-opened": 0xEAF7,
    "search": 0xEA6D,
    # Settings search filter (codicon.filter, 0xEAF1 in codiconsLibrary.ts).
    "filter": 0xEAF1,
    "scm": 0xEA68,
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
    "fold-down": 0xEAF3,
}

# VS Code draws chrome icons in the foreground colour; the inactive state uses
# the activity bar's inactive foreground.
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
}


def hex_to_rgb(value, fallback=(204, 204, 204)):
    if not value or not value.startswith("#"):
        return fallback
    value = value[1:]
    if len(value) == 8:
        value = value[:6]
    if len(value) != 6:
        return fallback
    return tuple(int(value[i:i + 2], 16) for i in (0, 2, 4))


def render(font_path, codepoint, size, rgb, fit=False):
    """Renders one glyph centred in a square bitmap.

    Rendering happens at 4x and is downsampled with LANCZOS: the old direct
    16 px draw clipped glyphs whose ink is wider than the em box (replace,
    replace-all) and left 1 px staircase edges. Seti glyphs are designed much
    smaller than their em box, so `fit=True` scales the ink to the 16 px row
    the way VS Code's file icons fill theirs; codicon ink is kept at its
    designed size, only centred and clamped so nothing is cropped.
    """
    supersample = 4
    work = size * supersample
    font = ImageFont.truetype(font_path, work)
    canvas = Image.new("RGBA", (work * 2, work * 2), (0, 0, 0, 0))
    draw = ImageDraw.Draw(canvas)
    draw.text((work, work), chr(codepoint), font=font, fill=rgb + (255,))
    alpha = canvas.getchannel("A")
    bbox = alpha.getbbox()
    if not bbox:
        return Image.new("RGBA", (size, size), (0, 0, 0, 0))

    ink = canvas.crop(bbox)
    limit = (size - 2) * supersample
    if fit:
        ratio = min(limit / ink.width, limit / ink.height)
    else:
        ratio = min(1.0, limit / ink.width, limit / ink.height)
    if ratio != 1.0:
        ink = ink.resize((max(1, round(ink.width * ratio)), max(1, round(ink.height * ratio))),
                         Image.LANCZOS)

    image = Image.new("RGBA", (work, work), (0, 0, 0, 0))
    image.alpha_composite(ink, ((work - ink.width) // 2, (work - ink.height) // 2))
    return image.resize((size, size), Image.LANCZOS)


def main():
    os.makedirs(OUT, exist_ok=True)
    for name in os.listdir(OUT):
        if name.endswith(".png"):
            os.remove(os.path.join(OUT, name))

    codicon_font = os.path.join(FONTS, "codicon.ttf")
    seti_font = os.path.join(FONTS, "seti.ttf")
    for path in (codicon_font, seti_font):
        if not os.path.exists(path):
            sys.exit("missing font: " + path)

    written = 0

    # UI chrome.
    for name, codepoint in CODICONS.items():
        for variant, rgb in CODICON_VARIANTS.items():
            for size in SIZES:
                image = render(codicon_font, codepoint, size, rgb)
                image.save(os.path.join(OUT, f"{name}-{variant}-{size}.png"))
                written += 1

    # The Extensions view draws each row's icon at 42 px (extensionsWidgets.css:7-9)
    # and the generic fallback for an extension without an icon is
    # Codicon.extensionsLarge (extensionsIcons.ts:10, 0xEC48). 42 px is not in
    # SIZES, so render that one codicon at the size the row actually uses.
    for variant, rgb in CODICON_VARIANTS.items():
        image = render(codicon_font, 0xEC48, 42, rgb)
        image.save(os.path.join(OUT, f"extensions-large-{variant}-42.png"))
        written += 1

    # File types: take the mapping straight out of VS Code's theme file.
    theme_path = os.path.join(FONTS, "vs-seti-icon-theme.json")
    with open(theme_path, encoding="utf-8") as handle:
        theme = json.load(handle)

    definitions = theme.get("iconDefinitions", {})
    wanted = set()

    for mapping in ("fileExtensions", "fileNames", "languageIds"):
        for definition_id in theme.get(mapping, {}).values():
            wanted.add(definition_id)
    wanted.update({"file", "folder", "folderExpanded", "_default"})

    for definition_id in sorted(wanted):
        definition = definitions.get(definition_id)
        if not definition:
            continue
        character = definition.get("fontCharacter")
        if not character:
            continue
        codepoint = int(character.lstrip("\\/"), 16)
        rgb = hex_to_rgb(definition.get("fontColor"))
        for size in SIZES:
            image = render(seti_font, codepoint, size, rgb, fit=True)
            image.save(os.path.join(OUT, f"seti-{definition_id}-normal-{size}.png"))
            written += 1

    print(f"wrote {written} icons to {OUT}")


if __name__ == "__main__":
    main()
