/*
 * Copyright (c) 2026 Antmicro <www.antmicro.com>
 * SPDX-License-Identifier: Apache-2.0
 *
 * Desktop (SDL2) preview of the piano roll. Mirrors app/src/main.cpp, with SDL
 * mouse/keyboard instead of USB HID and SDL audio instead of USB audio.
 */

#include <cstdio>
#include <cstdlib>
#include <filesystem>

#include <SDL.h>

#include <grvl/grvl.h>
#include <grvl/Manager.h>
#include <grvl/component/Label.h>
#include <grvl/platform/LinuxDesktopApp.h>

#include "PianoRoll.h"
#include "romfs.h"
#include "sdl_audio.h"
#include "sequencer.h"
#include "ui.h"

/* Set by PIANO_ROLL_LAYOUT in CMakeLists.txt */
static constexpr int WIDTH = PIANO_ROLL_WIDTH;
static constexpr int HEIGHT = PIANO_ROLL_HEIGHT;
static constexpr Uint32 FRAME_MS = 1000 / 60;

static bool mouse_down;
/* A press not yet seen by the GUI, so short clicks between frames are not lost */
static bool press_latched;

/* Same shortcuts as with a USB keyboard on the board, plus Esc to quit */
static bool handle_events()
{
	SDL_Event event;

	while (SDL_PollEvent(&event)) {
		if (event.type == SDL_QUIT) {
			return false;
		}

		if ((event.type == SDL_MOUSEBUTTONDOWN || event.type == SDL_MOUSEBUTTONUP) &&
		    event.button.button == SDL_BUTTON_LEFT) {
			mouse_down = event.type == SDL_MOUSEBUTTONDOWN;
			press_latched |= mouse_down;
			continue;
		}

		if (event.type != SDL_KEYDOWN || event.key.repeat) {
			continue;
		}

		switch (event.key.keysym.sym) {
		case SDLK_ESCAPE:
			return false;
		case SDLK_SPACE:
			ui::HandleKey(ui::Key::PlayStop);
			break;
		case SDLK_UP:
			ui::HandleKey(ui::Key::TempoUp);
			break;
		case SDLK_DOWN:
			ui::HandleKey(ui::Key::TempoDown);
			break;
		case SDLK_DELETE:
		case SDLK_BACKSPACE:
			ui::HandleKey(ui::Key::Clear);
			break;
		default:
			break;
		}
	}

	return true;
}

int main()
{
	grvl::LinuxDesktopApp app(WIDTH, HEIGHT);

	app.SetTitle("Piano Roll");
	grvl::Application::Init(&app);

	if (sdl_audio_start() != 0) {
		fprintf(stderr, "Running without sound\n");
	}

	auto &mgr = grvl::Manager::GetInstance();
	const std::filesystem::path romfs_path(ROMFS_PATH);

#ifdef PIANO_ROLL_EMBED_ROMFS
	// Assets compiled into the binary, ROMFS_PATH is not read then
	romfs_register();
#endif
	ui::LoadAssets(romfs_path, mgr);
	ui::Register(mgr);

	mgr.BuildFromXML((romfs_path / PIANO_ROLL_GUI_XML).string().c_str());
	mgr.InitializationFinished();
	mgr.SetActiveScreen("main", 0);

	auto *screen = mgr.GetActiveScreen();

	dynamic_cast<grvl::Label &>(*screen->GetElement("version")).SetText("SDL PREVIEW");
	/*
	 * Normally the system cursor is used. PIANO_ROLL_DRAW_CURSOR=1 shows the
	 * cursor drawn by grvl instead, like on the board (useful for recordings).
	 */
	const bool draw_cursor = getenv("PIANO_ROLL_DRAW_CURSOR") != nullptr;
	grvl::Component *cursor = screen->GetElement("cursor");

	cursor->SetVisible(draw_cursor);
	SDL_ShowCursor(draw_cursor ? SDL_DISABLE : SDL_ENABLE);

	PianoRoll *roll = &dynamic_cast<PianoRoll &>(*screen->GetElement("roll"));
	ui::StatusView status_view(mgr, "SDL audio");

	while (handle_events()) {
		const Uint32 frame_start = SDL_GetTicks();
		int x, y;

		SDL_GetMouseState(&x, &y);
		const bool pressed = mouse_down || press_latched;

		press_latched = false;

		if (draw_cursor && (cursor->GetX() != x || cursor->GetY() != y)) {
			cursor->SetX(x);
			cursor->SetY(y);
			mgr.ScheduleRedraw();
		}

		if (status_view.Update() || seq_is_playing()) {
			mgr.ScheduleRedraw();
		}

		app.Render();
		app.Swap();

		mgr.ProcessTouchPoint(pressed, x, y);
		roll->SyncPointer(pressed);

		const Uint32 elapsed = SDL_GetTicks() - frame_start;
		if (elapsed < FRAME_MS) {
			SDL_Delay(FRAME_MS - elapsed);
		}
	}

	seq_play(false);
	sdl_audio_stop();

	return 0;
}
