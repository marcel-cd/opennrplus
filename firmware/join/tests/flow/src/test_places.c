// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The join server's places (jrc.h): how long a pledge without a proof
 * keeps one, that nobody gives way when they are all taken, two runs under
 * one name, and that nobody without a proof ends the join of another.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include "harness.h"

#define ROUTER   0xA1U
#define STRANGER 0x5000U /* the first of its names */

static struct net net;
static struct node node, other;
static uint8_t hello[ONRP_COJP_MSG_MAX]; /* a stranger's message_1, right in form */
static size_t hello_len;

static void before(void *f)
{
	static struct node stranger;

	ARG_UNUSED(f);
	zassert_ok(onrp_join_crypto_init());
	make_net(&net);
	make_node(&node, 0xb2);
	make_node(&other, 0xc3);
	make_node(&stranger, 0x66);
	zassert_ok(onrp_pledge_start(&stranger.p, &stranger.cfg, 0, hello, sizeof(hello),
				     &hello_len));
}

/* A message to the join server; its answer's length, 0: none. */
static size_t rx(uint64_t via, uint64_t peer, const uint8_t *in, size_t len, uint32_t now_ms,
		 uint8_t *out)
{
	uint8_t none[ONRP_COJP_MSG_MAX];
	size_t n;

	zassert_ok(onrp_jrc_rx(&net.jrc, via, peer, in, len, now_ms, out ? out : none,
			       ONRP_COJP_MSG_MAX, &n));
	return n;
}

/* d up to its message_3, which stays in m; its length. */
static size_t until_3(struct node *d, uint64_t via, uint64_t peer, uint32_t now_ms, uint8_t *m)
{
	uint8_t m1[ONRP_COJP_MSG_MAX], m2[ONRP_COJP_MSG_MAX];
	size_t l1, l2, l3;

	zassert_ok(onrp_pledge_start(&d->p, &d->cfg, now_ms, m1, sizeof(m1), &l1));
	l2 = rx(via, peer, m1, l1, now_ms, m2);
	zassert_true(l2 > 0U);
	zassert_ok(onrp_pledge_rx(&d->p, m2, l2, now_ms, m, ONRP_COJP_MSG_MAX, &l3));
	zassert_true(l3 > 0U);
	return l3;
}

/* The answer to d's message_3 goes back to d. */
static enum onrp_pledge_state finish(struct node *d, uint64_t via, uint64_t peer, uint32_t now_ms,
				     const uint8_t *m, size_t len)
{
	uint8_t out[ONRP_COJP_MSG_MAX], none[ONRP_COJP_MSG_MAX];
	size_t n = rx(via, peer, m, len, now_ms, out), k;

	if (n > 0U) {
		zassert_ok(onrp_pledge_rx(&d->p, out, n, now_ms, none, sizeof(none), &k));
	}
	return onrp_pledge_state(&d->p);
}

/* The slowest join that works: message_2 as late as the pledge takes it,
 * message_3 half that time on its way. */
ZTEST(join_places, test_time_without_proof)
{
	uint8_t m[ONRP_COJP_MSG_MAX];
	size_t len = until_3(&node, 0, 7, 1000, m);

	zassert_equal(onrp_jrc_active(&net.jrc, 1000U + UNPROVEN_MS - 1U), 1);
	zassert_equal(onrp_jrc_active(&net.jrc, 1000U + UNPROVEN_MS), 0);
	zassert_equal(finish(&node, 0, 7, 1000U + UNPROVEN_MS, m, len), ONRP_PLEDGE_JOIN,
		      "too late: no answer");
	zassert_equal(net.events[ONRP_JRC_EV_STRAY], 1);

	len = until_3(&node, 0, 7, 500000U, m);
	zassert_equal(finish(&node, 0, 7, 500000U + UNPROVEN_MS - 1U, m, len), ONRP_PLEDGE_JOINED);
}

ZTEST(join_places, test_all_taken)
{
	uint8_t m[ONRP_COJP_MSG_MAX], late[ONRP_COJP_MSG_MAX];
	size_t len = until_3(&node, 0, 7, 1000, m), len_late;
	const uint32_t last = 2000U + 3U * ONRP_JRC_WAITING;

	/* Strangers under new names, over the node's path and another one. */
	for (uint32_t i = 0; i < 3U * ONRP_JRC_WAITING; i++) {
		size_t n = rx(i % 2U ? ROUTER : 0, STRANGER + i, hello, hello_len, 2000U + i, NULL);

		zassert_equal(n > 0U, i < ONRP_JRC_WAITING - 1U, "answered while a place is free");
	}
	zassert_equal(onrp_jrc_active(&net.jrc, last), ONRP_JRC_WAITING);
	zassert_equal(net.events[ONRP_JRC_EV_BUSY], 2U * ONRP_JRC_WAITING + 1U);

	zassert_ok(onrp_pledge_start(&other.p, &other.cfg, last, late, sizeof(late), &len_late));
	zassert_equal(rx(0, 8, late, len_late, last, NULL), 0U, "no place: no answer");
	zassert_equal(finish(&node, 0, 7, last + 1U, m, len), ONRP_PLEDGE_JOINED,
		      "nobody took the node's place");
	len_late = until_3(&other, 0, 8, last + 2U, late); /* the place the node had */
	zassert_equal(finish(&other, 0, 8, last + 3U, late, len_late), ONRP_PLEDGE_JOINED);
	zassert_equal(onrp_jrc_active(&net.jrc, last + UNPROVEN_MS), 0, "their time is over");
}

ZTEST(join_places, test_two_per_pledge)
{
	for (uint32_t i = 0; i < 5U; i++) {
		rx(0, 7, hello, hello_len, 1000U + i, NULL);
	}
	zassert_equal(onrp_jrc_active(&net.jrc, 1010), ONRP_JRC_PER_PEER);
	zassert_equal(net.events[ONRP_JRC_EV_BUSY], 0, "it has its own two");
}

/* A stranger under the node's name on its path, once before the node and
 * again after it has joined: neither ends the node's join. (One more of
 * its message_1s while the node's run waits would: jrc.h.) */
ZTEST(join_places, test_stranger_under_the_name)
{
	uint8_t m[ONRP_COJP_MSG_MAX];
	size_t len = until_3(&node, 0, 7, 1000, m);

	for (uint32_t i = 0; i < 5U; i++) {
		rx(0, 7, hello, hello_len, 6000U + 5000U * i, NULL);
	}
	zassert_equal(finish(&node, 0, 7, 40000, m, len), ONRP_PLEDGE_JOINED);
	zassert_equal(onrp_jrc_active(&net.jrc, 40000), 0, "the name's other runs are over");

	rx(0, 7, hello, hello_len, 50000, NULL);
	len = until_3(&node, 0, 7, 51000, m);
	zassert_equal(finish(&node, 0, 7, 70000, m, len), ONRP_PLEDGE_JOINED);
}

/* A wrong message_3 under the name, with a guessed C_R, over another
 * path: the node's run goes on. */
ZTEST(join_places, test_wrong_message_3_elsewhere)
{
	uint8_t m[ONRP_COJP_MSG_MAX], bad[ONRP_COJP_MSG_MAX];
	size_t len = until_3(&node, 0, 7, 1000, m);
	struct onrp_coap c;

	memcpy(bad, m, len);
	zassert_ok(onrp_coap_decode(&c, bad, len));
	bad[len - c.payload_len + 10U] ^= 0x01U;
	zassert_equal(rx(ROUTER, 7, bad, len, 2000, NULL), 0U);
	zassert_equal(net.events[ONRP_JRC_EV_EDHOC_FAIL], 0);
	zassert_equal(finish(&node, 0, 7, 3000, m, len), ONRP_PLEDGE_JOINED);
}

/* Octets that are no message_3, for every C_R there is, under the name
 * and over the node's own path: its run goes on. */
ZTEST(join_places, test_garbage_message_3)
{
	uint8_t m[ONRP_COJP_MSG_MAX], bad[64];
	size_t len = until_3(&node, 0, 7, 1000, m);
	struct onrp_coap c, g;

	zassert_ok(onrp_coap_decode(&c, m, len));
	for (unsigned int c_r = 0x20U; c_r <= 0x37U; c_r++) {
		const uint8_t kid[] = {0x08, (uint8_t)c_r}, none[] = {0xFF};
		int n;

		g = (struct onrp_coap){.code = ONRP_COAP_POST, .mid = c.mid};
		zassert_ok(onrp_coap_add(&g, ONRP_COAP_OPT_OSCORE, kid, sizeof(kid)));
		zassert_ok(onrp_coap_add(&g, ONRP_COAP_OPT_EDHOC, NULL, 0));
		g.payload = none;
		g.payload_len = sizeof(none);
		n = onrp_coap_encode(&g, bad, sizeof(bad));
		zassert_true(n > 0);
		zassert_equal(rx(0, 7, bad, (size_t)n, 2000, NULL), 0U);
	}
	zassert_equal(net.events[ONRP_JRC_EV_EDHOC_FAIL], 0);
	zassert_equal(net.events[ONRP_JRC_EV_STRAY], 24);
	zassert_equal(finish(&node, 0, 7, 3000, m, len), ONRP_PLEDGE_JOINED);
}

/* The node's name in use over more paths than there are values of C_R:
 * every message_1 is answered, and the node joins over its own. */
ZTEST(join_places, test_name_on_many_paths)
{
	uint8_t m[ONRP_COJP_MSG_MAX];
	size_t len;

	for (uint32_t i = 0; i < 2U * 40U; i++) {
		zassert_true(rx(ROUTER + 1U + i % 40U, 7, hello, hello_len, 1000U + i, NULL) > 0U);
	}
	len = until_3(&node, 0, 7, 2000, m);
	zassert_equal(finish(&node, 0, 7, 3000, m, len), ONRP_PLEDGE_JOINED);
}

/* The node starts over in the middle of its join, twice. */
ZTEST(join_places, test_restart)
{
	uint8_t m[ONRP_COJP_MSG_MAX];
	size_t len;

	until_3(&node, 0, 7, 1000, m);
	until_3(&node, 0, 7, 8000, m);
	len = until_3(&node, 0, 7, 15000, m);
	zassert_equal(finish(&node, 0, 7, 16000, m, len), ONRP_PLEDGE_JOINED);
	zassert_equal(onrp_jrc_active(&net.jrc, 16000), 0);
}

/* The node's message_3 comes over another router than its message_1. */
ZTEST(join_places, test_other_path)
{
	uint8_t m[ONRP_COJP_MSG_MAX];
	size_t len = until_3(&node, ROUTER, 7, 1000, m);

	zassert_equal(finish(&node, 0, 7, 2000, m, len), ONRP_PLEDGE_JOINED);
}

/* A proven node that waits for the user keeps its place whatever comes
 * without a proof; it is one place however often it starts over. */
ZTEST(join_places, test_pending_stays)
{
	uint8_t m[ONRP_COJP_MSG_MAX];
	size_t len;

	net.verdict[0] = ONRP_COJP_PENDING;
	net.verdict[1] = ONRP_COJP_PENDING;
	net.n_verdict = 2;
	join(&node, &net, 7, 900, 0);
	join(&node, &net, 7, 1000, 0);
	zassert_equal(onrp_pledge_state(&node.p), ONRP_PLEDGE_PENDING);
	zassert_equal(onrp_jrc_active(&net.jrc, 1000), 1);
	for (uint32_t i = 0; i < 3U * ONRP_JRC_WAITING; i++) {
		rx(0, STRANGER + i, hello, hello_len, 2000U + i, NULL);
		rx(0, 7, hello, hello_len, 2000U + i, NULL);
	}
	onrp_jrc_drop(&net.jrc, 7); /* its link was lost for a moment */
	zassert_ok(onrp_pledge_tick(&node.p, 31000, m, sizeof(m), &len));
	carry(&node, &net, 7, 31000, m, len, 0);
	zassert_equal(onrp_pledge_state(&node.p), ONRP_PLEDGE_JOINED);
}

/* More nodes wait for the user than there are places: the one that waits
 * longest starts over, the others are served. */
ZTEST(join_places, test_many_pending)
{
	static struct node d[ONRP_JRC_SESSIONS + 1U];

	for (unsigned int i = 0; i < ARRAY_SIZE(d); i++) {
		make_node(&d[i], (uint8_t)i);
		net.calls = 0;
		net.verdict[0] = ONRP_COJP_PENDING;
		net.n_verdict = 1;
		join(&d[i], &net, 100U + i, 1000U + i, 0);
		zassert_equal(onrp_pledge_state(&d[i].p), ONRP_PLEDGE_PENDING);
	}
	zassert_equal(onrp_jrc_active(&net.jrc, 2000), ONRP_JRC_SESSIONS);
	net.n_verdict = 0;
	zassert_equal(join(&node, &net, 7, 3000, 0), 4, "an ok needs none of them");
	zassert_equal(onrp_pledge_state(&node.p), ONRP_PLEDGE_JOINED);
	zassert_equal(onrp_jrc_active(&net.jrc, 3000), ONRP_JRC_SESSIONS);
}

ZTEST_SUITE(join_places, NULL, NULL, before, NULL, NULL);
