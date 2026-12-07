// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* The CVG's ARQ signalling (TS 103 636-5 6.3.9, 6.3.10; plan 4.5f). */

#include <zephyr/ztest.h>

#include <onrp/cvg.h>

ZTEST(cvg_arq, test_feedback_format_1)
{
	/* EP Mux IE 0x1C72, ARQ Feedback IE: ACK, a complete SDU, SN 0xABC. */
	static const uint8_t want[] = {0x00, 0x1C, 0x72, 0x06, 0x0A, 0xBC};
	struct onrp_cvg_arq a;
	uint8_t buf[8];

	zassert_equal(onrp_cvg_arq_fb_encode(0x1C72, false, 0xABC, buf, sizeof(buf)), 6);
	zassert_mem_equal(buf, want, sizeof(want));
	zassert_ok(onrp_cvg_arq_decode(buf, 6, &a));
	zassert_true(a.ep == 0x1C72 && !a.poll && !a.nack && a.info == ONRP_CVG_FB_SDU &&
		     a.sn == 0xABC);
	/* NACK. */
	zassert_equal(onrp_cvg_arq_fb_encode(0x1C72, true, 5, buf, sizeof(buf)), 6);
	zassert_equal(buf[4], 0x80);
	zassert_ok(onrp_cvg_arq_decode(buf, 6, &a));
	zassert_true(a.nack && a.sn == 5);
	zassert_equal(onrp_cvg_arq_fb_encode(0x1C72, false, 0x1000, buf, sizeof(buf)), -EINVAL);
	zassert_equal(onrp_cvg_arq_fb_encode(0x1C72, false, 1, buf, 5), -ENOBUFS);
}

ZTEST(cvg_arq, test_what_it_takes)
{
	/* "Complete SDUs up to" (101), with a length field (CVG Ext 01). */
	static const uint8_t up_to[] = {0x00, 0x1C, 0x72, 0x46, 0x02, 0x50, 0x09};
	/* An ARQ Poll IE (6.3.10): the last SDU sent, SN 7. */
	static const uint8_t poll[] = {0x00, 0x1C, 0x72, 0x07, 0x00, 0x07};
	/* A segment (001, format 2): not taken. */
	static const uint8_t seg[] = {0x00, 0x1C, 0x72, 0x46, 0x04, 0x10, 0x08, 0x00, 0x20};
	/* Data first: not signalling. */
	static const uint8_t data[] = {0x42, 0x05, 0x1C, 0x6E, 0x00, 0x01, 0x55};
	struct onrp_cvg_arq a;
	struct onrp_cvg_sdu s;

	zassert_ok(onrp_cvg_arq_decode(up_to, sizeof(up_to), &a));
	zassert_true(a.info == ONRP_CVG_FB_UP_TO && a.sn == 9 && !a.nack);
	zassert_ok(onrp_cvg_arq_decode(poll, sizeof(poll), &a));
	zassert_true(a.poll && a.sn == 7);
	zassert_equal(onrp_cvg_arq_decode(seg, sizeof(seg), &a), -ENOTSUP);
	zassert_equal(onrp_cvg_arq_decode(data, sizeof(data), &a), -ENOENT);
	zassert_ok(onrp_cvg_decode(data, sizeof(data), &s), "still data for the data path");
	/* Feedback without an endpoint in front: not a flow of ours. */
	zassert_equal(onrp_cvg_arq_decode(&up_to[3], 4, &a), -ENOENT);
}

/* 6.3.10: the ARQ Poll IE behind the EP Mux IE — Reserved (4) | Sequence
 * number (12); sent for an SDU that went out in several segments. */
ZTEST(cvg_arq, test_poll_ie)
{
	static const uint8_t want[] = {0x00, 0x1C, 0x72, 0x07, 0x0A, 0xBC};
	uint8_t b[ONRP_CVG_ARQ_POLL_LEN];
	struct onrp_cvg_arq a;

	zassert_equal(onrp_cvg_arq_poll_encode(0x1C72, 0xABC, b, sizeof(b)), sizeof(b));
	zassert_mem_equal(b, want, sizeof(want));
	zassert_ok(onrp_cvg_arq_decode(b, sizeof(b), &a));
	zassert_true(a.poll && !a.nack && a.ep == 0x1C72 && a.sn == 0xABC);
	zassert_equal(onrp_cvg_arq_poll_encode(0x1C72, 0x1000, b, sizeof(b)), -EINVAL);
	zassert_equal(onrp_cvg_arq_poll_encode(0x1C72, 1, b, sizeof(b) - 1U), -ENOBUFS);
}

ZTEST_SUITE(cvg_arq, NULL, NULL, NULL, NULL, NULL);
