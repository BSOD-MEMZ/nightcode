#!/usr/bin/env python3
"""Replace the VS Code badge in VS Code's Windows file-type icons with NightCode.

The source icons are Microsoft VS Code's resources/win32/*.ico (MIT).  Their
16..128 px frames are bottom-up 32 bpp DIBs; the 256 px frame is a PNG.  This
script decodes each frame in the correct orientation, masks the blue VS Code
badge in the bottom-right corner, overlays the matching NightCode PNG, and
rebuilds the ICO without changing frames smaller than 64 px.

Usage:  python tools/replace-vscode-logo.py
"""

from __future__ import annotations

import io
import os
import struct
import sys
from dataclasses import dataclass

from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC_DIR = os.path.join(ROOT, "assets", "fileicons", "vscode")
DST_DIR = os.path.join(ROOT, "assets", "fileicons", "nightcode")
LOGOS = {
    64: os.path.join(ROOT, "16.png"),
    96: os.path.join(ROOT, "32.png"),
    128: os.path.join(ROOT, "32.png"),
    256: os.path.join(ROOT, "48.png"),
}


@dataclass
class Frame:
    width: int
    height: int
    image: Image.Image | None  # None for untouched raw frames
    raw: bytes
    png: bool


def decode_dib(data: bytes) -> Image.Image:
    header = struct.unpack_from("<IiiHHIIiiII", data, 0)
    width, height = header[1], abs(header[2]) // 2
    top_down = header[2] < 0
    bit_count = header[4]
    if bit_count != 32:
        raise ValueError(f"unsupported DIB bit count {bit_count}")
    xor = data[40 : 40 + width * height * 4]
    image = Image.frombytes("RGBA", (width, height), xor, "raw", "BGRA")
    if not top_down:
        image = image.transpose(Image.Transpose.FLIP_TOP_BOTTOM)

    mask_offset = 40 + width * height * 4
    mask_stride = ((width + 31) // 32) * 4
    mask = data[mask_offset : mask_offset + mask_stride * height]
    pixels = image.load()
    for y in range(height):
        source_y = y if top_down else height - 1 - y
        for x in range(width):
            bit = (mask[source_y * mask_stride + x // 8] >> (7 - (x % 8))) & 1
            r, g, b, a = pixels[x, y]
            if bit:
                a = 0
            elif a == 0:
                a = 255
            pixels[x, y] = (r, g, b, a)
    return image


def encode_dib(image: Image.Image) -> bytes:
    width, height = image.size
    pixels = image.load()
    header = struct.pack(
        "<IiiHHIIiiII", 40, width, height * 2, 1, 32, 0, width * height * 4, 0, 0, 0, 0
    )
    rows = []
    for y in range(height - 1, -1, -1):  # BMP DIB is bottom-up
        row = bytearray()
        for x in range(width):
            r, g, b, a = pixels[x, y]
            row += bytes((b, g, r, a))
        rows.append(bytes(row))
    xor = b"".join(rows)
    mask_stride = ((width + 31) // 32) * 4
    mask = bytearray(mask_stride * height)
    for y in range(height):
        source_y = height - 1 - y
        for x in range(width):
            if pixels[x, y][3] < 128:
                mask[source_y * mask_stride + x // 8] |= 1 << (7 - (x % 8))
    return header + xor + bytes(mask)


def read_frames(path: str) -> list[Frame]:
    data = open(path, "rb").read()
    count = struct.unpack_from("<H", data, 4)[0]
    frames: list[Frame] = []
    for index in range(count):
        w, h, _colors, _reserved, _planes, _bits, size, offset = struct.unpack_from(
            "<BBBBHHII", data, 6 + index * 16
        )
        real_w, real_h = (w or 256), (h or 256)
        raw = data[offset : offset + size]
        if raw.startswith(b"\x89PNG\r\n\x1a\n"):
            frames.append(Frame(real_w, real_h, Image.open(io.BytesIO(raw)).convert("RGBA"), raw, True))
        elif real_w < 64:
            # Frames below 64 px have no VS Code badge; keep their original DIB
            # bytes untouched instead of re-encoding them.
            frames.append(Frame(real_w, real_h, None, raw, False))
        else:
            try:
                image = decode_dib(raw)
            except Exception as error:
                raise RuntimeError(f"{path}: {real_w}x{real_h}: {error}") from error
            frames.append(Frame(real_w, real_h, image, raw, False))
    return frames


def blue_components(image: Image.Image) -> list[tuple[int, int, int, int, int]]:
    """Return (area, left, top, right, bottom) for blue connected components."""
    width, height = image.size
    mask: set[tuple[int, int]] = set()
    for y in range(height):
        for x in range(width):
            r, g, b, a = image.getpixel((x, y))
            if a > 40 and b > 120 and b > r + 25 and b > g + 10 and g > 60:
                mask.add((x, y))
    components: list[tuple[int, int, int, int, int]] = []
    while mask:
        start = mask.pop()
        queue = [start]
        xs: list[int] = []
        ys: list[int] = []
        while queue:
            x, y = queue.pop()
            xs.append(x)
            ys.append(y)
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                point = (x + dx, y + dy)
                if point in mask:
                    mask.remove(point)
                    queue.append(point)
        components.append((len(xs), min(xs), min(ys), max(xs), max(ys)))
    return components


def badge_box(image: Image.Image) -> tuple[int, int, int, int] | None:
    components = blue_components(image)
    if not components:
        return None
    # The language glyph is normally centred; the VS Code badge is the blue
    # component closest to the bottom-right corner.
    best = max(components, key=lambda c: c[3] + c[4])
    if best[0] < 20:
        return None
    return best[1], best[2], best[3], best[4]


def replace_badge(image: Image.Image, source: str) -> Image.Image:
    box = badge_box(image)
    if box is None:
        return image
    left, top, right, bottom = box
    out = image.copy()
    pixels = out.load()
    for y in range(max(0, top - 2), min(out.height, bottom + 3)):
        for x in range(max(0, left - 2), min(out.width, right + 3)):
            r, g, b, a = pixels[x, y]
            if a > 20 and b > 100 and b > r + 15 and b > g + 5:
                pixels[x, y] = (246, 247, 248, 255)

    logo = Image.open(source).convert("RGBA")
    logo = logo.crop(logo.getbbox())
    center_x = (left + right + 1) // 2
    center_y = (top + bottom + 1) // 2
    target = max(right - left + 1, bottom - top + 1) + 4
    # Keep the new mark inside the page, not over its border.
    limit = 2 * min(center_x - 2, center_y - 2, out.width - 2 - center_x,
                    out.height - 2 - center_y)
    target = max(8, min(target, limit))
    ratio = min(target / logo.width, target / logo.height)
    new_w = max(1, int(logo.width * ratio))
    new_h = max(1, int(logo.height * ratio))
    logo = logo.resize((new_w, new_h), Image.LANCZOS)
    out.alpha_composite(logo, (center_x - new_w // 2, center_y - new_h // 2))
    return out


def write_ico(path: str, frames: list[Frame]) -> None:
    entries = []
    payload = bytearray()
    offset = 6 + 16 * len(frames)
    for frame in frames:
        if frame.image is None:
            data = frame.raw
        elif frame.png:
            buffer = io.BytesIO()
            frame.image.save(buffer, format="PNG", optimize=True)
            data = buffer.getvalue()
        else:
            data = encode_dib(frame.image)
        payload += data
        entries.append((frame.width, frame.height, len(data), offset))
        offset += len(data)

    out = bytearray(struct.pack("<HHH", 0, 1, len(frames)))
    for width, height, size, data_offset in entries:
        out += struct.pack(
            "<BBBBHHII", width & 0xFF, height & 0xFF, 0, 0, 1, 32, size, data_offset
        )
    out += payload
    open(path, "wb").write(out)


def main() -> int:
    os.makedirs(DST_DIR, exist_ok=True)
    names = sorted(name for name in os.listdir(SRC_DIR) if name.lower().endswith(".ico"))
    for name in names:
        source_path = os.path.join(SRC_DIR, name)
        frames = read_frames(source_path)
        changed = 0
        for frame in frames:
            if frame.width < 64 or frame.image is None:
                continue
            # Pick the supplied NightCode asset by frame size.
            if frame.width < 80:
                logo = LOGOS[64]
            elif frame.width < 200:
                logo = LOGOS[96]
            else:
                logo = LOGOS[256]
            replaced = replace_badge(frame.image, logo)
            if replaced is not frame.image:
                frame.image = replaced
                changed += 1
        write_ico(os.path.join(DST_DIR, name), frames)
        print(f"{name}: {changed} frame(s) updated")
    return 0


if __name__ == "__main__":
    sys.exit(main())
