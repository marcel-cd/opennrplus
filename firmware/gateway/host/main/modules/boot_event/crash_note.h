// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   crash_note.h
 * @brief  What a crash leaves for the next start: where it happened, in
 *         which task, and who called. Plain C, tested on the PC
 *         (test/t_crash.c); crash_hook.c writes one when the system
 *         panics and hands it to the boot event after the restart.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define CRASH_NOTE_MAGIC 0x6e6f7465u /* a note was written */
#define CRASH_NOTE_BT    5           /* callers kept */
#define CRASH_NOTE_WHAT  40
#define CRASH_NOTE_TASK  16
#define CRASH_NOTE_VER   32 /* a version as esp_app_desc_t holds it */
/** Room crash_note_text() needs at most, with its NUL: what, " at
 *  0x........", " in " and the task, ", from" and the callers. */
#define CRASH_NOTE_TEXT  136

/** Kept in memory a restart does not clear: after a power-on it holds
 *  anything, so crash_note_valid() before every use. */
struct crash_note {
	uint32_t magic;               /* CRASH_NOTE_MAGIC */
	uint32_t pc;                  /* the instruction it happened at */
	uint32_t bt[CRASH_NOTE_BT];   /* its callers, the nearest first; 0 ends them */
	char     what[CRASH_NOTE_WHAT]; /* the system's word for it, NUL-padded */
	char     task[CRASH_NOTE_TASK]; /* the task; empty before tasks run */
	char     ver[CRASH_NOTE_VER];   /* the image that crashed: the next start may be another's */
	uint32_t sum;                 /* over everything before it */
};

/** Mark @p n as written: its magic and its sum. */
void crash_note_seal(struct crash_note *n);

/** True when @p n is a note as crash_note_seal() left it. */
bool crash_note_valid(const struct crash_note *n);

/**
 * A note as one line for a JSON string: "<what> at 0x<pc> in <task>, from
 * 0x<caller> ...". Only printable ASCII, no quote and no backslash: other
 * octets of what and task become '?'.
 *
 * @param out  the line, NUL-terminated; CRASH_NOTE_TEXT octets hold any
 * @param cap  room in @p out; a shorter one cuts what and the task, and
 *             leaves out an address that does not fit whole
 * @return the line's length; 0 when @p n is not valid or @p cap is 0
 */
size_t crash_note_text(const struct crash_note *n, char *out, size_t cap);

/**
 * The version of the image that crashed, cleaned as the line is.
 *
 * @param out  the version, NUL-terminated; CRASH_NOTE_VER octets hold any
 * @param cap  room in @p out
 * @return its length; 0 when @p n is not valid, has none or @p cap is 0
 */
size_t crash_note_ver(const struct crash_note *n, char *out, size_t cap);
