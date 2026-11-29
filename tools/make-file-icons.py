"""Generates per-extension Windows .ico files from VS Code's Seti icon font.

Windows associations want an .ico with several sizes.  The codicon/seti PNG
assets are 16/32 px; here each glyph is rendered once at 256 px and packed as a
multi-size ICO (16..256), using the same theme colours as the explorer icons.

    python tools/make-file-icons.py
"""

import json
import os
import sys

from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
FONTS = os.path.join(ROOT, "assets", "fonts")
OUT = os.path.join(ROOT, "assets", "fileicons")
SIZES = (16, 24, 32, 48, 64, 128, 256)

# Extensions worth a Windows association.  Keep this list in sync with
# fileAssociations() in src/fileassociation.cpp.
EXTENSIONS = [
    "md", "markdown", "txt", "c", "h", "cpp", "cc", "cxx", "hpp", "hxx",
    "py", "js", "jsx", "ts", "tsx", "json", "html", "htm", "css", "scss",
    "less", "xml", "yml", "yaml", "sh", "ps1", "bat", "cmd", "rs", "go",
    "java", "cs", "php", "rb", "lua", "sql", "toml", "ini", "log",
    "svg", "png", "jpg", "jpeg", "gif", "ico", "pdf", "zip",
]


def hex_to_rgb(value, fallback=(204, 204, 204)):
    if not value or not value.startswith("#"):
        return fallback
    value = value[1:]
    if len(value) == 8:
        value = value[:6]
    if len(value) != 6:
        return fallback
    return tuple(int(value[i:i + 2], 16) for i in (0, 2, 4))


def render(font_path, codepoint, size, rgb):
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
    # Fill the square the way Seti file icons do in the explorer.
    limit = (size - 8) * supersample
    ratio = min(limit / ink.width, limit / ink.height)
    if ratio != 1.0:
        ink = ink.resize((max(1, round(ink.width * ratio)),
                          max(1, round(ink.height * ratio))), Image.LANCZOS)
    image = Image.new("RGBA", (work, work), (0, 0, 0, 0))
    image.alpha_composite(ink, ((work - ink.width) // 2, (work - ink.height) // 2))
    return image.resize((size, size), Image.LANCZOS)


def main():
    os.makedirs(OUT, exist_ok=True)
    for name in os.listdir(OUT):
        if name.endswith(".ico"):
            os.remove(os.path.join(OUT, name))

    font_path = os.path.join(FONTS, "seti.ttf")
    theme_path = os.path.join(FONTS, "vs-seti-icon-theme.json")
    if not os.path.exists(font_path) or not os.path.exists(theme_path):
        sys.exit("missing seti font/theme")
    with open(theme_path, encoding="utf-8") as handle:
        theme = json.load(handle)
    definitions = theme.get("iconDefinitions", {})
    by_extension = theme.get("fileExtensions", {})
    by_language = theme.get("languageIds", {})

    written = 0
    for extension in EXTENSIONS:
        definition_id = by_extension.get(extension) or by_language.get(extension) or "_default"
        definition = definitions.get(definition_id) or definitions.get("_default")
        if not definition or not definition.get("fontCharacter"):
            continue
        codepoint = int(definition["fontCharacter"].lstrip("\\/"), 16)
        rgb = hex_to_rgb(definition.get("fontColor"))
        image = render(font_path, codepoint, 256, rgb)
        path = os.path.join(OUT, extension + ".ico")
        image.save(path, format="ICO", sizes=[(s, s) for s in SIZES])
        written += 1

    # Generic file icon, used for unknown extensions.
    definition = definitions.get("_default")
    if definition and definition.get("fontCharacter"):
        codepoint = int(definition["fontCharacter"].lstrip("\\/"), 16)
        image = render(font_path, codepoint, 256, hex_to_rgb(definition.get("fontColor")))
        image.save(os.path.join(OUT, "default.ico"), format="ICO",
                   sizes=[(s, s) for s in SIZES])
        written += 1

    print(f"wrote {written} file icons to {OUT}")


if __name__ == "__main__":
    main()
