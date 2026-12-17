// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* FreeRTOS's mutex for the tests on the PC: one thread, so taking it is
 * nothing. */

#pragma once

typedef int *SemaphoreHandle_t;

#define portMAX_DELAY 0

static inline SemaphoreHandle_t xSemaphoreCreateMutex(void)
{
	static int mutex;

	return &mutex;
}

#define xSemaphoreTake(m, ticks) ((void)(m))
#define xSemaphoreGive(m)        ((void)(m))
