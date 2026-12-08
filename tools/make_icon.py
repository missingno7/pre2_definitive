#!/usr/bin/env python3
"""Writes every icon file of Prehistorik 2 Definitive from the logical pixel grid.

A development-time tool (Python 3 + Pillow); the build never runs it. The generated
files are committed, so nobody needs Python to build the program.

    python tools/make_icon.py                     # regenerate everything from tools/icon_grid.png
    python tools/make_icon.py --extract icon.png  # (re)create tools/icon_grid.png from the
                                                  # artist's 512x512 picture first

The master, tools/icon_grid.png, is the head as 19x16 logical pixels (transparent where
the head has no pixel). Every output is made from it by nearest-neighbour scaling on a
transparent square canvas, so the pixels stay crisp; nothing is resampled or blurred.
The head has a white outline 9/26 of a logical pixel wide (as in the artist's picture),
added as a binary round dilation of the scaled head, in whole output pixels; it is left
out where it would be less than one pixel.

Files written:
    cmake/pre2.ico                                    Windows (16..256, see ICO_SIZES)
    src/platform/icon_data.hpp                        window icon compiled into the program
    docs/release/pre2_definitive.png                  256x256, shipped in the Linux package
    android/app/src/main/res/mipmap-*/ic_launcher.png launcher icons (8 % margin each side)
"""
import argparse
import os
import struct
import sys
import zlib

import numpy as np
from PIL import Image

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
MASTER = os.path.join(ROOT, "tools", "icon_grid.png")
ICO_SIZES = (16, 20, 24, 32, 40, 48, 64, 128, 256)
ANDROID = (("mdpi", 48), ("hdpi", 72), ("xhdpi", 96), ("xxhdpi", 144), ("xxxhdpi", 192))
ANDROID_MARGIN = 0.08
WINDOW_ICON_SIZE = 64
OUTLINE = 9 / 26          # outline width in logical pixels (the artist's 512 px picture)

# The artist's picture: 19x16 cells of 26 px starting at (9, 48), white outline around.
SRC_ORIGIN = (9, 48)
SRC_CELL = 26
GRID_W, GRID_H = 19, 16


def extract(path):
    """Recovers the logical grid from the 512x512 picture (cell centres)."""
    src = np.array(Image.open(path).convert("RGBA"))
    ox, oy = SRC_ORIGIN
    grid = np.zeros((GRID_H, GRID_W, 4), np.uint8)
    for r in range(GRID_H):
        for c in range(GRID_W):
            px = src[oy + SRC_CELL * r + SRC_CELL // 2, ox + SRC_CELL * c + SRC_CELL // 2]
            if px[3] == 255 and tuple(px[:3]) != (255, 255, 255):
                grid[r, c] = px
    # The outline is not part of the grid: drop white cells (none in this picture's head).
    Image.fromarray(grid, "RGBA").save(MASTER, optimize=True)
    print("wrote", os.path.relpath(MASTER, ROOT))


def load_grid():
    return np.array(Image.open(MASTER).convert("RGBA"))


def render(grid, size, cell=None, outline=None):
    """The icon as a size x size RGBA array. cell: output pixels per logical pixel (default:
    as large as fits); outline: outline width in output pixels (default: proportional)."""
    gh, gw = grid.shape[:2]
    if outline is None:
        # 9/26 of a logical pixel, in whole pixels
        outline = int(size * 9 / 512 + 0.46) if cell is None else int(cell * OUTLINE + 0.46)
    if cell is None:
        cell = (size - 2 * outline) / gw
        if abs(cell - round(cell)) < 0.1:
            cell = float(round(cell))
    hw, hh = gw * cell, gh * cell
    x0 = (size - hw) / 2.0
    y0 = (size - hh) / 2.0
    # Nearest neighbour: each output pixel takes the logical pixel under its centre.
    xs = np.floor((np.arange(size) + 0.5 - x0) / cell).astype(int)
    ys = np.floor((np.arange(size) + 0.5 - y0) / cell).astype(int)
    inside = ((xs >= 0) & (xs < gw))[None, :] & ((ys >= 0) & (ys < gh))[:, None]
    out = np.zeros((size, size, 4), np.uint8)
    head = grid[np.clip(ys, 0, gh - 1)][:, np.clip(xs, 0, gw - 1)]
    head = np.where(inside[..., None], head, 0).astype(np.uint8)
    opaque = head[..., 3] > 0
    if outline > 0:
        grown = np.zeros_like(opaque)
        pad = np.pad(opaque, outline)
        for dy in range(-outline, outline + 1):
            for dx in range(-outline, outline + 1):
                if dx * dx + dy * dy <= outline * outline:
                    grown |= pad[outline + dy:outline + dy + size, outline + dx:outline + dx + size]
        out[grown] = (255, 255, 255, 255)
    out[opaque] = head[opaque]
    return out


def render_margin(grid, size, margin):
    """The icon inside a transparent border of margin * size on each side."""
    inner = size - 2 * int(round(size * margin))
    out = np.zeros((size, size, 4), np.uint8)
    off = (size - inner) // 2
    out[off:off + inner, off:off + inner] = render(grid, inner)
    return out


def png_bytes(arr):
    img = Image.fromarray(arr, "RGBA")
    import io
    b = io.BytesIO()
    img.save(b, "PNG", optimize=True)
    return b.getvalue()


def ico_bytes(grid):
    entries = []
    for s in ICO_SIZES:
        arr = render(grid, s)
        if s >= 256:
            data = png_bytes(arr)
        else:
            bgra = arr[::-1][:, :, [2, 1, 0, 3]].tobytes()          # bottom-up BGRA
            mask = bytes(((s + 31) // 32) * 4 * s)                  # AND mask: all opaque
            data = struct.pack("<IiiHHIIiiII", 40, s, 2 * s, 1, 32, 0, len(bgra) + len(mask), 0, 0, 0, 0)
            data += bgra + mask
        entries.append((s, data))
    head = struct.pack("<HHH", 0, 1, len(entries))
    offset = 6 + 16 * len(entries)
    table = b""
    body = b""
    for s, data in entries:
        table += struct.pack("<BBBBHHII", s % 256, s % 256, 0, 0, 1, 32, len(data), offset + len(body))
        body += data
    return head + table + body


def header_text(arr):
    size = arr.shape[0]
    flat = arr.reshape(-1)
    lines = []
    for i in range(0, flat.size, 16):
        lines.append("    " + ", ".join("%d" % v for v in flat[i:i + 16]) + ",")
    return (
        "#pragma once\n"
        "// Generated by tools/make_icon.py from tools/icon_grid.png: do not edit.\n"
        "// The window icon: %dx%d pixels, RGBA (SDL_PIXELFORMAT_RGBA32), top row first.\n"
        "\n#include <array>\n\nnamespace pre2::platform {\n\n"
        "inline constexpr int kWindowIconSize = %d;\n\n"
        "inline constexpr std::array<unsigned char, %d> kWindowIconRgba = {{\n%s\n}};\n\n"
        "}  // namespace pre2::platform\n" % (size, size, size, flat.size, "\n".join(lines))
    )


def write(path, data, text=False):
    full = os.path.join(ROOT, path)
    os.makedirs(os.path.dirname(full), exist_ok=True)
    with open(full, "wb") as f:
        f.write(data.encode("ascii") if text else data)
    print("wrote", path)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--extract", metavar="PNG", help="recover tools/icon_grid.png from the 512x512 picture first")
    args = ap.parse_args()
    if args.extract:
        extract(args.extract)
    grid = load_grid()
    write("cmake/pre2.ico", ico_bytes(grid))
    write("src/platform/icon_data.hpp", header_text(render(grid, WINDOW_ICON_SIZE, cell=3, outline=1)), text=True)
    write("docs/release/pre2_definitive.png", png_bytes(render(grid, 256)))
    for density, size in ANDROID:
        write("android/app/src/main/res/mipmap-%s/ic_launcher.png" % density,
              png_bytes(render_margin(grid, size, ANDROID_MARGIN)))


if __name__ == "__main__":
    sys.exit(main())
