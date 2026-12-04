#!/usr/bin/env python3
# Copyright (c) 2026 Antmicro <www.antmicro.com>
# SPDX-License-Identifier: Apache-2.0
#
# Copies the romfs directory to <output dir>, subsetting the TrueType fonts on
# the way. The full fonts cover thousands of glyphs while the GUI only uses
# ASCII, which shrinks them from ~1.5 MB to ~50 KB in total:
#  - only the glyphs for the given code points are kept,
#  - hinting is dropped, grvl does not use it,
#  - kerning is the only OpenType layout feature kept,
#  - variable fonts are pinned to their default instance (that is what grvl
#    renders anyway), which removes the variation tables.
#
# Usage: stage_romfs.py [--unicodes U+0020-007E] <romfs dir> <output dir>
#        (requires fonttools)

import argparse
import logging
import shutil
import sys
from pathlib import Path

try:
    from fontTools import subset
    from fontTools.ttLib import TTFont
    from fontTools.varLib import instancer
except ImportError:
    sys.exit("stage_romfs.py: fonttools is required (pip install fonttools)")

DEFAULT_UNICODES = "U+0020-007E"


def subset_font(src, dst, unicodes):
    options = subset.Options()
    options.hinting = False
    options.layout_features = ["kern"]

    # Keep the original timestamp, so the output is reproducible
    font = TTFont(src, recalcTimestamp=False)
    subsetter = subset.Subsetter(options)
    subsetter.populate(unicodes=unicodes)
    subsetter.subset(font)

    if "fvar" in font:
        # None pins an axis at its default value
        font = instancer.instantiateVariableFont(
            font, {axis.axisTag: None for axis in font["fvar"].axes})

    font.save(dst)


def main():
    parser = argparse.ArgumentParser(
        description="Copy romfs to the output directory, subsetting the fonts")
    parser.add_argument("--unicodes", default=DEFAULT_UNICODES,
                        help=f"code points to keep in the fonts (default: {DEFAULT_UNICODES})")
    parser.add_argument("romfs", type=Path)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()

    # fonttools warns about tables it drops (e.g. 'meta'), which is fine here
    logging.getLogger("fontTools").setLevel(logging.ERROR)

    unicodes = subset.parse_unicodes(args.unicodes)

    if args.output.exists():
        shutil.rmtree(args.output)

    for src in sorted(args.romfs.rglob("*")):
        dst = args.output / src.relative_to(args.romfs)
        if src.is_dir():
            dst.mkdir(parents=True, exist_ok=True)
            continue
        dst.parent.mkdir(parents=True, exist_ok=True)
        if src.suffix.lower() == ".ttf":
            subset_font(src, dst, unicodes)
            print(f"{src.relative_to(args.romfs)}: "
                  f"{src.stat().st_size} -> {dst.stat().st_size} bytes")
        else:
            shutil.copy2(src, dst)


if __name__ == "__main__":
    main()
