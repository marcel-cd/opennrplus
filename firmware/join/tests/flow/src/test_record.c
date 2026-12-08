// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * A member's join record as octets (plan 2.9; member.h): every field out
 * and in again, each where format 1 puts it; a record of another length
 * or format, or with a value no context has, is refused. Then the record
 * at work: a second join server takes over a member with it, each one
 * under numbers of its own (RFC 8613 7.2.1), and the member takes only
 * higher ones (7.4).
 */

#include <errno.h>
#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/join/member.h>

#include "harness.h"

static struct onrp_oscore ctx;
static const struct onrp_member_state held = {.hold = 2, .seal = 1, .cfg_version = 0x0A0B0C0DU};

static void before(void *f)
{
	ARG_UNUSED(f);
	zassert_ok(onrp_join_crypto_init());
	memset(&ctx, 0, sizeof(ctx)); /* the padding too: compared whole */
	for (size_t i = 0; i < sizeof(ctx.sender_key); i++) {
		ctx.sender_key[i] = (uint8_t)(0x10U + i);
		ctx.recipient_key[i] = (uint8_t)(0x30U + i);
	}
	for (size_t i = 0; i < sizeof(ctx.common_iv); i++) {
		ctx.common_iv[i] = (uint8_t)(0x50U + i);
	}
	memcpy(ctx.sender_id, "\x71\x72\x73\x74\x75\x76\x77", 7);
	ctx.sender_id_len = 7;
	ctx.recipient_id[0] = 0x4A;
	ctx.recipient_id_len = 1;
	ctx.ssn = 0x0102030405ULL;
	ctx.rx_high = 0x0605040302ULL;
	ctx.rx_window = 0x80000401UL;
	ctx.rx_any = true;
}

ZTEST(join_record, test_every_field_out_and_in)
{
	uint8_t rec[ONRP_MEMBER_RECORD_MAX];
	struct onrp_oscore o;
	struct onrp_member_state st;
	int n = onrp_member_record_export(&ctx, &held, rec, sizeof(rec));

	zassert_equal(n, ONRP_MEMBER_RECORD_LEN);
	zassert_true(n <= 128, "what the cloud's envelopes carry");
	/* Where format 1 puts them, little-endian. */
	zassert_equal(rec[0], ONRP_MEMBER_RECORD_FORMAT);
	zassert_mem_equal(&rec[1], ctx.sender_key, 16);
	zassert_mem_equal(&rec[17], ctx.recipient_key, 16);
	zassert_mem_equal(&rec[33], ctx.common_iv, 13);
	zassert_mem_equal(&rec[46], "\x07\x71\x72\x73\x74\x75\x76\x77", 8);
	zassert_mem_equal(&rec[54], "\x01\x4a\x00\x00\x00\x00\x00\x00", 8);
	zassert_mem_equal(&rec[62], "\x05\x04\x03\x02\x01\x00\x00\x00", 8);
	zassert_mem_equal(&rec[70], "\x02\x03\x04\x05\x06\x00\x00\x00", 8);
	zassert_mem_equal(&rec[78], "\x01\x04\x00\x80", 4);
	zassert_mem_equal(&rec[82], "\x01\x02\x01\x0d\x0c\x0b\x0a", 7);

	zassert_ok(onrp_member_record_import(rec, (size_t)n, &o, &st));
	zassert_mem_equal(&o, &ctx, sizeof(o));
	zassert_true(st.hold == 2 && st.seal == 1 && st.cfg_version == 0x0A0B0C0DU);

	/* A fresh context: no ID on one side, nothing sent or taken yet. */
	struct onrp_oscore fresh = ctx;
	const struct onrp_member_state none = {ONRP_MEMBER_NONE, ONRP_MEMBER_NONE, 0};

	memset(fresh.sender_id, 0, sizeof(fresh.sender_id));
	fresh.sender_id_len = 0;
	fresh.ssn = 0;
	fresh.rx_high = 0;
	fresh.rx_window = 0;
	fresh.rx_any = false;
	zassert_equal(onrp_member_record_export(&fresh, &none, rec, sizeof(rec)), n);
	zassert_ok(onrp_member_record_import(rec, (size_t)n, &o, &st));
	zassert_mem_equal(&o, &fresh, sizeof(o));
	zassert_true(st.hold == ONRP_MEMBER_NONE && st.seal == ONRP_MEMBER_NONE);
}

ZTEST(join_record, test_refused)
{
	static const struct onrp_oscore zero;
	uint8_t rec[ONRP_MEMBER_RECORD_LEN + 1], bad[ONRP_MEMBER_RECORD_LEN];
	struct onrp_oscore o;
	struct onrp_member_state st;

	zassert_equal(onrp_member_record_export(&ctx, &held, rec, ONRP_MEMBER_RECORD_LEN - 1),
		      -ENOBUFS);
	zassert_equal(onrp_member_record_export(&ctx, &held, rec, sizeof(rec)),
		      ONRP_MEMBER_RECORD_LEN);
	rec[ONRP_MEMBER_RECORD_LEN] = 0;

	/* Truncated, one octet more, nothing. */
	zassert_equal(onrp_member_record_import(rec, sizeof(rec) - 2, &o, &st), -EBADMSG);
	zassert_mem_equal(&o, &zero, sizeof(o), "nothing of a refused record is kept");
	zassert_equal(onrp_member_record_import(rec, sizeof(rec), &o, &st), -EBADMSG);
	zassert_equal(onrp_member_record_import(rec, 0, &o, &st), -EBADMSG);

	/* Another format, whatever its length. */
	memcpy(bad, rec, sizeof(bad));
	bad[0] = 2;
	zassert_equal(onrp_member_record_import(bad, sizeof(bad), &o, &st), -ENOTSUP);
	zassert_equal(onrp_member_record_import(bad, 40, &o, &st), -ENOTSUP);
	bad[0] = 0;
	zassert_equal(onrp_member_record_import(bad, sizeof(bad), &o, &st), -ENOTSUP);

	/* Values no context has: an ID of 8 octets, a flag of 2, a number
	 * the Partial IV cannot carry. */
	memcpy(bad, rec, sizeof(bad));
	bad[46] = 8;
	zassert_equal(onrp_member_record_import(bad, sizeof(bad), &o, &st), -EBADMSG);
	memcpy(bad, rec, sizeof(bad));
	bad[54] = 8;
	zassert_equal(onrp_member_record_import(bad, sizeof(bad), &o, &st), -EBADMSG);
	memcpy(bad, rec, sizeof(bad));
	bad[82] = 2;
	zassert_equal(onrp_member_record_import(bad, sizeof(bad), &o, &st), -EBADMSG);
	memcpy(bad, rec, sizeof(bad));
	bad[62 + 5] = 2; /* 2^41 */
	zassert_equal(onrp_member_record_import(bad, sizeof(bad), &o, &st), -EBADMSG);
	memcpy(bad, rec, sizeof(bad));
	bad[70 + 5] = 1; /* 2^40 */
	zassert_equal(onrp_member_record_import(bad, sizeof(bad), &o, &st), -EBADMSG);
	zassert_mem_equal(&o, &zero, sizeof(o));

	struct onrp_oscore long_id = ctx;

	long_id.recipient_id_len = 8;
	zassert_equal(onrp_member_record_export(&long_id, &held, rec, sizeof(rec)), -EINVAL);
}

/* One update from a join server to the member and its answer back. */
static int update(struct onrp_oscore *srv, struct onrp_oscore *mem, uint16_t mid, size_t *size)
{
	static struct onrp_cojp_update u, got;
	uint8_t req[ONRP_COJP_MSG_MAX], ans[ONRP_COJP_MSG_MAX];
	size_t req_len, ans_len;
	struct onrp_oscore_bind bind;
	int err;

	memset(&u, 0, sizeof(u));
	u.has_keys = true;
	u.seal = true;
	u.key_index = 1;
	u.mac_cfg_len = ONRP_COJP_MAC_CFG_MAX; /* the largest */
	err = onrp_member_update_request(srv, &u, mid, req, sizeof(req), &req_len, &bind);
	if (err != 0) {
		return err;
	}
	*size = req_len;
	err = onrp_member_update_serve(mem, req, req_len, &got, NULL, NULL, ans, sizeof(ans),
				       &ans_len);
	return err != 0 ? err : onrp_member_update_answer(srv, &bind, ans, ans_len);
}

ZTEST(join_record, test_a_second_join_server_takes_over)
{
	static struct net net;
	static struct node node;
	static struct onrp_oscore a, b, mem;
	struct onrp_member_state st = {0, 0, 0};
	uint8_t rec[ONRP_MEMBER_RECORD_MAX];
	size_t size;
	int n;

	make_net(&net);
	make_node(&node, 0xb4);
	zassert_equal(join(&node, &net, 9, 1000, 0), 4);
	a = net.joined_osc;
	mem = *onrp_pledge_oscore(&node.p);
	onrp_pledge_wipe(&node.p);

	/* Each join server numbers (counter << 8) | its own block: A is 1. */
	a.ssn = (0ULL << 8) | 1U;
	zassert_ok(update(&a, &mem, 1, &size));
	a.ssn = (1ULL << 8) | 1U; /* its next one */

	/* B (block 2) takes the record over and starts 16 counters on: 17. */
	n = onrp_member_record_export(&a, &st, rec, sizeof(rec));
	zassert_equal(n, ONRP_MEMBER_RECORD_LEN);
	zassert_ok(onrp_member_record_import(rec, (size_t)n, &b, &st));
	b.ssn = (((b.ssn >> 8) + 16U) << 8) | 2U;
	zassert_equal(b.ssn, (17ULL << 8) | 2U);
	zassert_ok(update(&b, &mem, 2, &size));

	/* A, which still has the record, is behind the member's window. */
	zassert_equal(update(&a, &mem, 3, &size), -EPERM, "a lower number is not taken");
	/* The same counter under another block is another number: taken, once. */
	a.ssn = (17ULL << 8) | 1U;
	zassert_ok(update(&a, &mem, 4, &size));
	a.ssn = (17ULL << 8) | 1U;
	zassert_equal(update(&a, &mem, 5, &size), -EPERM, "a replay");

	/* The largest update under the longest number still fits one message. */
	b.ssn = (0xFFFFFFFEULL << 8) | 239U;
	zassert_ok(update(&b, &mem, 6, &size));
	TC_PRINT("the largest update, 5-octet Partial IV: %zu octets\n", size);
	zassert_true(size <= ONRP_COJP_MSG_MAX);
	b.ssn = 1ULL << 40;
	zassert_equal(update(&b, &mem, 7, &size), -EPERM, "the numbers are used up");
}

ZTEST_SUITE(join_record, NULL, NULL, before, NULL, NULL);
