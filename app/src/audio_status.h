/*
 * Copyright (c) 2026 Antmicro <www.antmicro.com>
 * SPDX-License-Identifier: Apache-2.0
 *
 * State of the audio output, implemented by the USB audio backend on Zephyr
 * and by the SDL backend in the desktop preview.
 */

#ifndef PIANO_ROLL_AUDIO_STATUS_H
#define PIANO_ROLL_AUDIO_STATUS_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum audio_state {
	AUDIO_NO_DEVICE = 0,
	AUDIO_CONFIGURING,
	AUDIO_STREAMING,
	AUDIO_ERROR,
};

struct audio_status {
	enum audio_state state;
	uint32_t sample_rate;
	uint8_t channels;
	uint8_t bit_resolution;
};

void audio_get_status(struct audio_status *status);

#ifdef __cplusplus
}
#endif

#endif /* PIANO_ROLL_AUDIO_STATUS_H */
