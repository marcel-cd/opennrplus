// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The two ends of the HPC / PSN counter (rule S1; TS 103 636-4 cl.
 * 5.9.1.1: it only grows, no value twice with the same keys). It never
 * wraps: a counter's first HPC comes from the lower half of the range, at
 * HPC 0xFFFFFFFF the sender stops and the receiver takes nothing past it,
 * and before HPC 0 there is nothing either. A peer's HPC is still taken
 * from the whole range.
 */

#include "util.h"

#define LAST ONRP_SEC_HPC_LAST

static void tx_expect(struct onrp_sec_tx_ctr *c, uint16_t sn, uint32_t hpc)
{
	uint16_t s = 0xFFFF;
	uint32_t h = 0;

	zassert_ok(onrp_sec_tx_next(c, &s, &h), "sn %u", sn);
	zassert_equal(s, sn);
	zassert_equal(h, hpc);
}

/* No further number, and nothing changed by asking. */
static void tx_at_end(struct onrp_sec_tx_ctr *c)
{
	uint16_t s = 0x1234;
	uint32_t h = 0x56789ABCU;

	zassert_true(onrp_sec_tx_spent(c));
	zassert_equal(onrp_sec_tx_next(c, &s, &h), -EOVERFLOW);
	zassert_equal(onrp_sec_tx_next(c, &s, &h), -EOVERFLOW, "once more");
	zassert_equal(s, 0x1234, "no SN given");
	zassert_equal(h, 0x56789ABCU, "no HPC given");
	zassert_equal(c->hpc, LAST);
	zassert_true(onrp_sec_tx_spent(c));
}

/* psn is not taken, and the counter stays as it is. */
static void rx_refused(const struct onrp_sec_rx_ctr *c, uint16_t psn)
{
	const struct onrp_sec_rx_ctr was = *c;
	uint32_t h = 0x56789ABCU;

	zassert_equal(onrp_sec_rx_hpc(c, psn, &h), -EALREADY, "psn %u", psn);
	zassert_equal(h, 0x56789ABCU, "psn %u: an HPC given", psn);
	zassert_true(c->hpc == was.hpc && c->psn == was.psn && c->window == was.window &&
			     c->state == was.state,
		     "psn %u", psn);
}

static void rx_ok(struct onrp_sec_rx_ctr *c, uint16_t psn, uint32_t hpc)
{
	uint32_t h = 0;

	zassert_ok(onrp_sec_rx_hpc(c, psn, &h), "psn %u", psn);
	zassert_equal(h, hpc, "psn %u", psn);
	onrp_sec_rx_accept(c, h, psn);
	zassert_equal(onrp_sec_rx_hpc(c, psn, &h), -EALREADY, "psn %u taken twice", psn);
}

ZTEST(mac_sec_ctr_end, test_first_hpc_from_the_lower_half)
{
	struct onrp_sec_tx_ctr c;

	onrp_sec_tx_init(&c, 0xFFFFFFFFU, 0xFFFF);
	zassert_equal(c.hpc, ONRP_SEC_HPC_FIRST_MAX);
	zassert_equal(c.next_sn, 4095);
	onrp_sec_tx_init(&c, 0x80000000U, 0);
	zassert_equal(c.hpc, 0);
	onrp_sec_tx_init(&c, 0x92345678U, 7);
	zassert_equal(c.hpc, 0x12345678U);
	onrp_sec_tx_init(&c, 0x12345678U, 7);
	zassert_equal(c.hpc, 0x12345678U, "the lower half as drawn");
	/* The highest start with the wrap at once: 2^31 - 1 HPCs to the end. */
	onrp_sec_tx_init(&c, 0xFFFFFFFFU, 0);
	tx_expect(&c, 0, 0x80000000U);
	zassert_false(onrp_sec_tx_spent(&c));
}

ZTEST(mac_sec_ctr_end, test_sender_stops_at_the_last_hpc)
{
	struct onrp_sec_tx_ctr c = {.hpc = LAST - 1U, .next_sn = 4095};

	tx_expect(&c, 4095, LAST - 1U);
	tx_expect(&c, 0, LAST); /* the last wrap there is */
	c.next_sn = 4094;
	tx_expect(&c, 4094, LAST);
	zassert_false(onrp_sec_tx_spent(&c));
	tx_expect(&c, 4095, LAST); /* the last PDU of the counter */
	tx_at_end(&c);
	/* The peer's HPC cannot help: none is above. */
	zassert_ok(onrp_sec_tx_adopt(&c, LAST));
	tx_at_end(&c);
	zassert_equal(onrp_sec_tx_adopt(&c, 0), -EALREADY, "not back to the start");
	tx_at_end(&c);
}

ZTEST(mac_sec_ctr_end, test_resync_at_the_last_hpc)
{
	/* "increase the HPC at least by one": none above the last. */
	struct onrp_sec_tx_ctr c = {.hpc = LAST - 1U, .next_sn = 7};

	zassert_equal(onrp_sec_tx_bump_hpc(&c), LAST);
	zassert_false(onrp_sec_tx_spent(&c));
	tx_expect(&c, 7, LAST);
	zassert_equal(onrp_sec_tx_bump_hpc(&c), LAST, "it does not wrap to 0");
	tx_at_end(&c);
	/* A peer may send the last HPC: taken, and used while its SNs last. */
	c = (struct onrp_sec_tx_ctr){.hpc = 0x7FFFFFFFU, .next_sn = 4095};
	zassert_ok(onrp_sec_tx_adopt(&c, LAST));
	tx_expect(&c, 4095, LAST);
	tx_at_end(&c);
}

ZTEST(mac_sec_ctr_end, test_new_association_at_the_end)
{
	struct onrp_sec_tx_ctr c = {.hpc = LAST - (ONRP_SEC_HPC_STEP + 1U), .next_sn = 3};
	struct onrp_sec_rx_ctr rx;

	/* Room for exactly one leap. */
	onrp_sec_rx_init(&rx);
	onrp_sec_tx_leap(&c, &rx);
	zassert_equal(c.hpc, LAST);
	tx_expect(&c, 3, LAST);
	/* One HPC less room: no leap, a new counter is due. */
	c = (struct onrp_sec_tx_ctr){.hpc = LAST - ONRP_SEC_HPC_STEP, .next_sn = 3};
	onrp_sec_tx_leap(&c, &rx);
	tx_at_end(&c);
	/* The same when it is the peer that was near the end. */
	c = (struct onrp_sec_tx_ctr){.hpc = 100, .next_sn = 3};
	onrp_sec_rx_sync(&rx, LAST - 10U, 5);
	onrp_sec_tx_leap(&c, &rx);
	tx_at_end(&c);
	/* The new one: from the lower half again. */
	onrp_sec_tx_init(&c, 0xC0000005U, 9);
	zassert_false(onrp_sec_tx_spent(&c));
	tx_expect(&c, 9, 0x40000005U);
}

ZTEST(mac_sec_ctr_end, test_receiver_at_the_last_hpc)
{
	struct onrp_sec_rx_ctr c;

	/* A peer's HPC in the upper half, up to the last PDU of the counter. */
	onrp_sec_rx_init(&c);
	onrp_sec_rx_sync(&c, LAST - 1U, 4094);
	rx_ok(&c, 4095, LAST - 1U);
	rx_ok(&c, 0, LAST);
	rx_ok(&c, 1, LAST);
	onrp_sec_rx_sync(&c, LAST, 4093);
	rx_ok(&c, 4095, LAST);
	rx_ok(&c, 4094, LAST); /* late, inside the window */
	/* Past it: nothing. SN 0 would be HPC 0xFFFFFFFF + 1. */
	rx_refused(&c, 0);
	rx_refused(&c, 1);
	rx_refused(&c, 2000);
	rx_refused(&c, 4095); /* and the last ones stay taken */
	rx_refused(&c, 4094);
	zassert_equal(c.hpc, LAST);
	zassert_equal(c.psn, 4095);
	/* After our own Resynchronizing HPC at the last one. */
	onrp_sec_rx_expect(&c, LAST);
	rx_refused(&c, 0);
	rx_ok(&c, 7, LAST);
}

ZTEST(mac_sec_ctr_end, test_receiver_at_hpc_0)
{
	struct onrp_sec_rx_ctr c;
	uint32_t h = 0;

	/* The peer began at HPC 0: a sequence number "before the wrap"
	 * would be of an HPC below 0. */
	onrp_sec_rx_init(&c);
	onrp_sec_rx_sync(&c, 0, 2);
	rx_refused(&c, 4095);
	rx_refused(&c, 4090);
	rx_ok(&c, 1, 0); /* late on the same HPC: taken */
	rx_ok(&c, 3, 0);
	onrp_sec_rx_sync(&c, 0, 4095);
	rx_ok(&c, 0, 1); /* the wrap goes up as ever */
	/* One HPC higher the PDU before the wrap is the link's. */
	onrp_sec_rx_sync(&c, 1, 2);
	zassert_ok(onrp_sec_rx_hpc(&c, 4095, &h));
	zassert_equal(h, 0);
}

/* A PDU with its own HPC: "above" does not go round the end. */
ZTEST(mac_sec_ctr_end, test_link_check_at_the_ends)
{
	struct onrp_sec_tx_ctr tx = {.hpc = LAST - 15U, .next_sn = 1};
	struct onrp_sec_rx_ctr rx;

	/* Nothing received yet, our own counter near the end. */
	onrp_sec_rx_init(&rx);
	zassert_ok(onrp_sec_link_check(&rx, &tx, LAST - 15U, 0));
	zassert_ok(onrp_sec_link_check(&rx, &tx, LAST, 4095));
	zassert_equal(onrp_sec_link_check(&rx, &tx, 0, 0), -ERANGE, "HPC 0 after the last");
	zassert_equal(onrp_sec_link_check(&rx, &tx, 5, 0), -ERANGE);
	zassert_equal(onrp_sec_link_check(&rx, &tx, LAST - 16U, 0), -ERANGE);
	/* The peer near the end. */
	tx.hpc = 5000;
	onrp_sec_rx_sync(&rx, LAST - 3U, 9);
	zassert_ok(onrp_sec_link_check(&rx, &tx, LAST, 0));
	zassert_ok(onrp_sec_link_check(&rx, &tx, LAST - 4U, 4090), "one back");
	zassert_equal(onrp_sec_link_check(&rx, &tx, 2, 0), -EALREADY);
	zassert_equal(onrp_sec_link_check(&rx, &tx, 5001, 0), -EALREADY, "above ours, but older");
	/* The peer at HPC 0: the last HPC is not "one back". */
	onrp_sec_rx_sync(&rx, 0, 5);
	zassert_equal(onrp_sec_link_check(&rx, &tx, LAST, 4090), -ERANGE);
	zassert_equal(onrp_sec_link_check(&rx, &tx, LAST - 60U, 0), -ERANGE);
	zassert_ok(onrp_sec_link_check(&rx, &tx, 0, 6));
	zassert_ok(onrp_sec_link_check(&rx, &tx, ONRP_SEC_HPC_STEP, 0));
	zassert_equal(onrp_sec_link_check(&rx, &tx, ONRP_SEC_HPC_STEP + 1U, 0), -ERANGE);
}

/* Both sides of one link run into the end together: every PDU up to the
 * last is taken once, then the sender has none and the receiver takes
 * none. */
ZTEST(mac_sec_ctr_end, test_link_runs_to_the_end)
{
	struct onrp_sec_tx_ctr tx = {.hpc = LAST - 1U, .next_sn = 4090};
	struct onrp_sec_rx_ctr rx;
	uint16_t sn;
	uint32_t hpc, h;
	int sent = 0;

	onrp_sec_rx_init(&rx);
	onrp_sec_rx_sync(&rx, LAST - 1U, 4089);
	while (onrp_sec_tx_next(&tx, &sn, &hpc) == 0) {
		zassert_true(sent < 2 * 4096, "it never ends");
		zassert_ok(onrp_sec_rx_hpc(&rx, sn, &h), "PDU %d (sn %u)", sent, sn);
		zassert_equal(h, hpc, "PDU %d (sn %u): the receiver's HPC", sent, sn);
		onrp_sec_rx_accept(&rx, h, sn);
		zassert_equal(onrp_sec_rx_hpc(&rx, sn, &h), -EALREADY, "PDU %d taken twice", sent);
		sent++;
	}
	zassert_equal(sent, 6 + 4096, "up to (0xFFFFFFFF, 4095)");
	zassert_equal(rx.hpc, LAST);
	zassert_equal(rx.psn, 4095);
	tx_at_end(&tx);
	for (unsigned int psn = 0; psn < 4096U; psn++) {
		rx_refused(&rx, (uint16_t)psn);
	}
}

ZTEST_SUITE(mac_sec_ctr_end, NULL, NULL, NULL, NULL, NULL);
