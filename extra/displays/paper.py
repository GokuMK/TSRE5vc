#!/usr/bin/env python3
"""TSRE's own paper for display documents drawn as paper (the timetable book,
appdata/<version>/ui/displays/timetable.rml): an off-white sheet with a faint
mottle and grain, a little darker at its edges. Made, not photographed, so
TSRE ships it under its own licence.

    python3 extra/displays/paper.py appdata/0.7/ui/displays/timetable-paper.png

The document stretches it over its page (900x1274 for the book); a quarter of
that size keeps the file small and the grain below what a cab shows.
Needs numpy only (the PNG is written here).
"""
import struct
import sys
import zlib

import numpy as np

WIDTH, HEIGHT = 450, 637
# The sheet's colour (sRGB): a warm white as printed timetables have.
BASE = np.array([231.0, 228.0, 218.0])
SEED = 1987


def noise(rng, width, height, cells):
    """Value noise: a grid of random values smoothly interpolated."""
    gx, gy = cells + 1, max(2, round(cells * height / width)) + 1
    grid = rng.random((gy, gx))
    x = np.linspace(0, gx - 1, width, endpoint=False)
    y = np.linspace(0, gy - 1, height, endpoint=False)
    x0, y0 = np.floor(x).astype(int), np.floor(y).astype(int)
    fx, fy = x - x0, y - y0
    fx, fy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
    a = grid[np.ix_(y0, x0)]
    b = grid[np.ix_(y0, x0 + 1)]
    c = grid[np.ix_(y0 + 1, x0)]
    d = grid[np.ix_(y0 + 1, x0 + 1)]
    top = a + (b - a) * fx[None, :]
    bottom = c + (d - c) * fx[None, :]
    return top + (bottom - top) * fy[:, None]


def png(path, pixels):
    height, width, _ = pixels.shape
    rows = b"".join(b"\x00" + pixels[y].tobytes() for y in range(height))

    def chunk(kind, data):
        body = kind + data
        return struct.pack(">I", len(data)) + body + struct.pack(">I", zlib.crc32(body) & 0xFFFFFFFF)

    with open(path, "wb") as out:
        out.write(b"\x89PNG\r\n\x1a\n")
        out.write(chunk(b"IHDR", struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)))
        out.write(chunk(b"IDAT", zlib.compress(rows, 9)))
        out.write(chunk(b"IEND", b""))


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    rng = np.random.default_rng(SEED)
    # Mottle: a few octaves of soft blotches, about +-2 %.
    mottle = sum(noise(rng, WIDTH, HEIGHT, cells) * weight
                 for cells, weight in ((3, 0.5), (8, 0.3), (24, 0.2)))
    mottle = (mottle - mottle.mean()) * 0.045
    # Grain: fine fibres, +-1 %, a little longer across than down.
    grain = noise(rng, WIDTH, HEIGHT, 160) - 0.5
    grain = grain * 0.6 + (rng.random((HEIGHT, WIDTH)) - 0.5) * 0.4
    grain *= 0.02
    # Edges: 3 % darker at the border, fading in over a tenth of the sheet.
    x = np.minimum(np.arange(WIDTH), np.arange(WIDTH)[::-1]) / (WIDTH * 0.1)
    y = np.minimum(np.arange(HEIGHT), np.arange(HEIGHT)[::-1]) / (HEIGHT * 0.1)
    edge = 1.0 - 0.03 * (1.0 - np.clip(np.minimum(x[None, :], y[:, None]), 0.0, 1.0)) ** 2
    shade = (1.0 + mottle + grain) * edge
    pixels = np.clip(np.rint(BASE[None, None, :] * shade[:, :, None]), 0, 255).astype(np.uint8)
    png(sys.argv[1], pixels)


if __name__ == "__main__":
    main()
