// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   crash_hook.h
 * @brief  The note of the crash this start follows, once.
 */
#pragma once

#include <stdbool.h>

#include "crash_note.h"

/**
 * The note of the crash that led to this start. The note in memory is
 * cleared whatever the answer: a second call gives none.
 *
 * @param out  the note, a copy
 * @return true when this start follows a crash (the chip says so) and
 *         that crash left a valid note; false otherwise: @p out is then
 *         not valid (crash_note_valid())
 */
bool crash_hook_take(struct crash_note *out);
