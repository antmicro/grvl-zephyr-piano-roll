/*
 * Copyright (c) 2026 Antmicro <www.antmicro.com>
 * SPDX-License-Identifier: Apache-2.0
 *
 * POSIX implementation of the services from port.h.
 */

#include "port.h"

#include <string.h>
#include <time.h>

bool port_queue_put(port_queue_t *q, const void *elem)
{
	bool ok = false;

	pthread_mutex_lock(&q->lock);
	if (q->count < q->len) {
		const uint32_t tail = (q->head + q->count) % q->len;

		memcpy(&q->buf[tail * q->elem_size], elem, q->elem_size);
		q->count++;
		ok = true;
	}
	pthread_mutex_unlock(&q->lock);

	return ok;
}

bool port_queue_get(port_queue_t *q, void *elem)
{
	bool ok = false;

	pthread_mutex_lock(&q->lock);
	if (q->count > 0) {
		memcpy(elem, &q->buf[q->head * q->elem_size], q->elem_size);
		q->head = (q->head + 1) % q->len;
		q->count--;
		ok = true;
	}
	pthread_mutex_unlock(&q->lock);

	return ok;
}

void port_queue_purge(port_queue_t *q)
{
	pthread_mutex_lock(&q->lock);
	q->head = 0;
	q->count = 0;
	pthread_mutex_unlock(&q->lock);
}

/* PTHREAD_COND_INITIALIZER waits on CLOCK_REALTIME */
static uint64_t now_ns(void)
{
	struct timespec ts;

	clock_gettime(CLOCK_REALTIME, &ts);
	return (uint64_t)ts.tv_sec * 1000000000ULL + ts.tv_nsec;
}

static void *timer_thread(void *arg)
{
	port_timer_t *t = arg;

	pthread_mutex_lock(&t->lock);

	while (true) {
		while (!t->running) {
			pthread_cond_wait(&t->cond, &t->lock);
		}

		const uint32_t generation = t->generation;
		const struct timespec deadline = {
			.tv_sec = t->next_ns / 1000000000ULL,
			.tv_nsec = t->next_ns % 1000000000ULL,
		};

		pthread_cond_timedwait(&t->cond, &t->lock, &deadline);

		/* Restarted or stopped in the meantime, or a spurious wakeup */
		if (!t->running || generation != t->generation || now_ns() < t->next_ns) {
			continue;
		}

		t->next_ns += t->period_ns;
		if (t->next_ns < now_ns()) {
			/* We fell behind (e.g. the process was suspended), don't burst */
			t->next_ns = now_ns() + t->period_ns;
		}

		pthread_mutex_unlock(&t->lock);
		t->handler();
		pthread_mutex_lock(&t->lock);
	}

	return NULL;
}

void port_timer_start(port_timer_t *t, uint32_t initial_us, uint32_t period_us)
{
	pthread_mutex_lock(&t->lock);

	if (!t->thread_started) {
		pthread_t thread;

		pthread_create(&thread, NULL, timer_thread, t);
		pthread_detach(thread);
		t->thread_started = true;
	}

	t->running = true;
	t->generation++;
	t->next_ns = now_ns() + (uint64_t)initial_us * 1000U;
	t->period_ns = (uint64_t)period_us * 1000U;

	pthread_cond_signal(&t->cond);
	pthread_mutex_unlock(&t->lock);
}

void port_timer_stop(port_timer_t *t)
{
	pthread_mutex_lock(&t->lock);
	t->running = false;
	t->generation++;
	pthread_cond_signal(&t->cond);
	pthread_mutex_unlock(&t->lock);
}
