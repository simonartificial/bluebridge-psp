#!/usr/bin/env python3
"""Makes the BlueBridge app's pixel art. Standard library only.

    python3 psp/app/art/make_art.py

Writes, in psp/app:
    ICON0.PNG   the icon in the PSP's menu (144x80)
    PIC1.PNG    the background while it is selected there (480x272)
    assets.c    the background, icons and fonts used in the app

The icons are from Pixelarticons (MIT) and the font is Spleen (BSD), see
their folders. The rest is drawn here, at half size: every pixel is 2x2.
"""
import math
import re
import struct
import zlib
from pathlib import Path

HERE = Path(__file__).resolve().parent
APP = HERE.parent

BAYER = [[0, 8, 2, 10], [12, 4, 14, 6], [3, 11, 1, 9], [15, 7, 13, 5]]

NIGHT = [(9, 12, 38), (13, 20, 62), (18, 32, 92), (24, 50, 128),
         (34, 76, 168), (58, 112, 204), (104, 160, 232)]
WATER = [(20, 52, 120), (14, 36, 92), (10, 24, 68), (8, 14, 44)]
STEEL = (150, 200, 255)
STEEL_MID = (84, 136, 222)
STEEL_DARK = (38, 70, 150)
WHITE = (240, 248, 255)
GLOW = (120, 240, 255)
INK = (6, 8, 26)


class Canvas:
    def __init__(self, w, h, color=(0, 0, 0)):
        self.w, self.h = w, h
        self.px = [[color] * w for _ in range(h)]

    def set(self, x, y, c):
        if 0 <= x < self.w and 0 <= y < self.h:
            self.px[y][x] = c

    def rect(self, x, y, w, h, c):
        for j in range(y, y + h):
            for i in range(x, x + w):
                self.set(i, j, c)

    def bits(self, x, y, rows, c, scale=1):
        for j, row in enumerate(rows):
            for i, on in enumerate(row):
                if on:
                    self.rect(x + i * scale, y + j * scale, scale, scale, c)

    def outlined(self, x, y, rows, c, edge, scale=1):
        for dx in (-1, 0, 1):
            for dy in (-1, 0, 1):
                self.bits(x + dx, y + dy, rows, edge, scale)
        self.bits(x, y, rows, c, scale)

    def png(self, path, scale=2):
        raw = b"".join(
            (b"\0" + b"".join(bytes(p) * scale for p in row)) * scale
            for row in self.px)

        def chunk(tag, data):
            return (struct.pack(">I", len(data)) + tag + data +
                    struct.pack(">I", zlib.crc32(tag + data)))

        head = struct.pack(">IIBBBBB", self.w * scale, self.h * scale,
                           8, 2, 0, 0, 0)
        path.write_bytes(b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", head) +
                         chunk(b"IDAT", zlib.compress(raw, 9)) +
                         chunk(b"IEND", b""))


# ---- Sources ---------------------------------------------------------------

def load_icon(name):
    """A Pixelarticons SVG as 24 rows of 24 booleans."""
    svg = (HERE / "pixelarticons" / f"{name}.svg").read_text()
    grid = [[False] * 24 for _ in range(24)]
    for d in re.findall(r'<path[^>]*?\sd="([^"]+)"', svg):
        polygons, x, y, points = [], 0.0, 0.0, []
        tokens = re.findall(r"[A-Za-z]|-?\d*\.?\d+", d)
        i, cmd = 0, ""
        while i < len(tokens):
            if tokens[i].isalpha():
                cmd = tokens[i]
                i += 1
            if cmd in "Zz":
                if points:
                    x, y = points[0]
                    polygons.append(points)
                    points = []
                continue
            rel = cmd.islower()
            op = cmd.upper()
            if op == "H":
                x = float(tokens[i]) + (x if rel else 0)
                i += 1
            elif op == "V":
                y = float(tokens[i]) + (y if rel else 0)
                i += 1
            elif op in "ML":
                nx, ny = float(tokens[i]), float(tokens[i + 1])
                x, y = (x + nx, y + ny) if rel else (nx, ny)
                i += 2
                if op == "M":
                    if points:
                        polygons.append(points)
                    points = []
                    cmd = "l" if rel else "L"
            else:
                raise ValueError(f"{name}.svg: path command {cmd}")
            points.append((x, y))
        if points:
            polygons.append(points)
        for row in range(24):
            for col in range(24):
                cx, cy, winding = col + 0.5, row + 0.5, 0
                for poly in polygons:
                    for (x0, y0), (x1, y1) in zip(poly, poly[1:] + poly[:1]):
                        if (y0 <= cy) != (y1 <= cy):
                            if x0 + (cy - y0) * (x1 - x0) / (y1 - y0) > cx:
                                winding += 1 if y1 > y0 else -1
                if winding:
                    grid[row][col] = True
    return grid


def load_font(name, width, height):
    """ASCII 32-126, each as `height` rows of `width` booleans."""
    glyphs = {}
    text = (HERE / "spleen" / f"{name}-ascii.bdf").read_text()
    for char in text.split("STARTCHAR ")[1:]:
        code = int(re.search(r"ENCODING (\d+)", char).group(1))
        rows = char.split("BITMAP\n")[1].split("ENDCHAR")[0].split()
        bits = len(rows[0]) * 4
        glyphs[code] = [[bool(int(r, 16) >> (bits - 1 - x) & 1)
                         for x in range(width)] for r in rows]
        assert len(rows) == height
    return [glyphs[c] for c in range(32, 127)]


# ---- Scene -----------------------------------------------------------------

def dither(colors, t, x, y):
    t = max(0.0, min(0.9999, t)) * (len(colors) - 1)
    i = int(t)
    return colors[i + (t - i > (BAYER[y % 4][x % 4] + 0.5) / 16)]


def cable_y(x, towers, top, sag, end_drop):
    left, right = towers
    if left <= x <= right:
        t = (x - left) / (right - left) * 2 - 1
        return top + sag * (1 - t * t)
    d = (left - x) if x < left else (x - right)
    return top + end_drop * d


def draw_scene(c, horizon, towers, tower_top, deck, sag, end_drop,
               stars, moon):
    for y in range(horizon):
        for x in range(c.w):
            c.set(x, y, dither(NIGHT, (y / horizon) ** 1.5, x, y))
    # Stars from a fixed little generator, so the picture never changes.
    seed = 7
    for i in range(stars):
        seed = (seed * 1103515245 + 12345) & 0x7FFFFFFF
        x = (seed >> 8) % c.w
        seed = (seed * 1103515245 + 12345) & 0x7FFFFFFF
        y = (seed >> 8) % int(horizon * 0.6)
        c.set(x, y, WHITE if i % 3 == 0 else (110, 140, 210))
        if i % 11 == 0:
            for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                c.set(x + dx, y + dy, (70, 96, 170))
    if moon:
        mx, my, r = moon
        for y in range(-r - 4, r + 5):
            for x in range(-r - 4, r + 5):
                d = math.hypot(x, y)
                if d <= r:
                    c.set(mx + x, my + y,
                          (190, 212, 246) if x + y > r * 0.75 else WHITE)
                elif d <= r + 4 and (x + y) % 2 == 0:
                    c.set(mx + x, my + y, (40, 62, 130))
        for x, y in ((-3, -2), (-2, -2), (2, 3), (-4, 3)):
            c.set(mx + x, my + y, (190, 212, 246))
    # Hills
    for x in range(c.w):
        h = 5 + 3 * math.sin(x / 17) + 2 * math.sin(x / 7 + 1)
        for y in range(horizon - int(h), horizon):
            c.set(x, y, (20, 40, 104))

    for y in range(horizon, c.h):
        for x in range(c.w):
            t = (y - horizon) / max(1, c.h - horizon)
            c.set(x, y, dither(WATER, t, x, y))

    draw_bridge(c, towers, tower_top, deck, sag, end_drop, horizon)

    # Reflection: the bridge again, upside down, broken up by ripples.
    for y in range(horizon + 1, c.h):
        src = 2 * horizon - y
        if src < 0:
            break
        shift = round(1.4 * math.sin(y * 1.3))
        for x in range(c.w):
            if 0 <= x + shift < c.w and (y + x // 5) % 3 != 0:
                p = c.px[src][x + shift]
                if p in (STEEL, STEEL_MID, WHITE, GLOW):
                    c.set(x, y, (38, 78, 160) if p == STEEL_MID
                          else (56, 104, 190))


def draw_bridge(c, towers, tower_top, deck, sag, end_drop, foot):
    for x in range(c.w):
        y = round(cable_y(x, towers, tower_top + 1, sag, end_drop))
        if y < deck:
            if x % 5 == 0:
                c.rect(x, y, 1, deck - y, STEEL_MID)
            c.rect(x, y, 1, 2, STEEL)
    c.rect(0, deck, c.w, 1, WHITE)
    c.rect(0, deck + 1, c.w, 2, STEEL_MID)
    c.rect(0, deck + 3, c.w, 1, STEEL_DARK)
    for x in range(2, c.w, 5):
        c.set(x, deck + 2, STEEL_DARK)
    for tx in towers:
        c.rect(tx - 5, tower_top - 1, 11, 2, WHITE)
        for side in (-5, 3):
            c.rect(tx + side, tower_top, 3, foot - tower_top + 1, STEEL)
            c.rect(tx + side + 2, tower_top, 1, foot - tower_top + 1,
                   STEEL_MID)
        for y in range(tower_top + 7, deck - 3, 12):
            c.rect(tx - 2, y, 5, 2, STEEL_MID)
        c.rect(tx - 7, foot - 2, 15, 3, STEEL_DARK)


def draw_psp(c, x, y):
    """A small PSP, 58x26."""
    body, light, dark = (26, 30, 48), (74, 84, 118), (12, 14, 26)
    for j in range(26):
        inset = {0: 5, 1: 3, 2: 2, 3: 1, 4: 1}.get(min(j, 25 - j), 0)
        c.rect(x + inset - 1, y + j, 60 - 2 * inset, 1, INK)
        c.rect(x + inset, y + j, 58 - 2 * inset, 1, body)
    c.rect(x + 5, y, 48, 1, light)
    c.rect(x + 5, y + 25, 48, 1, dark)
    c.rect(x + 13, y + 3, 32, 19, dark)
    for j in range(17):
        for i in range(30):
            c.set(x + 14 + i, y + 4 + j,
                  dither([(30, 70, 170), (90, 190, 250)], j / 17, i, j))
    # On its screen: a bridge, of course.
    for i in range(30):
        t = (i - 14.5) / 9
        cy = 6 + round(5 * (1 - t * t)) if abs(t) <= 1 else 6 + round((abs(t) - 1) * 9)
        c.set(x + 14 + i, y + 4 + min(cy, 12), WHITE)
    c.rect(x + 14, y + 16, 30, 1, WHITE)
    for tx in (19, 37):
        c.rect(x + tx, y + 9, 2, 10, WHITE)
    c.rect(x + 5, y + 6, 3, 7, light)      # D-pad
    c.rect(x + 3, y + 8, 7, 3, light)
    c.rect(x + 5, y + 17, 4, 4, light)     # stick
    for dx, dy, col in ((3, 0, (90, 220, 160)), (6, 3, (240, 110, 120)),
                        (3, 6, (120, 170, 250)), (0, 3, (240, 150, 210))):
        c.rect(x + 47 + dx, y + 6 + dy, 2, 2, col)


def text(c, x, y, font, string, color, edge=None):
    for ch in string:
        glyph = font[ord(ch) - 32]
        if edge:
            for dx, dy in ((1, 1), (1, 0), (0, 1), (-1, 0), (0, -1)):
                c.bits(x + dx, y + dy, glyph, edge)
        x += len(glyph[0])
    x -= sum(len(font[ord(ch) - 32][0]) for ch in string)
    for ch in string:
        glyph = font[ord(ch) - 32]
        c.bits(x, y, glyph, color)
        x += len(glyph[0])


def draw_gamepad(c, x, y, icon):
    c.outlined(x, y, icon, WHITE, INK)
    c.rect(x + 4, y + 6, 16, 12, (34, 60, 150))
    c.bits(x, y, icon, WHITE)
    c.rect(x + 14, y + 9, 2, 2, (240, 110, 120))
    c.rect(x + 16, y + 13, 2, 2, GLOW)


def waves(c, x, y, count, color):
    """Radio waves going right."""
    for k in range(count):
        r = 4 + k * 4
        for j in range(-r, r + 1):
            i = math.sqrt(max(0, r * r - j * j))
            if abs(j) <= r * 0.7:
                c.rect(x + round(i), y + j, 2, 1, color)


def make_menu_background(icons, fonts):
    c = Canvas(240, 136)
    draw_scene(c, 98, (92, 196), 28, 80, 40, 0.62, 70, (218, 22, 9))
    # The controller's signal crosses the bridge to the PSP.
    draw_gamepad(c, 116, 88, icons["gamepad"])
    waves(c, 142, 100, 3, GLOW)
    draw_psp(c, 166, 88)
    text(c, 142, 118, fonts["8x16"], "Blue", STEEL, INK)
    text(c, 174, 118, fonts["8x16"], "Bridge", WHITE, INK)
    return c


def make_icon(icons):
    c = Canvas(72, 40)
    draw_scene(c, 32, (18, 54), 5, 25, 14, 0.75, 14, None)
    draw_gamepad(c, 24, 8, icons["gamepad"])
    for x in range(72):
        c.set(x, 0, STEEL_DARK)
        c.set(x, 39, STEEL_DARK)
    for y in range(40):
        c.set(0, y, STEEL_DARK)
        c.set(71, y, STEEL_DARK)
    return c


def make_app_background():
    c = Canvas(240, 136)
    draw_scene(c, 112, (60, 180), 40, 98, 48, 0.62, 60, None)
    # Dark, so that text on it is easy to read.
    for row in c.px:
        for x, (r, g, b) in enumerate(row):
            row[x] = (r * 38 // 100, g * 38 // 100, b * 42 // 100)
    return c


# ---- C output ---------------------------------------------------------------

def c_rows(glyph):
    return [sum(1 << x for x, on in enumerate(row) if on) for row in glyph]


def write_c(background, icons, fonts):
    palette = sorted({p for row in background.px for p in row})
    assert len(palette) <= 256
    index = {p: i for i, p in enumerate(palette)}
    out = ["/* Made by art/make_art.py. Don't edit. */",
           '#include "assets.h"', ""]

    def table(decl, values, fmt, per_line):
        out.append(f"{decl} = {{")
        for i in range(0, len(values), per_line):
            out.append("    " + ", ".join(fmt % v for v in
                                          values[i:i + per_line]) + ",")
        out.append("};\n")

    table("const uint32_t bg_palette[256]",
          [0xFF000000 | b << 16 | g << 8 | r for r, g, b in palette],
          "0x%08X", 6)
    table("const uint8_t bg_pixels[BG_W * BG_H]",
          [index[p] for row in background.px for p in row], "%d", 24)
    for name, glyph in icons.items():
        table(f"const uint32_t icon_{name.replace('-', '_')}[ICON_SIZE]",
              c_rows(glyph), "0x%06X", 8)
    for name, glyphs in fonts.items():
        height = len(glyphs[0])
        table(f"const uint16_t font_{name}[95 * {height}]",
              [v for g in glyphs for v in c_rows(g)], "0x%03X", 12)
    (APP / "assets.c").write_text("\n".join(out))


def main():
    icons = {p.stem: load_icon(p.stem)
             for p in sorted((HERE / "pixelarticons").glob("*.svg"))}
    fonts = {f"{w}x{h}": load_font(f"spleen-{w}x{h}", w, h)
             for w, h in ((6, 12), (8, 16), (12, 24))}
    make_menu_background(icons, fonts).png(APP / "PIC1.PNG")
    make_icon(icons).png(APP / "ICON0.PNG")
    write_c(make_app_background(), icons, fonts)


if __name__ == "__main__":
    main()
