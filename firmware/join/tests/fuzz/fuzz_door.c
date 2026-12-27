// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for the door of the join server (src/jrc/jrc_door.c): what
 * anybody on the radio can send to the join endpoint, before any key is
 * looked at. The input is a list of steps on one door, each of two octets
 * and, for a message from the input, its length and its octets:
 *
 *   octet 0   bits 0-1  what: 0 a message from the input, 1 a message_1,
 *                       2 a request with an OSCORE option (message_3 or a
 *                       Join Request), 3 the join server takes one out
 *             bits 2-3  the path it came over, bits 4-6 the sender's name
 *             bit 7     the caller knows the sender as a node
 *   octet 1   tenths of a second since the step before
 *   octet 2   of a message from the input: its length (255: 300 octets,
 *             more than the door takes)
 *
 * What must hold: a message that is not taken leaves the door as it was;
 * one that is taken waits there as it came, once per sender and path; no
 * path has more than its share of the places; a message_1 comes at most
 * every ONRP_JRC_DOOR_MSG1_MS from one sender and never takes the place of
 * that sender's later message; the nodes' answers go out first, then what
 * came first; taken out to the last, the door is empty.
 */

#include <stdlib.h>
#include <string.h>

#include <onrp/join/jrc_door.h>

#include "fuzz_common.h"

/* POST /.well-known/edhoc with true and a short message_1; a POST with an
 * OSCORE option; 2.04 with a payload. */
static const uint8_t MSG1[] = {0x52, 0x02, 0x00, 0x01, 0xAA, 0xBB, 0xBB, '.', 'w', 'e', 'l', 'l',
			       '-',  'k',  'n',  'o',  'w',  'n',  0x05, 'e', 'd', 'h', 'o', 'c',
			       0xFF, 0xF5, 0x03, 0x02, 0x41, 0x00, 0x05};
static const uint8_t JOIN[] = {0x52, 0x02, 0x00, 0x02, 0xAA, 0xBB, 0x93, 0x09,
			       0x00, 0x20, 0xFF, 1,    2,    3,	   4,	 5};
static const uint8_t ANSWER[] = {0x52, 0x44, 0x00, 0x03, 0xAA, 0xBB, 0x90, 0xFF, 1, 2, 3};

static struct onrp_jrc_door door;

static bool is_message_1(const uint8_t *msg, size_t len)
{
	struct onrp_coap m;

	return len <= ONRP_COJP_MSG_MAX && onrp_coap_decode(&m, msg, len) == 0 &&
	       m.code == ONRP_COAP_POST && onrp_coap_find(&m, ONRP_COAP_OPT_OSCORE) == NULL &&
	       onrp_cojp_is_edhoc_path(&m);
}

/* The place a sender's message waits in, of n; NULL: none. Never two. */
static const struct onrp_jrc_door_slot *place_of(const struct onrp_jrc_door_slot *slots, size_t n,
						 uint64_t via, uint64_t peer)
{
	const struct onrp_jrc_door_slot *at = NULL;

	for (size_t i = 0; i < n; i++) {
		if (slots[i].turn != 0U && slots[i].msg.via == via && slots[i].msg.peer == peer) {
			FUZZ_CHECK(at == NULL);
			at = &slots[i];
		}
	}
	return at;
}

/* What holds for the door after every step. */
static void in_order(void)
{
	unsigned int waiting = 0;

	for (size_t i = 0; i < ONRP_JRC_DOOR_PLEDGES + ONRP_JRC_DOOR_ANSWERS; i++) {
		bool answer = i >= ONRP_JRC_DOOR_PLEDGES;
		const struct onrp_jrc_door_slot *s =
			answer ? &door.answer[i - ONRP_JRC_DOOR_PLEDGES] : &door.pledge[i];
		unsigned int same_via = 0;
		struct onrp_coap m;

		if (s->turn == 0U) {
			continue;
		}
		waiting++;
		FUZZ_CHECK(s->turn <= door.turn && s->msg.len <= ONRP_COJP_MSG_MAX);
		FUZZ_CHECK(onrp_coap_decode(&m, s->msg.data, s->msg.len) == 0);
		FUZZ_CHECK(answer ? m.code >= ONRP_COAP_CODE(2, 0) : m.code == ONRP_COAP_POST);
		FUZZ_CHECK(answer || s->msg1 == is_message_1(s->msg.data, s->msg.len));
		(void)place_of(answer ? door.answer : door.pledge,
			       answer ? ONRP_JRC_DOOR_ANSWERS : ONRP_JRC_DOOR_PLEDGES, s->msg.via,
			       s->msg.peer);
		for (size_t k = 0; !answer && k < ONRP_JRC_DOOR_PLEDGES; k++) {
			same_via += door.pledge[k].turn != 0U && door.pledge[k].msg.via == s->msg.via;
		}
		FUZZ_CHECK(same_via <= ONRP_JRC_DOOR_PER_VIA);
	}
	FUZZ_CHECK(onrp_jrc_door_waiting(&door) == waiting);
}

static void put(uint64_t via, uint64_t peer, bool registered, const uint8_t *msg, size_t len,
		uint32_t now_ms)
{
	static struct onrp_jrc_door before;
	const struct onrp_jrc_door_slot *own =
		place_of(door.pledge, ONRP_JRC_DOOR_PLEDGES, via, peer), *at;
	bool msg1 = is_message_1(msg, len), soon = false;
	enum onrp_jrc_door_say say;

	memcpy(&before, &door, sizeof(door));
	for (size_t i = 0; i < ONRP_JRC_DOOR_SOURCES; i++) {
		soon = soon || (door.src[i].used && door.src[i].via == via &&
				door.src[i].peer == peer &&
				now_ms - door.src[i].ms < ONRP_JRC_DOOR_MSG1_MS);
	}
	say = onrp_jrc_door_put(&door, via, peer, registered, msg, len, now_ms);
	if (msg1 && (soon || (own != NULL && !before.pledge[own - door.pledge].msg1))) {
		FUZZ_CHECK(say == ONRP_JRC_DOOR_TOO_SOON);
	}
	if (say != ONRP_JRC_DOOR_TAKEN) {
		FUZZ_CHECK(memcmp(&door, &before, sizeof(door)) == 0);
		return;
	}
	at = place_of(door.pledge, ONRP_JRC_DOOR_PLEDGES, via, peer);
	if (at == NULL || at->msg.len != len || memcmp(at->msg.data, msg, len) != 0) {
		at = place_of(door.answer, ONRP_JRC_DOOR_ANSWERS, via, peer);
		FUZZ_CHECK(registered);
	}
	FUZZ_CHECK(at != NULL && at->msg.len == len && memcmp(at->msg.data, msg, len) == 0);
}

/* The one that came first of n places; NULL: none waits. */
static const struct onrp_jrc_door_slot *first_of(const struct onrp_jrc_door_slot *slots, size_t n)
{
	const struct onrp_jrc_door_slot *first = NULL;

	for (size_t i = 0; i < n; i++) {
		if (slots[i].turn != 0U && (first == NULL || slots[i].turn < first->turn)) {
			FUZZ_CHECK(first == NULL || slots[i].turn != first->turn);
			first = &slots[i];
		}
	}
	return first;
}

/* false: nothing waited. */
static bool get(void)
{
	const struct onrp_jrc_door_slot *answer = first_of(door.answer, ONRP_JRC_DOOR_ANSWERS);
	const struct onrp_jrc_door_slot *next =
		answer != NULL ? answer : first_of(door.pledge, ONRP_JRC_DOOR_PLEDGES);
	unsigned int waiting = onrp_jrc_door_waiting(&door);
	struct onrp_jrc_door_msg expect, got;

	if (next != NULL) {
		expect = next->msg;
	}
	if (!onrp_jrc_door_get(&door, &got)) {
		FUZZ_CHECK(next == NULL && waiting == 0U);
		return false;
	}
	FUZZ_CHECK(next != NULL && got.via == expect.via && got.peer == expect.peer);
	FUZZ_CHECK(got.len == expect.len && memcmp(got.data, expect.data, got.len) == 0);
	FUZZ_CHECK(onrp_jrc_door_waiting(&door) == waiting - 1U);
	FUZZ_CHECK(waiting > 1U || door.turn == 0U);
	return true;
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	static const uint64_t vias[] = {0, 0xA, 0xB, 0xC};
	struct fuzz_in in = {data, size, 0};
	uint32_t now_ms = 0xFFFFF000U; /* 4 s before the count of milliseconds comes round */

	memset(&door, 0, sizeof(door));
	while (in.pos < in.len) {
		uint8_t step = fuzz_u8(&in), what = step & 3U;
		uint64_t via = vias[(step >> 2) & 3U], peer = 0x5000U + ((step >> 4) & 7U);
		size_t len = 0;
		uint8_t *msg;

		now_ms += 100U * fuzz_u8(&in);
		if (what == 3U) {
			(void)get();
		} else if (what == 0U) {
			len = fuzz_u8(&in);
			msg = fuzz_take(&in, len < 255U ? len : 300U, &len); /* and too long */
			put(via, peer, (step & 0x80U) != 0U, msg, len, now_ms);
			free(msg);
		} else {
			put(via, peer, (step & 0x80U) != 0U, what == 1U ? MSG1 : JOIN,
			    what == 1U ? sizeof(MSG1) : sizeof(JOIN), now_ms);
		}
		in_order();
	}
	while (get()) {
		in_order();
	}
	FUZZ_CHECK(onrp_jrc_door_waiting(&door) == 0U && door.turn == 0U);
	return 0;
}

static void seeds(void)
{
	/* A message_1 of one sender, its request after it, a second message_1
	 * too soon, another sender's message_1 over another path, one taken
	 * out, a node's answer, the rest taken out. */
	uint8_t steps[96] = {0x11, 10, 0x12, 10, 0x11, 10, 0x25, 60, 0x03, 1, 0x90, 5, sizeof(ANSWER)};
	size_t n = 13;

	memcpy(&steps[n], ANSWER, sizeof(ANSWER));
	n += sizeof(ANSWER);
	steps[n++] = 0x03;
	steps[n++] = 1;
	steps[n++] = 0x10; /* and a message_1 as octets of the input */
	steps[n++] = 80;
	steps[n++] = sizeof(MSG1);
	memcpy(&steps[n], MSG1, sizeof(MSG1));
	fuzz_seed("steps", steps, n + sizeof(MSG1));
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	fuzz_seeds(seeds);
	return 0;
}
