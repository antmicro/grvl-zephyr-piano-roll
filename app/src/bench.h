/*
 * Copyright (c) 2026 Antmicro <www.antmicro.com>
 * SPDX-License-Identifier: Apache-2.0
 *
 * Optional on-target rendering benchmark, enabled with CONFIG_APP_BENCH.
 * Replaces the mouse with a scripted one and logs per-phase frame statistics:
 *   idle    - cursor still, sequencer stopped
 *   cursor  - cursor circling over the grid, sequencer stopped
 *   playing - cursor circling, sequencer playing a pattern
 *   paint   - mouse pressed, dragging across the grid (toggles notes), playing
 */

#pragma once

#ifdef CONFIG_APP_BENCH

#include <cmath>
#include <cstdint>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "layout.h"
#include "sequencer.h"

#ifdef CONFIG_STM32_LTDC
#include <soc.h>
#endif

namespace bench {

static constexpr int PHASE_FRAMES = 600;
static const char *const PHASE_NAMES[] = { "idle", "cursor", "playing", "paint" };
static constexpr int NUM_PHASES = 4;

struct Acc {
	uint32_t n = 0;
	uint64_t sum = 0;
	uint32_t max = 0;
	void Add(uint32_t v)
	{
		n++;
		sum += v;
		max = v > max ? v : max;
	}
	uint32_t AvgUs() const { return n ? k_cyc_to_us_floor32(sum / n) : 0; }
	uint32_t MaxUs() const { return k_cyc_to_us_floor32(max); }
};

struct Bench {
	int frame = 0;
	int phase = 0;
	uint32_t t_start = 0, t_render = 0, t_last_start = 0;
	/* in ms: the cycle counter wraps every few seconds */
	uint32_t phase_start_ms = 0;
	Acc work, render, swap, period;
	uint32_t slow = 0; /* frame periods > 1.5 vblank */
	uint32_t hist[4] = {}; /* period in vblanks: 1, 2, 3, >3 */
	uint32_t underruns = 0; /* frames in which the LTDC FIFO ran empty */
	uint32_t refresh_us = 16800; /* refresh period of the display */

	void Reset()
	{
		work = render = swap = period = Acc {};
		slow = 0;
		underruns = 0;
		for (auto &h : hist) {
			h = 0;
		}
		phase_start_ms = k_uptime_get_32();
	}

	/* Time between two vertical syncs of the LTDC */
	static uint32_t MeasureRefreshUs()
	{
#ifdef CONFIG_STM32_LTDC
		const uint32_t timeout = k_ms_to_cyc_ceil32(200);
		const uint32_t start = k_cycle_get_32();
		uint32_t edges[2];

		for (uint32_t &edge : edges) {
			while (LTDC->CDSR & LTDC_CDSR_VSYNCS) {
				if (k_cycle_get_32() - start > timeout) {
					return 16800;
				}
			}
			while (!(LTDC->CDSR & LTDC_CDSR_VSYNCS)) {
				if (k_cycle_get_32() - start > timeout) {
					return 16800;
				}
			}
			edge = k_cycle_get_32();
		}
		return k_cyc_to_us_floor32(edges[1] - edges[0]);
#else
		return 16800;
#endif
	}

	void EnterPhase(int p)
	{
		phase = p;
		seq_play(p >= 2);
		if (p == 2) {
			seq_clear();
			for (int s = 0; s < 16; s++) {
				seq_set(s, (s * 5) % 12, true);
				seq_set(s, (s * 3 + 2) % 12, true);
			}
		}
		Reset();
	}

	/* Called right after the real mouse is read: overrides it */
	void Input(int32_t &x, int32_t &y, bool &pressed)
	{
		if (frame == 0) {
			refresh_us = MeasureRefreshUs();
			printk("B refresh period %u us\n", refresh_us);
			EnterPhase(0);
		}
		/* The paths are relative to the piano roll, see layout.h */
		const float t = frame * 0.05f;
		const int32_t cx = ROLL_X + ROLL_W / 2;
		const int32_t cy = ROLL_Y + ROLL_H / 2;
		switch (phase) {
		case 0:
			x = cx;
			y = cy;
			pressed = false;
			break;
		case 1:
		case 2:
			x = cx + (int32_t)(ROLL_W * 0.34f * cosf(t));
			y = cy + (int32_t)(ROLL_H * 0.38f * sinf(t));
			pressed = false;
			break;
		default:
			/* zig-zag drag over the grid */
			x = ROLL_X + ROLL_W * (12 + (frame * 7) % 560) / 584;
			y = ROLL_Y + ROLL_H * (18 + ((frame / 80) % 2 ? 200 : 60) + frame % 80) / 312;
			pressed = (frame % 160) < 140;
			break;
		}
	}

	void FrameStart()
	{
		const uint32_t now = k_cycle_get_32();
		if (t_last_start && frame % PHASE_FRAMES != 1) {
			const uint32_t p = now - t_last_start;
			period.Add(p);
			const uint32_t us = k_cyc_to_us_floor32(p);
			const uint32_t vb = (us + refresh_us / 2) / refresh_us;
			hist[vb <= 1 ? 0 : vb == 2 ? 1 : vb == 3 ? 2 : 3]++;
			if (us > refresh_us * 3 / 2) {
				slow++;
			}
		}
		t_last_start = now;
		t_start = now;
#ifdef CONFIG_STM32_LTDC
		if (LTDC->ISR & LTDC_ISR_FUIF) {
			underruns++;
			LTDC->ICR = LTDC_ICR_CFUIF;
		}
#endif
	}

	void AfterRender() { t_render = k_cycle_get_32(); }

	void AfterSwap()
	{
		const uint32_t now = k_cycle_get_32();
		render.Add(t_render - t_start);
		swap.Add(now - t_render);
		frame++;
		if (frame % PHASE_FRAMES == 0) {
			Report();
			EnterPhase((phase + 1) % NUM_PHASES);
		}
	}

	void Report()
	{
		const uint32_t ms = k_uptime_get_32() - phase_start_ms;
		const uint32_t fps10 = ms ? (uint32_t)(period.n * 10000ULL / ms) : 0;
		printk("B %s n=%u fps=%u.%u per=%u/%u\n", PHASE_NAMES[phase], period.n,
		       fps10 / 10, fps10 % 10, period.AvgUs(), period.MaxUs());
		printk("B %s rend=%u/%u swap=%u/%u\n", PHASE_NAMES[phase], render.AvgUs(),
		       render.MaxUs(), swap.AvgUs(), swap.MaxUs());
		printk("B %s vb=%u,%u,%u,%u slow=%u fu=%u\n", PHASE_NAMES[phase], hist[0], hist[1],
		       hist[2], hist[3], slow, underruns);
	}
};

} // namespace bench

#define BENCH_DECL bench::Bench bench_state
#define BENCH_INPUT(x, y, p) bench_state.Input(x, y, p)
#define BENCH_FRAME_START() bench_state.FrameStart()
#define BENCH_AFTER_RENDER() bench_state.AfterRender()
#define BENCH_AFTER_SWAP() bench_state.AfterSwap()

#else

#define BENCH_DECL
#define BENCH_INPUT(x, y, p)
#define BENCH_FRAME_START()
#define BENCH_AFTER_RENDER()
#define BENCH_AFTER_SWAP()

#endif
