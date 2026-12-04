#!/usr/bin/env python3
# Copyright (c) 2026 Antmicro <www.antmicro.com>
# SPDX-License-Identifier: Apache-2.0
#
# Generates a self-contained, animated SVG preview of the running application
# (e.g. for embedding in a blog post), from the same sources as the firmware:
# romfs/gui*.xml for the screen layout, src/layout.h for the piano roll
# geometry and the romfs fonts, which are converted to paths.
#
# The sequencer plays PATTERN below with CSS animations only, so it also
# works as <img src="...svg">. The image scales to any size; CSS media
# queries inside it (evaluated against the size the image is displayed at)
# keep the lines one screen pixel wide when it is shrunk and drop the details
# that would be illegible.
#
# Usage: gen_preview_svg.py [--layout sd|hd|3x2|fhd] [--zephyr-version X.Y.Z]
#                           [-o output.svg]
# Requires fonttools and uharfbuzz.

import argparse
import re
import xml.etree.ElementTree as ET
from pathlib import Path

import uharfbuzz as hb
from fontTools.pens.svgPathPen import SVGPathPen
from fontTools.ttLib import TTFont

APP = Path(__file__).resolve().parent.parent
ROMFS = APP / "romfs"

LAYOUTS = {
    # name: (gui file, layout.h config, asset scale, image suffix)
    "sd": ("gui.xml", None, 1, ""),
    "hd": ("gui-hd.xml", "CONFIG_APP_LAYOUT_HD", 1.5, "-hd"),
    "3x2": ("gui-3x2.xml", "CONFIG_APP_LAYOUT_3X2", 1.5, "-3x2"),
    "fhd": ("gui-fhd.xml", "CONFIG_APP_LAYOUT_FHD", 2.25, "-fhd"),
}

# Colors, keep in sync with scripts/gen_assets.py and src/PianoRoll.cpp
PANEL_BG = "#121212"
PANEL_BORDER = "#2c2c2c"
ROW_WHITE = "#171717"
ROW_BLACK = "#101010"
LINE_ROW = "#1f1f1f"
LINE_OCTAVE = "#323232"
LINE_STEP = "#212121"
LINE_BEAT = "#3a3a3a"
KEY_WHITE = "#d8d8d8"
KEY_BLACK = "#1b1b1b"
KEY_LINE = "#a0a0a0"
KEY_LABEL = "#6e6e6e"
ICON = "#e9e9e9"
NOTE_COLOR = "#00bd70"
NOTE_PLAYING_COLOR = "#8cffcb"
PLAYHEAD_COLOR = "#262626"
WHITE_KEY_ACTIVE = "#00bd70"
BLACK_KEY_ACTIVE = "#008f55"
# src/ui.cpp
TEXT_COLOR = "#e9e9e9"
STATUS_OK_COLOR = "#00bd70"

NOTE_BASE = 48
# The pattern on the screen: (step, row), rows: 0 = C3
A3, B3, C4 = 9, 11, 12
PATTERN = [(0, C4), (2, B3), (3, C4), (4, A3), (6, C4), (8, B3), (9, C4), (10, A3)]
BPM = 60
STATUS_TEXT = "USB audio  48 kHz / 16-bit"

# Inline icon + text gap in buttons (contentLayout="Inline")
ICON_GAP = 6


def parse_layout(config):
    """The #defines of src/layout.h for the given CONFIG_APP_LAYOUT_*"""
    text = (APP / "src" / "layout.h").read_text()
    sections, current, name = {}, None, None
    for line in text.splitlines():
        m = re.match(r"#(?:el)?if defined\((\w+)\)", line)
        if m:
            name = m.group(1)
            sections[name] = current = {}
            continue
        if line.startswith("#else"):
            sections[None] = current = {}
            continue
        if line.startswith("#endif"):
            current = None
            continue
        m = re.match(r"#define\s+(\w+)\s+(\d+)\s*$", line)
        if m and current is not None:
            current[m.group(1)] = int(m.group(2))
    return sections[config]


def is_black(row):
    return (NOTE_BASE + row) % 12 in (1, 3, 6, 8, 10)


def color(argb):
    return "#" + argb[-6:].lower()


def fmt(v):
    return f"{v:.2f}".rstrip("0").rstrip(".")


class Fonts:
    """Text to paths: each glyph is defined once and <use>d"""

    def __init__(self):
        self.fonts = {}
        self.defs = {}

    def load(self, name):
        if name not in self.fonts:
            path = ROMFS / "fonts" / f"{name}.ttf"
            data = path.read_bytes()
            face = hb.Face(data)
            tt = TTFont(path)
            self.fonts[name] = (hb.Font(face), tt, tt.getGlyphSet(), tt.getGlyphOrder(),
                                tt["head"].unitsPerEm, tt["OS/2"].sCapHeight)
        return self.fonts[name]

    def glyph(self, name, gid):
        _, _, glyphset, order, _, _ = self.load(name)
        key = f"{name}-{gid}"
        if key not in self.defs:
            pen = SVGPathPen(glyphset)
            glyphset[order[gid]].draw(pen)
            self.defs[key] = pen.getCommands()
        return key

    def measure(self, name, text):
        font, _, _, _, upem, cap = self.load(name)
        buf = hb.Buffer()
        buf.add_str(text)
        buf.guess_segment_properties()
        hb.shape(font, buf)
        return buf, sum(p.x_advance for p in buf.glyph_positions), upem, cap

    def text(self, font_spec, text, x, y, w, h, align, fill, cls=""):
        """A grvl label: text aligned in the box, centered vertically"""
        name, size = font_spec.rsplit("-", 1)
        size = float(size)
        buf, advance, upem, cap = self.measure(name, text)
        s = size / upem
        width = advance * s
        if align == "Center":
            tx = x + (w - width) / 2
        elif align == "Right":
            tx = x + w - width
        else:
            tx = x
        ty = y + h / 2 + cap * s / 2
        uses, pen_x = [], 0
        for info, pos in zip(buf.glyph_infos, buf.glyph_positions):
            key = self.glyph(name, info.codepoint)
            if self.defs[key]:
                uses.append(f'<use href="#{key}" x="{pen_x + pos.x_offset}"/>')
            pen_x += pos.x_advance
        cls = f' class="{cls}"' if cls else ""
        return (f'<g{cls} fill="{fill}" transform="translate({fmt(tx)} {fmt(ty)}) '
                f'scale({s:.6f} -{s:.6f})">{"".join(uses)}</g>')

    def svg_defs(self):
        return "".join(f'<path id="{k}" d="{d}"/>' for k, d in self.defs.items() if d)


def icon(name, x, y, scale):
    """The button icons of scripts/gen_assets.py, as vectors"""
    if name == "play":
        w, h = 10 * scale, 12 * scale
        return w, h, (f'<path fill="{ICON}" d="M{fmt(x + scale / 4)} {fmt(y)}'
                      f'L{fmt(x + w)} {fmt(y + h / 2)}L{fmt(x + scale / 4)} {fmt(y + h)}Z"/>')
    if name == "stop":
        w = h = 10 * scale
        return w, h, (f'<rect fill="{ICON}" x="{fmt(x)}" y="{fmt(y)}" width="{fmt(w)}" '
                      f'height="{fmt(h)}" rx="{fmt(2 * scale)}"/>')
    if name == "clear":
        w = h = 10 * scale
        i = scale / 4
        return w, h, (f'<path stroke="{ICON}" stroke-width="{fmt(1.6 * scale)}" '
                      f'd="M{fmt(x + i)} {fmt(y + i)}L{fmt(x + w - i)} {fmt(y + h - i)}'
                      f'M{fmt(x + i)} {fmt(y + h - i)}L{fmt(x + w - i)} {fmt(y + i)}"/>')
    raise ValueError(name)


def box(x, y, w, h, el):
    """A grvl box border: 1px inside the element, rounded"""
    out = []
    r = float(el.get("borderArcRadius", 0))
    bg = el.get("backgroundColor")
    border = el.get("borderColor")
    if bg:
        out.append(f'<rect x="{fmt(x)}" y="{fmt(y)}" width="{fmt(w)}" height="{fmt(h)}" '
                   f'rx="{fmt(r)}" fill="{color(bg)}"/>')
    if border:
        out.append(f'<rect class="ln" x="{fmt(x + .5)}" y="{fmt(y + .5)}" width="{fmt(w - 1)}" '
                   f'height="{fmt(h - 1)}" rx="{fmt(max(r - .5, 0))}" fill="none" '
                   f'stroke="{color(border)}"/>')
    return out


def piano_roll(L, x0, y0, scale, loop_s):
    """The roll.png artwork plus the PianoRoll widget, playing"""
    kw, bkw, cw, ch = L["KEYS_W"], L["BLACK_KEY_W"], L["CELL_W"], L["CELL_H"]
    steps, rows, pad, inset = L["STEPS"], L["ROWS"], L["PANEL_PAD"], L["NOTE_INSET"]
    roll_w, roll_h = kw + steps * cw, rows * ch
    gx = x0 + kw

    def top(row):
        return y0 + (rows - 1 - row) * ch

    out = []
    pw, ph = roll_w + 2 * pad, roll_h + 2 * pad
    r = round(12 * scale)
    out.append(f'<rect x="{x0 - pad + .5}" y="{y0 - pad + .5}" width="{pw - 1}" height="{ph - 1}" '
               f'rx="{r - .5}" fill="{PANEL_BG}" stroke="{PANEL_BORDER}" class="ln"/>')

    # Grid rows
    for row in range(rows):
        if is_black(row):
            out.append(f'<rect x="{gx}" y="{top(row)}" width="{steps * cw + 1}" height="{ch}" '
                       f'fill="{ROW_BLACK}"/>')
    out.insert(1, f'<rect x="{gx}" y="{y0}" width="{steps * cw + 1}" height="{roll_h}" '
                  f'fill="{ROW_WHITE}"/>')

    # Playhead, under the horizontal lines and right of the vertical ones
    out.append(f'<rect id="playhead" x="{gx + 1}" y="{y0}" width="{cw - 1}" height="{roll_h}" '
               f'fill="{PLAYHEAD_COLOR}"/>')

    # Horizontal lines at the top of each row, stronger between B and C
    rl, ol = [], []
    for row in range(rows):
        octave = (NOTE_BASE + row) % 12 == 11
        (ol if octave else rl).append(f"M{gx} {top(row) + .5}h{steps * cw}")
    ol.append(f"M{gx} {y0 + roll_h + .5}h{steps * cw}")
    out.append(f'<path class="ln rows" stroke="{LINE_ROW}" d="{"".join(rl)}"/>')
    out.append(f'<path class="ln" stroke="{LINE_OCTAVE}" d="{"".join(ol)}"/>')

    # Vertical lines at the left edge of each step, stronger on beats
    sl, bl = [], []
    for step in range(steps + 1):
        (bl if step % 4 == 0 else sl).append(f"M{gx + step * cw + .5} {y0}v{roll_h + 1}")
    out.append(f'<path class="ln steps" stroke="{LINE_STEP}" d="{"".join(sl)}"/>')
    out.append(f'<path class="ln" stroke="{LINE_BEAT}" d="{"".join(bl)}"/>')

    # Keyboard: one row per semitone
    out.append(f'<rect x="{x0}" y="{y0}" width="{kw}" height="{roll_h}" fill="{KEY_WHITE}"/>')
    kl = []
    for row in range(rows):
        y = top(row)
        pc = (NOTE_BASE + row) % 12
        if is_black(row):
            out.append(f'<rect x="{x0}" y="{y}" width="{bkw}" height="{ch}" fill="{KEY_BLACK}"/>')
            # White key boundaries run through the middle of the black keys
            kl.append(f"M{x0 + bkw} {y + ch // 2 + .5}H{x0 + kw}")
        elif pc in (4, 11) and row + 1 < rows:
            kl.append(f"M{x0} {y + .5}h{kw}")
    out.append(f'<path class="ln" stroke="{KEY_LINE}" d="{"".join(kl)}"/>')

    # Pattern
    cells = PATTERN
    # The firmware puts a note NOTE_INSET away from the top-left grid lines and
    # 1px away from the bottom-right ones; centered here, as the difference
    # shows when the vector image is enlarged. The cell interior starts right of
    # / below the 1px grid line.
    for step, row in cells:
        out.append(f'<rect class="n s{step}" x="{fmt(gx + step * cw + 1 + inset / 2)}" '
                   f'y="{fmt(top(row) + 1 + inset / 2)}" '
                   f'width="{cw - inset - 1}" height="{ch - inset - 1}" rx="{fmt(3 * scale)}"/>')

    # Sounding keys, hidden unless their row has a note at the current step
    key_steps = {}
    for step, row in cells:
        key_steps.setdefault(row, set()).add(step)
    for row in sorted(key_steps):
        black = is_black(row)
        out.append(f'<rect class="k r{row}" x="{x0 + 1}" y="{top(row) + 1}" '
                   f'width="{(bkw if black else kw) - 2}" height="{ch - 1}" '
                   f'fill="{BLACK_KEY_ACTIVE if black else WHITE_KEY_ACTIVE}"/>')

    # C labels on the keys, drawn later with the other text
    labels = [(f"C{(NOTE_BASE + row) // 12 - 1}", top(row)) for row in range(rows)
              if (NOTE_BASE + row) % 12 == 0]

    # Animations: all have the length of one loop and start together
    css = []
    pct = lambda step: f"{100 * step / steps:.4f}%"  # noqa: E731
    css.append(f"#playhead{{animation:ph {loop_s:.4f}s steps({steps},end) infinite}}"
               f"@keyframes ph{{to{{transform:translateX({steps * cw}px)}}}}")
    css.append(f".n{{fill:{NOTE_COLOR}}}.k{{opacity:0}}")
    for step in sorted({s for s, _ in cells}):
        css.append(f".s{step}{{animation:s{step} {loop_s:.4f}s step-end infinite}}"
                   f"@keyframes s{step}{{0%,100%{{fill:{NOTE_COLOR}}}"
                   f"{pct(step)}{{fill:{NOTE_PLAYING_COLOR}}}"
                   f"{pct(step + 1)}{{fill:{NOTE_COLOR}}}}}")
    for row, on in key_steps.items():
        frames = ["0%,100%{opacity:0}"] if 0 not in on else ["0%{opacity:1}", "100%{opacity:0}"]
        for step in range(steps):
            if step in on and step - 1 not in on:
                frames.append(f"{pct(step)}{{opacity:1}}")
            if step in on and step + 1 not in on and step + 1 < steps:
                frames.append(f"{pct(step + 1)}{{opacity:0}}")
        css.append(f".r{row}{{animation:r{row} {loop_s:.4f}s step-end infinite}}"
                   f"@keyframes r{row}{{{''.join(frames)}}}")

    return out, labels, "".join(css)


# Vector logos in app/assets, with the part of the PNG they cover in romfs
# (fractions of its size: the zephyr images are padded squares)
LOGOS = {
    "grvl": (0, 0, 1, 1),
    "zephyr": (7 / 68, 16 / 68, 56 / 68, 34 / 68),
}


def logo(name, x, y, w, h):
    """app/assets/<name>.svg fitted into the box, centered, inlined"""
    root = ET.parse(APP / "assets" / f"{name}.svg").getroot()
    vx, vy, vw, vh = (float(v) for v in root.get("viewBox").split())
    s = min(w / vw, h / vh)
    tx, ty = x + (w - vw * s) / 2 - vx * s, y + (h - vh * s) / 2 - vy * s
    ET.register_namespace("", "http://www.w3.org/2000/svg")
    inner = "".join(ET.tostring(child, encoding="unicode").replace(
        ' xmlns="http://www.w3.org/2000/svg"', "") for child in root)
    return f'<g transform="translate({fmt(tx)} {fmt(ty)}) scale({s:.6f})">{inner}</g>'


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--layout", choices=LAYOUTS, default="hd")
    ap.add_argument("--zephyr-version", default="4.5.0",
                    help="shown in the top right corner like KERNEL_VERSION_STRING")
    ap.add_argument("-o", "--output", type=Path,
                    default=APP.parent / "docs" / "piano-roll-preview.svg")
    args = ap.parse_args()

    gui, config, scale, suffix = LAYOUTS[args.layout]
    L = parse_layout(config)
    view = ET.parse(ROMFS / gui).getroot().find("customView")
    sw, sh = {"sd": (640, 480), "hd": (1280, 720), "3x2": (1080, 720),
              "fhd": (1920, 1080)}[args.layout]
    loop_s = L["STEPS"] * 60 / (BPM * 4)

    fonts = Fonts()
    body, text = [], []
    css = []

    # Runtime state of a playing sequencer, see src/main.cpp and src/ui.cpp
    texts = {
        "version": f"ZEPHYR V{args.zephyr_version}",
        "bpm": f"{BPM} BPM",
        "status": STATUS_TEXT,
    }
    hidden = {"play", "cursor"}
    shown = {"stop"}
    classes = {"hint": "hint", "version": "small", "status": "small", "status_dot": "small"}
    colors = {"status": TEXT_COLOR, "status_dot": STATUS_OK_COLOR}

    def walk(parent, ox, oy):
        for el in parent:
            eid = el.get("id")
            if eid in hidden or (el.get("visible") == "false" and eid not in shown):
                continue
            x, y = ox + int(el.get("x", 0)), oy + int(el.get("y", 0))
            w, h = int(el.get("width", 0)), int(el.get("height", 0))
            tag = el.tag
            if tag == "image":
                cid = el.get("contentId")
                if cid == "roll":
                    continue  # drawn with the pianoRoll
                path = ROMFS / "images" / f"{cid}{suffix}.png"
                iw, ih = (int.from_bytes(path.read_bytes()[o:o + 4], "big") for o in (16, 20))
                bx, by, bw, bh = LOGOS[cid]
                body.append(logo(cid, x + bx * iw, y + by * ih, bw * iw, bh * ih))
            elif tag == "pianoRoll":
                roll, labels, roll_css = piano_roll(L, x, y, scale, loop_s)
                body.extend(roll)
                css.append(roll_css)
                for label, ly in labels:
                    text.append(fonts.text(f"geistmono-medium-{round(9 * scale)}", label,
                                           x, ly, L["KEYS_W"] - round(4 * scale), L["CELL_H"],
                                           "Right", KEY_LABEL, "small"))
            elif tag == "label":
                fill = colors.get(eid, color(el.get("textColor")))
                text.append(fonts.text(el.get("font"), texts.get(eid, el.get("text")),
                                       x, y, w, h, el.get("alignment", "Left"), fill,
                                       classes.get(eid, "")))
            elif tag == "division":
                rects = box(x, y, w, h, el)
                if eid in colors:
                    rects[0] = rects[0].replace(color(el.get("backgroundColor")), colors[eid])
                if eid in classes:
                    rects = [f'<g class="{classes[eid]}">{"".join(rects)}</g>']
                body.extend(rects)
                walk(el, x, y)
            elif tag == "button":
                body.extend(box(x, y, w, h, el))
                label = el.get("text")
                font = el.get("font")
                name, size = font.rsplit("-", 1)
                _, adv, upem, _ = fonts.measure(name, label)
                tw = adv * float(size) / upem
                img = el.get("image")
                if img:
                    iw, ih, _ = icon(img, 0, 0, scale)
                    total = iw + ICON_GAP * scale + tw
                    ix = x + (w - total) / 2
                    body.append(icon(img, ix, y + (h - ih) / 2, scale)[2])
                    text.append(fonts.text(font, label, ix + iw + ICON_GAP * scale, y, tw, h,
                                           "Left", color(el.get("textColor"))))
                else:
                    text.append(fonts.text(font, label, x, y, w, h, "Center",
                                           color(el.get("textColor"))))

    walk(view, 0, 0)

    # Level of detail, by the width the image is displayed at
    css.append(
        ".ln{stroke-width:1px}"
        # Below the native size: keep the lines one screen pixel wide
        f"@media (max-width:{sw - 1}px){{.ln{{vector-effect:non-scaling-stroke}}}}"
        # Drop the text that would be too small to read, then the finest lines
        f"@media (max-width:{round(sw * .55)}px){{.hint{{display:none}}}}"
        f"@media (max-width:{round(sw * .4)}px){{.small{{display:none}}}}"
        f"@media (max-width:{round(sw * .3)}px){{.rows,.steps{{display:none}}}}"
        "@media (prefers-reduced-motion:reduce){*{animation-play-state:paused!important}}"
    )

    bg = color(view.get("backgroundColor"))
    svg = (
        f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 {sw} {sh}" width="{sw}" '
        f'height="{sh}" role="img" aria-labelledby="t">'
        f'<title id="t">GRVL Piano Roll running on Zephyr RTOS</title>'
        f'<style>{"".join(css)}</style>'
        f'<defs>{fonts.svg_defs()}</defs>'
        f'<rect width="{sw}" height="{sh}" fill="{bg}"/>'
        f'{"".join(body)}{"".join(text)}</svg>\n'
    )
    args.output.parent.mkdir(parents=True, exist_ok=True)
    args.output.write_text(svg)
    print(f"{args.output}: {len(svg) // 1024} KiB")


if __name__ == "__main__":
    main()
