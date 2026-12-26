// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * One honest pledge joins while strangers send the join server as many
 * message_1 as a plain radio link carries (message_1 takes a second up),
 * each under a new name: door and join server together, with the times of
 * the gateway host (its P-256) and of the radio (a message in segments,
 * one a second up, one in two seconds down). In steps of 0.1 s.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/join/jrc_door.h>

#include "harness.h"

#define STEP_MS   100U
#define MSG1_MS   655U /* the host's time for a message_1 */
#define MSG3_MS   239U
#define UP1_MS    1000U /* message_1 on the radio */
#define DOWN2_MS  15000U
#define UP3_MS    5000U
#define DOWN4_MS  10000U
#define HONEST    7U
#define TIME_MS   400000U

/* A stranger's link: a message_1 every every_ms, over via. */
struct link {
	uint64_t via, name; /* name 0: a new one each time */
	uint32_t every_ms, from_ms;
};

static struct net net;
static struct node node;
static struct onrp_jrc_door door;
static uint8_t hello[ONRP_COJP_MSG_MAX];
static size_t hello_len;

/* What is on its way from and to the honest pledge's name. */
static struct flight {
	uint8_t m[ONRP_COJP_MSG_MAX];
	size_t len; /* 0: free */
	bool up;
	uint32_t at_ms;
} air[16];

static struct {
	unsigned int sent, served, runs;
	unsigned int answered; /* message_2s to the honest pledge */
} seen;
static uint32_t msg1_ms; /* the host's time for a message_1 it answers */

static void before(void *f)
{
	static struct node stranger;

	ARG_UNUSED(f);
	zassert_ok(onrp_join_crypto_init());
	make_net(&net);
	make_node(&node, 0xb2);
	make_node(&stranger, 0x66);
	zassert_ok(onrp_pledge_start(&stranger.p, &stranger.cfg, 0, hello, sizeof(hello),
				     &hello_len));
	memset(&door, 0, sizeof(door));
	memset(air, 0, sizeof(air));
	memset(&seen, 0, sizeof(seen));
	msg1_ms = MSG1_MS;
}

static void send(const uint8_t *m, size_t len, bool up, uint32_t at_ms)
{
	for (size_t i = 0; i < ARRAY_SIZE(air); i++) {
		if (air[i].len == 0U) {
			memcpy(air[i].m, m, len);
			air[i].len = len;
			air[i].up = up;
			air[i].at_ms = at_ms;
			return;
		}
	}
	zassert_unreachable("more in the air than the test holds");
}

/* The honest pledge has something to send (len 0: not). */
static void pledge_sends(const uint8_t *m, size_t len, uint32_t now_ms, uint32_t hop_ms)
{
	bool first = onrp_pledge_state(&node.p) == ONRP_PLEDGE_EDHOC;

	if (len > 0U) {
		send(m, len, true, now_ms + hop_ms + (first ? UP1_MS : UP3_MS));
		seen.runs += first ? 1U : 0U;
	}
}

/* The join server takes one message; when it is through with it. */
static uint32_t serve(uint32_t now_ms, uint32_t hop_ms)
{
	static struct onrp_jrc_door_msg m;
	uint8_t out[ONRP_COJP_MSG_MAX];
	unsigned int calls = net.calls;
	uint32_t done;
	size_t n;

	if (!onrp_jrc_door_get(&door, &m)) {
		return now_ms;
	}
	zassert_ok(onrp_jrc_rx(&net.jrc, m.via, m.peer, m.data, m.len, now_ms, out, sizeof(out),
			       &n));
	/* One it does not answer costs it no P-256 work. */
	done = now_ms + (net.calls != calls ? MSG3_MS : n > 0U ? msg1_ms : 10U);
	if (m.peer == HONEST && n > 0U) { /* the answer to a stranger of that name too */
		seen.answered += net.calls == calls ? 1U : 0U;
		send(out, n, false,
		     done + hop_ms + (net.calls != calls ? DOWN4_MS : DOWN2_MS));
	}
	seen.served++;
	return done;
}

static void arrive(uint64_t via, uint32_t now_ms, uint32_t hop_ms)
{
	uint8_t m[ONRP_COJP_MSG_MAX];
	size_t len;

	for (size_t i = 0; i < ARRAY_SIZE(air); i++) {
		if (air[i].len == 0U || now_ms < air[i].at_ms) {
			continue;
		}
		if (air[i].up) {
			onrp_jrc_door_put(&door, via, HONEST, false, air[i].m, air[i].len, now_ms);
			air[i].len = 0;
			continue;
		}
		zassert_ok(onrp_pledge_rx(&node.p, air[i].m, air[i].len, now_ms, m, sizeof(m),
					  &len));
		air[i].len = 0;
		pledge_sends(m, len, now_ms, hop_ms);
	}
}

/* How long the honest pledge took from start_ms on; 0: it did not join. */
static uint32_t run(const struct link *l, size_t links, uint64_t via, uint32_t start_ms,
		    uint32_t hop_ms)
{
	uint32_t busy = 0;
	uint64_t name = 0x5000U;
	uint8_t m[ONRP_COJP_MSG_MAX];
	size_t len = 0;

	for (uint32_t now = 0; now < TIME_MS; now += STEP_MS) {
		for (size_t i = 0; i < links; i++) {
			if (now >= l[i].from_ms && (now - l[i].from_ms) % l[i].every_ms == 0U) {
				onrp_jrc_door_put(&door, l[i].via, l[i].name ? l[i].name : name++,
						  false, hello, hello_len, now);
				seen.sent++;
			}
		}
		if (now == start_ms) {
			zassert_ok(onrp_pledge_start(&node.p, &node.cfg, now, m, sizeof(m), &len));
		} else if (now > start_ms) {
			zassert_ok(onrp_pledge_tick(&node.p, now, m, sizeof(m), &len));
		}
		pledge_sends(m, len, now, hop_ms);
		arrive(via, now, hop_ms);
		if (now > start_ms && onrp_pledge_state(&node.p) == ONRP_PLEDGE_JOINED) {
			TC_PRINT("joined after %u ms, run %u; strangers sent %u, "
				 "%u messages served\n",
				 now - start_ms, seen.runs, seen.sent, seen.served);
			return now - start_ms;
		}
		if (now > start_ms && onrp_pledge_state(&node.p) == ONRP_PLEDGE_FAILED) {
			return 0; /* it has tried as often as it does */
		}
		if (now >= busy) {
			busy = serve(now, hop_ms);
		}
	}
	return 0;
}

ZTEST(join_stranger, test_quiet)
{
	zassert_true(run(NULL, 0, 0, 1000, 0) > 0U);
	zassert_equal(seen.runs, 1);
}

/* Two links flat out at the gateway's own radio, the pledge at a router,
 * and the other way round. */
ZTEST(join_stranger, test_two_links_at_the_gateway)
{
	static const struct link l[] = {{.every_ms = 1000}, {.every_ms = 1000, .from_ms = 300}};

	zassert_true(run(l, 2, 0xB, 60000, 6000) > 0U);
	zassert_equal(seen.runs, 1, "the first try");
}

ZTEST(join_stranger, test_two_links_at_routers)
{
	static const struct link l[] = {{.via = 0xA, .every_ms = 1000},
					{.via = 0xB, .every_ms = 1000, .from_ms = 300}};

	zassert_true(run(l, 2, 0, 60000, 0) > 0U);
	zassert_equal(seen.runs, 1, "the first try");
}

/* The stranger has the other pledge's place (join.max_pledges 2) at the
 * honest one's own router, or at the gateway's radio when the pledge is
 * there. A new name costs it a new association: as fast as it releases
 * the last one and gets through the door again, 1 s at best. */
ZTEST(join_stranger, test_at_the_same_router)
{
	static const uint32_t every_ms[] = {2500, 2000, 1000};

	for (size_t i = 0; i < ARRAY_SIZE(every_ms); i++) {
		const struct link l[] = {{.via = 0xB, .every_ms = every_ms[i]}};

		before(NULL);
		zassert_true(run(l, 1, 0xB, 100000, 3000) > 0U);
		zassert_equal(seen.runs, 1, "the first try");
	}
}

/* And a second link somewhere else, slow or flat out. */
ZTEST(join_stranger, test_at_the_same_router_and_elsewhere)
{
	static const struct {
		uint64_t own, other;
		uint32_t own_ms, other_ms;
	} at[] = {{0xB, 0xA, 2000, 9000}, {0xB, 0xA, 2500, 9000}, {0xB, 0xA, 2000, 1000},
		  {0xB, 0, 2000, 1000},	  {0, 0xA, 2000, 9000},	  {0, 0xA, 2000, 1000}};

	for (size_t i = 0; i < ARRAY_SIZE(at); i++) {
		const struct link l[] = {
			{.via = at[i].own, .every_ms = at[i].own_ms},
			{.via = at[i].other, .every_ms = at[i].other_ms, .from_ms = 300}};

		before(NULL);
		zassert_true(run(l, 2, at[i].own, 100000, at[i].own ? 3000 : 0) > 0U, "case %zu",
			     i);
		zassert_equal(seen.runs, 1, "case %zu: the first try", i);
	}
}

/* A stranger that heard the pledge's name when it associated uses it on
 * the same path; another one flat out elsewhere. */
ZTEST(join_stranger, test_same_name)
{
	static const struct link l[] = {
		{.via = 0, .name = HONEST, .every_ms = 5000, .from_ms = 63000},
		{.via = 0xA, .every_ms = 1000}};

	zassert_true(run(l, 2, 0, 60000, 0) > 0U);
	zassert_equal(seen.runs, 1, "the first try");
}

/* The same flood at a host three times as fast: three links fill the
 * places of a slow one. */
static const struct link fast[] = {{.via = 0xB, .every_ms = 1000},
				   {.via = 0xA, .every_ms = 900, .from_ms = 300},
				   {.via = 0, .every_ms = 1100, .from_ms = 500}};

/* With the places such a host needs, nothing is different. */
ZTEST(join_stranger, test_fast_host)
{
	for (uint32_t i = 0; i < 2U; i++) {
		before(NULL);
		net.cfg.n_waiting = 4U * ONRP_JRC_WAITING;
		msg1_ms = 200;
		zassert_true(run(fast, 3, 0xB, 100000U + 7300U * i, 3000) > 0U);
		zassert_equal(seen.runs, 1, "the first try");
		zassert_equal(net.events[ONRP_JRC_EV_BUSY], 0, "never all taken");
	}
}

/* With too few, they are all taken: a new pledge gets an answer only when
 * one is free. Whoever got its message_2 joins: nobody gives way. */
ZTEST(join_stranger, test_every_place_taken)
{
	unsigned int joined = 0;

	for (uint32_t i = 0; i < 3U; i++) {
		before(NULL);
		msg1_ms = 200;
		if (run(fast, 3, 0xB, 100000U + 7300U * i, 3000) > 0U) {
			joined++;
		} else {
			zassert_equal(seen.answered, 0, "start %u: answered, and not joined", i);
		}
		zassert_true(net.events[ONRP_JRC_EV_BUSY] > 0U, "they were all taken");
	}
	TC_PRINT("%u of 3 starts joined\n", joined);
	zassert_true(joined > 0U);
}

ZTEST_SUITE(join_stranger, NULL, NULL, before, NULL, NULL);
