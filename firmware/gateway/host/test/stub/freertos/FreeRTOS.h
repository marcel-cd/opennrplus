// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* FreeRTOS for the tests on the PC: one thread, so a critical section
 * is nothing. */

#pragma once

typedef int portMUX_TYPE;

#define portMUX_INITIALIZER_UNLOCKED 0
#define taskENTER_CRITICAL(mux)      ((void)(mux))
#define taskEXIT_CRITICAL(mux)       ((void)(mux))
#define portENTER_CRITICAL(mux)      ((void)(mux))
#define portEXIT_CRITICAL(mux)       ((void)(mux))
