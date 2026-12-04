/*
 * Copyright (c) 2026 Antmicro <www.antmicro.com>
 * SPDX-License-Identifier: Apache-2.0
 *
 * Piano roll widget for grvl, registered from the application (no grvl changes
 * needed) and used in gui.xml as <pianoRoll x=".." y=".." />.
 *
 * The keyboard and the grid are a static image placed underneath this widget,
 * so it only has to draw the dynamic parts: the playhead, the notes and the
 * keys that currently sound. Hit testing is plain arithmetic on the layout.
 */

#ifndef PIANO_ROLL_WIDGET_H
#define PIANO_ROLL_WIDGET_H

#include <grvl/component/Canvas.h>
#include <grvl/ImageContent.h>
#include "../src/render/RasterizerState.h"
#include "../src/render/Compositor.h"
#include <array>
#include <memory>

#include "layout.h"

class PianoRoll : public grvl::Canvas {
public:
	static constexpr const char *name = "PianoRoll";

	static PianoRoll *BuildFromXML(grvl::XmlElement xml);

	void Draw(grvl::Compositor &compositor, int32_t ParentRenderX, int32_t ParentRenderY) override;
	void Redraw(grvl::Painter &painter, int32_t x, int32_t y) override;
	grvl::Touch::TouchResponse ProcessTouch(const grvl::Touch &tp, int32_t ParentX,
						int32_t ParentY, int32_t modificator = 0) override;

	void ClearTouch() override;

	/*
	 * Safety net called every frame with the raw mouse button state: useful in case if grvl
	 * ever drops the touch without delivering a release.
	 */
	void SyncPointer(bool pressed);

	static void SetImages(const grvl::ImageContent *note, const grvl::ImageContent *notePlaying,
			      const grvl::ImageContent *playhead);

private:
	enum class Mode {
		None,
		Keys,  /* playing live on the keyboard */
		Paint, /* drawing notes into the grid */
	};

	Mode mode { Mode::None };
	int heldNote { -1 };
	bool paintValue { false };
	int lastStep { -1 };
	int lastRow { -1 };

	struct Note {
		std::unique_ptr<grvl::RasterizerState> state;
		bool playing { false };
	};

	std::array<Note, STEPS * ROWS> notes;
	std::unique_ptr<grvl::RasterizerState> playheadState;
	std::array<std::unique_ptr<grvl::RasterizerState>, ROWS> activeKeys;

	static const grvl::ImageContent *noteImage;
	static const grvl::ImageContent *notePlayingImage;
	static const grvl::ImageContent *playheadImage;

	static int RowAt(int32_t localY);
	static int StepAt(int32_t localX);

	void PressKeys(int row);
	void PaintCell(int step, int row);
	void Release();
};

#endif /* PIANO_ROLL_WIDGET_H */
