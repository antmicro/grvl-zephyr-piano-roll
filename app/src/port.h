/*
 * Copyright (c) 2026 Antmicro <www.antmicro.com>
 * SPDX-License-Identifier: Apache-2.0
 *
 * The few OS services used by the synthesizer and the sequencer, so they can
 * run both on Zephyr and in the desktop (SDL) preview build:
 *  - a fixed-size message queue, safe to use from ISRs on Zephyr,
 *  - a periodic timer calling a handler (ISR context on Zephyr),
 *  - logging and a couple of utility macros.
 */

#ifndef PIANO_ROLL_PORT_H
#define PIANO_ROLL_PORT_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __ZEPHYR__

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

#define PORT_LOG_MODULE(name) LOG_MODULE_REGISTER(name, CONFIG_APP_LOG_LEVEL)
#define PORT_LOG_INF(...) LOG_INF(__VA_ARGS__)
#define PORT_LOG_ERR(...) LOG_ERR(__VA_ARGS__)

typedef struct k_msgq port_queue_t;

#define PORT_QUEUE_DEFINE(name, elem_size, len) K_MSGQ_DEFINE(name, elem_size, len, 4)

static inline bool port_queue_put(port_queue_t *q, const void *elem)
{
	return k_msgq_put(q, elem, K_NO_WAIT) == 0;
}

static inline bool port_queue_get(port_queue_t *q, void *elem)
{
	return k_msgq_get(q, elem, K_NO_WAIT) == 0;
}

static inline void port_queue_purge(port_queue_t *q)
{
	k_msgq_purge(q);
}

typedef struct k_timer port_timer_t;

#define PORT_TIMER_DEFINE(name, handler)                                  \
	static void name##_expiry(struct k_timer *timer)                  \
	{                                                                 \
		ARG_UNUSED(timer);                                        \
		handler();                                                \
	}                                                                 \
	K_TIMER_DEFINE(name, name##_expiry, NULL)

static inline void port_timer_start(port_timer_t *t, uint32_t initial_us, uint32_t period_us)
{
	k_timer_start(t, K_USEC(initial_us), K_USEC(period_us));
}

static inline void port_timer_stop(port_timer_t *t)
{
	k_timer_stop(t);
}

#else /* Desktop (POSIX) */

#include <pthread.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PORT_LOG_MODULE(name)
#define PORT_LOG_INF(fmt, ...) printf("[inf] " fmt "\n", ##__VA_ARGS__)
#define PORT_LOG_ERR(fmt, ...) fprintf(stderr, "[err] " fmt "\n", ##__VA_ARGS__)

#define ARG_UNUSED(x) (void)(x)
#define ARRAY_SIZE(a) (sizeof(a) / sizeof((a)[0]))
#define BIT(n) (1UL << (n))
#define MIN(a, b) (((a) < (b)) ? (a) : (b))
#define MAX(a, b) (((a) > (b)) ? (a) : (b))
#define CLAMP(v, lo, hi) MIN(MAX(v, lo), hi)
#define DIV_ROUND_UP(n, d) (((n) + (d) - 1) / (d))
#define USEC_PER_SEC 1000000U

typedef struct port_queue {
	pthread_mutex_t lock;
	uint8_t *buf;
	uint32_t elem_size;
	uint32_t len;
	uint32_t head;
	uint32_t count;
} port_queue_t;

#define PORT_QUEUE_DEFINE(name, elem_size_, len_)                        \
	static uint8_t name##_buf[(elem_size_) * (len_)];                 \
	static port_queue_t name = {                                      \
		.lock = PTHREAD_MUTEX_INITIALIZER,                        \
		.buf = name##_buf,                                        \
		.elem_size = (elem_size_),                                \
		.len = (len_),                                            \
	}

bool port_queue_put(port_queue_t *q, const void *elem);
bool port_queue_get(port_queue_t *q, void *elem);
void port_queue_purge(port_queue_t *q);

typedef struct port_timer {
	pthread_mutex_t lock;
	pthread_cond_t cond;
	void (*handler)(void);
	bool thread_started;
	bool running;
	uint32_t generation;
	uint64_t next_ns;
	uint64_t period_ns;
} port_timer_t;

#define PORT_TIMER_DEFINE(name, handler_)                                 \
	static port_timer_t name = {                                      \
		.lock = PTHREAD_MUTEX_INITIALIZER,                        \
		.cond = PTHREAD_COND_INITIALIZER,                         \
		.handler = handler_,                                      \
	}

void port_timer_start(port_timer_t *t, uint32_t initial_us, uint32_t period_us);
void port_timer_stop(port_timer_t *t);

#ifdef __cplusplus
}
#endif

#endif /* __ZEPHYR__ */

static inline void port_put_le16(uint16_t v, uint8_t *p)
{
	p[0] = v & 0xff;
	p[1] = v >> 8;
}

static inline void port_put_le24(uint32_t v, uint8_t *p)
{
	p[0] = v & 0xff;
	p[1] = (v >> 8) & 0xff;
	p[2] = (v >> 16) & 0xff;
}

static inline void port_put_le32(uint32_t v, uint8_t *p)
{
	port_put_le24(v, p);
	p[3] = v >> 24;
}

#endif /* PIANO_ROLL_PORT_H */
