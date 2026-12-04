/*
 * Copyright (c) 2026 Antmicro <www.antmicro.com>
 * SPDX-License-Identifier: Apache-2.0
 */

#include "sequencer.h"

#include <stdatomic.h>

#include "layout.h"
#include "port.h"
#include "synth.h"

/* Portion of a step that a sequenced note is held for */
#define GATE_PERCENT 85

static _Atomic uint32_t pattern[STEPS];
static _Atomic int current_step = -1;
static _Atomic int bpm = SEQ_BPM_DEFAULT;
static _Atomic bool playing;

static uint32_t step_us(int beats_per_minute)
{
	/* Four 1/16 steps per beat */
	return 60U * USEC_PER_SEC / (beats_per_minute * 4U);
}

static void seq_tick(void)
{
	const int step = (atomic_load(&current_step) + 1) % STEPS;
	const uint16_t gate_ms = step_us(atomic_load(&bpm)) * GATE_PERCENT / 100U / 1000U;
	uint32_t mask = atomic_load(&pattern[step]);

	atomic_store(&current_step, step);

	while (mask != 0) {
		const int row = __builtin_ctz(mask);

		synth_note_on(NOTE_BASE + row, gate_ms);
		mask &= mask - 1;
	}
}

PORT_TIMER_DEFINE(seq_timer, seq_tick);

bool seq_get(int step, int row)
{
	if (step < 0 || step >= STEPS || row < 0 || row >= ROWS) {
		return false;
	}

	return (atomic_load(&pattern[step]) & BIT(row)) != 0;
}

void seq_set(int step, int row, bool on)
{
	if (step < 0 || step >= STEPS || row < 0 || row >= ROWS) {
		return;
	}

	if (on) {
		atomic_fetch_or(&pattern[step], (uint32_t)BIT(row));
	} else {
		atomic_fetch_and(&pattern[step], ~(uint32_t)BIT(row));
	}
}

uint32_t seq_step_mask(int step)
{
	if (step < 0 || step >= STEPS) {
		return 0;
	}

	return atomic_load(&pattern[step]);
}

void seq_clear(void)
{
	for (int i = 0; i < STEPS; i++) {
		atomic_store(&pattern[i], 0);
	}
}

void seq_play(bool play)
{
	if (play == seq_is_playing()) {
		return;
	}

	if (play) {
		/* The first tick fires right away and plays step 0 */
		atomic_store(&current_step, -1);
		atomic_store(&playing, true);
		port_timer_start(&seq_timer, 0, step_us(atomic_load(&bpm)));
	} else {
		port_timer_stop(&seq_timer);
		atomic_store(&playing, false);
		atomic_store(&current_step, -1);
	}
}

bool seq_is_playing(void)
{
	return atomic_load(&playing);
}

int seq_current_step(void)
{
	return seq_is_playing() ? atomic_load(&current_step) : -1;
}

void seq_set_bpm(int new_bpm)
{
	new_bpm = CLAMP(new_bpm, SEQ_BPM_MIN, SEQ_BPM_MAX);
	atomic_store(&bpm, new_bpm);

	if (seq_is_playing()) {
		const uint32_t period = step_us(new_bpm);

		/* Keep the position, just change the pace from the next step */
		port_timer_start(&seq_timer, period, period);
	}
}

int seq_get_bpm(void)
{
	return atomic_load(&bpm);
}
