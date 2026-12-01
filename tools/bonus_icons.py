#!/usr/bin/env python3
"""The bonuses' badges and names, drawn from scratch: data/bonus_hud.png.

  row 1 (y 0..19)   6 round badges, 20 x 20, in the colours of the bonuses'
                    lollies, each with its sign in white: Bouclier (a
                    shield), Grappin (a hook), Double tir (two arrows),
                    Gelee (a snowflake), Laser (three beams), Division (a
                    ball split in two)
  row 2 (y 20..30)  their names, in a small pixel font (5 x 7, outlined),
                    each centred in a 64 x 11 cell
The frames are in sprites.json ("bonus_hud"): badges 0..5, names 6..11.
Needs Pillow.
  python3 tools/bonus_icons.py"""
import math
import os

from PIL import Image, ImageDraw, ImageFilter

BADGE, SCALE = 20, 4            # badges are drawn 4 times bigger, then made smaller (smooth edges)
NAME_W, NAME_H = 64, 11
NAMES = ["BOUCLIER", "GRAPPIN", "DOUBLE TIR", "GELEE", "LASER", "DIVISION"]
COLOURS = [(70, 175, 60), (225, 60, 60), (235, 185, 35), (80, 185, 240), (245, 120, 30), (165, 60, 205)]
OUTLINE = (20, 16, 48)

# ------------------------------------------------------------------ badges
def badge(i):
    n = BADGE * SCALE
    img = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    d = ImageDraw.Draw(img)
    r, g, b = COLOURS[i]
    d.ellipse([2, 2, n - 3, n - 3], fill=OUTLINE + (255,))
    # the disc: lighter at the top left
    disc = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    px = disc.load()
    c, rad = n / 2, n / 2 - 6
    for y in range(n):
        for x in range(n):
            dx, dy = x + 0.5 - c, y + 0.5 - c
            if dx * dx + dy * dy > rad * rad:
                continue
            t = max(0.0, min(1.0, 0.5 + (dx + dy) / (4 * rad)))   # 0 top left .. 1 bottom right
            k = 1.35 - 0.7 * t
            px[x, y] = (min(255, int(r * k)), min(255, int(g * k)), min(255, int(b * k)), 255)
    img.alpha_composite(disc)
    sign = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    SIGNS[i](ImageDraw.Draw(sign), n)
    shadow = Image.new("RGBA", (n, n), (0, 0, 0, 0))
    shadow.paste((OUTLINE[0], OUTLINE[1], OUTLINE[2], 200), (0, 0), sign.split()[3])
    img.alpha_composite(shadow.transform((n, n), Image.AFFINE, (1, 0, -3, 0, 1, -3)))
    img.alpha_composite(sign)
    return img.resize((BADGE, BADGE), Image.LANCZOS)


WHITE = (255, 255, 255, 255)


def shield(d, n):
    d.polygon([(26, 18), (54, 18), (56, 22), (56, 40), (50, 54), (40, 62), (30, 54), (24, 40), (24, 22)], fill=WHITE)
    d.polygon([(40, 24), (50, 24), (50, 40), (46, 50), (40, 55)], fill=COLOURS[0] + (255,))


def hook(d, n):
    d.line([(46, 12), (46, 44)], fill=WHITE, width=8)          # the shank
    d.arc([20, 26, 54, 62], 0, 180, fill=WHITE, width=8)       # the bend
    d.polygon([(17, 46), (31, 46), (20, 30)], fill=WHITE)      # the point, pointing up


def arrows(d, n):
    for x in (29, 51):
        d.line([(x, 60), (x, 30)], fill=WHITE, width=7)
        d.polygon([(x - 10, 34), (x + 10, 34), (x, 18)], fill=WHITE)


def snowflake(d, n):
    c = n / 2
    for k in range(6):
        a = math.radians(90 + 60 * k)
        ex, ey = c + 24 * math.cos(a), c - 24 * math.sin(a)
        d.line([(c, c), (ex, ey)], fill=WHITE, width=5)
        for side in (-1, 1):   # the branches
            mx, my = c + 15 * math.cos(a), c - 15 * math.sin(a)
            b = a + side * math.radians(45)
            d.line([(mx, my), (mx + 8 * math.cos(b), my - 8 * math.sin(b))], fill=WHITE, width=4)
    d.ellipse([c - 5, c - 5, c + 5, c + 5], fill=WHITE)


def beams(d, n):
    for x, top in ((27, 26), (40, 16), (53, 26)):
        d.line([(x, 62), (x, top)], fill=WHITE, width=6)
        d.ellipse([x - 5, top - 5, x + 5, top + 5], fill=WHITE)


def split(d, n):
    c = n / 2
    d.pieslice([c - 26, c - 16, c + 6, c + 16], 90, 270, fill=WHITE)    # the left half, moved left
    d.pieslice([c - 6, c - 16, c + 26, c + 16], 270, 90, fill=WHITE)    # the right half, moved right
    for dy in (-12, 0, 12):                                            # the crack between them
        d.line([(c - 3, c + dy - 4), (c + 3, c + dy + 4)], fill=WHITE, width=3)


SIGNS = [shield, hook, arrows, snowflake, beams, split]

# ------------------------------------------------------------------- names
FONT = {   # 5 x 7, the letters the names need
    "A": ["01110", "10001", "10001", "11111", "10001", "10001", "10001"],
    "B": ["11110", "10001", "10001", "11110", "10001", "10001", "11110"],
    "C": ["01110", "10001", "10000", "10000", "10000", "10001", "01110"],
    "D": ["11110", "10001", "10001", "10001", "10001", "10001", "11110"],
    "E": ["11111", "10000", "10000", "11110", "10000", "10000", "11111"],
    "G": ["01110", "10001", "10000", "10111", "10001", "10001", "01111"],
    "I": ["11111", "00100", "00100", "00100", "00100", "00100", "11111"],
    "L": ["10000", "10000", "10000", "10000", "10000", "10000", "11111"],
    "N": ["10001", "11001", "10101", "10011", "10001", "10001", "10001"],
    "O": ["01110", "10001", "10001", "10001", "10001", "10001", "01110"],
    "P": ["11110", "10001", "10001", "11110", "10000", "10000", "10000"],
    "R": ["11110", "10001", "10001", "11110", "10100", "10010", "10001"],
    "S": ["01111", "10000", "10000", "01110", "00001", "00001", "11110"],
    "T": ["11111", "00100", "00100", "00100", "00100", "00100", "00100"],
    "U": ["10001", "10001", "10001", "10001", "10001", "10001", "01110"],
    "V": ["10001", "10001", "10001", "10001", "01010", "01010", "00100"],
    " ": ["00000"] * 7,
}
TOP, BOTTOM = (255, 255, 255), (255, 226, 120)   # the letters: white, to light yellow at the bottom


def name(text, colour):
    img = Image.new("RGBA", (NAME_W, NAME_H), (0, 0, 0, 0))
    width = len(text) * 6 - 1
    x0, y0 = (NAME_W - width) // 2, 2
    fill = Image.new("RGBA", (NAME_W, NAME_H), (0, 0, 0, 0))
    px = fill.load()
    for i, ch in enumerate(text):
        for y, row in enumerate(FONT[ch]):
            for x, bit in enumerate(row):
                if bit == "1":
                    t = y / 6
                    px[x0 + i * 6 + x, y0 + y] = tuple(int(a + (b - a) * t) for a, b in zip(TOP, BOTTOM)) + (255,)
    mask = fill.split()[3]
    around = mask.filter(ImageFilter.MaxFilter(3))   # the outline: every pixel next to a letter's
    img.paste(OUTLINE + (255,), (0, 0), around)
    below = Image.new("L", (NAME_W, NAME_H), 0)       # and a shadow below it, in the bonus's colour (darker)
    below.paste(around, (0, 1))
    dark = tuple(c // 2 for c in colour) + (255,)
    shadow = Image.new("RGBA", (NAME_W, NAME_H), dark)
    shadow.putalpha(below)
    out = Image.new("RGBA", (NAME_W, NAME_H), (0, 0, 0, 0))
    out.alpha_composite(shadow)
    out.alpha_composite(img)
    out.alpha_composite(fill)
    return out


if __name__ == "__main__":
    sheet = Image.new("RGBA", (6 * NAME_W, BADGE + NAME_H), (0, 0, 0, 0))
    for i in range(6):
        sheet.alpha_composite(badge(i), (i * BADGE, 0))
        sheet.alpha_composite(name(NAMES[i], COLOURS[i]), (i * NAME_W, BADGE))
    out = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "data", "bonus_hud.png")
    sheet.save(out, optimize=True)
    print(f"{os.path.normpath(out)}: {sheet.width} x {sheet.height}")
