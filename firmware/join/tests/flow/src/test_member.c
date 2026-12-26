// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * After the join (K2, C1): both sides keep the OSCORE
 * context; the join server's Parameter Update reaches the member, which
 * answers 2.04, or 4.00 for a configuration it refuses; a replayed update
 * is refused, and one that comes after a newer one; the largest update fits one message; the codec of the
 * update (keys, switch, configuration) and the Join Response's Key Index.
 * The plan of what a member gets: test_member_plan.c.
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
	.has_keys = true,
	.key_index = 1,
};

static int refuse(void *ctx, const struct onrp_cojp_update *u)
{
	ARG_UNUSED(ctx);
	return u->mac_cfg_len > 0U ? -EINVAL : 0;
}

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
	zassert_ok(onrp_member_update_serve(&mem, req, req_len, &got, NULL, NULL, ans, sizeof(ans), &ans_len));
	zassert_mem_equal(&got, &next, sizeof(got));
	zassert_ok(onrp_member_update_answer(&srv, &bind, ans, ans_len));

	/* The same request again: a replay, refused without an answer. */
	zassert_not_equal(onrp_member_update_serve(&mem, req, req_len, &got, NULL, NULL, ans,
						   sizeof(ans), &ans_len), 0);

	/* A second update goes on the next sequence number. */
	zassert_ok(onrp_member_update_request(&srv, &next, 101, req, sizeof(req), &req_len, &bind));
	zassert_ok(onrp_member_update_serve(&mem, req, req_len, &got, NULL, NULL, ans, sizeof(ans), &ans_len));
	zassert_ok(onrp_member_update_answer(&srv, &bind, ans, ans_len));
}

/* A key change that starts over (K2): another pair under the same Key
 * Index. The update with the pair from before may come late, or come
 * back: it never takes the place of the new one. The gateways' numbers
 * rise by 256 from update to update (host, join_ssn.h). */
ZTEST(join_member, test_older_update_after_a_newer)
{
	struct onrp_cojp_update other = next, got;
	uint8_t late[ONRP_COJP_MSG_MAX], req[ONRP_COJP_MSG_MAX], ans[ONRP_COJP_MSG_MAX];
	size_t late_len, req_len, ans_len;
	struct onrp_oscore_bind b_late, bind;

	memset(other.mac_cipher_key, 0x77, sizeof(other.mac_cipher_key));
	zassert_ok(onrp_member_update_request(&srv, &next, 1, late, sizeof(late), &late_len,
					      &b_late));
	srv.ssn += 255U;
	zassert_ok(onrp_member_update_request(&srv, &other, 2, req, sizeof(req), &req_len, &bind));
	zassert_ok(onrp_member_update_serve(&mem, req, req_len, &got, NULL, NULL, ans, sizeof(ans),
					    &ans_len));
	zassert_mem_equal(&got, &other, sizeof(got));
	zassert_equal(got.key_index, next.key_index);
	zassert_not_equal(onrp_member_update_serve(&mem, late, late_len, &got, NULL, NULL, ans,
						   sizeof(ans), &ans_len), 0);
}

ZTEST(join_member, test_switch_and_configuration)
{
	static struct onrp_cojp_update u, got;
	uint8_t req[ONRP_COJP_MSG_MAX], ans[ONRP_COJP_MSG_MAX];
	size_t req_len, ans_len;
	struct onrp_oscore_bind bind;

	/* The largest: keys, the switch and a configuration at its limit. */
	u = next;
	u.seal = true;
	u.mac_cfg_len = ONRP_COJP_MAC_CFG_MAX;
	memset(u.mac_cfg, 0x5a, sizeof(u.mac_cfg));
	zassert_ok(onrp_member_update_request(&srv, &u, 7, req, sizeof(req), &req_len, &bind));
	TC_PRINT("the largest update %zu octets\n", req_len);
	zassert_true(req_len <= ONRP_COJP_MSG_MAX, "one CVG SDU");
	zassert_ok(onrp_member_update_serve(&mem, req, req_len, &got, refuse, NULL, ans,
					    sizeof(ans), &ans_len));
	zassert_mem_equal(&got, &u, sizeof(got));
	zassert_equal(onrp_member_update_answer(&srv, &bind, ans, ans_len), -EACCES, "4.00");

	/* The switch alone. */
	memset(&u, 0, sizeof(u));
	u.seal = true;
	u.key_index = 2;
	zassert_ok(onrp_member_update_request(&srv, &u, 8, req, sizeof(req), &req_len, &bind));
	zassert_ok(onrp_member_update_serve(&mem, req, req_len, &got, refuse, NULL, ans,
					    sizeof(ans), &ans_len));
	zassert_true(got.seal && !got.has_keys && got.key_index == 2 && got.mac_cfg_len == 0);
	zassert_ok(onrp_member_update_answer(&srv, &bind, ans, ans_len));
}

ZTEST(join_member, test_answer_to_another_request)
{
	uint8_t req[ONRP_COJP_MSG_MAX], ans[ONRP_COJP_MSG_MAX];
	size_t req_len, ans_len;
	struct onrp_oscore_bind b1, b2;
	struct onrp_cojp_update got;

	zassert_ok(onrp_member_update_request(&srv, &next, 1, req, sizeof(req), &req_len, &b1));
	zassert_ok(onrp_member_update_serve(&mem, req, req_len, &got, NULL, NULL, ans, sizeof(ans), &ans_len));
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
	memset(&bad, 0, sizeof(bad));
	zassert_equal(onrp_cojp_update_encode(&bad, buf, sizeof(buf)), -EINVAL, "nothing");
	/* A configuration alone: no Key Index. */
	bad.mac_cfg_len = 3;
	memcpy(bad.mac_cfg, "\x08\x07\x00", 3);
	n = onrp_cojp_update_encode(&bad, buf, sizeof(buf));
	zassert_true(n > 0);
	zassert_ok(onrp_cojp_update_decode(buf, (size_t)n, &u));
	zassert_mem_equal(&u, &bad, sizeof(u));
	/* {16: 1} without its Key Index; {2: key} without 3. */
	zassert_equal(onrp_cojp_update_decode((const uint8_t *)"\xa1\x10\x01", 3, &u), -EBADMSG);
	buf[0] = 0xa1;
	buf[1] = 0x02;
	buf[2] = 0x50;
	memset(&buf[3], 0x11, 16);
	zassert_equal(onrp_cojp_update_decode(buf, 19, &u), -EBADMSG);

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
