// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for the join server (onrp_jrc_rx(), src/jrc/) behind its
 * door: what a node that has not proven the key of a node the network
 * knows can send. One honest node that the network knows, and strangers
 * with key pairs of their own.
 *
 * Octet 0 of the input: bits 0-2 the state the join server starts in
 * (jrc_states.h), bits 3-4 what the network answers a stranger's key
 * (blocked, pending, unknown), bit 5 the messages go past the door,
 * bits 6-7 the room for the join server's answer. Then up to STEPS
 * messages, each one octet, a length and that many octets (length 255: no
 * message, the gateway's radio has lost the sender, onrp_jrc_drop()):
 *
 *   bits 0-1  the sender's name: the honest node's or one of three others
 *   bits 2-3  the path: the gateway's radio (the honest node's) or a router
 *   bits 4-5  the time since the message before
 *   bits 6-7  0  the octets are the datagram
 *             1  message_3 for the run the name has, the octets as its
 *                plaintext under the K_3 that the sender of that run's
 *                message_1 has, and what follows it
 *             2  the stranger of that name runs EDHOC with its own key;
 *                the octets are the plaintext of its first request
 *             3  the octets are the plaintext of a request on the context
 *                of that stranger; none: its own next Join Request
 *
 * What must hold: the join server answers 0 or -ENOBUFS and stays inside
 * its buffers; no input makes a joined node or asks the admission for the
 * honest node's key; a message the door refuses leaves the door as it
 * was; the stored record of a member stays as it was; a name has at most
 * ONRP_JRC_PER_PEER waiting places over a path; the honest node's run
 * goes on unless its own name was used over its own path; the honest node
 * joins afterwards; and after the sweep every place is free again and
 * holds nothing.
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <onrp/join/jrc_door.h>
#include <onrp/join/member.h>

#include "fuzz_common.h"
#include "jrc_states.h"

#define STEPS 8U

static enum jrc_state state;
static bool past_door, own_path_used;
static size_t room;

/* A message of the honest member's name is first tried as its answer to
 * the update (the gateway host does so): it is none, and the record stays. */
static void no_answer(const uint8_t *in, size_t len)
{
	uint8_t again[ONRP_MEMBER_RECORD_LEN];
	struct onrp_oscore o;
	struct onrp_member_state st;

	FUZZ_CHECK(onrp_member_record_import(w.record, sizeof(w.record), &o, &st) == 0);
	FUZZ_CHECK(onrp_member_update_answer(&o, &w.update, in, len) == -EBADMSG);
	FUZZ_CHECK(onrp_member_record_export(&o, &st, again, sizeof(again)) == (int)sizeof(again));
	FUZZ_CHECK(memcmp(again, w.record, sizeof(again)) == 0);
}

/* One datagram to the join endpoint. The join server's answer into
 * answer (ONRP_COJP_MSG_MAX octets): its length, 0 for none. */
static size_t send(uint64_t via, uint64_t peer, const uint8_t *msg, size_t len, uint8_t *answer)
{
	static struct onrp_jrc_door before;
	static struct onrp_jrc_door_msg got;
	const unsigned int joined = w.net.joined, known = w.net.admits_known;
	bool member = state == JRC_JOINED && peer == JRC_HONEST && via == 0U;
	uint8_t *in = fuzz_block(msg, len), *out = malloc(room);
	size_t n = 0;
	int err = 0;

	own_path_used = own_path_used || (peer == JRC_HONEST && via == 0U);
	memcpy(&before, &w.door, sizeof(before));
	if (!past_door &&
	    onrp_jrc_door_put(&w.door, via, peer, member, in, len, w.now_ms) != ONRP_JRC_DOOR_TAKEN) {
		FUZZ_CHECK(memcmp(&before, &w.door, sizeof(before)) == 0);
	} else {
		if (!past_door) {
			FUZZ_CHECK(onrp_jrc_door_get(&w.door, &got) && got.via == via);
			FUZZ_CHECK(got.peer == peer && got.len == len && memcmp(got.data, in, len) == 0);
			FUZZ_CHECK(onrp_jrc_door_waiting(&w.door) == 0U);
		}
		if (member) {
			no_answer(in, len);
		}
		err = onrp_jrc_rx(&w.net.jrc, via, peer, in, len, w.now_ms, out, room, &n);
		FUZZ_CHECK((err == 0 || err == -ENOBUFS) && n <= room);
		FUZZ_CHECK(jrc_waiting_of(via, peer) <= ONRP_JRC_PER_PEER);
	}
	FUZZ_CHECK(w.net.joined == joined && w.net.admits_known == known);
	n = err == 0 ? n : 0U;
	memcpy(answer, out, n);
	free(in);
	free(out);
	return n;
}

/* Kind 1: message_3 with body[1..] as its plaintext (body[0] octets of it)
 * and the rest as what follows it, for the newest run of that name. */
static void sealed_3(uint64_t via, uint64_t peer, const uint8_t *body, size_t len)
{
	uint8_t msg[640], pl[600], answer[ONRP_COJP_MSG_MAX], opt[3] = {0x09, 0x00, 0x00};
	struct onrp_coap m = {.type = ONRP_COAP_NON, .code = ONRP_COAP_POST, .mid = 1, .tkl = 2};
	const struct onrp_jrc_waiting *run = NULL;
	size_t n3 = len > 0U ? body[0] % len : 0U, m3;
	int n;

	for (size_t i = 0; i < ONRP_JRC_WAITING; i++) {
		const struct onrp_jrc_place *at = &w.net.waiting[i].at;

		if (at->used && at->peer == peer && (run == NULL || at->nth > run->at.nth)) {
			run = &w.net.waiting[i];
		}
	}
	if (run == NULL || len == 0U) {
		(void)send(via, peer, body, len, answer);
		return;
	}
	m3 = fuzz_seal_msg3(&w.net.jrc.ecfg, &run->edhoc, &body[1], n3, pl, sizeof(pl));
	FUZZ_CHECK(m3 > 0U);
	memcpy(&pl[m3], &body[1U + n3], len - 1U - n3);
	opt[2] = run->edhoc.c_own[0]; /* the OSCORE kid is the run's C_R */
	(void)onrp_coap_add(&m, ONRP_COAP_OPT_OSCORE, opt, sizeof(opt));
	(void)onrp_coap_add(&m, ONRP_COAP_OPT_EDHOC, NULL, 0);
	m.payload = pl;
	m.payload_len = m3 + len - 1U - n3;
	n = onrp_coap_encode(&m, msg, sizeof(msg));
	FUZZ_CHECK(n > 0);
	(void)send(via, peer, msg, (size_t)n, answer);
}

/* The join server's answer to a stranger, read by that stranger. */
static void answered(struct world_node *s, const uint8_t *answer, size_t len)
{
	uint8_t m[ONRP_COJP_MSG_MAX];
	size_t n = 0;

	if (len > 0U) {
		FUZZ_CHECK(onrp_pledge_rx(&s->p, answer, len, w.now_ms, m, sizeof(m), &n) == 0);
		FUZZ_CHECK(onrp_pledge_state(&s->p) != ONRP_PLEDGE_JOINED);
	}
}

/* Kind 2: a stranger's true EDHOC; its first request is its own Join
 * Request, or the plaintext body[1..] with the sequence number body[0]. */
static void true_run(struct world_node *s, uint64_t via, uint64_t peer, const uint8_t *body,
		     size_t len)
{
	uint8_t m[ONRP_COJP_MSG_MAX], a[ONRP_COJP_MSG_MAX], req[512], osc[ONRP_COJP_MSG_MAX];
	uint8_t both[640];
	const uint8_t *m3 = NULL;
	size_t n = 0, na, m3_len = 0, osc_len = 0;
	int k;

	FUZZ_CHECK(onrp_pledge_start(&s->p, &s->cfg, w.now_ms, m, sizeof(m), &n) == 0);
	na = send(via, peer, m, n, a);
	if (na == 0U) {
		return; /* no place, too soon at the door, or no room for message_2 */
	}
	FUZZ_CHECK(onrp_pledge_rx(&s->p, a, na, w.now_ms, m, sizeof(m), &n) == 0 && n > 0U);
	if (len > 0U) {
		FUZZ_CHECK(onrp_cojp_comb_split(m, n, &m3, &m3_len, osc, sizeof(osc), &osc_len) == 0);
		osc_len = fuzz_seal_request(&s->p.osc, body[0] & 3U, s->p.token, &body[1], len - 1U,
					    req, sizeof(req));
		k = onrp_cojp_comb_build(req, osc_len, m3, m3_len, both, sizeof(both));
		if (k <= 0) {
			return; /* together longer than a message of the join */
		}
		na = send(via, peer, both, (size_t)k, a);
	} else {
		na = send(via, peer, m, n, a);
	}
	answered(s, a, na);
}

/* Kind 3: a request on the context a stranger's run left. */
static void on_context(struct world_node *s, uint64_t via, uint64_t peer, const uint8_t *body,
		       size_t len)
{
	uint8_t m[512], a[ONRP_COJP_MSG_MAX];
	size_t n = 0;

	if (len > 0U) {
		n = fuzz_seal_request(&s->p.osc, body[0], s->p.token, &body[1], len - 1U, m, sizeof(m));
	} else if (onrp_pledge_state(&s->p) == ONRP_PLEDGE_PENDING) {
		if ((int32_t)(onrp_pledge_due(&s->p) - w.now_ms) > 0) {
			w.now_ms = onrp_pledge_due(&s->p);
		}
		FUZZ_CHECK(onrp_pledge_tick(&s->p, w.now_ms, m, sizeof(m), &n) == 0);
	}
	if (n > 0U) {
		answered(s, a, send(via, peer, m, n, a));
	}
}

static void step(struct fuzz_in *in)
{
	static const uint64_t vias[] = {0, 0xA, 0xB, 0xC};
	static const uint32_t waits[] = {0, 1000, WORLD_REPLY_MS + 1000U, WORLD_SESSION_MS + 1000U};
	uint8_t a[ONRP_COJP_MSG_MAX], h = fuzz_u8(in);
	unsigned int who = h & 3U;
	uint64_t via = vias[(h >> 2) & 3U];
	size_t len = fuzz_u8(in);
	uint8_t *body;

	w.now_ms += waits[(h >> 4) & 3U];
	if (len == 255U) {
		own_path_used = own_path_used || who == 0U;
		onrp_jrc_drop(&w.net.jrc, JRC_NAME[who]);
		return;
	}
	body = fuzz_take(in, len, &len);
	switch (h >> 6) {
	case 0:
		(void)send(via, JRC_NAME[who], body, len, a);
		break;
	case 1:
		sealed_3(via, JRC_NAME[who], body, len);
		break;
	case 2:
		true_run(&w.stranger[who], via, JRC_NAME[who], body, len);
		break;
	default:
		on_context(&w.stranger[who], via, JRC_NAME[who], body, len);
		break;
	}
	free(body);
}

/* The honest node's join to its end, and every place free again. */
static void after(uint32_t t0)
{
	const unsigned int joined = w.net.joined;
	uint32_t next;

	if (state == JRC_WAITS && !own_path_used && w.now_ms - t0 < WORLD_UNPROVEN_MS) {
		(void)world_carry(&w.node, &w.net, 0, JRC_HONEST, w.now_ms, w.next, w.next_len, 2);
		FUZZ_CHECK(onrp_pledge_state(&w.node.p) == ONRP_PLEDGE_JOINED);
	}
	world_go_on(&w.node, &w.net, 0, JRC_HONEST, &w.now_ms);
	if (state == JRC_JOINED || onrp_pledge_state(&w.node.p) != ONRP_PLEDGE_JOINED) {
		world_join(&w.node, &w.net, 0, JRC_HONEST, w.now_ms);
		world_go_on(&w.node, &w.net, 0, JRC_HONEST, &w.now_ms);
	}
	FUZZ_CHECK(onrp_pledge_state(&w.node.p) == ONRP_PLEDGE_JOINED);
	FUZZ_CHECK(w.net.joined == joined + 1U);
	FUZZ_CHECK(memcmp(w.net.joined_node.eui64, w.node.eui64, 8) == 0 &&
		   memcmp(w.net.joined_node.x, w.node.x, 32) == 0);

	/* The sweep says when the next place is over, and then it is. */
	next = onrp_jrc_sweep(&w.net.jrc, w.now_ms);
	FUZZ_CHECK((next == 0U) == (onrp_jrc_active(&w.net.jrc, w.now_ms) == 0U));
	FUZZ_CHECK(next == 0U || onrp_jrc_active(&w.net.jrc, w.now_ms + next) <
					 onrp_jrc_active(&w.net.jrc, w.now_ms));
	w.now_ms += WORLD_SESSION_MS + WORLD_UNPROVEN_MS;
	FUZZ_CHECK(onrp_jrc_sweep(&w.net.jrc, w.now_ms) == 0U && world_net_empty(&w.net));
	FUZZ_CHECK(onrp_jrc_door_waiting(&w.door) == 0U);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	static const enum onrp_cojp_status verdict[] = {ONRP_COJP_BLOCKED, ONRP_COJP_PENDING,
							ONRP_COJP_UNKNOWN, ONRP_COJP_PENDING};
	static const size_t rooms[] = {ONRP_COJP_MSG_MAX, ONRP_COJP_MSG_MAX, 80, 12};
	struct fuzz_in in = {data, size, 0};
	uint8_t first = fuzz_u8(&in);
	uint32_t t0;

	state = (enum jrc_state)((first & 7U) % JRC_STATES);
	jrc_state_start(state);
	w.net.other = verdict[(first >> 3) & 3U];
	past_door = (first & 0x20U) != 0U;
	room = rooms[first >> 6];
	own_path_used = false;
	t0 = w.now_ms;
	for (unsigned int i = 0; i < STEPS && in.pos < in.len; i++) {
		step(&in);
	}
	after(t0);
	return 0;
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	jrc_states_build();
	fuzz_seeds(jrc_seeds);
	return 0;
}
