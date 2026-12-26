// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* ESP-IDF's esp_random.h for the tests on the PC (test/run.sh): the test
 * brings the numbers, so a run can be repeated. */

#pragma once

#include <stddef.h>

void esp_fill_random(void *buf, size_t len);
