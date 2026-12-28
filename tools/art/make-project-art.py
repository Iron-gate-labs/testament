#!/usr/bin/env python3
"""Draw the two raster assets that Testament creates in code: the reading paper and the Mail icon.

Both are original project work, produced only by this file (standard library, fixed seed), and are
offered under CC BY-SA 4.0 like the other Testament artwork.
"""
import argparse
import math
import random
import struct
import zlib
from pathlib import Path

THEMES = Path(__file__).resolve().parents[2] / "themes"

# A closed letter with a wax seal, on the 38x32 grid of the Modern navigation icons.
ENVELOPE = """\
.kkkkkkkkkkkkkkkkkkkkkk.
khhhhhhhhhhhhhhhhhhhhhhk
khkphhhhhhhhhhhhhhhhpkhk
khpkkphhhhhhhhhhhhpkkphk
khpppkkphhhhhhhhpkkppphk
khppppphkphhhhpkhppppphk
khpppppppkkppkkppppppphk
khppppppppprrppppppppphk
khpppppppprrrrppppppppsk
khppppppkprsrrrpkpppppsk
khpppkkppprrrrrpppkkppsk
khpkkpppppprrrpppppkkpsk
khkpppppppppppppppppppsk
kssssssssssssssssssssssk
.kkkkkkkkkkkkkkkkkkkkkk.
""".split()
COLOURS = {"k": (66, 38, 21, 255), "h": (245, 211, 149, 255), "p": (214, 158, 84, 255),
           "s": (149, 100, 53, 255), "r": (140, 40, 34, 255), ".": (0, 0, 0, 0)}
SEAL_LIGHT = (250, 196, 80, 255)


def png(path, width, height, channels, rows):
    def chunk(kind, data):
        return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", zlib.crc32(kind + data))
    header = struct.pack(">IIBBBBB", width, height, 8, {3: 2, 4: 6}[channels], 0, 0, 0)
    body = zlib.compress(b"".join(b"\0" + bytes(row) for row in rows), 9)
    path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header) + chunk(b"IDAT", body) + chunk(b"IEND", b""))


def paper(size=512, seed=1611):
    """Seamless warm paper: a few octaves of smooth noise that wrap at the tile edges."""
    rng = random.Random(seed)
    field = [[0.0] * size for _ in range(size)]
    for cells, weight in ((4, 0.7), (16, 0.9), (32, 1.7), (64, 1.0)):
        grid = [[rng.gauss(0, 1) for _ in range(cells)] for _ in range(cells)]
        steps = []
        for i in range(size):
            position = i * cells / size
            index = int(position)
            blend = (1 - math.cos((position - index) * math.pi)) / 2
            steps.append((index, (index + 1) % cells, blend))
        for y, (y0, y1, v) in enumerate(steps):
            row = field[y]
            line = [a + (b - a) * v for a, b in zip(grid[y0], grid[y1])]
            for x, (x0, x1, u) in enumerate(steps):
                row[x] += weight * (line[x0] + (line[x1] - line[x0]) * u)
    values = [value for row in field for value in row]
    mean = sum(values) / len(values)
    deviation = math.sqrt(sum((value - mean) ** 2 for value in values) / len(values))
    rows = []
    for row in field:
        out = bytearray()
        for value in row:
            shade = max(-8, min(8, round((value - mean) / deviation * 2.4)))
            out += bytes((239 + shade, 225 + shade, 188 + shade))
        rows.append(out)
    return rows


def envelope(scale):
    width, height = 38, 32
    left, top = (width - len(ENVELOPE[0])) // 2, (height - len(ENVELOPE)) // 2
    grid = [[COLOURS["."]] * width for _ in range(height)]
    for y, line in enumerate(ENVELOPE):
        for x, key in enumerate(line):
            colour = COLOURS[key]
            if key == "s" and 6 < x < 16 and 6 < y < 12:
                colour = SEAL_LIGHT
            grid[top + y][left + x] = colour
    rows = []
    for line in grid:
        row = b"".join(bytes(pixel) * scale for pixel in line)
        rows += [row] * scale
    return rows


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--themes", type=Path, default=THEMES)
    themes = parser.parse_args().themes
    png(themes / "cathedral/assets/paper-soft.png", 512, 512, 3, paper())
    for scale in (1, 2):
        png(themes / f"modern/modern/icons/nav.mail/{38 * scale}x{32 * scale}.png", 38 * scale, 32 * scale, 4, envelope(scale))


if __name__ == "__main__":
    main()
