/*
 * Copyright (c) 2026 Antmicro <www.antmicro.com>
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef PIANO_ROLL_SDL_AUDIO_H
#define PIANO_ROLL_SDL_AUDIO_H

#include "audio_status.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Opens the default SDL playback device and streams the synth to it */
int sdl_audio_start(void);
void sdl_audio_stop(void);

#ifdef __cplusplus
}
#endif

#endif /* PIANO_ROLL_SDL_AUDIO_H */
