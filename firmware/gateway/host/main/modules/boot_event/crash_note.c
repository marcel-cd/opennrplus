// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   crash_note.c
 * @brief  A crash's note: sealed, checked, and as a line of text.
 *
 * The note lies in memory that keeps its content over a restart and holds
 * anything after a power-on: only one with the magic and the right sum is
 * read. Its texts come from the system and from a task's name; what goes
 * into the boot event's JSON is cleaned here.
 */
#include "crash_note.h"

#include <stdio.h>
#include <string.h>

/* FNV-1a over the note without its sum. */
static uint32_t sum_of(const struct crash_note *n)
{
	const uint8_t *p = (const uint8_t *)n;
	uint32_t h = 2166136261u;

	for (size_t i = 0; i < offsetof(struct crash_note, sum); i++) {
		h = (h ^ p[i]) * 16777619u;
	}
	return h;
}

void crash_note_seal(struct crash_note *n)
{
	n->magic = CRASH_NOTE_MAGIC;
	n->sum = sum_of(n);
}

bool crash_note_valid(const struct crash_note *n)
{
	return n->magic == CRASH_NOTE_MAGIC && n->sum == sum_of(n);
}

/* src[max] up to its NUL into out[cap] from at, cleaned; the new length. */
static size_t put_clean(char *out, size_t cap, size_t at, const char *src, size_t max)
{
	for (size_t i = 0; i < max && src[i] != '\0' && at + 1 < cap; i++) {
		char c = src[i];

		if (c < 0x20 || c > 0x7e || c == '"' || c == '\\') c = '?';
		out[at++] = c;
	}
	out[at] = '\0';
	return at;
}

/* before and v as 0x and eight digits at out[at], whole or not at all (half
 * an address would name another place); the new length. */
static size_t put_hex(char *out, size_t cap, size_t at, const char *before, uint32_t v)
{
	if (strlen(before) + 10U >= cap - at) return at;
	return at + (size_t)snprintf(&out[at], cap - at, "%s0x%08x", before, (unsigned)v);
}

size_t crash_note_text(const struct crash_note *n, char *out, size_t cap)
{
	size_t at;

	if (cap == 0) return 0;
	out[0] = '\0';
	if (!crash_note_valid(n)) return 0;
	at = put_clean(out, cap, 0, n->what[0] != '\0' ? n->what : "crash", sizeof(n->what));
	at = put_hex(out, cap, at, " at ", n->pc);
	if (n->task[0] != '\0') {
		at = put_clean(out, cap, at, " in ", 4);
		at = put_clean(out, cap, at, n->task, sizeof(n->task));
	}
	for (size_t i = 0; i < CRASH_NOTE_BT && n->bt[i] != 0; i++) {
		size_t was = at;

		at = put_hex(out, cap, at, i == 0 ? ", from " : " ", n->bt[i]);
		if (at == was) break; /* no room: none of the later ones either */
	}
	return at;
}

size_t crash_note_ver(const struct crash_note *n, char *out, size_t cap)
{
	if (cap == 0) return 0;
	out[0] = '\0';
	if (!crash_note_valid(n)) return 0;
	return put_clean(out, cap, 0, n->ver, sizeof(n->ver));
}
