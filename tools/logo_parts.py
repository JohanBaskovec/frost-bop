#!/usr/bin/env python3
"""The logo in parts, for the splash screen's animation (menu.c): the cloud
puffs out, the title pops up, and the balls fly out of the cloud.

  data/logo_parts.png  the parts; their frames go into data/sprites.json
                       ("logo_parts"), each placed (offset) where it sits in
                       the logo:
                         0 .. PUFFS-1          the puffs' outlines (a blue ring)
                         PUFFS .. 2*PUFFS-1    the puffs (white): drawn after
                                               all the outlines, so the cloud
                                               only has one round its edge
                         then BALLS balls, then the title ("FROST Bop")
  data/logo.png        all of them in place (the menu's small logo, and the
                       splash screen's last picture)

The cloud and the balls are drawn here; the title is cut out of the
original logo (tools/logo_src.png): its letters by their colours, with
their outlines and their blue glow.
Needs Pillow, numpy and scipy.
  python3 tools/logo_parts.py"""
import json
import math
import os

import numpy as np
from PIL import Image, ImageDraw
from scipy import ndimage

HERE = os.path.dirname(os.path.abspath(__file__))
DATA = os.path.join(HERE, "..", "data")
SCALE = 4   # drawn 4 times bigger, then made smaller (smooth edges)

# the cloud: puffs (middle x, y, radius) in the logo, from the middle out (the order they puff out in)
PUFFS = [(185, 80, 45), (120, 85, 42), (245, 85, 40), (150, 58, 24), (163, 34, 20), (192, 30, 21), (132, 30, 22), (222, 36, 20),
         (78, 78, 30), (100, 36, 22), (250, 34, 20), (70, 52, 24), (276, 52, 20), (284, 84, 16)]
# the balls: middle, radius, colour; in the order they're drawn (the later in front)
BALLS = [((28.3, 64.3), 21.5, (150, 50, 165)), ((30.5, 27.6), 15, (225, 85, 20)), ((32.4, 95.5), 20, (225, 150, 15)),
         ((9.5, 95), 8, (45, 160, 25)), ((65, 5.5), 4.5, (225, 150, 15)), ((99.5, 18.2), 8, (225, 150, 15)),
         ((183.5, 26.8), 7.7, (150, 50, 165)), ((220, 18), 4.5, (225, 150, 15)), ((276, 30.5), 8, (45, 160, 25)),
         ((312, 54), 4.5, (150, 50, 165)), ((307, 99.5), 8.3, (225, 85, 20))]

BLACK, BLUE, CYAN, PALE, WHITE = (0, 0, 0), (32, 112, 248), (64, 208, 248), (200, 240, 250), (248, 248, 248)


def clamp(v):
    return max(0, min(255, int(round(v))))


# ------------------------------------------------------------------- cloud
def disc(r, ring):
    """A puff: its outline (ring: a blue ring round radius r, black outside), or the puff itself (white, shaded)."""
    pad = 7 if ring else 2
    n = int(math.ceil(r + pad)) * 2
    big = n * SCALE
    img = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    c = big / 2
    R = r * SCALE
    if ring:
        d = ImageDraw.Draw(img)
        for rad, col in ((R + 5 * SCALE, BLACK), (R + 4 * SCALE, BLUE), (R + 1 * SCALE, CYAN), (R + 0.3 * SCALE, PALE)):
            d.ellipse([c - rad, c - rad, c + rad, c + rad], fill=col + (255,))
    else:
        px = img.load()
        for y in range(big):
            for x in range(big):
                dx, dy = (x + 0.5 - c) / R, (y + 0.5 - c) / R
                d2 = dx * dx + dy * dy
                if d2 > 1:
                    continue
                # light from the top left: pale blue towards the bottom right edge
                t = max(0.0, min(1.0, (math.sqrt(d2) - 0.55) / 0.45)) * max(0.0, min(1.0, 0.5 + 0.6 * (dx + 1.4 * dy)))
                px[x, y] = tuple(clamp(a + (b - a) * t) for a, b in zip(WHITE, PALE)) + (255,)
    return img.resize((n, n), Image.LANCZOS)


# ------------------------------------------------------------------- balls
def ball(r, colour):
    """A shiny ball: its colour, darker at the bottom right, a white shine at the top left, a dark edge."""
    pad = 2
    n = int(math.ceil(r + pad)) * 2
    big = n * SCALE
    img = Image.new("RGBA", (big, big), (0, 0, 0, 0))
    px = img.load()
    c, R = big / 2, r * SCALE
    for y in range(big):
        for x in range(big):
            dx, dy = (x + 0.5 - c) / R, (y + 0.5 - c) / R
            d2 = dx * dx + dy * dy
            if d2 > 1:
                continue
            dz = math.sqrt(1 - d2)
            light = max(0.0, (-0.45 * dx - 0.6 * dy + 0.66 * dz))          # from the top left, in front
            k = 0.35 + 0.95 * light
            col = [v * k for v in colour]
            bounce = max(0.0, 0.5 * dx + 0.7 * dy - 0.2) * (1 - dz) * 1.2   # light from below, at the bottom right edge
            col = [v + (min(255, w * 1.6 + 60) - v) * bounce * 0.5 for v, w in zip(col, colour)]
            sx, sy = dx + 0.38, dy + 0.42                                   # the shine
            shine = max(0.0, 1 - (sx * sx * 2.2 + sy * sy * 3.2) / 0.09)
            col = [v + (255 - v) * min(1.0, shine * 1.3) for v in col]
            edge = max(0.0, (math.sqrt(d2) - 0.9) / 0.1)                    # a dark edge
            col = [v * (1 - 0.65 * edge) for v in col]
            px[x, y] = tuple(clamp(v) for v in col) + (255,)
    return img.resize((n, n), Image.LANCZOS)


# ------------------------------------------------------------------- title
def title(src):
    """FROST and Bop, with their outlines and glow, cut out of the original logo."""
    a = np.asarray(src).astype(float)
    rgb, alpha = a[..., :3] / 255, a[..., 3]
    mx, mn = rgb.max(-1), rgb.min(-1)
    sat = np.where(mx > 0, (mx - mn) / np.maximum(mx, 1e-6), 0)
    r, g, b = rgb[..., 0], rgb[..., 1], rgb[..., 2]
    hue = np.zeros_like(mx)   # 0..1
    d = np.maximum(mx - mn, 1e-6)
    hue = np.where(mx == r, ((g - b) / d) % 6, np.where(mx == g, (b - r) / d + 2, (r - g) / d + 4)) / 6
    h, w = alpha.shape
    yy, xx = np.mgrid[0:h, 0:w]
    opaque = alpha >= 128
    warm = opaque & ((hue < 0.2) | (hue > 0.9)) & (sat > 0.45) & (mx > 0.25)
    green = opaque & (hue >= 0.2) & (hue <= 0.45) & (a[..., 1] > a[..., 0] + 15) & (a[..., 1] > a[..., 2] + 15)   # (its light parts too)
    frost_box = (xx >= 50) & (xx <= 290) & (yy >= 45) & (yy <= 140)
    bop_box = (xx >= 18) & (xx <= 160) & (yy >= 105) & (yy <= 205)
    not_balls = np.ones_like(opaque)
    for (cx, cy), rad, _ in BALLS:
        not_balls &= (xx - cx) ** 2 + (yy - cy) ** 2 > (rad + 1) ** 2
    core = (warm & frost_box & not_balls) | (green & bop_box)
    core = ndimage.binary_opening(core, iterations=1) | (core & ndimage.binary_dilation(ndimage.binary_opening(core), iterations=1))
    dist = ndimage.distance_transform_edt(~core)
    near = ndimage.binary_fill_holes(dist <= 3.2)                       # the letters, their outlines, and inside them
    glow = (dist <= 12) & (a[..., 0] < 90) & (a[..., 2] > 80) & (a[..., 2] < 215) & (a[..., 1] < 135) & \
           (a[..., 2] > a[..., 0] + 60) & (alpha > 0)
    glow = ndimage.binary_fill_holes(near | glow) & (near | glow | (dist <= 12) & (alpha < 255) & (a[..., 2] > a[..., 0] + 40))
    cloud_blue = (a[..., 2] > 230) & (a[..., 0] < 110) & (dist > 1)   # the old cloud's outline and lines (the letters have none)
    keep = (near | glow) & ~cloud_blue
    labels, n = ndimage.label(keep)                                     # without stray bits (of the old cloud)
    sizes = ndimage.sum(keep, labels, range(1, n + 1))
    keep &= np.isin(labels, 1 + np.flatnonzero(sizes >= 40))
    keep = ndimage.binary_fill_holes(keep)                               # (the blue inside the letters stays)
    out = a.copy()
    out[..., 3] = np.where(keep, alpha, 0)
    out[..., :3] = np.where(keep[..., None], out[..., :3], 0)
    return Image.fromarray(out.astype(np.uint8), "RGBA")


# ------------------------------------------------------------------- sheet
def cloud_gaps():
    """Places inside the cloud no puff covers (their outlines would show there)."""
    h, w = 260, 360
    yy, xx = np.mgrid[0:h, 0:w]
    union = np.zeros((h, w), bool)
    for cx, cy, r in PUFFS:
        union |= (xx - cx) ** 2 + (yy - cy) ** 2 <= r * r
    return int((ndimage.binary_fill_holes(union) & ~union).sum())


def main():
    assert cloud_gaps() == 0, "a gap in the cloud: move or add a puff"
    src = Image.open(os.path.join(HERE, "logo_src.png")).convert("RGBA")
    W, H = src.size
    parts = []   # (image, x, y in the logo)
    for cx, cy, r in PUFFS:
        img = disc(r, True)
        parts.append((img, cx - img.width // 2, cy - img.height // 2))
    for cx, cy, r in PUFFS:
        img = disc(r, False)
        parts.append((img, cx - img.width // 2, cy - img.height // 2))
    for (cx, cy), r, colour in BALLS:
        img = ball(r, colour)
        parts.append((img, int(round(cx)) - img.width // 2, int(round(cy)) - img.height // 2))
    t = title(src)
    box = t.getbbox()
    parts.append((t.crop(box), box[0], box[1]))

    # the logo, all in place (cropped to what's drawn: the parts may stick out of the original's box)
    left = min(0, min(x for _, x, _ in parts))
    top = min(0, min(y for _, _, y in parts))
    right = max(W, max(x + i.width for i, x, _ in parts))
    bottom = max(H, max(y + i.height for i, _, y in parts))
    logo = Image.new("RGBA", (right - left, bottom - top), (0, 0, 0, 0))
    for img, x, y in parts:
        logo.alpha_composite(img, (x - left, y - top))
    box = logo.getbbox()
    logo = logo.crop(box)
    ox, oy = left + box[0], top + box[1]   # the logo's top left, in the parts' coordinates
    logo.save(os.path.join(DATA, "logo.png"), optimize=True)

    # the sheet: rows, a pixel apart
    sheet_w, x, y, row_h, places = 512, 0, 0, 0, []
    for img, _, _ in parts:
        if x + img.width > sheet_w:
            x, y, row_h = 0, y + row_h + 1, 0
        places.append((x, y))
        x += img.width + 1
        row_h = max(row_h, img.height)
    sheet = Image.new("RGBA", (sheet_w, y + row_h), (0, 0, 0, 0))
    frames = []
    for (img, px, py), (sx, sy) in zip(parts, places):
        sheet.alpha_composite(img, (sx, sy))
        frames.append({"rect": [sx, sy, sx + img.width, sy + img.height], "offset": [px - ox, py - oy]})
    sheet.save(os.path.join(DATA, "logo_parts.png"), optimize=True)

    path = os.path.join(DATA, "sprites.json")
    text = open(path).read()
    entry = '    "logo_parts": {\n      "image": "logo_parts.png",\n      "frames": [\n' + ",\n".join(
        f'        {{"rect": {json.dumps(f["rect"])}, "offset": {json.dumps(f["offset"])}}}' for f in frames) + "\n      ]\n    }"
    start = text.find('    "logo_parts": {')
    if start >= 0:   # replace it
        end = text.index("\n    }", start) + len("\n    }")
        text = text[:start] + entry + text[end:]
    else:            # after the last sheet
        end = text.index('\n  },\n  "ball_frames"')
        text = text[:end] + ",\n" + entry + text[end:]
    json.loads(text)
    open(path, "w").write(text)
    print(f"logo.png {logo.width} x {logo.height}; logo_parts.png {sheet.width} x {sheet.height}, "
          f"{len(PUFFS)} puffs, {len(BALLS)} balls, the title")


if __name__ == "__main__":
    main()
