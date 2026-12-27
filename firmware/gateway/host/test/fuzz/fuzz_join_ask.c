// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/join_server/join_ask.c with random input: messages of members,
 * updates they leave unanswered and the cloud's answers, in any order,
 * from more nodes than the table holds. The input: per step what happens
 * (1), which node (1) and how much later (1, in 10 s). */

#include <string.h>

#include "fuzz_common.h"
#include "modules/join_server/join_ask.h"

#define NODES 160U /* the table holds JOIN_ASK_NODES */

static join_ask_t a;
/* What must be so, kept beside it. */
static bool m_asked[NODES], m_waits[NODES];
static uint32_t m_asked_s[NODES];

/* The cloud is asked about node i: only when it may be, and not again
 * within the limit — however often the node is heard or silent. */
static void asked(unsigned int i, uint32_t now, bool may_ask)
{
	FUZZ_CHECK(may_ask);
	FUZZ_CHECK(!m_asked[i] || now - m_asked_s[i] >= JOIN_ASK_EVERY_S);
	m_asked[i] = true;
	m_asked_s[i] = now;
}

static void step(uint8_t what, unsigned int i, uint32_t now)
{
	uint8_t eui64[8] = {0x02, 0, 0, 0, 0, 0, (uint8_t)(i >> 8), (uint8_t)i};
	bool may_ask = (what & 0x80U) == 0U, back = false;

	switch (what % 7U) {
	case 0:
		if (join_ask_heard(&a, eui64, now, may_ask, &back) == JOIN_ASK_NOW) {
			asked(i, now, may_ask);
		}
		FUZZ_CHECK(back == m_waits[i]); /* heard: it gets updates again */
		m_waits[i] = false;
		break;
	case 1:
		if (join_ask_no_record(&a, eui64, now, may_ask)) {
			asked(i, now, may_ask);
		}
		break;
	case 2: {
		join_ask_unanswered_t r = join_ask_unanswered(&a, eui64, now, may_ask);

		if (r == JOIN_ASK_GO_ON_ASK || r == JOIN_ASK_GAVE_UP_ASK) {
			asked(i, now, may_ask);
		}
		if (r == JOIN_ASK_GAVE_UP || r == JOIN_ASK_GAVE_UP_ASK) {
			FUZZ_CHECK(!m_waits[i] && join_ask_tries(&a, eui64) >= JOIN_ASK_UNANSWERED);
			m_waits[i] = true;
		}
		break;
	}
	case 3:
		if (!join_ask_none(&a, eui64, now)) {
			FUZZ_CHECK(join_ask_said_none(&a, eui64)); /* said before */
		}
		break;
	case 4:
		join_ask_given(&a, eui64);
		m_waits[i] = false;
		FUZZ_CHECK(join_ask_tries(&a, eui64) == 0U && !join_ask_said_none(&a, eui64));
		break;
	case 5:
		join_ask_done(&a, eui64);
		m_waits[i] = false;
		m_asked[i] = false;
		FUZZ_CHECK(join_ask_tries(&a, eui64) == 0U && !join_ask_said_none(&a, eui64));
		break;
	default:
		break;
	}
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct fuzz_in in = {data, size};
	uint32_t now = 1000;

	memset(&a, 0, sizeof(a));
	memset(m_asked, 0, sizeof(m_asked));
	memset(m_waits, 0, sizeof(m_waits));
	while (in.left > 0U) {
		uint8_t what = fuzz_u8(&in);
		unsigned int i = fuzz_u8(&in) % NODES;

		now += fuzz_u8(&in) * 10U;
		step(what, i, now);
	}
	/* A node that gave up its place keeps it until it is heard, whatever
	 * the others did; no node stands in the table twice. */
	for (unsigned int k = 0; k < NODES; k++) {
		uint8_t e[8] = {0x02, 0, 0, 0, 0, 0, (uint8_t)(k >> 8), (uint8_t)k};

		FUZZ_CHECK(join_ask_waits(&a, e) == m_waits[k]);
	}
	for (unsigned int k = 0; k < JOIN_ASK_NODES; k++) {
		for (unsigned int j = 0; j < k && (a.n[k].flags & 1U) != 0U; j++) {
			FUZZ_CHECK((a.n[j].flags & 1U) == 0U ||
				   memcmp(a.n[j].eui64, a.n[k].eui64, 8) != 0);
		}
	}
	return 0;
}
