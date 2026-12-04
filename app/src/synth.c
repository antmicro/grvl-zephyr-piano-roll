/*
 * Copyright (c) 2026 Antmicro <www.antmicro.com>
 * SPDX-License-Identifier: Apache-2.0
 */

#include "synth.h"

#include <errno.h>
#include <math.h>
#include <string.h>

#include "port.h"

PORT_LOG_MODULE(synth);

/* Single-cycle waveform, indexed by the top bits of a 32-bit phase */
#define WAVE_BITS       10
#define WAVE_LEN        BIT(WAVE_BITS)
#define WAVE_SHIFT      (32 - WAVE_BITS)

/* Envelope is a Q30 fixed point gain */
#define ENV_ONE         (1 << 30)
#define ENV_SILENT      (ENV_ONE >> 12)  /* ~ -72 dB */

#define ATTACK_MS       4
#define DECAY_TAU_S     0.9f
#define RELEASE_TAU_S   0.04f

/* Each voice peaks at 1/VOICE_HEADROOM of full scale */
#define VOICE_HEADROOM  4

#define EVENT_QUEUE_LEN 64

enum env_stage {
	STAGE_OFF = 0,
	STAGE_ATTACK,
	STAGE_DECAY,
	STAGE_RELEASE,
};

struct voice {
	uint8_t note;
	uint8_t stage;
	uint32_t phase;
	uint32_t inc;
	int32_t env;
	/* samples left until auto-release, 0 means "held" */
	uint32_t gate_left;
};

enum event_type {
	EVENT_NOTE_ON,
	EVENT_NOTE_OFF,
};

struct synth_event {
	uint8_t type;
	uint8_t note;
	uint16_t gate_ms;
};

PORT_QUEUE_DEFINE(synth_events, sizeof(struct synth_event), EVENT_QUEUE_LEN);

static struct {
	uint32_t sample_rate;
	uint8_t channels;
	uint8_t bytes_per_sample;

	int32_t attack_step;
	int32_t decay_k;
	int32_t release_k;

	uint32_t note_inc[128];
	int16_t wave[WAVE_LEN];

	struct voice voices[SYNTH_VOICES];
} synth;

static void build_wavetable(void)
{
	/* A mellow, electric-piano-ish tone: fundamental plus a few harmonics */
	static const float harmonics[] = { 1.0f, 0.42f, 0.18f, 0.07f };
	float peak = 0.0f;
	static float tmp[WAVE_LEN];

	for (unsigned int i = 0; i < WAVE_LEN; i++) {
		const float x = 2.0f * 3.14159265f * (float)i / WAVE_LEN;
		float v = 0.0f;

		for (unsigned int h = 0; h < ARRAY_SIZE(harmonics); h++) {
			v += harmonics[h] * sinf((float)(h + 1) * x);
		}
		tmp[i] = v;
		peak = MAX(peak, fabsf(v));
	}

	for (unsigned int i = 0; i < WAVE_LEN; i++) {
		synth.wave[i] = (int16_t)(tmp[i] / peak * 32000.0f);
	}
}

int synth_configure(uint32_t sample_rate, uint8_t channels, uint8_t bytes_per_sample)
{
	if (sample_rate == 0 || channels == 0 ||
	    bytes_per_sample < 2 || bytes_per_sample > 4) {
		PORT_LOG_ERR("Unsupported format: %u Hz, %u ch, %u bytes/sample",
			sample_rate, channels, bytes_per_sample);
		return -ENOTSUP;
	}

	synth.sample_rate = sample_rate;
	synth.channels = channels;
	synth.bytes_per_sample = bytes_per_sample;

	synth.attack_step = ENV_ONE / MAX(1, (int32_t)(sample_rate * ATTACK_MS / 1000));
	synth.decay_k = (int32_t)(expf(-1.0f / (DECAY_TAU_S * sample_rate)) * ENV_ONE);
	synth.release_k = (int32_t)(expf(-1.0f / (RELEASE_TAU_S * sample_rate)) * ENV_ONE);

	for (unsigned int n = 0; n < ARRAY_SIZE(synth.note_inc); n++) {
		const double freq = 440.0 * pow(2.0, ((int)n - 69) / 12.0);

		synth.note_inc[n] = (uint32_t)(freq / sample_rate * 4294967296.0);
	}

	build_wavetable();
	memset(synth.voices, 0, sizeof(synth.voices));
	port_queue_purge(&synth_events);

	PORT_LOG_INF("Synth configured: %u Hz, %u ch, %u-bit",
		sample_rate, channels, bytes_per_sample * 8);

	return 0;
}

void synth_note_on(uint8_t note, uint16_t gate_ms)
{
	const struct synth_event ev = {
		.type = EVENT_NOTE_ON,
		.note = note & 0x7f,
		.gate_ms = gate_ms,
	};

	/* Dropping an event when nobody is streaming is fine */
	(void)port_queue_put(&synth_events, &ev);
}

void synth_note_off(uint8_t note)
{
	const struct synth_event ev = {
		.type = EVENT_NOTE_OFF,
		.note = note & 0x7f,
	};

	(void)port_queue_put(&synth_events, &ev);
}

static struct voice *allocate_voice(uint8_t note)
{
	struct voice *quietest = &synth.voices[0];

	/* Retrigger the same note instead of stacking it */
	for (int i = 0; i < SYNTH_VOICES; i++) {
		if (synth.voices[i].stage != STAGE_OFF && synth.voices[i].note == note) {
			return &synth.voices[i];
		}
	}

	for (int i = 0; i < SYNTH_VOICES; i++) {
		struct voice *v = &synth.voices[i];

		if (v->stage == STAGE_OFF) {
			v->phase = 0;
			return v;
		}
		if (v->env < quietest->env) {
			quietest = v;
		}
	}

	return quietest;
}

static void process_events(void)
{
	struct synth_event ev;

	while (port_queue_get(&synth_events, &ev)) {
		if (ev.type == EVENT_NOTE_ON) {
			struct voice *v = allocate_voice(ev.note);

			v->note = ev.note;
			v->inc = synth.note_inc[ev.note];
			v->stage = STAGE_ATTACK;
			v->gate_left = ev.gate_ms == 0 ? 0 :
				MAX(1U, ev.gate_ms * synth.sample_rate / 1000U);
			continue;
		}

		for (int i = 0; i < SYNTH_VOICES; i++) {
			struct voice *v = &synth.voices[i];

			if (v->note == ev.note && v->stage != STAGE_OFF) {
				v->stage = STAGE_RELEASE;
			}
		}
	}
}

static inline int32_t env_step(struct voice *v)
{
	switch (v->stage) {
	case STAGE_ATTACK:
		v->env += synth.attack_step;
		if (v->env >= ENV_ONE) {
			v->env = ENV_ONE;
			v->stage = STAGE_DECAY;
		}
		break;
	case STAGE_DECAY:
		v->env = (int32_t)(((int64_t)v->env * synth.decay_k) >> 30);
		break;
	case STAGE_RELEASE:
		v->env = (int32_t)(((int64_t)v->env * synth.release_k) >> 30);
		break;
	default:
		return 0;
	}

	if (v->gate_left != 0 && --v->gate_left == 0) {
		v->stage = STAGE_RELEASE;
	}

	if (v->stage != STAGE_ATTACK && v->env < ENV_SILENT) {
		v->stage = STAGE_OFF;
		v->env = 0;
	}

	return v->env;
}

static inline int32_t voice_sample(struct voice *v)
{
	const uint32_t idx = v->phase >> WAVE_SHIFT;
	const int32_t frac = (v->phase >> (WAVE_SHIFT - 16)) & 0xffff;
	const int32_t a = synth.wave[idx];
	const int32_t b = synth.wave[(idx + 1) & (WAVE_LEN - 1)];
	const int32_t w = a + (((b - a) * frac) >> 16);
	const int32_t amp = env_step(v) >> 15; /* Q15 */

	v->phase += v->inc;

	return (w * amp) >> 15;
}

static inline int32_t soft_clip(int32_t x)
{
	const int32_t knee = 24576;

	if (x > knee) {
		x = knee + ((x - knee) >> 2);
	} else if (x < -knee) {
		x = -knee + ((x + knee) >> 2);
	}

	return CLAMP(x, -32767, 32767);
}

uint16_t synth_render(uint8_t *buf, uint16_t len, void *user_data)
{
	ARG_UNUSED(user_data);

	const uint16_t frame_size = synth.channels * synth.bytes_per_sample;
	const uint16_t frames = frame_size ? len / frame_size : 0;
	uint8_t *out = buf;

	process_events();

	for (uint16_t f = 0; f < frames; f++) {
		int32_t acc = 0;

		for (int i = 0; i < SYNTH_VOICES; i++) {
			if (synth.voices[i].stage != STAGE_OFF) {
				acc += voice_sample(&synth.voices[i]);
			}
		}

		const int32_t s = soft_clip(acc / VOICE_HEADROOM);

		for (uint8_t ch = 0; ch < synth.channels; ch++) {
			switch (synth.bytes_per_sample) {
			case 2:
				port_put_le16((uint16_t)s, out);
				break;
			case 3:
				port_put_le24((uint32_t)(s << 8), out);
				break;
			default:
				port_put_le32((uint32_t)(s << 16), out);
				break;
			}
			out += synth.bytes_per_sample;
		}
	}

	return frames * frame_size;
}
