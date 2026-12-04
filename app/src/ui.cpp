/*
 * Copyright (c) 2026 Antmicro <www.antmicro.com>
 * SPDX-License-Identifier: Apache-2.0
 */

#include "ui.h"

#include <algorithm>
#include <cstdio>
#include <memory>

#include <grvl/grvl.h>

#ifdef __ZEPHYR__
#include <zephyr/cache.h>
#endif

#include "PianoRoll.h"
#include "sequencer.h"

namespace ui {

namespace {

constexpr int BPM_STEP = 5;

/*
 * Font sizes and image variants of the layout, see layout.h. OPAQUE_FORMAT is
 * the framebuffer format: opaque images in it are copied without blending.
 */
#if defined(CONFIG_APP_LAYOUT_FHD)
#define TEXT_SIZE      27
#define TEXT_SIZE_STR  "27"
#define TITLE_SIZE     45
#define TITLE_SIZE_STR "45"
#define IMAGE(name)    name "-fhd.png"
#define OPAQUE_FORMAT  grvl::Format::RGB565
#define ROLL_FORMAT    OPAQUE_FORMAT
#define FAST_POOL_SIZE (192 * 1024)
#elif defined(CONFIG_APP_LAYOUT_HD) || defined(CONFIG_APP_LAYOUT_3X2)
#define TEXT_SIZE      18
#define TEXT_SIZE_STR  "18"
#define TITLE_SIZE     30
#define TITLE_SIZE_STR "30"
#ifdef CONFIG_APP_LAYOUT_3X2
#define IMAGE(name)    name "-3x2.png"
#else
#define IMAGE(name)    name "-hd.png"
#endif
#define OPAQUE_FORMAT  grvl::Format::RGB565
#define ROLL_FORMAT    OPAQUE_FORMAT
#define FAST_POOL_SIZE (96 * 1024)
#else
#define TEXT_SIZE      12
#define TEXT_SIZE_STR  "12"
#define TITLE_SIZE     20
#define TITLE_SIZE_STR "20"
#define IMAGE(name)    name ".png"
#define OPAQUE_FORMAT  grvl::Format::RGB888
#define ROLL_FORMAT    grvl::Format::AL88
#define FAST_POOL_SIZE (64 * 1024)
#endif

constexpr uint32_t TEXT_COLOR = 0xFFE9E9E9;
constexpr uint32_t TEXT_DIM_COLOR = 0xFFA1A1A1;
constexpr uint32_t TEXT_ERROR_COLOR = 0xFFFFACA3;
constexpr uint32_t STATUS_IDLE_COLOR = 0xFF464646;
constexpr uint32_t STATUS_BUSY_COLOR = 0xFFFFB547;
constexpr uint32_t STATUS_OK_COLOR = 0xFF00BD70;
constexpr uint32_t STATUS_ERROR_COLOR = 0xFFFF3941;

void PlayClicked(void *sender, const grvl::Event::ArgVector &args)
{
	seq_play(true);
}

void StopClicked(void *sender, const grvl::Event::ArgVector &args)
{
	seq_play(false);
}

void ClearClicked(void *sender, const grvl::Event::ArgVector &args)
{
	seq_clear();
}

void BpmDownClicked(void *sender, const grvl::Event::ArgVector &args)
{
	seq_set_bpm(seq_get_bpm() - BPM_STEP);
}

void BpmUpClicked(void *sender, const grvl::Event::ArgVector &args)
{
	seq_set_bpm(seq_get_bpm() + BPM_STEP);
}

/* See load_image_fast() in LoadAssets() */
uint8_t fast_pool[FAST_POOL_SIZE] __attribute__((aligned(32)));
size_t fast_pool_used;

} // namespace

void LoadAssets(const std::filesystem::path &romfs, grvl::Manager &manager)
{
	auto font_data = [&](const char *file) {
		return std::make_shared<grvl::TrueTypeData>((romfs / "fonts" / file).string().c_str());
	};

	auto inter_regular = font_data("inter-regular.ttf");
	auto inter_medium = font_data("inter-medium.ttf");
	auto geistmono_regular = font_data("geistmono-regular.ttf");
	auto geistmono_medium = font_data("geistmono-medium.ttf");

	auto inter_regular_text = new grvl::TrueTypeFont(inter_regular, TEXT_SIZE);

	manager.AddFontToFontContainer("normal", inter_regular_text);
	manager.AddFontToFontContainer("inter-regular-" TEXT_SIZE_STR, inter_regular_text);
	manager.AddFontToFontContainer("inter-medium-" TITLE_SIZE_STR,
				       new grvl::TrueTypeFont(inter_medium, TITLE_SIZE));
	manager.AddFontToFontContainer("geistmono-regular-" TEXT_SIZE_STR,
				       new grvl::TrueTypeFont(geistmono_regular, TEXT_SIZE));
	manager.AddFontToFontContainer("geistmono-medium-" TEXT_SIZE_STR,
				       new grvl::TrueTypeFont(geistmono_medium, TEXT_SIZE));

	auto load_image = [&](const char *name, const char *file, grvl::Format format) {
		auto *image = new grvl::ImageContent((romfs / "images" / file).string().c_str(), format);

		manager.AddImageContentToContainer(name, image);
		return image;
	};

	/*
	 * Small images drawn often (on every playhead step or cursor move) are
	 * kept in the internal RAM: on the board the DMA2D reads them much
	 * faster from there than from the SDRAM, which is also busy feeding the
	 * display. The images are never freed.
	 */
	auto load_image_fast = [&](const char *name, const char *file, grvl::Format format) {
		const grvl::ImageContent decoded((romfs / "images" / file).string().c_str(), format);
		const size_t size = decoded.GetDataLength();

		if (fast_pool_used + size > sizeof(fast_pool)) {
			return load_image(name, file, format);
		}

		uint8_t *pixels = fast_pool + fast_pool_used;

		fast_pool_used += (size + 31) & ~31U;
		std::copy_n(decoded.GetFrameData(0), size, pixels);
#ifdef __ZEPHYR__
		/* The DMA2D reads it from the memory, not from the CPU cache */
		sys_cache_data_flush_range(pixels, size);
#endif
		auto *image = new grvl::ImageContent(pixels, decoded.GetWidth(), decoded.GetHeight(),
						     1, format);

		manager.AddImageContentToContainer(name, image);
		return image;
	};

	load_image_fast("cursor", IMAGE("cursor"), grvl::Format::AL88);
	load_image("grvl", IMAGE("grvl"), grvl::Format::AL88);
	load_image("zephyr", IMAGE("zephyr"), grvl::Format::ARGB8888);
	load_image("roll", IMAGE("roll"), ROLL_FORMAT);
	load_image("play", IMAGE("play"), grvl::Format::AL88);
	load_image("stop", IMAGE("stop"), grvl::Format::AL88);
	load_image("clear", IMAGE("clear"), grvl::Format::AL88);
	PianoRoll::SetImages(load_image_fast("note", IMAGE("note"), grvl::Format::ARGB8888),
			     load_image_fast("note_playing", IMAGE("note_playing"), grvl::Format::ARGB8888),
			     load_image_fast("playhead", IMAGE("playhead"), OPAQUE_FORMAT));
}

void Register(grvl::Manager &manager)
{
	grvl::register_widget<PianoRoll>();

	manager.AddCallbackToContainer("PlayClicked", PlayClicked);
	manager.AddCallbackToContainer("StopClicked", StopClicked);
	manager.AddCallbackToContainer("ClearClicked", ClearClicked);
	manager.AddCallbackToContainer("BpmDownClicked", BpmDownClicked);
	manager.AddCallbackToContainer("BpmUpClicked", BpmUpClicked);
}

void HandleKey(Key key)
{
	switch (key) {
	case Key::PlayStop:
		seq_play(!seq_is_playing());
		break;
	case Key::TempoUp:
		seq_set_bpm(seq_get_bpm() + BPM_STEP);
		break;
	case Key::TempoDown:
		seq_set_bpm(seq_get_bpm() - BPM_STEP);
		break;
	case Key::Clear:
		seq_clear();
		break;
	}
}

StatusView::StatusView(grvl::Manager &manager, const char *audio_name)
	: audioName(audio_name)
{
	auto *screen = manager.GetActiveScreen();

	play = screen->GetElement("play");
	stop = screen->GetElement("stop");
	dot = screen->GetElement("status_dot");
	status = &dynamic_cast<grvl::Label &>(*screen->GetElement("status"));
	bpm = &dynamic_cast<grvl::Label &>(*manager.FindElementInTheActiveScreenById("bpm"));
}

bool StatusView::Update()
{
	bool changed = false;
	const bool playing = seq_is_playing();
	const int cur_bpm = seq_get_bpm();
	struct audio_status audio;

	audio_get_status(&audio);

	if (playing != shownPlaying) {
		play->SetVisible(!playing);
		stop->SetVisible(playing);
		shownPlaying = playing;
		changed = true;
	}

	if (cur_bpm != shownBpm) {
		char text[16];

		snprintf(text, sizeof(text), "%d BPM", cur_bpm);
		bpm->SetText(text);
		shownBpm = cur_bpm;
		changed = true;
	}

	if (audio.state != shownAudio.state || audio.sample_rate != shownAudio.sample_rate ||
	    audio.bit_resolution != shownAudio.bit_resolution) {
		ShowAudio(audio);
		shownAudio = audio;
		changed = true;
	}

	return changed;
}

void StatusView::ShowAudio(const struct audio_status &audio)
{
	char text[48];

	switch (audio.state) {
	case AUDIO_STREAMING:
		snprintf(text, sizeof(text), "%s  %u kHz / %u-bit", audioName,
			 (unsigned)(audio.sample_rate / 1000), audio.bit_resolution);
		status->SetText(text);
		status->SetTextColor(TEXT_COLOR);
		dot->SetBackgroundColor(STATUS_OK_COLOR);
		break;
	case AUDIO_CONFIGURING:
		snprintf(text, sizeof(text), "Connecting %s...", audioName);
		status->SetText(text);
		status->SetTextColor(TEXT_DIM_COLOR);
		dot->SetBackgroundColor(STATUS_BUSY_COLOR);
		break;
	case AUDIO_ERROR:
		snprintf(text, sizeof(text), "%s error", audioName);
		status->SetText(text);
		status->SetTextColor(TEXT_ERROR_COLOR);
		dot->SetBackgroundColor(STATUS_ERROR_COLOR);
		break;
	default:
		snprintf(text, sizeof(text), "No %s device", audioName);
		status->SetText(text);
		status->SetTextColor(TEXT_DIM_COLOR);
		dot->SetBackgroundColor(STATUS_IDLE_COLOR);
		break;
	}
}

} // namespace ui
