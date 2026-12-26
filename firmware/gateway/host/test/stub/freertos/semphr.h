// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* FreeRTOS's mutexes for the tests on the PC: one thread, so a mutex only
 * finds what would hang in the firmware — one taken twice that is not
 * recursive, one given back that nobody has. */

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

static inline SemaphoreHandle_t xSemaphoreCreateMutex(void)
{
	return calloc(1, sizeof(StaticSemaphore_t));
}

static inline int test_mutex(SemaphoreHandle_t m, int by, int most)
{
	m->taken += by;
	if (m->taken < 0 || m->taken > most) {
		printf("  FAILED: a mutex %s\n", by > 0 ? "taken twice" : "given back twice");
		abort();
	}
	return pdTRUE;
}

#define xSemaphoreCreateRecursiveMutexStatic(mem) xSemaphoreCreateMutexStatic(mem)
#define xSemaphoreTake(m, ticks)                  test_mutex(m, 1, 1)
#define xSemaphoreGive(m)                         test_mutex(m, -1, 1)
#define xSemaphoreTakeRecursive(m, ticks)         test_mutex(m, 1, 99)
#define xSemaphoreGiveRecursive(m)                test_mutex(m, -1, 99)
