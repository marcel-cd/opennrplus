// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* HPC / PSN counters — TS 103 636-4 cl. 5.9.1.1, 5.9.1.3, Table 6.4.3.1-2. */

#include "util.h"

static void tx_expect(struct onrp_sec_tx_ctr *c, uint16_t sn, uint32_t hpc)
{
	uint16_t s;
	uint32_t h;

	zassert_ok(onrp_sec_tx_next(c, &s, &h));
	zassert_equal(s, sn);
	zassert_equal(h, hpc);
}

static uint32_t rx_hpc(const struct onrp_sec_rx_ctr *c, uint16_t psn)
{
	uint32_t h = 0;

	zassert_ok(onrp_sec_rx_hpc(c, psn, &h), "psn %u", psn);
	return h;
}

static void rx_ok(struct onrp_sec_rx_ctr *c, uint16_t psn, uint32_t hpc)
{
	zassert_equal(rx_hpc(c, psn), hpc, "psn %u", psn);
	onrp_sec_rx_accept(c, hpc, psn);
}

static void rx_replay(const struct onrp_sec_rx_ctr *c, uint16_t psn)
{
	uint32_t h;

	zassert_equal(onrp_sec_rx_hpc(c, psn, &h), -EALREADY, "psn %u", psn);
}

ZTEST(mac_sec_ctr, test_tx_wrap)
{
	/* "if the MAC PDU sequence number is 0 or rolls over 0: increment
	 * the HPC by one" (cl. 5.9.1.3). */
	struct onrp_sec_tx_ctr c;

	onrp_sec_tx_init(&c, 100, 4094);
	tx_expect(&c, 4094, 100);
	tx_expect(&c, 4095, 100);
	tx_expect(&c, 0, 101);
	tx_expect(&c, 1, 101);
	zassert_equal(onrp_sec_tx_bump_hpc(&c), 102); /* resync: at least + 1 */
	tx_expect(&c, 2, 102);
	zassert_equal(onrp_sec_tx_adopt(&c, 50), -EALREADY); /* would repeat IVs */
	zassert_ok(onrp_sec_tx_adopt(&c, 500));
	tx_expect(&c, 3, 500);
}

ZTEST(mac_sec_ctr, test_rx_in_order_and_wrap)
{
	struct onrp_sec_rx_ctr c;
	uint32_t h;

	onrp_sec_rx_init(&c);
	zassert_equal(onrp_sec_rx_hpc(&c, 7, &h), -ENOENT);
	onrp_sec_rx_sync(&c, 10, 4094); /* a Resynchronizing HPC PDU */
	rx_ok(&c, 4095, 10);
	rx_ok(&c, 0, 11);     /* SN 0: next HPC */
	rx_ok(&c, 1, 11);
	rx_ok(&c, 2000, 11);  /* lost PDUs in between (< half the SN space) */
	rx_ok(&c, 3900, 11);
	rx_ok(&c, 5, 12);     /* wrapped while PDUs were lost */
	rx_replay(&c, 5);
	rx_replay(&c, 3000);  /* > 2048 ahead reads as behind the window (impl.) */
}

ZTEST(mac_sec_ctr, test_rx_expect)
{
	/* After sending a Resynchronizing HPC the peer uses that HPC. */
	struct onrp_sec_rx_ctr c;

	onrp_sec_rx_init(&c);
	onrp_sec_rx_expect(&c, 500);
	zassert_equal(rx_hpc(&c, 7), 500);
	zassert_equal(rx_hpc(&c, 0), 501);
	rx_ok(&c, 7, 500);
	rx_ok(&c, 8, 500);
}

ZTEST(mac_sec_ctr, test_rx_reorder_window)
{
	/* Parallel HARQ processes deliver out of order (impl.: window 32). */
	struct onrp_sec_rx_ctr c;

	onrp_sec_rx_init(&c);
	onrp_sec_rx_sync(&c, 10, 100);
	rx_ok(&c, 102, 10);
	rx_ok(&c, 101, 10);    /* late */
	rx_replay(&c, 101);
	rx_replay(&c, 102);
	rx_replay(&c, 100);
	rx_ok(&c, 80, 10);     /* 22 behind: still inside */
	rx_replay(&c, 70);     /* 32 behind: outside */
	rx_ok(&c, 200, 10);    /* jump: the window restarts */
	rx_replay(&c, 102);

	/* Across the wrap: late PDUs belong to the previous HPC. */
	onrp_sec_rx_sync(&c, 20, 4095);
	rx_ok(&c, 1, 21);
	rx_ok(&c, 0, 21);
	rx_replay(&c, 4095);
	onrp_sec_rx_sync(&c, 20, 4093);
	rx_ok(&c, 1, 21);
	rx_ok(&c, 4094, 20);
	rx_ok(&c, 4095, 20);
	rx_replay(&c, 4093);
}

ZTEST(mac_sec_ctr, test_rx_check)
{
	/* PDUs with their own HPC (Security Info IE): newer than the highest
	 * accepted, or a hole in the window (impl.); replays refused. */
	struct onrp_sec_rx_ctr c;

	onrp_sec_rx_init(&c);
	zassert_ok(onrp_sec_rx_check(&c, 1, 1), "no reference yet");
	onrp_sec_rx_sync(&c, 10, 100);
	zassert_equal(onrp_sec_rx_check(&c, 10, 100), -EALREADY);
	zassert_ok(onrp_sec_rx_check(&c, 10, 101));
	zassert_ok(onrp_sec_rx_check(&c, 11, 3));    /* a higher HPC */
	zassert_ok(onrp_sec_rx_check(&c, 10, 90));   /* a hole in the window */
	zassert_equal(onrp_sec_rx_check(&c, 10, 60), -EALREADY); /* behind it */
	zassert_equal(onrp_sec_rx_check(&c, 9, 4000), -EALREADY);
	onrp_sec_rx_accept(&c, 10, 90);
	zassert_equal(onrp_sec_rx_check(&c, 10, 90), -EALREADY);
	onrp_sec_rx_accept(&c, 12, 5);
	zassert_equal(onrp_sec_rx_check(&c, 11, 3), -EALREADY, "older than the window now");
	/* After our Resynchronizing HPC only that HPC onwards. */
	onrp_sec_rx_expect(&c, 500);
	zassert_ok(onrp_sec_rx_check(&c, 500, 0));
	zassert_equal(onrp_sec_rx_check(&c, 499, 4095), -EALREADY);
}

/* A PDU with its own HPC: the link's and new, or refused (impl.). */
ZTEST(mac_sec_ctr, test_link_check)
{
	const uint32_t far = 1U << 31;
	struct onrp_sec_rx_ctr rx;
	struct onrp_sec_tx_ctr tx;

	/* The peer's request at 1000, our answer from 5000 on. */
	onrp_sec_tx_init(&tx, 5000, 7);
	onrp_sec_rx_init(&rx);
	onrp_sec_rx_sync(&rx, 1000, 50);
	zassert_ok(onrp_sec_link_check(&rx, &tx, 1000, 51));
	zassert_equal(onrp_sec_link_check(&rx, &tx, 1000, 50), -EALREADY);
	zassert_equal(onrp_sec_link_check(&rx, &tx, 900, 60), -EALREADY);
	zassert_ok(onrp_sec_link_check(&rx, &tx, 1000 + ONRP_SEC_HPC_STEP, 0));
	zassert_equal(onrp_sec_link_check(&rx, &tx, 1001 + ONRP_SEC_HPC_STEP, 0), -ERANGE);
	zassert_ok(onrp_sec_link_check(&rx, &tx, 5001, 0), "it goes above ours");
	zassert_equal(onrp_sec_link_check(&rx, &tx, 4999, 0), -ERANGE);
	zassert_ok(onrp_sec_link_check(&rx, &tx, 5000 + ONRP_SEC_HPC_STEP, 0));
	zassert_equal(onrp_sec_link_check(&rx, &tx, 5001 + ONRP_SEC_HPC_STEP, 0), -ERANGE);
	zassert_equal(onrp_sec_link_check(&rx, &tx, far, 0), -ERANGE, "newer, of another one");
	/* Reordered across a wrap of the sequence number. */
	onrp_sec_rx_sync(&rx, 1001, 3);
	zassert_ok(onrp_sec_link_check(&rx, &tx, 1000, 4090));
	/* The next association: all of this one is behind or too far. */
	onrp_sec_tx_leap(&tx, &rx);
	zassert_equal(tx.hpc, 5001 + ONRP_SEC_HPC_STEP);
	onrp_sec_rx_sync(&rx, 9000, 0);
	onrp_sec_tx_leap(&tx, &rx);
	zassert_equal(tx.hpc, 9001 + ONRP_SEC_HPC_STEP);
	onrp_sec_rx_sync(&rx, 77, 0);
	zassert_equal(onrp_sec_link_check(&rx, &tx, 9000, 5), -ERANGE);
}

ZTEST_SUITE(mac_sec_ctr, NULL, NULL, NULL, NULL, NULL);
