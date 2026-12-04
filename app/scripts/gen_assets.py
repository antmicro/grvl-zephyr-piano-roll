#!/usr/bin/env python3
# Copyright (c) 2026 Antmicro <www.antmicro.com>
# SPDX-License-Identifier: Apache-2.0
#
# Generates the static artwork of the piano roll (keyboard + grid panel) and
# the button icons. Geometry must match src/layout.h.
#
# Usage: gen_assets.py [--hd | --fhd | --3x2] <romfs dir>   (requires Pillow)
#
# --hd, --fhd and --3x2 generate the variants for 1280x720 (*-hd.png,
# CONFIG_APP_LAYOUT_HD), 1920x1080 (*-fhd.png, CONFIG_APP_LAYOUT_FHD) and
# 1080x720 (*-3x2.png, CONFIG_APP_LAYOUT_3X2): the same artwork with the
# geometry of layout.h for them (scaled by 1.5, 2.25 and 1.5, the grid
# stretched to the screen width), plus scaled copies of the hand-made logos
# and cursor.

import sys
from pathlib import Path

from PIL import Image, ImageDraw, ImageFont

VARIANTS = ("hd", "fhd", "3x2")
VARIANT = next((v for v in VARIANTS if f"--{v}" in sys.argv[1:]), "")
SCALE = {"": 1, "hd": 1.5, "fhd": 2.25, "3x2": 1.5}[VARIANT]
SUFFIX = f"-{VARIANT}" if VARIANT else ""

# --- keep in sync with src/layout.h ---------------------------------------
KEYS_W, BLACK_KEY_W, CELL_W, CELL_H, PANEL_PAD, NOTE_INSET = {
    "": (56, 34, 33, 13, 8, 2),
    "hd": (84, 51, 69, 20, 12, 3),
    "fhd": (126, 76, 103, 30, 18, 4),
    "3x2": (92, 56, 56, 20, 12, 3),
}[VARIANT]
STEPS = 16
ROWS = 24
NOTE_BASE = 48
NOTE_RADIUS = 3 * SCALE
# ---------------------------------------------------------------------------

ROLL_W = KEYS_W + STEPS * CELL_W
ROLL_H = ROWS * CELL_H

# Palette borrowed from the greeter demo
PANEL_BG = (18, 18, 18)
PANEL_BORDER = (44, 44, 44)
ROW_WHITE = (23, 23, 23)
ROW_BLACK = (16, 16, 16)
LINE_ROW = (31, 31, 31)
LINE_OCTAVE = (50, 50, 50)
LINE_STEP = (33, 33, 33)
LINE_BEAT = (58, 58, 58)
KEY_WHITE = (216, 216, 216)
KEY_BLACK = (27, 27, 27)
KEY_LINE = (160, 160, 160)
KEY_LABEL = (110, 110, 110)
ICON = (233, 233, 233)
SCREEN_BG = (16, 16, 16)  # backgroundColor of the main view in gui*.xml
# keep in sync with src/PianoRoll.cpp
NOTE_COLOR = (0x00, 0xBD, 0x70)
NOTE_PLAYING_COLOR = (0x8C, 0xFF, 0xCB)
PLAYHEAD_COLOR = (0x26, 0x26, 0x26)

SS = 4  # supersampling factor for anti-aliased shapes


def is_black(row):
    return (NOTE_BASE + row) % 12 in (1, 3, 6, 8, 10)


def row_top(row):
    return (ROWS - 1 - row) * CELL_H


def rounded_mask(size, radius):
    w, h = size
    big = Image.new("L", (w * SS, h * SS), 0)
    ImageDraw.Draw(big).rounded_rectangle(
        (0, 0, w * SS - 1, h * SS - 1), radius=radius * SS, fill=255)
    return big.resize((w, h), Image.LANCZOS)


def gen_roll(romfs):
    w, h = ROLL_W + 2 * PANEL_PAD, ROLL_H + 2 * PANEL_PAD
    img = Image.new("RGB", (w, h), PANEL_BG)
    d = ImageDraw.Draw(img)
    ox, oy = PANEL_PAD, PANEL_PAD
    gx = ox + KEYS_W

    # Grid rows
    for row in range(ROWS):
        y = oy + row_top(row)
        d.rectangle((gx, y, gx + STEPS * CELL_W, y + CELL_H - 1),
                    fill=ROW_BLACK if is_black(row) else ROW_WHITE)

    # Horizontal lines at the top of each row, stronger between B and C
    for row in range(ROWS):
        y = oy + row_top(row)
        octave = (NOTE_BASE + row) % 12 == 11
        d.line((gx, y, gx + STEPS * CELL_W, y), fill=LINE_OCTAVE if octave else LINE_ROW)
    d.line((gx, oy + ROLL_H, gx + STEPS * CELL_W, oy + ROLL_H), fill=LINE_OCTAVE)

    # Vertical lines at the left edge of each step, stronger on beats
    for step in range(STEPS + 1):
        x = gx + step * CELL_W
        d.line((x, oy, x, oy + ROLL_H), fill=LINE_BEAT if step % 4 == 0 else LINE_STEP)

    # Keyboard: one row per semitone
    for row in range(ROWS):
        y = oy + row_top(row)
        d.rectangle((ox, y, ox + KEYS_W - 1, y + CELL_H - 1), fill=KEY_WHITE)

    for row in range(ROWS):
        y = oy + row_top(row)
        pc = (NOTE_BASE + row) % 12
        if is_black(row):
            d.rectangle((ox, y, ox + BLACK_KEY_W - 1, y + CELL_H - 1), fill=KEY_BLACK)
            # White key boundaries run through the middle of the black keys
            mid = y + CELL_H // 2
            d.line((ox + BLACK_KEY_W, mid, ox + KEYS_W - 1, mid), fill=KEY_LINE)
        elif pc in (4, 11) and row + 1 < ROWS:
            # E|F and B|C: neighbouring white keys
            d.line((ox, y, ox + KEYS_W - 1, y), fill=KEY_LINE)

    font = ImageFont.truetype(str(romfs / "fonts" / "geistmono-medium.ttf"), round(9 * SCALE))
    for row in range(ROWS):
        if (NOTE_BASE + row) % 12 == 0:
            label = f"C{(NOTE_BASE + row) // 12 - 1}"
            y = oy + row_top(row) + CELL_H // 2
            d.text((ox + KEYS_W - round(4 * SCALE), y), label, font=font, fill=KEY_LABEL, anchor="rm")

    # Rounded panel with a 1px border, transparent corners
    border = Image.new("RGB", (w, h), PANEL_BORDER)
    inner = rounded_mask((w - 2, h - 2), round(12 * SCALE) - 1)
    framed = border.copy()
    framed.paste(img.crop((1, 1, w - 1, h - 1)), (1, 1), inner)
    out = framed.convert("RGBA")
    out.putalpha(rounded_mask((w, h), round(12 * SCALE)))
    if VARIANT:
        # Opaque, with the corners blended over the screen background: it is
        # then copied instead of blended, which halves the memory reads
        bg = Image.new("RGBA", (w, h), SCREEN_BG + (255,))
        bg.alpha_composite(out)
        out = bg.convert("RGB")
    out.save(romfs / "images" / f"roll{SUFFIX}.png")


def gen_note(romfs, name, color):
    # A note fills a grid cell up to the grid lines of the next one
    w, h = CELL_W - NOTE_INSET - 1, CELL_H - NOTE_INSET - 1
    note = Image.new("RGBA", (w, h), color + (0,))
    note.putalpha(rounded_mask((w, h), NOTE_RADIUS))
    note.save(romfs / "images" / f"{name}{SUFFIX}.png")


def gen_playhead(romfs):
    # The playhead column: highlighted cell interiors with the horizontal grid
    # lines of the artwork between them, opaque, drawn over the artwork
    w, h = CELL_W - 1, ROLL_H
    img = Image.new("RGB", (w, h), PLAYHEAD_COLOR)
    d = ImageDraw.Draw(img)
    for row in range(ROWS):
        octave = (NOTE_BASE + row) % 12 == 11
        d.line((0, row_top(row), w - 1, row_top(row)), fill=LINE_OCTAVE if octave else LINE_ROW)
    img.save(romfs / "images" / f"playhead{SUFFIX}.png")


def gen_icon(romfs, name, size, draw_fn):
    w, h = round(size[0] * SCALE), round(size[1] * SCALE)
    big = Image.new("L", (w * SS, h * SS), 0)
    draw_fn(ImageDraw.Draw(big), w * SS, h * SS)
    alpha = big.resize((w, h), Image.LANCZOS)
    icon = Image.new("RGBA", (w, h), ICON + (0,))
    icon.putalpha(alpha)
    icon.save(romfs / "images" / f"{name}{SUFFIX}.png")


def scale_image(romfs, name):
    img = Image.open(romfs / "images" / f"{name}.png").convert("RGBA")
    size = (round(img.width * SCALE), round(img.height * SCALE))
    # Resample with premultiplied alpha, so transparent pixels do not bleed in
    img.convert("RGBa").resize(size, Image.LANCZOS).convert("RGBA").save(
        romfs / "images" / f"{name}{SUFFIX}.png")


def main():
    args = [a for a in sys.argv[1:] if a.lstrip("-") not in VARIANTS]
    romfs = Path(args[0]) if args else Path(__file__).parent.parent / "romfs"

    gen_roll(romfs)
    gen_note(romfs, "note", NOTE_COLOR)
    gen_playhead(romfs)
    gen_note(romfs, "note_playing", NOTE_PLAYING_COLOR)
    gen_icon(romfs, "play", (10, 12),
             lambda d, w, h: d.polygon([(SS, 0), (w - 1, h / 2), (SS, h - 1)], fill=255))
    gen_icon(romfs, "stop", (10, 10),
             lambda d, w, h: d.rounded_rectangle((0, 0, w - 1, h - 1), radius=2 * SCALE * SS, fill=255))
    gen_icon(romfs, "clear", (10, 10),
             lambda d, w, h: (d.line((SS, SS, w - SS, h - SS), fill=255, width=int(1.6 * SCALE * SS)),
                              d.line((SS, h - SS, w - SS, SS), fill=255, width=int(1.6 * SCALE * SS))))
    if VARIANT:
        for name in ("cursor", "grvl", "zephyr"):
            scale_image(romfs, name)


if __name__ == "__main__":
    main()
