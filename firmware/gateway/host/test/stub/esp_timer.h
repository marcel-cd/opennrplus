// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* ESP-IDF's esp_timer.h, as much of it as the tested files use: for the
 * tests on the PC (test/run.sh). The test is the clock behind it. */

#pragma once

#include <stdint.h>

#include "esp_err.h"

typedef struct esp_timer *esp_timer_handle_t;
typedef struct {
	void (*callback)(void *arg);
	void *arg;
	const char *name;
} esp_timer_create_args_t;

/* Since the start, in us. */
int64_t esp_timer_get_time(void);
esp_err_t esp_timer_create(const esp_timer_create_args_t *args, esp_timer_handle_t *out);
esp_err_t esp_timer_start_periodic(esp_timer_handle_t timer, uint64_t period_us);
esp_err_t esp_timer_stop(esp_timer_handle_t timer);
