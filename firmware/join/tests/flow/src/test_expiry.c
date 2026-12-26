// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The join server's places when their time is over (jrc.h): wiped, and
 * not back when the 32-bit clock comes round or the settings give more
 * time; the order of a name's runs and their connection identifiers.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include "harness.h"

#define ROUTER 0xA1U

static struct net net;
static struct node node, other;
static uint8_t hello[ONRP_COJP_MSG_MAX]; /* a stranger's message_1, right in form */
static size_t hello_len;
static uint8_t junk[ONRP_COJP_MSG_MAX]; /* one that EDHOC refuses */
static size_t junk_len;

static void before(void *f)
{
	static struct node stranger;
	struct onrp_coap c;

	ARG_UNUSED(f);
	zassert_ok(onrp_join_crypto_init());
	make_net(&net);
	make_node(&node, 0xb2);
	make_node(&other, 0xc3);
	make_node(&stranger, 0x66);
	zassert_ok(onrp_pledge_start(&stranger.p, &stranger.cfg, 0, hello, sizeof(hello),
				     &hello_len));
	zassert_ok(onrp_coap_decode(&c, hello, hello_len));
	memcpy(junk, hello, hello_len);
	junk_len = hello_len - c.payload_len + 2U;
}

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
	return l3;
}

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

static bool all_zero(const void *p, size_t n)
{
	const uint8_t *b = p;

	for (size_t i = 0; i < n; i++) {
		if (b[i] != 0U) {
			return false;
		}
	}
	return true;
}

/* A run that never got its proof. The recorded message_3 comes again when
 * the clock has come round to the run's time: no run, no answer. */
ZTEST(join_expiry, test_run_wiped)
{
	uint8_t m[ONRP_COJP_MSG_MAX], late[ONRP_COJP_MSG_MAX];
	size_t len, len_late;
	unsigned int calls;

	rx(0, 8, hello, hello_len, 900, NULL); /* place 0 */
	len = until_3(&node, 0, 7, 1000, m);   /* place 1: the node's run */
	zassert_true(net.waiting[1].at.used && net.waiting[1].at.peer == 7U);
	zassert_equal(finish(&node, 0, 7, 1000U + UNPROVEN_MS, m, len), ONRP_PLEDGE_JOIN,
		      "too late: no answer");
	zassert_true(all_zero(&net.waiting[1], sizeof(net.waiting[1])), "its keys are gone");

	len_late = until_3(&other, 0, 8, 200000U, late);
	zassert_equal(finish(&other, 0, 8, 201000U, late, len_late), ONRP_PLEDGE_JOINED);
	calls = net.calls;
	/* 2^32 ms + 5 s after the node's message_1, over another path. */
	zassert_equal(onrp_jrc_active(&net.jrc, 6000U), 0);
	zassert_equal(rx(ROUTER, 7, m, len, 6000U, NULL), 0U);
	zassert_equal(net.calls, calls, "no admission for a message_3 played again");
}

/* The caller's timer: when the next place's time is over, and it is wiped
 * then without any message. A node told "pending" the same. */
ZTEST(join_expiry, test_sweep)
{
	uint8_t m[ONRP_COJP_MSG_MAX];

	zassert_equal(onrp_jrc_sweep(&net.jrc, 500), 0, "none in use");
	(void)until_3(&node, 0, 7, 1000, m);
	zassert_equal(onrp_jrc_sweep(&net.jrc, 1010), UNPROVEN_MS - 10U);
	zassert_true(net.waiting[0].at.used);
	zassert_equal(onrp_jrc_sweep(&net.jrc, 1000U + UNPROVEN_MS), 0);
	zassert_true(all_zero(&net.waiting[0], sizeof(net.waiting[0])));

	net.verdict[0] = ONRP_COJP_PENDING;
	net.n_verdict = 1;
	join(&other, &net, 8, 500000, 0);
	zassert_equal(onrp_pledge_state(&other.p), ONRP_PLEDGE_PENDING);
	zassert_equal(onrp_jrc_sweep(&net.jrc, 500000U + 1000U), SESSION_MS - 1000U);
	zassert_equal(onrp_jrc_sweep(&net.jrc, 500000U + SESSION_MS), 0);
	zassert_true(all_zero(&net.jrc.s[0], sizeof(net.jrc.s[0])), "its context is gone");
}

/* The settings give a run more time after its time was over (the gateway
 * sets it from the network's settings): it is not back. */
ZTEST(join_expiry, test_longer_time)
{
	uint8_t m[ONRP_COJP_MSG_MAX];
	size_t len = until_3(&node, 0, 7, 1000, m);

	zassert_equal(onrp_jrc_active(&net.jrc, 1000U + 2U * UNPROVEN_MS), 0);
	net.cfg.unproven_ms = 4U * UNPROVEN_MS;
	zassert_equal(onrp_jrc_active(&net.jrc, 1000U + 2U * UNPROVEN_MS + 1U), 0);
	zassert_equal(finish(&node, 0, 7, 1000U + 2U * UNPROVEN_MS + 1U, m, len),
		      ONRP_PLEDGE_JOIN, "no answer");
}

/* Two message_1s of a name in the same millisecond: the third still takes
 * the second's place, the first run stays. */
ZTEST(join_expiry, test_same_millisecond)
{
	uint8_t m[ONRP_COJP_MSG_MAX];
	size_t len = until_3(&node, 0, 7, 1000, m);

	zassert_true(rx(0, 7, hello, hello_len, 1000, NULL) > 0U);
	zassert_true(rx(0, 7, hello, hello_len, 5000, NULL) > 0U);
	zassert_equal(onrp_jrc_active(&net.jrc, 5000), ONRP_JRC_PER_PEER);
	zassert_equal(finish(&node, 0, 7, 6000, m, len), ONRP_PLEDGE_JOINED);
}

/* A name with 16 runs over 8 paths, and 224 message_1s in between that
 * EDHOC refuses: the 17th run still gets a connection identifier of its
 * own, so the node's message_3 finds its run over another path too. */
ZTEST(join_expiry, test_identifiers_in_turn)
{
	uint8_t m[ONRP_COJP_MSG_MAX];
	size_t len = 0;

	for (uint32_t i = 0; i < 16U; i++) {
		uint64_t via = ROUTER + 1U + i / 2U;

		if (i == 8U) { /* the honest node, over the fifth path */
			len = until_3(&node, via, 7, 1000U + i, m);
		} else {
			zassert_true(rx(via, 7, hello, hello_len, 1000U + i, NULL) > 0U);
		}
	}
	for (uint32_t i = 0; i < 224U; i++) {
		zassert_equal(rx(0, 99, junk, junk_len, 1100, NULL), 0U);
	}
	zassert_true(rx(ROUTER + 9U, 7, hello, hello_len, 1200, NULL) > 0U);
	for (size_t i = 0; i < 16U; i++) {
		zassert_not_equal(net.waiting[16].edhoc.c_own[0], net.waiting[i].edhoc.c_own[0]);
	}
	zassert_equal(finish(&node, 0, 7, 1300, m, len), ONRP_PLEDGE_JOINED);
}

ZTEST_SUITE(join_expiry, NULL, NULL, before, NULL, NULL);
