// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * After the join (plan 5.5, K2): both sides keep the OSCORE context;
 * the join server's Parameter Update reaches the member, which answers
 * 2.04; a replayed update is refused; the codec of the update and the
 * Join Response's Key Index.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/join/member.h>

#include "harness.h"

static struct net net;
static struct node node;
static struct onrp_oscore srv, mem;

static const struct onrp_cojp_update next = {
	.mac_integrity_key = {0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7, 0xA8,
			      0xA9, 0xAA, 0xAB, 0xAC, 0xAD, 0xAE, 0xAF, 0xA0},
	.mac_cipher_key = {0xC1, 0xC2, 0xC3, 0xC4, 0xC5, 0xC6, 0xC7, 0xC8,
			   0xC9, 0xCA, 0xCB, 0xCC, 0xCD, 0xCE, 0xCF, 0xC0},
	.key_index = 1,
};

static void before(void *f)
{
	ARG_UNUSED(f);
	zassert_ok(onrp_join_crypto_init());
	make_net(&net);
	make_node(&node, 0xb3);
	zassert_equal(join(&node, &net, 9, 1000, 0), 4);
	zassert_equal(net.joined, 1, "joined() once");
	zassert_not_null(onrp_pledge_oscore(&node.p));
	srv = net.joined_osc;
	mem = *onrp_pledge_oscore(&node.p);
	onrp_pledge_wipe(&node.p);
}

ZTEST(join_member, test_update_reaches_the_member)
{
	uint8_t req[ONRP_COJP_MSG_MAX], ans[ONRP_COJP_MSG_MAX];
	size_t req_len, ans_len;
	struct onrp_oscore_bind bind;
	struct onrp_cojp_update got;

	zassert_ok(onrp_member_update_request(&srv, &next, 100, req, sizeof(req), &req_len, &bind));
	TC_PRINT("update %zu octets\n", req_len);
	zassert_true(req_len <= 80, "one CVG SDU, a few segments");
	zassert_ok(onrp_member_update_serve(&mem, req, req_len, &got, ans, sizeof(ans), &ans_len));
	zassert_mem_equal(&got, &next, sizeof(got));
	zassert_ok(onrp_member_update_answer(&srv, &bind, ans, ans_len));

	/* The same request again: a replay, refused without an answer. */
	zassert_not_equal(onrp_member_update_serve(&mem, req, req_len, &got, ans, sizeof(ans),
						   &ans_len), 0);

	/* A second update goes on the next sequence number. */
	zassert_ok(onrp_member_update_request(&srv, &next, 101, req, sizeof(req), &req_len, &bind));
	zassert_ok(onrp_member_update_serve(&mem, req, req_len, &got, ans, sizeof(ans), &ans_len));
	zassert_ok(onrp_member_update_answer(&srv, &bind, ans, ans_len));
}

ZTEST(join_member, test_answer_to_another_request)
{
	uint8_t req[ONRP_COJP_MSG_MAX], ans[ONRP_COJP_MSG_MAX];
	size_t req_len, ans_len;
	struct onrp_oscore_bind b1, b2;
	struct onrp_cojp_update got;

	zassert_ok(onrp_member_update_request(&srv, &next, 1, req, sizeof(req), &req_len, &b1));
	zassert_ok(onrp_member_update_serve(&mem, req, req_len, &got, ans, sizeof(ans), &ans_len));
	zassert_ok(onrp_member_update_request(&srv, &next, 2, req, sizeof(req), &req_len, &b2));
	zassert_equal(onrp_member_update_answer(&srv, &b2, ans, ans_len), -EBADMSG);
}

ZTEST(join_member, test_codec)
{
	uint8_t buf[ONRP_COJP_RESP_MAX];
	struct onrp_cojp_update u;
	struct onrp_cojp_resp a = {.status = ONRP_COJP_OK, .network_id = 1, .long_rd_id = 2,
				   .key_index = 2}, b;
	int n = onrp_cojp_update_encode(&next, buf, sizeof(buf));

	zassert_true(n > 0);
	zassert_ok(onrp_cojp_update_decode(buf, (size_t)n, &u));
	zassert_mem_equal(&u, &next, sizeof(u));
	/* {2: key, 3: key} without the Key Index */
	zassert_equal(onrp_cojp_update_decode(buf, (size_t)n - 2, &u), -EBADMSG);
	struct onrp_cojp_update bad = next;

	bad.key_index = 4;
	zassert_equal(onrp_cojp_update_encode(&bad, buf, sizeof(buf)), -EINVAL);

	n = onrp_cojp_resp_encode(&a, buf, sizeof(buf));
	zassert_true(n > 0);
	zassert_ok(onrp_cojp_resp_decode(buf, (size_t)n, &b));
	zassert_equal(b.key_index, 2);
	a.key_index = 0; /* absent: 0, as before */
	n = onrp_cojp_resp_encode(&a, buf, sizeof(buf));
	zassert_ok(onrp_cojp_resp_decode(buf, (size_t)n, &b));
	zassert_equal(b.key_index, 0);
}

ZTEST_SUITE(join_member, NULL, NULL, before, NULL, NULL);
