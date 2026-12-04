/*
 * Copyright (c) 2026 Antmicro <www.antmicro.com>
 * SPDX-License-Identifier: Apache-2.0
 *
 * A one-bar, 16-step sequencer. Steps are 1/16 notes. Timing comes from a
 * kernel timer, so playback does not depend on the GUI frame rate.
 */

#ifndef PIANO_ROLL_SEQUENCER_H
#define PIANO_ROLL_SEQUENCER_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SEQ_BPM_MIN     60
#define SEQ_BPM_MAX     200
#define SEQ_BPM_DEFAULT 110

bool seq_get(int step, int row);
void seq_set(int step, int row, bool on);
/* Bitmask of rows enabled in a step (bit 0 = bottom row) */
uint32_t seq_step_mask(int step);
void seq_clear(void);

void seq_play(bool play);
bool seq_is_playing(void);
/* Current step while playing, -1 otherwise */
int seq_current_step(void);

void seq_set_bpm(int bpm);
int seq_get_bpm(void);

#ifdef __cplusplus
}
#endif

#endif /* PIANO_ROLL_SEQUENCER_H */
