// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* FreeRTOS's mutexes for the robustness tests on the PC: as the tests'
 * (test/stub/freertos/semphr.h) — one thread, a mutex only finds what
 * would hang in the firmware — but without memory of their own: a
 * harness starts the tested files again for every input, and what a
 * start made the one before must not count as lost memory. */

#pragma once

#include <stdio.h>
#include <stdlib.h>

typedef struct {
	int taken;
} StaticSemaphore_t;
typedef StaticSemaphore_t *SemaphoreHandle_t;

#define portMAX_DELAY 0
#define pdTRUE        1

static inline SemaphoreHandle_t xSemaphoreCreateMutexStatic(StaticSemaphore_t *mem)
{
	mem->taken = 0;
	return mem;
}

/* One per place that makes one, made anew there every time. */
#define xSemaphoreCreateMutex() \
	({ \
		static StaticSemaphore_t mutex_mem; \
		xSemaphoreCreateMutexStatic(&mutex_mem); \
	})

static inline int test_mutex(SemaphoreHandle_t m, int by, int most)
{
	m->taken += by;
	if (m->taken < 0 || m->taken > most) {
		fprintf(stderr, "NOT SO: a mutex %s\n", by > 0 ? "taken twice" : "given back twice");
		abort();
	}
	return pdTRUE;
}

#define xSemaphoreCreateRecursiveMutexStatic(mem) xSemaphoreCreateMutexStatic(mem)
#define xSemaphoreTake(m, ticks)                  test_mutex(m, 1, 1)
#define xSemaphoreGive(m)                         test_mutex(m, -1, 1)
#define xSemaphoreTakeRecursive(m, ticks)         test_mutex(m, 1, 99)
#define xSemaphoreGiveRecursive(m)                test_mutex(m, -1, 99)
