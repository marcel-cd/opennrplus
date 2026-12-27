// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* ESP-IDF's esp_heap_caps.h for the robustness tests on the PC: one
 * heap, so the address checker watches what the firmware puts in PSRAM. */

#pragma once

#include <stdlib.h>

#define MALLOC_CAP_SPIRAM            0
#define MALLOC_CAP_INTERNAL          0
#define MALLOC_CAP_8BIT              0
#define heap_caps_malloc(n, caps)    malloc(n)
#define heap_caps_calloc(k, n, caps) calloc(k, n)
#define heap_caps_free(p)            free(p)
