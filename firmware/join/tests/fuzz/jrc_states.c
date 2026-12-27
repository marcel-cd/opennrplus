// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* jrc_states.h */

#include <string.h>

#include "fuzz_common.h"
#include "jrc_states.h"

const uint64_t JRC_NAME[JRC_NAMES] = {JRC_HONEST, 0x66, 0x5000, 0x9999};

struct jrc_world w;
static struct jrc_world start[JRC_STATES];

static void build(enum jrc_state st)
{
	static const struct onrp_cojp_update u = {.seal = true, .key_index = 1};
	const struct onrp_member_state held = {.hold = 0, .seal = 0};
	uint8_t m[ONRP_COJP_MSG_MAX];
	struct onrp_oscore o;
	size_t len = 0;

	fuzz_random_seed(1);
	memset(&w, 0, sizeof(w));
	world_net_make(&w.net, 0x4A);
	world_node_make(&w.node, 0xb2);
	world_net_knows(&w.net, &w.node);
	for (unsigned int i = 0; i < JRC_NAMES; i++) {
		world_node_make(&w.stranger[i], i == 0U ? 0xb2 : (uint8_t)(0x60U + i));
	}
	w.now_ms = WORLD_START_MS;
	w.net.pending = st == JRC_PENDING ? 1U : 0U;
	if (st == JRC_WAITS) {
		FUZZ_CHECK(onrp_pledge_start(&w.node.p, &w.node.cfg, w.now_ms, w.next,
					     sizeof(w.next), &len) == 0);
		w.next_len = world_carry(&w.node, &w.net, 0, JRC_HONEST, w.now_ms, w.next, len, 2);
		FUZZ_CHECK(w.next_len > 0U && onrp_pledge_state(&w.node.p) == ONRP_PLEDGE_JOIN);
	} else if (st == JRC_JOINED || st == JRC_PENDING) {
		world_join(&w.node, &w.net, 0, JRC_HONEST, w.now_ms);
		FUZZ_CHECK(onrp_pledge_state(&w.node.p) ==
			   (st == JRC_JOINED ? ONRP_PLEDGE_JOINED : ONRP_PLEDGE_PENDING));
	}
	if (st == JRC_JOINED) {
		memcpy(&o, &w.net.joined_osc, sizeof(o));
		FUZZ_CHECK(onrp_member_update_request(&o, &u, 1, m, sizeof(m), &len, &w.update) == 0);
		FUZZ_CHECK(onrp_member_record_export(&o, &held, w.record, sizeof(w.record)) > 0);
	}
	for (unsigned int i = 0; st == JRC_FULL && i < ONRP_JRC_WAITING; i++) {
		FUZZ_CHECK(onrp_pledge_start(&w.stranger[1].p, &w.stranger[1].cfg, w.now_ms, m,
					     sizeof(m), &len) == 0);
		/* eight names, each over many paths: a name's runs differ in C_R */
		len = world_carry(&w.stranger[1], &w.net, 0x100U + i / 8U, 0x5000U + i % 8U, w.now_ms,
				  m, len, 1);
		FUZZ_CHECK(len > 0U);
	}
	memcpy(&start[st], &w, sizeof(w));
}

void jrc_states_build(void)
{
	for (int st = 0; st < JRC_STATES; st++) {
		build((enum jrc_state)st);
	}
}

void jrc_state_start(enum jrc_state st)
{
	memcpy(&w, &start[st], sizeof(w));
	fuzz_random_seed(2);
}

unsigned int jrc_waiting_of(uint64_t via, uint64_t peer)
{
	unsigned int n = 0;

	for (size_t i = 0; i < ONRP_JRC_WAITING; i++) {
		const struct onrp_jrc_place *at = &w.net.waiting[i].at;

		n += at->used && at->via == via && at->peer == peer ? 1U : 0U;
	}
	return n;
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

void jrc_seeds(void)
{
	/* a request's plaintext: its number, POST, Uri-Path "j", {15: 64} */
	static const uint8_t ask[] = {7, 0x02, 0xB1, 'j', 0xFF, 0xA1, 0x0F, 0x18, 0x40};
	/* 2.04 with an empty OSCORE option, as a member's answer looks */
	static const uint8_t answer[] = {0x52, 0x44, 0x00, 0x03, 0xAA, 0xBB, 0x90, 0xFF, 1, 2, 3,
					 4,    5,    6,	   7,	 8,    9};
	uint8_t m1[ONRP_COJP_MSG_MAX], pt3[200];
	size_t m1_len = 0, n3;
	struct input in;

	/* A stranger's message_1, and a PLAINTEXT_3 with its credential, a MAC
	 * that is none, and four octets after it. */
	jrc_state_start(JRC_FRESH);
	FUZZ_CHECK(onrp_pledge_start(&w.stranger[1].p, &w.stranger[1].cfg, w.now_ms, m1,
				     sizeof(m1), &m1_len) == 0);
	n3 = 2U + w.stranger[1].cred_len + 9U;
	pt3[0] = (uint8_t)n3;
	pt3[1] = 0xA1;
	pt3[2] = 0x0E;
	memcpy(&pt3[3], w.stranger[1].cred, w.stranger[1].cred_len);
	pt3[1U + n3 - 9U] = 0x48;
	memset(&pt3[1U + n3 - 8U], 0x55, 8U + 4U);

	in = (struct input){{JRC_FRESH}, 1};
	add(&in, 0x01, m1, m1_len); /* as it is, under a stranger's name */
	add(&in, 0x41, pt3, 1U + n3 + 4U);
	fuzz_seed("fresh-message_1-and-3", in.p, in.n);

	in = (struct input){{JRC_FRESH | 1U << 3}, 1}; /* strangers are told "pending" */
	add(&in, 0x81, NULL, 0); /* a true run */
	add(&in, 0xD1, NULL, 0); /* a second later its next Join Request */
	add(&in, 0xC1, ask, sizeof(ask));
	add(&in, 0xC1, ask, sizeof(ask)); /* and the same once more */
	fuzz_seed("fresh-true-run", in.p, in.n);

	in = (struct input){{JRC_WAITS}, 1};
	add(&in, 0x00, m1, m1_len); /* under the honest node's name over its path */
	add(&in, 0x40, pt3, 1U + n3 + 4U);
	fuzz_seed("waits-own-name", in.p, in.n);

	in = (struct input){{JRC_WAITS | 1U << 5}, 1}; /* past the door */
	add(&in, 0x04, m1, m1_len); /* the honest node's name over another path */
	add(&in, 0x44, pt3, 1U + n3 + 4U);
	add(&in, 0x82, ask, sizeof(ask)); /* another name: a true run with a request */
	fuzz_seed("waits-other-path", in.p, in.n);

	in = (struct input){{JRC_JOINED}, 1};
	add(&in, 0x00, answer, sizeof(answer));
	add(&in, 0x80, NULL, 0); /* a stranger with the member's name and EUI-64 */
	fuzz_seed("joined-own-name", in.p, in.n);

	in = (struct input){{JRC_PENDING | 1U << 3}, 1};
	for (uint8_t who = 0; who < JRC_NAMES; who++) { /* more pending than places */
		add(&in, (uint8_t)(0x80U | who << 2 | who), NULL, 0);
	}
	fuzz_seed("pending-many", in.p, in.n);

	in = (struct input){{JRC_FULL | 2U << 6}, 1}; /* little room for the answer */
	add(&in, 0x03, m1, m1_len);
	add(&in, 0x23, m1, m1_len); /* a minute later */
	add(&in, 0xB3, NULL, 0);    /* and after all the places' time */
	fuzz_seed("full", in.p, in.n);
}
