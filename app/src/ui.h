/*
 * Copyright (c) 2026 Antmicro <www.antmicro.com>
 * SPDX-License-Identifier: Apache-2.0
 *
 * GUI glue shared by the Zephyr application and the desktop preview:
 * assets, widget/callback registration, keyboard shortcuts and the status bar.
 */

#ifndef PIANO_ROLL_UI_H
#define PIANO_ROLL_UI_H

#include <filesystem>

#include <grvl/Manager.h>
#include <grvl/component/Label.h>

#include "audio_status.h"

namespace ui {

/* Fonts and images from the romfs directory */
void LoadAssets(const std::filesystem::path &romfs, grvl::Manager &manager);

/* The PianoRoll widget and button callbacks, call before BuildFromXML() */
void Register(grvl::Manager &manager);

enum class Key {
	PlayStop,
	TempoUp,
	TempoDown,
	Clear,
};

void HandleKey(Key key);

/* Mirrors the sequencer and audio state into the widgets that show them */
class StatusView {
public:
	/* audio_name is shown in the status bar, e.g. "USB audio" */
	StatusView(grvl::Manager &manager, const char *audio_name);

	/* Returns true if anything visible changed */
	bool Update();

private:
	const char *audioName;
	grvl::Component *play;
	grvl::Component *stop;
	grvl::Component *dot;
	grvl::Label *status;
	grvl::Label *bpm;

	bool shownPlaying { false };
	int shownBpm { -1 };
	struct audio_status shownAudio { AUDIO_ERROR, 0, 0, 0 };

	void ShowAudio(const struct audio_status &audio);
};

} // namespace ui

#endif /* PIANO_ROLL_UI_H */
