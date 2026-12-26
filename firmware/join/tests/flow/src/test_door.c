// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The door of the join server (jrc_door.h): what gets a place in the
 * queue, what is dropped, in which order it comes out. */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/join/jrc_door.h>

static struct onrp_jrc_door door;
static struct onrp_jrc_door_msg got;

struct msg {
	uint8_t m[64];
	size_t len;
};

static struct msg coap(uint8_t code, bool edhoc_path, bool oscore, uint8_t mark)
{
	static const uint8_t kid[] = {0x09, 0x20};
	struct onrp_coap c = {.type = ONRP_COAP_CON, .code = code, .payload = &mark,
			      .payload_len = 1};
	struct msg r = {.len = 0};
	int n;

	if (oscore) {
		zassert_ok(onrp_coap_add(&c, ONRP_COAP_OPT_OSCORE, kid, sizeof(kid)));
	}
	if (edhoc_path) {
		zassert_ok(onrp_cojp_edhoc_path(&c));
	}
	n = onrp_coap_encode(&c, r.m, sizeof(r.m));
	zassert_true(n > 0);
	r.len = (size_t)n;
	return r;
}

static struct msg msg1(uint8_t mark)
{
	return coap(ONRP_COAP_POST, true, false, mark);
}

static struct msg msg3(uint8_t mark)
{
	return coap(ONRP_COAP_POST, false, true, mark);
}

static struct msg answer(uint8_t mark)
{
	return coap(ONRP_COAP_CHANGED, false, true, mark);
}

static enum onrp_jrc_door_say put(uint64_t via, uint64_t peer, struct msg m, uint32_t now_ms)
{
	return onrp_jrc_door_put(&door, via, peer, false, m.m, m.len, now_ms);
}

static enum onrp_jrc_door_say put_node(uint64_t peer, struct msg m)
{
	return onrp_jrc_door_put(&door, 0, peer, true, m.m, m.len, 1000);
}

static uint8_t mark(void)
{
	return got.data[got.len - 1U];
}

static void before(void *f)
{
	ARG_UNUSED(f);
	memset(&door, 0, sizeof(door));
}

ZTEST(join_door, test_not_for_us)
{
	static const uint8_t long_one[ONRP_COJP_MSG_MAX + 1U] = {0x40, 0x02};

	zassert_equal(put(0, 1, coap(ONRP_COAP_POST, false, false, 1), 0),
		      ONRP_JRC_DOOR_NOT_FOR_US);
	zassert_equal(put(0, 1, coap(ONRP_COAP_GET, true, false, 1), 0), ONRP_JRC_DOOR_NOT_FOR_US);
	zassert_equal(put(0, 1, answer(1), 0), ONRP_JRC_DOOR_NOT_FOR_US, "not a node of ours");
	zassert_equal(onrp_jrc_door_put(&door, 0, 1, true, (const uint8_t *)"\x40", 1, 0),
		      ONRP_JRC_DOOR_NOT_FOR_US);
	zassert_equal(onrp_jrc_door_put(&door, 0, 1, true, long_one, sizeof(long_one), 0),
		      ONRP_JRC_DOOR_NOT_FOR_US);
	zassert_false(onrp_jrc_door_get(&door, &got));
}

ZTEST(join_door, test_order)
{
	zassert_equal(put(0, 1, msg1(10), 1000), ONRP_JRC_DOOR_TAKEN);
	zassert_equal(put(9, 2, msg3(20), 1000), ONRP_JRC_DOOR_TAKEN);
	zassert_equal(put_node(3, answer(30)), ONRP_JRC_DOOR_TAKEN);
	zassert_equal(onrp_jrc_door_waiting(&door), 3);
	zassert_true(onrp_jrc_door_get(&door, &got));
	zassert_equal(mark(), 30, "a node's answer first");
	zassert_true(onrp_jrc_door_get(&door, &got));
	zassert_equal(mark(), 10);
	zassert_equal(got.via, 0);
	zassert_equal(got.peer, 1);
	zassert_true(onrp_jrc_door_get(&door, &got));
	zassert_equal(mark(), 20);
	zassert_equal(got.via, 9);
	zassert_false(onrp_jrc_door_get(&door, &got));
}

ZTEST(join_door, test_message_1_pace)
{
	zassert_equal(put(0, 1, msg1(1), 1000), ONRP_JRC_DOOR_TAKEN);
	zassert_true(onrp_jrc_door_get(&door, &got));
	zassert_equal(put(0, 1, msg1(1), 1000U + ONRP_JRC_DOOR_MSG1_MS - 1U),
		      ONRP_JRC_DOOR_TOO_SOON);
	zassert_equal(put(0, 1, msg3(1), 1001), ONRP_JRC_DOOR_TAKEN, "its message_3 is not held up");
	zassert_true(onrp_jrc_door_get(&door, &got));
	zassert_equal(put(5, 1, msg1(1), 1001), ONRP_JRC_DOOR_TAKEN, "that name at a router");
	zassert_equal(put(0, 1, msg1(1), 1000U + ONRP_JRC_DOOR_MSG1_MS), ONRP_JRC_DOOR_TAKEN);
}

/* A stranger with ever new names fills the table of the pace: nobody is
 * kept out by that. */
ZTEST(join_door, test_many_names)
{
	for (uint32_t i = 0; i < 5U * ONRP_JRC_DOOR_SOURCES; i++) {
		zassert_equal(put(0, 100U + i, msg1(1), 1000), ONRP_JRC_DOOR_TAKEN);
		zassert_true(onrp_jrc_door_get(&door, &got));
	}
	zassert_equal(put(0, 1, msg1(1), 1000), ONRP_JRC_DOOR_TAKEN);
}

ZTEST(join_door, test_one_per_pledge)
{
	zassert_equal(put(0, 1, msg3(1), 1000), ONRP_JRC_DOOR_TAKEN);
	zassert_equal(put(0, 1, msg3(2), 1000), ONRP_JRC_DOOR_TAKEN);
	zassert_equal(put(0, 1, msg1(3), 1000), ONRP_JRC_DOOR_TOO_SOON,
		      "a message_1 does not take a message_3's place");
	zassert_equal(onrp_jrc_door_waiting(&door), 1);
	zassert_true(onrp_jrc_door_get(&door, &got));
	zassert_equal(mark(), 2, "the newer one");
}

ZTEST(join_door, test_paths)
{
	/* one router's pledges: two places, no more */
	for (uint32_t i = 0; i < 10U; i++) {
		zassert_equal(put(0xA, 100U + i, msg1(1), 1000),
			      i < ONRP_JRC_DOOR_PER_VIA ? ONRP_JRC_DOOR_TAKEN : ONRP_JRC_DOOR_FULL);
	}
	zassert_equal(put(0xB, 1, msg1(1), 1000), ONRP_JRC_DOOR_TAKEN);
	/* three paths full: a fourth still gets one, a second one not */
	zassert_equal(put(0xB, 2, msg1(1), 1000), ONRP_JRC_DOOR_TAKEN);
	zassert_equal(put(0xC, 1, msg1(1), 1000), ONRP_JRC_DOOR_TAKEN);
	zassert_equal(put(0xC, 2, msg1(1), 1000), ONRP_JRC_DOOR_TAKEN);
	zassert_equal(put(0, 7, msg1(77), 1000), ONRP_JRC_DOOR_TAKEN);
	zassert_equal(onrp_jrc_door_waiting(&door), ONRP_JRC_DOOR_PLEDGES);
	zassert_equal(put(0xD, 7, msg1(78), 1000), ONRP_JRC_DOOR_TAKEN);
	zassert_equal(put(0xE, 7, msg1(79), 1000), ONRP_JRC_DOOR_TAKEN);
	zassert_equal(put(0xF, 7, msg1(80), 1000), ONRP_JRC_DOOR_FULL, "one each now");
	for (unsigned int i = 0; i < 3U; i++) {
		zassert_true(onrp_jrc_door_get(&door, &got));
	}
	zassert_true(onrp_jrc_door_get(&door, &got));
	zassert_equal(mark(), 77);
}

/* The queue full of join messages, sent under the nodes' own names too:
 * every node's answer to a key change still gets in. */
ZTEST(join_door, test_answers_have_their_own)
{
	for (uint32_t i = 0; i < 40U; i++) {
		put(i % 5U, i, msg1(1), 1000);
		put_node(200U + i, msg1(1));
		put_node(200U + i, msg3(1));
	}
	for (uint32_t i = 0; i < ONRP_JRC_DOOR_ANSWERS; i++) {
		zassert_equal(put_node(200U + i, answer(50)), ONRP_JRC_DOOR_TAKEN);
	}
	zassert_equal(put_node(300, answer(50)), ONRP_JRC_DOOR_FULL);
	for (uint32_t i = 0; i < ONRP_JRC_DOOR_ANSWERS; i++) {
		zassert_true(onrp_jrc_door_get(&door, &got));
		zassert_equal(mark(), 50);
		zassert_equal(got.peer, 200U + i);
	}
}

ZTEST_SUITE(join_door, NULL, NULL, before, NULL, NULL);
