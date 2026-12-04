/*
 * Copyright (c) 2026 Antmicro <www.antmicro.com>
 * SPDX-License-Identifier: Apache-2.0
 */

#ifndef PIANO_ROLL_USB_AUDIO_H
#define PIANO_ROLL_USB_AUDIO_H

#include "audio_status.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Starts the thread that waits for a UAC2 device and streams the synth to it */
int usb_audio_start(void);

#ifdef __cplusplus
}
#endif

#endif /* PIANO_ROLL_USB_AUDIO_H */
