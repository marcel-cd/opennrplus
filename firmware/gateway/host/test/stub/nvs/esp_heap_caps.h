// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* For ESP-IDF's NVS on the PC (test/run.sh): it takes malloc() there. */

#pragma once

#include <stdlib.h>

#define MALLOC_CAP_INTERNAL        0
#define MALLOC_CAP_8BIT            0
#define heap_caps_malloc(n, caps)  malloc(n)
#define heap_caps_calloc(k, n, caps) calloc(k, n)
#define heap_caps_free(p)          free(p)
