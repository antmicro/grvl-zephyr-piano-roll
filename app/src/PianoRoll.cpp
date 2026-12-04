/*
 * Copyright (c) 2026 Antmicro <www.antmicro.com>
 * SPDX-License-Identifier: Apache-2.0
 */

#include "PianoRoll.h"

#include <algorithm>

#include <grvl/Painter.h>

#include "layout.h"
#include "sequencer.h"
#include "synth.h"

namespace {

/* The notes and the playhead are images, their colors are in scripts/gen_assets.py */
constexpr uint32_t WHITE_KEY_ACTIVE_COLOR = 0xFF00BD70;
constexpr uint32_t BLACK_KEY_ACTIVE_COLOR = 0xFF008F55;

/* Short preview when a note is drawn into the grid */
constexpr uint16_t PREVIEW_GATE_MS = 180;

/* Local (widget) coordinates of the top-left corner of a row */
constexpr int32_t RowTop(int row)
{
	return (ROWS - 1 - row) * CELL_H;
}

} // namespace

const grvl::ImageContent *PianoRoll::noteImage = nullptr;
const grvl::ImageContent *PianoRoll::notePlayingImage = nullptr;
const grvl::ImageContent *PianoRoll::playheadImage = nullptr;

PianoRoll *PianoRoll::BuildFromXML(grvl::XmlElement xml)
{
	auto *roll = new PianoRoll();

	roll->InitFromXML(xml);
	/* The geometry is fixed by layout.h and the artwork */
	roll->SetSize(ROLL_W, ROLL_H);

	return roll;
}

int PianoRoll::RowAt(int32_t localY)
{
	return std::clamp<int>(ROWS - 1 - localY / CELL_H, 0, ROWS - 1);
}

int PianoRoll::StepAt(int32_t localX)
{
	return std::clamp<int>((localX - KEYS_W) / CELL_W, 0, STEPS - 1);
}

void PianoRoll::PressKeys(int row)
{
	const int note = NOTE_BASE + row;

	if (note == heldNote) {
		return;
	}

	if (heldNote >= 0) {
		synth_note_off(heldNote);
	}

	heldNote = note;
	synth_note_on(note, 0);
}

void PianoRoll::PaintCell(int step, int row)
{
	if (step == lastStep && row == lastRow) {
		return;
	}

	if (paintValue && row != lastRow) {
		synth_note_on(NOTE_BASE + row, PREVIEW_GATE_MS);
	}

	seq_set(step, row, paintValue);
	lastStep = step;
	lastRow = row;
}

void PianoRoll::Release()
{
	if (heldNote >= 0) {
		synth_note_off(heldNote);
		heldNote = -1;
	}

	mode = Mode::None;
	lastStep = -1;
	lastRow = -1;
}

void PianoRoll::ClearTouch()
{
	Release();
	Canvas::ClearTouch();
}

void PianoRoll::SyncPointer(bool pressed)
{
	if (!pressed && mode != Mode::None) {
		Release();
	}
}

grvl::Touch::TouchResponse PianoRoll::ProcessTouch(const grvl::Touch &tp, int32_t ParentX,
						   int32_t ParentY, int32_t modificator)
{
	const int32_t localX = tp.GetCurrentX() - ParentX - X;
	const int32_t localY = tp.GetCurrentY() - ParentY - Y;

	switch (tp.GetState()) {
	case grvl::Touch::Pressed:
		Release();

		if (!Visible || !IsTouchPointInObject(tp.GetStartX() - ParentX,
						      tp.GetStartY() - ParentY, modificator)) {
			return grvl::Touch::TouchNotApplicable;
		}

		if (localX < KEYS_W) {
			mode = Mode::Keys;
			PressKeys(RowAt(localY));
		} else {
			const int step = StepAt(localX);
			const int row = RowAt(localY);

			mode = Mode::Paint;
			paintValue = !seq_get(step, row);
			PaintCell(step, row);
		}
		return grvl::Touch::TouchHandled;

	case grvl::Touch::Moving:
		if (mode == Mode::Keys) {
			/* Glide over the keys, even slightly outside of them */
			PressKeys(RowAt(localY));
		} else if (mode == Mode::Paint) {
			PaintCell(StepAt(localX), RowAt(localY));
		} else {
			return grvl::Touch::TouchNotApplicable;
		}

		return grvl::Touch::TouchHandled;

	case grvl::Touch::Released:
		if (mode == Mode::None) {
			return grvl::Touch::TouchNotApplicable;
		}
		Release();
		return grvl::Touch::TouchReleased;

	default:
		return grvl::Touch::TouchNotApplicable;
	}
}

void PianoRoll::SetImages(const grvl::ImageContent *note, const grvl::ImageContent *notePlaying,
			  const grvl::ImageContent *playhead)
{
	noteImage = note;
	notePlayingImage = notePlaying;
	playheadImage = playhead;
}

void PianoRoll::Draw(grvl::Compositor &compositor, int32_t ParentRenderX, int32_t ParentRenderY)
{
	if (!Visible || noteImage == nullptr) {
		return;
	}

	const int playhead = seq_current_step();
	const int32_t x0 = ParentRenderX + X;
	const int32_t y0 = ParentRenderY + Y;
	const int32_t gridX = x0 + KEYS_W;

	/* Playhead - right of the vertical grid line of its column */
	if (playhead >= 0) {
		const int32_t playheadX = gridX + playhead * CELL_W + 1;

		if (playheadState == nullptr) {
			playheadState = compositor.CreateState(playheadX, y0, *playheadImage);
		} else {
			playheadState->SetPosition(playheadX, y0);
		}
		compositor.Enqueue(*playheadState);
	}

	/* Notes */
	for (int step = 0; step < STEPS; step++) {
		const uint32_t mask = seq_step_mask(step);
		const bool playing = step == playhead;

		for (int row = 0; row < ROWS; row++) {
			Note &note = notes[step * ROWS + row];

			if (!(mask & (1U << row))) {
				note.state = nullptr;
				continue;
			}

			const int32_t noteX = gridX + step * CELL_W + NOTE_INSET;
			const int32_t noteY = y0 + RowTop(row) + NOTE_INSET;

			if (note.state == nullptr || note.playing != playing) {
				note.state = compositor.CreateState(
					noteX, noteY, playing ? *notePlayingImage : *noteImage);
				note.playing = playing;
			} else {
				note.state->SetPosition(noteX, noteY);
			}
			compositor.Enqueue(*note.state);
		}
	}

	/* Keys that are sounding: the held one and the current step's notes */
	uint32_t active = seq_step_mask(playhead);

	if (heldNote >= 0) {
		active |= 1U << (heldNote - NOTE_BASE);
	}

	for (int row = 0; row < ROWS; row++) {
		if (!(active & (1U << row))) {
			continue;
		}

		auto &key = activeKeys[row];
		const int32_t keyY = y0 + RowTop(row) + 1;

		if (key == nullptr) {
			const bool black = row_is_black_key(row);

			key = compositor.CreateState(x0 + 1, keyY, (black ? BLACK_KEY_W : KEYS_W) - 2,
						     CELL_H - 1,
						     black ? BLACK_KEY_ACTIVE_COLOR : WHITE_KEY_ACTIVE_COLOR);
		} else {
			key->SetPosition(x0 + 1, keyY);
		}
		compositor.Enqueue(*key);
	}
}

void PianoRoll::Redraw(grvl::Painter &painter, int32_t x, int32_t y)
{
	// Not defined.
}
