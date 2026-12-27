// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Random input for a joining node (onrp_pledge_rx(), src/pledge/): what a
 * false join server can answer, in place of the node's own.
 *
 * Octet 0 of the input: bits 0-1 the state the node starts in
 * (pledge_states.h), bit 2 it has its network's key pinned, bits 3-4 what
 * the false join server answers the node's Join Request (blocked,
 * pending, ok, unknown), bits 6-7 the room for what the node sends. Then
 * up to STEPS steps, each one octet, a length and that many octets:
 *
 *   bit 0     the node's token is put into the datagram
 *   bits 4-5  the time since the step before
 *   bits 6-7  0  the octets are the datagram
 *             1  message_2 with the octets as its plaintext, encrypted as
 *                a responder does it for the node's last message_1
 *             2  the false join server (a join server of this library
 *                with a key of its own) answers what the node sent last;
 *                with octets: they are the plaintext of its Join Response
 *             3  the node's timer runs
 *
 * What must hold: the node answers 0 or -ENOBUFS and stays inside its
 * buffers; it takes a Join Response only from the join server whose
 * message_2 it took, and message_2 only from one that proves a key: the
 * pinned one, or with no key pinned the first; so a node with a pinned
 * key takes nothing here, and its last Join Response stays as it was;
 * a node that is in, or waits for a Join Response, is not changed by a
 * datagram it does not take; and the node joins its own network
 * afterwards, at once with the answer that was kept back if nothing
 * happened to it.
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include "fuzz_common.h"
#include "pledge_states.h"

#define STEPS 8U

static bool pinned;
static size_t room;
static struct onrp_pledge was; /* the node before a step */

static bool has_answer(enum onrp_pledge_state st)
{
	return st == ONRP_PLEDGE_JOINED || st == ONRP_PLEDGE_PENDING || st == ONRP_PLEDGE_REFUSED;
}

/* What the node sends goes nowhere yet: it is kept as its last message. */
static void sent(const uint8_t *out, size_t n, int err)
{
	FUZZ_CHECK((err == 0 || err == -ENOBUFS) && n <= room);
	if (err == 0 && n > 0U) {
		memcpy(pw.last, out, n);
		pw.last_len = n;
	}
}

/* A datagram to the node. proven: from the join server that proved its
 * key to this node in this run, so the node may take it. */
static void to_node(const uint8_t *msg, size_t len, bool proven)
{
	struct onrp_pledge *p = &pw.node.p;
	uint8_t *in = fuzz_block(msg, len), *out = malloc(room);
	enum onrp_pledge_state st;
	size_t n = 0;
	int err;

	memcpy(&was, p, sizeof(was));
	err = onrp_pledge_rx(p, in, len, pw.now_ms, out, room, &n);
	sent(out, n, err);
	st = onrp_pledge_state(p);
	if (!proven) {
		/* no Join Response, and no message_2 either */
		FUZZ_CHECK(memcmp(&p->resp, &was.resp, sizeof(p->resp)) == 0);
		FUZZ_CHECK(st == was.state || !has_answer(st));
		FUZZ_CHECK(st != ONRP_PLEDGE_JOIN || was.state == ONRP_PLEDGE_JOIN);
	}
	if (!proven && (was.state == ONRP_PLEDGE_JOIN || has_answer(was.state))) {
		FUZZ_CHECK(memcmp(p, &was, sizeof(was)) == 0 && n == 0U);
	}
	if (has_answer(st) && st != was.state) { /* a pinned node only from its own network */
		FUZZ_CHECK(!pinned);
	}
	free(in);
	free(out);
}

/* 2.04 with the node's token and a payload. */
static size_t changed(const uint8_t *payload, size_t len, uint8_t *out, size_t cap)
{
	struct onrp_coap m = {.type = ONRP_COAP_NON, .code = ONRP_COAP_CHANGED, .mid = 9, .tkl = 2,
			      .payload = payload, .payload_len = len};
	int n;

	memcpy(m.token, pw.node.p.token, 2);
	n = onrp_coap_encode(&m, out, cap);
	FUZZ_CHECK(n > 0);
	return (size_t)n;
}

/* Kind 1: message_2 around a plaintext, for the node's message_1. */
static void sealed_2(const uint8_t *body, size_t len)
{
	uint8_t m2[400], msg[420];
	struct onrp_coap m1;
	size_t n = 0;

	if (onrp_pledge_state(&pw.node.p) == ONRP_PLEDGE_EDHOC &&
	    onrp_coap_decode(&m1, pw.last, pw.last_len) == 0 && m1.payload_len > 1U) {
		n = fuzz_seal_msg2(&m1.payload[1], m1.payload_len - 1U, pw.eph, body, len, m2,
				   sizeof(m2));
	}
	if (n == 0U) { /* no message_1 to answer: the octets as they are */
		to_node(body, len, false);
		return;
	}
	to_node(msg, changed(m2, n, msg, sizeof(msg)), false);
}

/* Kind 2: the false join server gets what the node sent last and
 * answers; its Join Response is its own, or body as the plaintext. */
static void false_server(const uint8_t *body, size_t len)
{
	uint8_t a[ONRP_COJP_MSG_MAX], made[ONRP_OSCORE_PT_MAX + 64U];
	const unsigned int admits = pw.other.admits;
	bool first = onrp_pledge_state(&pw.node.p) == ONRP_PLEDGE_EDHOC;
	size_t na = 0;

	FUZZ_CHECK(onrp_jrc_rx(&pw.other.jrc, 0, PLEDGE_NAME, pw.last, pw.last_len, pw.now_ms, a,
			       sizeof(a), &na) == 0);
	if (na == 0U) {
		return; /* not a message for it: the node's run with its true network */
	}
	if (pw.other.admits != admits && len > 0U) {
		na = fuzz_seal_response(&pw.other.admit_osc, &pw.node.p.bind, pw.node.p.token, body,
					len, made, sizeof(made));
		to_node(made, na, !pinned);
		return;
	}
	to_node(a, na, !pinned);
	if (first && !pinned && room == ONRP_COJP_MSG_MAX) {
		/* its message_2: a node without a pinned key goes on with it */
		FUZZ_CHECK(onrp_pledge_state(&pw.node.p) == ONRP_PLEDGE_JOIN);
	}
}

static void step(struct fuzz_in *in)
{
	static const uint32_t waits[] = {0, 1000, WORLD_REPLY_MS + 1000U, 200000};
	uint8_t h = fuzz_u8(in);
	size_t len, n = 0;
	uint8_t *body = fuzz_take(in, fuzz_u8(in), &len), *out;
	int err;

	pw.now_ms += waits[(h >> 4) & 3U];
	if ((h & 1U) != 0U && len >= 6U) {
		memcpy(&body[4], pw.node.p.token, 2);
	}
	switch (h >> 6) {
	case 0:
		to_node(body, len, false);
		break;
	case 1:
		sealed_2(body, len);
		break;
	case 2:
		false_server(body, len);
		break;
	default:
		out = malloc(room);
		err = onrp_pledge_tick(&pw.node.p, pw.now_ms, out, room, &n);
		sent(out, n, err);
		free(out);
		break;
	}
	free(body);
}

/* The node has joined, and the join server it met is its own network's. */
static bool in_own_network(void)
{
	uint8_t x[ONRP_JOIN_P256_LEN], y[ONRP_JOIN_P256_LEN];

	return onrp_pledge_network_key(&pw.node.p, x, y) == 0 &&
	       memcmp(x, pw.net.x, sizeof(x)) == 0 && memcmp(y, pw.net.y, sizeof(y)) == 0;
}

/* The node's own network takes over: the join ends there. */
static void after(const struct onrp_pledge *first)
{
	struct onrp_pledge *p = &pw.node.p;
	uint8_t out[ONRP_COJP_MSG_MAX];
	size_t n = 0;

	if (pw.next_len > 0U && memcmp(p, first, sizeof(*p)) == 0) {
		FUZZ_CHECK(onrp_pledge_rx(p, pw.next, pw.next_len, pw.now_ms, out, sizeof(out),
					  &n) == 0);
		FUZZ_CHECK(in_own_network());
	} else if (onrp_pledge_state(p) == ONRP_PLEDGE_EDHOC) {
		memcpy(pw.next, pw.last, pw.last_len); /* its message_1 gets through now */
		(void)world_carry(&pw.node, &pw.net, 0, PLEDGE_NAME, pw.now_ms, pw.next, pw.last_len,
				  8);
	}
	world_go_on(&pw.node, &pw.net, 0, PLEDGE_NAME, &pw.now_ms);
	if (!in_own_network()) { /* it gave up, or a false join server took it in */
		FUZZ_CHECK(!pinned || onrp_pledge_state(p) != ONRP_PLEDGE_JOINED);
		world_join(&pw.node, &pw.net, 0, PLEDGE_NAME, pw.now_ms);
		world_go_on(&pw.node, &pw.net, 0, PLEDGE_NAME, &pw.now_ms);
	}
	FUZZ_CHECK(in_own_network() && onrp_pledge_oscore(p) != NULL);
	FUZZ_CHECK(onrp_pledge_response(p)->network_id == PLEDGE_TRUE_NET);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	static const enum onrp_cojp_status verdict[] = {ONRP_COJP_BLOCKED, ONRP_COJP_PENDING,
							ONRP_COJP_OK, ONRP_COJP_UNKNOWN};
	static const size_t rooms[] = {ONRP_COJP_MSG_MAX, ONRP_COJP_MSG_MAX, 80, 12};
	static struct onrp_pledge first_state;
	struct fuzz_in in = {data, size, 0};
	uint8_t first = fuzz_u8(&in);

	pinned = (first & 4U) != 0U;
	pledge_state_start((enum pledge_state)(first & 3U), pinned);
	pw.other.other = verdict[(first >> 3) & 3U];
	room = rooms[first >> 6];
	memcpy(&first_state, &pw.node.p, sizeof(first_state));
	for (unsigned int i = 0; i < STEPS && in.pos < in.len; i++) {
		step(&in);
	}
	after(&first_state);
	return 0;
}

int LLVMFuzzerInitialize(int *argc, char ***argv)
{
	pledge_states_build();
	fuzz_seeds(pledge_seeds);
	return 0;
}
