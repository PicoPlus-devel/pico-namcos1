#!/usr/bin/env python3
"""
mkartwork.py - build the pico-bootLoader menu tiles of pico-namcos1.

    tools/capture_footage.sh ~/roms/arcade ~/tmp/namcos1_footage
    tools/mkartwork.py --footage ~/tmp/namcos1_footage --bootloader ../pico-bootLoader/emu/assets

writes DIR/themes/0/namcos1.png (640x480) and DIR/themes/1/namcos1.png
(320x240). Run the bootloader's tools/png2raw.py on the two PNGs afterwards to
build their .444/.555 caches. The screensaver image built into the firmware,
DefaultSS*.c, is made by tools/mkdefaultss.py.

The ROM sets are not part of this project, so neither are pictures of the
games: they are taken from your own ROM sets by the host harness
(tools/capture_footage.sh), then laid out here. The footage folder holds two
PPM pictures for each of the six games, each the game's picture alone
(Splatterhouse's and Shadowland's 288x224, the vertical games upright,
224x288; the display shows the pixels square): title-<game>.ppm, its title
screen, and play-<game>.ppm, a moment of play.

The tiles follow the two themes of pico-bootLoader, with the geometry of its
tools/make_category_art.py:

    theme 0   640x480: flat ground, a huge ghosted silhouette (Pac-Man), a
              boxed badge on the left with the logos of Galaga '88, Pac-Mania
              and Splatterhouse one under the other, the wordmark and a rule
    theme 1   320x240: the six games in play in a grid, three by two, each
              picture covering its cell, white wordmark across the middle

Requires numpy and ffmpeg (with librsvg). From pico-cps1's tools/mkartwork.py
(from pico-robocop2's, pico-robocop's, pico-rastan's, pico-ddragon's and
pico-salamander's, derived from pico-1943's).
"""

import argparse
import base64
import os
import subprocess
import sys
import tempfile

import numpy as np


def load_footage(footage, name):
    path = os.path.join(footage, name + ".ppm")
    if not os.path.exists(path):
        sys.exit("%s not found - see tools/capture_footage.sh" % path)
    with open(path, "rb") as f:
        data = f.read()
    parts = data.split(b"\n", 3)
    w, h = map(int, parts[1].split())
    return np.frombuffer(parts[3][:w * h * 3], np.uint8).reshape(h, w, 3)


def resize(img, ow, oh):
    """Area-average (or repeat) img to ow x oh."""
    h, w, _ = img.shape
    ys = np.minimum((np.arange(oh + 1) * h / oh).astype(int), h)
    xs = np.minimum((np.arange(ow + 1) * w / ow).astype(int), w)
    out = np.zeros((oh, ow, 3), np.uint8)
    for j in range(oh):
        band = img[ys[j]:max(ys[j + 1], ys[j] + 1)].astype(np.float64).mean(axis=0)
        for i in range(ow):
            out[j, i] = band[xs[i]:max(xs[i + 1], xs[i] + 1)].mean(axis=0).round()
    return out


def load_picture(footage, name):
    return load_footage(footage, name)  # the display shows the pixels square


def write_png(path, img):
    h, w, _ = img.shape
    with tempfile.NamedTemporaryFile(suffix=".ppm", delete=False) as f:
        f.write(b"P6\n%d %d\n255\n" % (w, h))
        f.write(img.tobytes())
        ppm = f.name
    try:
        subprocess.run(["ffmpeg", "-loglevel", "error", "-y", "-i", ppm, path], check=True)
    finally:
        os.unlink(ppm)


def png_data_uri(img):
    with tempfile.TemporaryDirectory() as d:
        path = os.path.join(d, "a.png")
        write_png(path, img)
        with open(path, "rb") as f:
            return "data:image/png;base64," + base64.b64encode(f.read()).decode("ascii")


def rasterise(svg, out_png):
    with tempfile.TemporaryDirectory() as d:
        path = os.path.join(d, "tile.svg")
        with open(path, "w") as f:
            f.write(svg)
        subprocess.run(["ffmpeg", "-y", "-v", "error", "-i", path, "-frames:v", "1", "-update", "1",
                        "-pix_fmt", "rgb24", "-compression_level", "9", out_png], check=True)


def decode_png(path):
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", path, "-f", "rawvideo", "-pix_fmt", "rgb24", "-"],
                         check=True, capture_output=True).stdout
    probe = subprocess.run(["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries",
                            "stream=width,height", "-of", "csv=p=0", path],
                           check=True, capture_output=True, text=True).stdout.strip().split(",")
    w, h = int(probe[0]), int(probe[1])
    return np.frombuffer(raw, np.uint8).reshape(h, w, 3)


# ---------------------------------------------------------------------------
# Theme 0, geometry from pico-bootLoader's tools/make_category_art.py
# ---------------------------------------------------------------------------
T0_W, T0_H = 640, 480
T0_GROUND, T0_TINT = "#2b2440", "#3e355c"
BADGE_X, BADGE_Y, BADGE_W, BADGE_H = 2, 186, 90, 108
BADGE_FRAME = 8
RULE_Y, RULE_TH = 229, 2
DASH_X0, DASH_X1 = 94, 108
TEXT_X, TEXT_BASELINE, TEXT_SIZE = 114, 246, 45
WORDMARK = "NAMCO SYSTEM 1"

# The ghosted silhouette: Pac-Man (Pac-Mania) in a 100x100 box, his mouth
# open to the right. `knock` is punched back out of it in the ground colour:
# his eye.
SHIP_HULL = (
    '<path d="M50 50 L94 28 A48 48 0 1 0 94 72 Z"/>'  # body and mouth
)
SHIP_KNOCK = (
    '<circle cx="54" cy="24" r="6"/>'  # eye
)
WATERMARK = (505, 368, 300, 35)  # centre x, centre y, box size, rotation

# The badge, on black: three games' logos from their title screens, one under
# the other: (footage name, rows, columns in the picture), each fitted into
# BADGE_ART_W x LOGO_MAX_H. The badge picture's size is the aspect of the
# badge's inside, 74x92.
LOGOS = (
    ("title-galaga88", (22, 135), (8, 216)),   # Galaga '88
    ("title-pacmania", (21, 95), (0, 224)),    # Pac-Mania (below the scores)
    ("title-splatter", (28, 100), (30, 252)),  # Splatterhouse
)
BADGE_ART_W, BADGE_ART_H = 224, 278
LOGO_MAX_H = 86
LOGO_GAP = 6
BADGE_GROUND = "#000000"


def shrink(img, f):
    """Area-average img by the factor f (<= 1)."""
    h, w, _ = img.shape
    oh, ow = max(1, int(round(h * f))), max(1, int(round(w * f)))
    ys = (np.arange(oh + 1) * h / oh).astype(int)
    xs = (np.arange(ow + 1) * w / ow).astype(int)
    out = np.zeros((oh, ow, 3), np.uint8)
    for j in range(oh):
        band = img[ys[j]:max(ys[j + 1], ys[j] + 1)].astype(np.float64).mean(axis=0)
        for i in range(ow):
            out[j, i] = band[xs[i]:max(xs[i + 1], xs[i] + 1)].mean(axis=0).round()
    return out


def badge_art(footage):
    crops = []
    for name, rows, cols in LOGOS:
        logo = load_picture(footage, name)[rows[0]:rows[1], cols[0]:cols[1]]
        crops.append(shrink(logo, min(1.0, BADGE_ART_W / logo.shape[1], LOGO_MAX_H / logo.shape[0])))
    art = np.zeros((BADGE_ART_H, BADGE_ART_W, 3), np.uint8)
    y = (BADGE_ART_H - sum(c.shape[0] for c in crops) - LOGO_GAP * (len(crops) - 1)) // 2
    for c in crops:
        x = (BADGE_ART_W - c.shape[1]) // 2
        art[y:y + c.shape[0], x:x + c.shape[1]] = c
        y += c.shape[0] + LOGO_GAP
    return art


def theme0_svg(rule_x0, badge=None):
    cx, cy, size, rot = WATERMARK
    s = size / 100.0
    parts = [
        f'<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" '
        f'width="{T0_W}" height="{T0_H}">',
        f'<rect width="{T0_W}" height="{T0_H}" fill="{T0_GROUND}"/>',
        f'<g transform="rotate({rot} {cx} {cy}) translate({cx - size / 2},{cy - size / 2}) scale({s:.5f})">'
        f'<g fill="{T0_TINT}" color="{T0_TINT}">{SHIP_HULL}</g><g fill="{T0_GROUND}">{SHIP_KNOCK}</g></g>',
    ]
    if rule_x0 is None:
        # measuring pass: the wordmark alone
        parts.append(
            f'<rect width="{T0_W}" height="{T0_H}" fill="#000"/>'
            f'<text x="{TEXT_X}" y="{TEXT_BASELINE}" font-family="Liberation Sans" font-weight="bold" '
            f'font-size="{TEXT_SIZE}" letter-spacing="2" fill="#ffffff">{WORDMARK}</text></svg>')
        return "".join(parts)

    ix, iy = BADGE_X + BADGE_FRAME, BADGE_Y + BADGE_FRAME
    iw, ih = BADGE_W - 2 * BADGE_FRAME, BADGE_H - 2 * BADGE_FRAME
    parts.append(
        f'<rect x="{BADGE_X}" y="{BADGE_Y}" width="{BADGE_W}" height="{BADGE_H}" fill="#ffffff"/>'
        f'<rect x="{ix}" y="{iy}" width="{iw}" height="{ih}" fill="{BADGE_GROUND}"/>'
        f'<svg x="{ix}" y="{iy}" width="{iw}" height="{ih}" viewBox="0 0 {BADGE_ART_W} {BADGE_ART_H}" '
        f'preserveAspectRatio="xMidYMid slice"><image xlink:href="{png_data_uri(badge)}" '
        f'width="{BADGE_ART_W}" height="{BADGE_ART_H}"/></svg>')
    parts.append(
        f'<rect x="{DASH_X0}" y="{RULE_Y}" width="{DASH_X1 - DASH_X0}" height="{RULE_TH}" fill="#ffffff"/>'
        f'<text x="{TEXT_X}" y="{TEXT_BASELINE}" font-family="Liberation Sans" font-weight="bold" '
        f'font-size="{TEXT_SIZE}" letter-spacing="2" fill="#ffffff">{WORDMARK}</text>'
        f'<rect x="{rule_x0}" y="{RULE_Y}" width="{637 - rule_x0}" height="{RULE_TH}" fill="#ffffff"/>')
    parts.append("</svg>")
    return "".join(parts)


def theme0_tile(out_png, footage):
    # measure the wordmark's ink, then start the rule 12px after it
    with tempfile.TemporaryDirectory() as d:
        probe = os.path.join(d, "m.png")
        rasterise(theme0_svg(None), probe)
        ink = (decode_png(probe) > 128).any(axis=2)
        cols = np.where(ink.any(axis=0))[0]
        rule_x0 = int(cols.max()) + 12
    rasterise(theme0_svg(rule_x0, badge_art(footage)), out_png)


# ---------------------------------------------------------------------------
# Theme 1: six games, three columns by two rows, 2px black seams
# ---------------------------------------------------------------------------
T1_W, T1_H = 320, 240
GRID_COLS = ((0, 105), (107, 213), (215, 320))
GRID_ROWS = ((0, 119), (121, 240))
# per cell, left to right and top to bottom: the game's play picture and the
# point the cell is centred on, as fractions of the picture's width and height
# (where the player is)
GRID = (
    ("play-galaga88", 0.50, 0.55),
    ("play-splatter", 0.42, 0.55),
    ("play-dspirit", 0.50, 0.60),
    ("play-pacmania", 0.50, 0.50),
    ("play-shadowld", 0.35, 0.70),
    ("play-dangseed", 0.55, 0.45),
)
T1_TEXT_Y, T1_TEXT_SIZE, T1_STROKE = 114, 33, "#101820"


def theme1_tile(out_png, footage):
    parts = [
        f'<svg xmlns="http://www.w3.org/2000/svg" xmlns:xlink="http://www.w3.org/1999/xlink" '
        f'width="{T1_W}" height="{T1_H}"><defs>',
    ]
    cells = [(c, r) for r in GRID_ROWS for c in GRID_COLS]
    for k, ((x0, x1), (y0, y1)) in enumerate(cells):
        parts.append(f'<clipPath id="c{k}"><rect x="{x0}" y="{y0}" width="{x1 - x0}" height="{y1 - y0}"/></clipPath>')
    parts.append(f'</defs><rect width="{T1_W}" height="{T1_H}" fill="#000"/>')
    for k, ((x0, x1), (y0, y1)) in enumerate(cells):
        name, fx, fy = GRID[k]
        pic = load_picture(footage, name)
        ph, pw, _ = pic.shape
        # scaled to cover the cell, centred on the focus, the cell covered
        cw, ch = x1 - x0, y1 - y0
        f = max(cw / pw, ch / ph)
        w, h = round(pw * f), round(ph * f)
        img = resize(pic, w, h)
        x = round((x0 + x1) / 2 - fx * w)
        y = round((y0 + y1) / 2 - fy * h)
        x = min(x0, max(x1 - w, x))
        y = min(y0, max(y1 - h, y))
        parts.append(f'<g clip-path="url(#c{k})"><image xlink:href="{png_data_uri(img)}" x="{x}" y="{y}" '
                     f'width="{w}" height="{h}"/></g>')
    parts.append(
        f'<text x="{T1_W // 2}" y="{T1_TEXT_Y}" text-anchor="middle" font-family="Liberation Sans Narrow" '
        f'font-weight="bold" font-style="italic" font-size="{T1_TEXT_SIZE}" letter-spacing="1" '
        f'fill="#ffffff" stroke="{T1_STROKE}" stroke-width="3" paint-order="stroke fill">{WORDMARK}</text>')
    parts.append("</svg>")
    rasterise("".join(parts), out_png)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--footage", metavar="DIR", required=True, help="frames from tools/capture_footage.sh")
    ap.add_argument("--bootloader", metavar="DIR", required=True, help="pico-bootLoader emu/assets directory")
    args = ap.parse_args()

    for theme, make in (("0", theme0_tile), ("1", theme1_tile)):
        path = os.path.join(args.bootloader, "themes", theme, "namcos1.png")
        make(path, args.footage)
        print("wrote", path)
    return 0


if __name__ == "__main__":
    sys.exit(main())
