// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/boot_event/crash_note.c: the note a crash leaves in memory that
 * a restart does not clear, and its line for the boot event's JSON. */

#include <string.h>

#include "check.h"
#include "modules/boot_event/crash_note.h"

/* A note as the panic handler writes one. */
static void note(struct crash_note *n, const char *what, const char *task, int callers)
{
	memset(n, 0, sizeof(*n));
	n->pc = 0x4201abcd;
	strncpy(n->what, what, sizeof(n->what) - 1);
	strncpy(n->task, task, sizeof(n->task) - 1);
	strncpy(n->ver, "0.5.2-3-gabc1234", sizeof(n->ver) - 1);
	for (int i = 0; i < callers; i++) n->bt[i] = 0x42000000u + (uint32_t)i;
	crash_note_seal(n);
}

int main(void)
{
	struct crash_note n;
	char t[CRASH_NOTE_TEXT + 8];
	char small[64];
	char v[CRASH_NOTE_VER + 8];
	size_t len;

	CASE("a sealed note is valid and reads as one line");
	note(&n, "LoadProhibited", "tybus", 2);
	CHECK(crash_note_valid(&n));
	len = crash_note_text(&n, t, sizeof(t));
	CHECK(strcmp(t, "LoadProhibited at 0x4201abcd in tybus, from 0x42000000 0x42000001") == 0);
	CHECK(len == strlen(t));

	CASE("the image that crashed");
	CHECK(crash_note_ver(&n, v, sizeof(v)) == 16 && strcmp(v, "0.5.2-3-gabc1234") == 0);

	CASE("before tasks run, and without callers");
	note(&n, "abort() was called at PC 0x40376f2b", "", 0);
	(void)crash_note_text(&n, t, sizeof(t));
	CHECK(strcmp(t, "abort() was called at PC 0x40376f2b at 0x4201abcd") == 0);

	CASE("memory after a power-on is no note");
	memset(&n, 0xa5, sizeof(n));
	CHECK(!crash_note_valid(&n));
	CHECK(crash_note_text(&n, t, sizeof(t)) == 0 && t[0] == '\0');
	CHECK(crash_note_ver(&n, v, sizeof(v)) == 0 && v[0] == '\0');
	memset(&n, 0, sizeof(n));
	CHECK(!crash_note_valid(&n));

	CASE("one octet changed after the seal: no note");
	note(&n, "IllegalInstruction", "mqtt_task", 3);
	n.bt[1] ^= 0x100;
	CHECK(!crash_note_valid(&n));
	note(&n, "IllegalInstruction", "mqtt_task", 3);
	n.magic = 0;
	CHECK(!crash_note_valid(&n));

	CASE("nothing that breaks a JSON string gets out");
	note(&n, "assert \"x\" \\ failed\n\x01\x80\xff", "t\"a\\sk", 1);
	(void)crash_note_text(&n, t, sizeof(t));
	CHECK(strchr(t, '"') == NULL && strchr(t, '\\') == NULL && strchr(t, '\n') == NULL);
	CHECK(strncmp(t, "assert ?x? ? failed????", 23) == 0);
	for (size_t i = 0; t[i] != '\0'; i++) CHECK(t[i] >= 0x20 && t[i] <= 0x7e);
	memcpy(n.ver, "1\"2\\3\n", 6);
	crash_note_seal(&n);
	(void)crash_note_ver(&n, v, sizeof(v));
	CHECK(strncmp(v, "1?2?3?", 6) == 0);

	CASE("the longest note fits CRASH_NOTE_TEXT; texts without a NUL stay inside");
	memset(&n, 0, sizeof(n));
	n.pc = 0xffffffff;
	memset(n.what, 'w', sizeof(n.what));
	memset(n.task, 't', sizeof(n.task));
	memset(n.ver, 'v', sizeof(n.ver));
	for (int i = 0; i < CRASH_NOTE_BT; i++) n.bt[i] = 0xffffffff;
	crash_note_seal(&n);
	memset(t, 'Z', sizeof(t));
	len = crash_note_text(&n, t, CRASH_NOTE_TEXT);
	CHECK(len < CRASH_NOTE_TEXT && t[len] == '\0' && t[CRASH_NOTE_TEXT] == 'Z');
	CHECK(len == sizeof(n.what) + 14 + 4 + sizeof(n.task) + 7 + CRASH_NOTE_BT * 10 + CRASH_NOTE_BT - 1);
	memset(v, 'Z', sizeof(v));
	CHECK(crash_note_ver(&n, v, CRASH_NOTE_VER) == CRASH_NOTE_VER - 1 && v[CRASH_NOTE_VER] == 'Z');

	CASE("a short buffer: its NUL inside, and no address cut in two");
	note(&n, "LoadProhibited", "tybus", 3);
	memset(small, 'Z', sizeof(small));
	/* room for "LoadProhibited at 0x4201abcd in tybus, from 0x42000000" (54)
	 * and four more octets: the second caller does not fit, so it is left out */
	len = crash_note_text(&n, small, 54 + 4 + 1);
	CHECK(strcmp(small, "LoadProhibited at 0x4201abcd in tybus, from 0x42000000") == 0);
	CHECK(len == 54 && small[59] == 'Z');
	/* too short for the place itself: what is cut, no half address */
	memset(small, 'Z', sizeof(small));
	len = crash_note_text(&n, small, 20);
	CHECK(strcmp(small, "LoadProhibited in t") == 0 && len == 19 && small[20] == 'Z');
	CHECK(crash_note_text(&n, small, 0) == 0);
	CHECK(crash_note_text(&n, small, 1) == 0 && small[0] == '\0');

	return t_result("t_crash");
}
