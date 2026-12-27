// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A data PDU without MAC security on a secured link (rule S1; TS 103 636-4
 * 5.9.1): a stranger without the network's keys sends one in the child's
 * name into the child's uplink slot, and one in the parent's name into the
 * child's downlink part — with the DATA MAC PDU header and an SDU, and
 * with the Unicast header, an Association Release and an SDU. Such a PDU
 * changes nothing: nothing is delivered, nobody is released, the receive
 * counter of the link stays where it was and the transmit counter is not
 * set by it; the error is counted. The honest PDUs after it go through on
 * the association the two have.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/mac.h>
#include <onrp/mac/codes.h>

#include "../../../src/mac/core/data_priv.h"
#include "scenario.h"

#define FT_ID 0x101U
#define PT_ID 0x201U

static struct onrp_sim w;
static struct onrp_mac ft, pt;
static struct ind_log ft_log, pt_log;
static struct onrp_phy *bad;
static struct rec heard;
static int ftn, ptn;

static void world(uint64_t seed)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();

	cfg.keepalive.ul_period_s = 90; /* the child is silent between the test's sends */
	world_init(&w, seed, 0);
	ftn = node_at(&w, 0, 0);
	mac_node_keyed(&w, ftn, &ft, ONRP_MAC_ROLE_FT, FT_ID, &cfg, &ft_log);
	onrp_sim_run_for(&w, MS(10));
	ptn = node_at(&w, 10, 0);
	mac_node_keyed(&w, ptn, &pt, ONRP_MAC_ROLE_PT, PT_ID, &cfg, &pt_log);
	bad = raw_radio(&w, node_at(&w, 5, 5), &heard);
	until_link(&w, &pt, 9000);
	onrp_sim_run_for(&w, MS(1500));
}

static uint16_t short_of(int node)
{
	return onrp_phy_short_id(onrp_sim_phy(&w, node));
}

/* The stranger's PDU, filling the link's part as the honest ones do: the
 * DATA header, or the Unicast header with an Association Release; the
 * sequence number the receiver would see next. */
static uint16_t plain_pdu(bool up, bool unicast, uint8_t *buf, size_t cap)
{
	const struct onrp_mac_hdr h = {
		.sec = ONRP_MAC_SEC_NONE,
		.type = unicast ? ONRP_MAC_HDR_UNICAST : ONRP_MAC_HDR_DATA,
		.sn = up ? pt.pt->as.tx.next_sn : ft.ft->child[0].tx.next_sn,
		.rx_addr = up ? FT_ID : PT_ID,
		.tx_addr = up ? PT_ID : FT_ID,
	};
	const struct onrp_mac_ie_val rel = {
		.type = ONRP_MAC_IE_ASSOC_RELEASE,
		.assoc_rel = {.cause = ONRP_MAC_RELEASE_TERMINATION},
	};
	struct onrp_mac_pdu_builder b;

	zassert_ok(onrp_mac_pdu_begin(&b, buf, cap, &h));
	if (unicast) {
		zassert_ok(onrp_mac_pdu_add(&b, &rel));
	}
	zassert_ok(onrp_mac_pdu_add_sdu(&b, ONRP_MAC_IE_UP_FLOW1, (const uint8_t *)"evil", 4));
	zassert_true(mac_tb_fill_to(&b, 1, 0, ft.ft->child[0].alloc.part) >= 0);
	return (uint16_t)onrp_mac_pdu_len(&b);
}

/* The PDU in the child's next slot: up in the child's name, else in the
 * parent's name in the downlink part. */
static void into_slot(const uint8_t *pdu, uint16_t len, bool up)
{
	struct onrp_mac_child_info c;
	uint64_t t;

	zassert_ok(onrp_mac_child_get(&ft, 0, &c));
	t = c.alloc.next_time;
	if (!up) {
		t += (uint64_t)(c.alloc.dl_start - c.alloc.ul_start) * ONRP_PHY_SUBSLOT_TICKS;
	}
	while (t < onrp_sim_now(&w) + MS(3)) {
		t += (uint64_t)c.alloc.repeat * ONRP_PHY_FRAME_TICKS;
	}
	zassert_ok(onrp_phy_short_id_set(bad, short_of(up ? ptn : ftn)));

	const struct onrp_phy_tx tx = {
		.start_time = t,
		.handle = 77,
		.receiver_id = short_of(up ? ftn : ptn),
		.mcs = 1,
		.tx_power = onrp_phy_tx_power_code(10),
		.hdr = up ? ONRP_PHY_HDR_T2_HARQ : ONRP_PHY_HDR_T2_NO_HARQ,
		.harq = {.process = 0, .ndi = 1, .rv = 0},
		.data = pdu,
		.len = len,
	};

	zassert_ok(onrp_phy_tx(bad, &tx));
	onrp_sim_run_until(&w, t + MS(30));
}

/* Reports up and messages down, one every 2 s: all of them arrive. */
static void goes_on(void)
{
	int up0 = ft_log.data_rx, ok0 = pt_log.data_ok, down0 = pt_log.data_rx;

	for (int i = 0; i < 10; i++) {
		zassert_true(onrp_mac_data_send(&pt, 0, (const uint8_t *)"x1", 2) > 0);
		zassert_true(onrp_mac_data_send(&ft, PT_ID, (const uint8_t *)"d1", 2) > 0);
		onrp_sim_run_for(&w, MS(2000));
	}
	zassert_equal(pt_log.data_ok - ok0, 10, "%d reports told delivered", pt_log.data_ok - ok0);
	zassert_equal(ft_log.data_rx - up0, 10, "%d reports arrived", ft_log.data_rx - up0);
	zassert_equal(pt_log.data_rx - down0, 10, "%d messages down", pt_log.data_rx - down0);
	zassert_equal(pt_log.assoc[ONRP_MAC_ASSOC_ACCEPTED], 1, "associated again");
	zassert_equal(ft_log.assoc[ONRP_MAC_ASSOC_RELEASED] + ft_log.assoc[ONRP_MAC_ASSOC_LOST], 0);
	zassert_equal(pt_log.assoc[ONRP_MAC_ASSOC_RELEASED] + pt_log.assoc[ONRP_MAC_ASSOC_LOST], 0);
	zassert_equal(pt.pt->as.state, ONRP_MAC_ASSOC_DONE);
	zassert_true(pt.pt->d.link, "the link's HPC is set up");
	zassert_equal(ft.ft->child[0].sec, ONRP_MAC_LINK_HPC);
}

static void run(bool up, bool unicast, uint64_t seed)
{
	const struct onrp_mac *victim = up ? &ft : &pt;
	const struct ind_log *log = up ? &ft_log : &pt_log;
	const struct onrp_sec_rx_ctr *rx;
	const struct onrp_sec_tx_ctr *tx;
	struct onrp_sec_rx_ctr rx0;
	uint8_t pdu[ONRP_MAC_TB_MAX];
	uint32_t errs, tx_hpc;
	int got;

	world(seed);
	rx = up ? &ft.ft->child[0].d.rx : &pt.pt->d.rx;
	tx = up ? &ft.ft->child[0].tx : &pt.pt->as.tx;
	for (int i = 0; i < 3; i++) {
		rx0 = *rx;
		tx_hpc = tx->hpc;
		errs = onrp_mac_stats(victim)->sec_err;
		got = log->data_rx;
		into_slot(pdu, plain_pdu(up, unicast, pdu, sizeof(pdu)), up);
		zassert_equal(onrp_mac_stats(victim)->sec_err, errs + 1U, "PDU %d: not counted", i);
		zassert_equal(log->data_rx, got, "PDU %d: delivered", i);
		zassert_true(rx->hpc == rx0.hpc && rx->psn == rx0.psn && rx->window == rx0.window &&
				     rx->state == rx0.state,
			     "PDU %d: the receive counter moved", i);
		zassert_equal(tx->hpc, tx_hpc, "PDU %d: the transmit HPC moved", i);
		zassert_true(ft.ft->child[0].used && ft.ft->child[0].long_id == PT_ID);
		zassert_equal(pt.pt->as.state, ONRP_MAC_ASSOC_DONE, "PDU %d: released", i);
		onrp_sim_run_for(&w, MS(3000));
	}
	zassert_equal(onrp_mac_stats(victim)->data.rx, (uint32_t)log->data_rx);
	goes_on();
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST(plain_data, test_in_the_childs_name)
{
	run(true, false, 91);
}

ZTEST(plain_data, test_in_the_childs_name_a_release)
{
	run(true, true, 92);
}

ZTEST(plain_data, test_in_the_parents_name)
{
	run(false, false, 93);
}

ZTEST(plain_data, test_in_the_parents_name_a_release)
{
	run(false, true, 94);
}

ZTEST_SUITE(plain_data, NULL, NULL, NULL, NULL, NULL);
