/*
 * Copyright (c) 2026 Antmicro <www.antmicro.com>
 * SPDX-License-Identifier: Apache-2.0
 *
 * Piano roll geometry. The static artwork (romfs/images/roll.png) is generated
 * by scripts/gen_assets.py from the same numbers - keep both in sync.
 */

#ifndef PIANO_ROLL_LAYOUT_H
#define PIANO_ROLL_LAYOUT_H

#if defined(CONFIG_APP_LAYOUT_FHD)

/* 1920x1080, see romfs/gui-fhd.xml: the 1280x720 layout scaled by 1.5 */
#define ROLL_X          73
#define ROLL_Y          162
#define KEYS_W          126
#define BLACK_KEY_W     76
#define STEPS           16
#define ROWS            24
#define CELL_W          103
#define CELL_H          30
#define PANEL_PAD       18
#define NOTE_INSET      4

#elif defined(CONFIG_APP_LAYOUT_3X2)

/*
 * 1080x720 (3:2), see romfs/gui-3x2.xml: the 1280x720 layout narrowed to
 * 1080 pixels, with wider keys and narrower steps to fill the width.
 */
#define ROLL_X          46
#define ROLL_Y          108
#define KEYS_W          92
#define BLACK_KEY_W     56
#define STEPS           16
#define ROWS            24
#define CELL_W          56
#define CELL_H          20
#define PANEL_PAD       12
#define NOTE_INSET      3

#elif defined(CONFIG_APP_LAYOUT_HD)

/*
 * 1280x720, see romfs/gui-hd.xml: the elements of the 640x480 design scaled
 * by 1.5, with the piano roll stretched over the whole width.
 */
#define ROLL_X          46
#define ROLL_Y          108
#define KEYS_W          84
#define BLACK_KEY_W     51
#define STEPS           16
#define ROWS            24
#define CELL_W          69
#define CELL_H          20
#define PANEL_PAD       12
#define NOTE_INSET      3

#else

/* Top-left corner of the playable area (keys + grid), in screen pixels */
#define ROLL_X          28
#define ROLL_Y          72

/* Keyboard column on the left */
#define KEYS_W          56
#define BLACK_KEY_W     34

/* Sequencer grid */
#define STEPS           16
#define ROWS            24
#define CELL_W          33
#define CELL_H          13

/* The artwork panel surrounds the playable area with this padding */
#define PANEL_PAD       8

/* Notes: gap to the top-left grid lines of the cell */
#define NOTE_INSET      2

#endif /* CONFIG_APP_LAYOUT_* */

#define GRID_X          (ROLL_X + KEYS_W)
#define ROLL_W          (KEYS_W + STEPS * CELL_W)
#define ROLL_H          (ROWS * CELL_H)

/* MIDI note of the bottom row (C3). Row 0 is the bottom one. */
#define NOTE_BASE       48

static inline int row_is_black_key(int row)
{
	const int pc = (NOTE_BASE + row) % 12;

	return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

#endif /* PIANO_ROLL_LAYOUT_H */
