/*
 * Copyright (c) 2026 Antmicro <www.antmicro.com>
 * SPDX-License-Identifier: Apache-2.0
 *
 * Desktop stand-in for the USB audio backend: the very same synth_render()
 * that fills UAC2 OUT transfers on the board fills SDL audio buffers here.
 */

#include "sdl_audio.h"

#include <string.h>

#include <SDL.h>

#include "synth.h"

static SDL_AudioDeviceID device;
static struct audio_status status = { .state = AUDIO_NO_DEVICE };

static void audio_callback(void *userdata, Uint8 *stream, int len)
{
	while (len > 0) {
		/* synth_render() takes at most 64 KiB per call */
		const uint16_t chunk = len > 0x8000 ? 0x8000 : (uint16_t)len;
		const uint16_t filled = synth_render(stream, chunk, userdata);

		if (filled < chunk) {
			memset(stream + filled, 0, chunk - filled);
		}
		stream += chunk;
		len -= chunk;
	}
}

int sdl_audio_start(void)
{
	SDL_AudioSpec want, have;

	if (SDL_InitSubSystem(SDL_INIT_AUDIO) != 0) {
		SDL_Log("SDL audio init failed: %s", SDL_GetError());
		status.state = AUDIO_ERROR;
		return -1;
	}

	SDL_zero(want);
	want.freq = 48000;
	want.format = AUDIO_S16LSB;
	want.channels = 2;
	/*
	 * 8 ms: low latency, and a whole number of milliseconds at 48 kHz, which
	 * keeps SDL's "disk" driver (used for recordings) running in real time.
	 */
	want.samples = 384;
	want.callback = audio_callback;

	device = SDL_OpenAudioDevice(NULL, 0, &want, &have, SDL_AUDIO_ALLOW_FREQUENCY_CHANGE);
	if (device == 0) {
		SDL_Log("Failed to open an audio device: %s", SDL_GetError());
		status.state = AUDIO_NO_DEVICE;
		return -1;
	}

	if (synth_configure(have.freq, have.channels, 2) != 0) {
		SDL_CloseAudioDevice(device);
		device = 0;
		status.state = AUDIO_ERROR;
		return -1;
	}

	status = (struct audio_status) {
		.state = AUDIO_STREAMING,
		.sample_rate = have.freq,
		.channels = have.channels,
		.bit_resolution = 16,
	};

	SDL_PauseAudioDevice(device, 0);

	return 0;
}

void sdl_audio_stop(void)
{
	if (device != 0) {
		SDL_CloseAudioDevice(device);
		device = 0;
	}
}

void audio_get_status(struct audio_status *out)
{
	*out = status;
}
