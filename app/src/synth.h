/*
 * Copyright (c) 2026 Antmicro <www.antmicro.com>
 * SPDX-License-Identifier: Apache-2.0
 *
 * Small polyphonic wavetable synthesizer feeding the USB audio OUT stream.
 *
 * Note events may be posted from any context (threads or ISRs). They are
 * consumed by synth_render(), which runs in the USB host thread as the
 * UAC2 OUT transfer callback.
 */

#ifndef PIANO_ROLL_SYNTH_H
#define PIANO_ROLL_SYNTH_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Number of simultaneously sounding notes */
#define SYNTH_VOICES 8

/*
 * Prepare the synthesizer for a given stream format. Must not be called while
 * the stream is running. Drops any pending note events.
 */
int synth_configure(uint32_t sample_rate, uint8_t channels, uint8_t bytes_per_sample);

/*
 * Start a note. With gate_ms == 0 the note sounds until synth_note_off(),
 * otherwise it is released automatically after gate_ms milliseconds.
 */
void synth_note_on(uint8_t note, uint16_t gate_ms);
void synth_note_off(uint8_t note);

/* UAC2 OUT callback: fill buf (up to len bytes) with interleaved PCM */
uint16_t synth_render(uint8_t *buf, uint16_t len, void *user_data);

#ifdef __cplusplus
}
#endif

#endif /* PIANO_ROLL_SYNTH_H */
