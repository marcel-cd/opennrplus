// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* pledge_states.h */

#include <string.h>

#include <onrp/join/crypto.h>

#include "fuzz_common.h"
#include "pledge_states.h"

struct pledge_world pw;
static struct pledge_world start[PLEDGE_STATES][2];

static void build(enum pledge_state st, bool pinned)
{
	uint8_t x[ONRP_JOIN_P256_LEN], y[ONRP_JOIN_P256_LEN];
	size_t len = 0;

	fuzz_random_seed(1);
	memset(&pw, 0, sizeof(pw));
	world_net_make(&pw.net, 0x4A);
	world_net_make(&pw.other, 0x4B);
	world_node_make(&pw.node, 0xb2);
	world_net_knows(&pw.net, &pw.node);
	pw.other.network_id = 0x0BAD0BADU;
	FUZZ_CHECK(onrp_join_p256_keygen(pw.eph, x, y) == 0);
	if (pinned) {
		pw.node.cfg.pin_x = pw.net.x;
		pw.node.cfg.pin_y = pw.net.y;
	}
	pw.now_ms = WORLD_START_MS;
	pw.net.pending = st == PLEDGE_ASKED ? 1U : 0U;
	FUZZ_CHECK(onrp_pledge_start(&pw.node.p, &pw.node.cfg, pw.now_ms, pw.last, sizeof(pw.last),
				     &len) == 0);
	pw.last_len = len;
	if (st == PLEDGE_SENT_3 || st == PLEDGE_ASKED) { /* message_2 back, message_3 out */
		memcpy(pw.next, pw.last, len);
		len = world_carry(&pw.node, &pw.net, 0, PLEDGE_NAME, pw.now_ms, pw.next, len, 2);
		memcpy(pw.last, pw.next, len);
		pw.last_len = len;
	}
	if (st == PLEDGE_ASKED) { /* "pending" back, and the next Join Request at its time */
		(void)world_carry(&pw.node, &pw.net, 0, PLEDGE_NAME, pw.now_ms, pw.next, len, 2);
		FUZZ_CHECK(onrp_pledge_state(&pw.node.p) == ONRP_PLEDGE_PENDING);
		pw.now_ms = onrp_pledge_due(&pw.node.p);
		FUZZ_CHECK(onrp_pledge_tick(&pw.node.p, pw.now_ms, pw.last, sizeof(pw.last),
					    &pw.last_len) == 0);
	}
	if (st == PLEDGE_SENT_3 || st == PLEDGE_ASKED) { /* the answer to it: kept back */
		memcpy(pw.next, pw.last, pw.last_len);
		pw.next_len = world_carry(&pw.node, &pw.net, 0, PLEDGE_NAME, pw.now_ms, pw.next,
					  pw.last_len, 1);
		FUZZ_CHECK(pw.next_len > 0U && onrp_pledge_state(&pw.node.p) == ONRP_PLEDGE_JOIN);
	}
	if (st == PLEDGE_IS_IN) {
		memcpy(pw.next, pw.last, len);
		(void)world_carry(&pw.node, &pw.net, 0, PLEDGE_NAME, pw.now_ms, pw.next, len, 8);
		FUZZ_CHECK(onrp_pledge_state(&pw.node.p) == ONRP_PLEDGE_JOINED);
	}
	memcpy(&start[st][pinned], &pw, sizeof(pw));
}

void pledge_states_build(void)
{
	for (int st = 0; st < PLEDGE_STATES; st++) {
		build((enum pledge_state)st, false);
		build((enum pledge_state)st, true);
	}
}

void pledge_state_start(enum pledge_state st, bool pinned)
{
	memcpy(&pw, &start[st][pinned], sizeof(pw));
	fuzz_random_seed(2);
}

/* An input: the first octet, then steps of (octet, length, octets). */
struct input {
	uint8_t p[1024];
	size_t n;
};

static void add(struct input *in, uint8_t step, const uint8_t *body, size_t len)
{
	in->p[in->n++] = step;
	in->p[in->n++] = (uint8_t)len;
	if (len > 0U) {
		memcpy(&in->p[in->n], body, len);
	}
	in->n += len;
}

void pledge_seeds(void)
{
	/* 2.04 with a token and 12 octets: the token is put right (bit 0) */
	static const uint8_t plain[] = {0x52, 0x44, 0x00, 0x03, 0, 0, 0xFF, 1, 2, 3, 4, 5, 6,
					7,    8,    9,	  10,	11, 12};
	/* the same with an empty OSCORE option: as a Join Response looks */
	static const uint8_t sealed[] = {0x52, 0x44, 0x00, 0x03, 0, 0, 0x90, 0xFF, 1, 2, 3, 4, 5,
					 6,    7,    8,	   9,	 10, 11, 12};
	/* a Join Response's plaintext: 2.04, {1: "ok"} without its keys, and
	 * {1: "pending", 10: 4000000} */
	static const uint8_t no_keys[] = {0x44, 0xFF, 0xA1, 0x01, 0x62, 'o', 'k'};
	static const uint8_t wait[] = {0x44, 0xFF, 0xA2, 0x01, 0x67, 'p',  'e',	 'n', 'd',
				       'i',  'n',  'g',	 0x0A, 0x1A, 0x00, 0x3D, 0x09, 0x00};
	uint8_t pt2[200];
	size_t n2;
	struct input in;

	/* PLAINTEXT_2 of a join server nobody has a key for: C_R, its
	 * credential by value, a MAC that is none */
	pledge_state_start(PLEDGE_SENT_1, false);
	n2 = 3U + pw.other.cred_len + 9U;
	pt2[0] = 0x27;
	pt2[1] = 0xA1;
	pt2[2] = 0x0E;
	memcpy(&pt2[3], pw.other.cred, pw.other.cred_len);
	pt2[n2 - 9U] = 0x48;
	memset(&pt2[n2 - 8U], 0x55, 8);

	for (uint8_t pin = 0; pin < 2U; pin++) {
		in = (struct input){{(uint8_t)(PLEDGE_SENT_1 | pin << 2)}, 1};
		add(&in, 0x01, plain, sizeof(plain));
		add(&in, 0x40, pt2, n2);
		add(&in, 0xE0, NULL, 0); /* and its timer, a minute later */
		fuzz_seed(pin ? "sent-1-pinned" : "sent-1", in.p, in.n);

		/* the false join server answers for the true one: its message_2,
		 * then its Join Response, then one made here */
		in = (struct input){{(uint8_t)(PLEDGE_SENT_1 | pin << 2 | 1U << 3)}, 1};
		add(&in, 0x80, NULL, 0);
		add(&in, 0x80, NULL, 0);
		add(&in, 0xD0, NULL, 0);
		add(&in, 0x80, wait, sizeof(wait));
		fuzz_seed(pin ? "false-server-pinned" : "false-server", in.p, in.n);
	}
	in = (struct input){{PLEDGE_SENT_1}, 1};
	add(&in, 0x80, NULL, 0);
	add(&in, 0x80, no_keys, sizeof(no_keys));
	fuzz_seed("false-server-no-keys", in.p, in.n);

	in = (struct input){{PLEDGE_SENT_3 | 1U << 2}, 1};
	add(&in, 0x01, sealed, sizeof(sealed));
	add(&in, 0x80, NULL, 0);
	fuzz_seed("sent-3-pinned", in.p, in.n);

	in = (struct input){{PLEDGE_ASKED | 2U << 6}, 1}; /* little room for what it sends */
	add(&in, 0x01, sealed, sizeof(sealed));
	add(&in, 0xE0, NULL, 0);
	fuzz_seed("asked", in.p, in.n);

	in = (struct input){{PLEDGE_IS_IN | 1U << 2}, 1};
	add(&in, 0x01, sealed, sizeof(sealed));
	add(&in, 0xF0, NULL, 0);
	fuzz_seed("is-in-pinned", in.p, in.n);
}
