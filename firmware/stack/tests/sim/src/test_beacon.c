// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The FT's beacons (TS 103 636-4 5.2, 5.8.2, 6.4.2.2, 6.4.2.3;
 * doc/stack/mac.org frame map): a Cluster Beacon at slot 0 every cluster
 * period, a Network Beacon halfway between two, the periods from the
 * configuration and a new period applied at runtime (C2); the octets on
 * air against the spec layout, decoded back with the codec and by the PT.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/mac.h>

#include "scenario.h"

#define FT_ID 0x00000101U
#define PT_ID 0x00000201U

static struct onrp_sim w;
static struct onrp_mac ft, pt;
static struct ind_log ft_log, pt_log;
static struct rec rr;

/* A raw radio at 10 m listening on TEST_CARRIER for `ms`. */
static void listener(uint32_t ms)
{
	struct onrp_phy *p = raw_radio(&w, node_at(&w, 10, 0), &rr);
	const struct onrp_phy_rx rx = {
		.start_time = MS(1), .handle = 1, .duration = (uint32_t)MS(ms),
		.carrier = TEST_CARRIER, .mode = ONRP_PHY_RX_CONTINUOUS,
	};

	zassert_ok(onrp_phy_rx(p, &rx));
}

ZTEST(mac_beacon, test_schedule)
{
	static const struct {
		uint8_t kind;
		uint32_t frame;
	} want[] = {
		{ONRP_MAC_BEACON_CLUSTER, 0},   {ONRP_MAC_BEACON_NETWORK, 100},
		{ONRP_MAC_BEACON_CLUSTER, 200}, {ONRP_MAC_BEACON_CLUSTER, 400},
		{ONRP_MAC_BEACON_NETWORK, 500}, {ONRP_MAC_BEACON_CLUSTER, 600},
		{ONRP_MAC_BEACON_CLUSTER, 800},
	};
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_mac_status st;

	world_init(&w, 1, 0);
	mac_node(&w, node_at(&w, 0, 0), &ft, ONRP_MAC_ROLE_FT, FT_ID, &cfg, &ft_log);
	listener(9000);
	onrp_sim_run_for(&w, MS(9000));
	zassert_ok(onrp_mac_status_get(&ft, &st));

	/* Cluster period 200 frames (2 s), network period 400 (4 s), the
	 * Network Beacon halfway between two Cluster Beacons. */
	zassert_equal(ft_log.tx_done, ARRAY_SIZE(want), "sent %d", ft_log.tx_done);
	for (size_t i = 0; i < ARRAY_SIZE(want); i++) {
		const struct onrp_mac_tx_done *t = &ft_log.tx[i];
		const struct onrp_phy_evt *e = rec_nth(&rr, ONRP_PHY_EVT_RX, (int)i);

		zassert_equal(t->kind, want[i].kind, "beacon %u", (unsigned int)i);
		zassert_equal(t->frame, want[i].frame, "beacon %u", (unsigned int)i);
		zassert_equal(t->result, ONRP_PHY_OK);
		/* At slot 0: the packet starts with its frame (cl. 6.4.2.3). */
		zassert_equal(t->start_time, st.frame0 + (uint64_t)t->frame * ONRP_PHY_FRAME_TICKS);
		zassert_not_null(e);
		zassert_equal(e->rx.stf_time, t->start_time);
		zassert_equal(e->rx.plcf.type, ONRP_PHY_PLCF_TYPE_1, "beacons: type 1 (5.2.3)");
		/* Network Beacon 41 octets, Cluster Beacon 46 at MCS1: 3
		 * subslots each, padded to their transport block (5.6), 69
		 * octets on air. */
		zassert_equal(e->rx.len, 69);
		zassert_equal(e->rx.plcf.subslots, 3);
	}
}

ZTEST(mac_beacon, test_period_change_at_runtime)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();

	cfg.beacon.cluster_period_ms = 100;
	world_init(&w, 5, 0);
	mac_node(&w, node_at(&w, 10, 0), &pt, ONRP_MAC_ROLE_PT, PT_ID, &cfg, &pt_log);
	mac_node(&w, node_at(&w, 0, 0), &ft, ONRP_MAC_ROLE_FT, FT_ID, &cfg, &ft_log);
	onrp_sim_run_for(&w, MS(1000));
	zassert_equal(pt_log.locked, 1);

	int before = ft_log.tx_done;

	/* C2: a new configuration applies without a restart. */
	cfg.version = 2;
	cfg.beacon.cluster_period_ms = 500;
	zassert_ok(onrp_mac_config_set(&ft, &cfg));
	cfg.beacon.cluster_period_ms = 777;
	zassert_equal(onrp_mac_config_set(&ft, &cfg), -EINVAL);
	onrp_sim_run_for(&w, MS(3000));

	/* The last Cluster Beacon (frame 90) promised frame 100; from there
	 * every 50 frames: 100, 150, … 350. */
	uint32_t f = 100;
	int cbs = 0;

	for (int i = before; i < ft_log.tx_done; i++) {
		if (ft_log.tx[i].kind != ONRP_MAC_BEACON_CLUSTER) {
			continue;
		}
		zassert_equal(ft_log.tx[i].frame, f, "Cluster Beacon %d", cbs);
		f += 50;
		cbs++;
	}
	zassert_equal(cbs, 6);
	/* The PT followed: the new period field, no beacon missed. */
	zassert_equal(pt_log.lost, 0);
	zassert_equal(onrp_mac_stats(&pt)->missed, 0);
	zassert_equal(pt_log.beacon[pt_log.beacons - 1].cb_period, ONRP_MAC_CB_PERIOD_500MS);
}

/* Octets of the default beacons (MCS1, sim radio: MCS max 4, D = 2),
 * from the layouts of TS 103 636-4 6.3.2-6.3.4, 6.4.2.2/3, 6.4.3.x; the
 * 4 nonce octets (random) are taken from what was received. */
static const uint8_t cb_frame0[] = {
	0x01,                         /* MAC header type: v00, sec 00, Beacon 0001 */
	0x00, 0xDE, 0xCE,             /* Beacon header: Network ID 24 MSB */
	0x00, 0x00, 0x01, 0x01,       /* Transmitter Address (FT Long RD ID) */
	0x49, 0x04,                   /* mux: Ext 01, Cluster Beacon, 4 octets */
	0x00,                         /* SFN 0 */
	0x00,                         /* no TX power, FO, Next Channel, TimeToNext */
	0x66,                         /* NB period 4000 ms (6), CB period 2000 ms (6) */
	0x35,                         /* countToTrigger 4x (3), RelQ 3 dB (1), MinQ 3 dB (1) */
	0x53, 0x08,                   /* mux: Ext 01, Random Access Resource IE, 8 */
	0x0C,                         /* Repeat 01 (frames), SFN 1, no channels */
	0x08,                         /* start subslot 8: block 1 (frame map, pitch 8) */
	0x82,                         /* length 2 slots */
	0x91,                         /* MAX len 2 slots, CWmin_sig 1 */
	0x19,                         /* DECT_Delay 0, response window 3, CWmax_sig 1 */
	0x0A, 0xFF,                   /* repetition 10 frames, validity permanent */
	0x01,                         /* from SFN 1: the door's phase, drawn from the
				       * FT's Long RD ID (rule N1) */
	0xE2, 0xE4,                   /* RD capability short: MCS +3, CB_MC, D 2, no DWA */
	0x5D, 0x04, 0, 0, 0, 0,       /* Access Token IE: Beacon Nonce */
	0x51, 0x06,                   /* Route Info IE */
	0x00, 0x00, 0x01, 0x01, 0x00, /* sink = FT, cost 0 */
	0x00,                         /* app seq: 0 in every beacon (rule C1) */
	0x58, 0x05,                   /* Load Info IE (rule A1) */
	0x04, 0x00,                   /* RD PT load present; traffic not measured */
	0x20, 0x00, 0x00,             /* 32 allowed; none in FT mode, none in PT mode */
	/* No Source Routing IE (rule D1). */
};

static const uint8_t nb_frame100[] = {
	0x01, 0x00, 0xDE, 0xCE, 0x00, 0x00, 0x01, 0x01,
	0x48, 0x08,                   /* mux: Ext 01, Network Beacon, 8 octets */
	0x00,                         /* no TX power / Power const / Current, 0 extra channels */
	0x66,                         /* periods */
	0x06, 0x8D,                   /* Next Cluster Channel 1677 */
	0x00, 0x0F, 0x42, 0x40,       /* Time to next: 1 000 000 µs (100 frames) */
	0xE2, 0xE4,
	0x5D, 0x04, 0, 0, 0, 0,
	0x51, 0x06, 0x00, 0x00, 0x01, 0x01, 0x00, 0x00,
	0x58, 0x05, 0x04, 0x00, 0x20, 0x00, 0x00, /* Load Info IE, as in the Cluster Beacon */
};

static uint32_t be32(const uint8_t *p)
{
	return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
}

/* want, then a Padding IE up to the transport block (6.4.3.8: MAC_Ext
 * 01, type 000000, its length, zeros): the block is what arrives. */
static void expect_octets(const struct onrp_phy_evt *e, const uint8_t *want, size_t len,
			  size_t nonce_at)
{
	uint8_t x[ONRP_MAC_TB_MAX] = {0};
	int tb;

	zassert_not_null(e);
	tb = onrp_phy_tbs_bytes(e->rx.plcf.mcs, e->rx.plcf.subslots);
	zassert_equal(e->rx.len, tb);
	zassert_true(tb >= (int)len + 3 && tb <= (int)sizeof(x));
	memcpy(x, want, len);
	x[len] = 0x40;
	x[len + 1] = (uint8_t)(tb - (int)len - 2);
	memcpy(&x[nonce_at], &e->rx.data[nonce_at], 4);
	zassert_mem_equal(e->rx.data, x, (size_t)tb);
}

ZTEST(mac_beacon, test_octets_on_air)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_mac_hdr h;
	struct onrp_mac_ie_iter it;
	struct onrp_mac_ie ie;
	struct onrp_mac_ie_val v[7];

	world_init(&w, 1, 0);
	mac_node(&w, node_at(&w, 0, 0), &ft, ONRP_MAC_ROLE_FT, FT_ID, &cfg, &ft_log);
	mac_node(&w, node_at(&w, 5, 0), &pt, ONRP_MAC_ROLE_PT, PT_ID, &cfg, &pt_log);
	listener(1500);
	onrp_sim_run_for(&w, MS(1500));

	const struct onrp_phy_evt *cb = rec_nth(&rr, ONRP_PHY_EVT_RX, 0);
	const struct onrp_phy_evt *nb = rec_nth(&rr, ONRP_PHY_EVT_RX, 1);

	expect_octets(cb, cb_frame0, sizeof(cb_frame0), 28);
	expect_octets(nb, nb_frame100, sizeof(nb_frame100), 22);
	zassert_not_equal(be32(&cb->rx.data[28]), be32(&nb->rx.data[22]), "nonce per beacon");

	/* The codec reads back what the layout says. */
	zassert_equal(onrp_mac_pdu_parse(cb->rx.data, cb->rx.len, &h, &it), ONRP_MAC_HDR_LEN_BEACON);
	for (int i = 0; i < 6; i++) {
		zassert_equal(onrp_mac_ie_next(&it, &ie), 1);
		zassert_ok(onrp_mac_ie_parse(&ie, &v[i]));
	}
	zassert_equal(onrp_mac_ie_next(&it, &ie), 0, "no Source Routing IE (rule D1)");
	zassert_equal(v[0].type, ONRP_MAC_IE_CLUSTER_BEACON);
	zassert_equal(v[0].cb.cb_period, ONRP_MAC_CB_PERIOD_2000MS);
	zassert_equal(v[1].type, ONRP_MAC_IE_RACH);
	zassert_equal(v[1].rach.res.start_subslot, 8);
	zassert_equal(v[1].rach.repetition, 10);
	zassert_equal(v[2].type, ONRP_MAC_IE_RD_CAP_SHORT);
	zassert_true(v[2].rd_cap_short.cb_mc);
	zassert_equal(v[3].type, ONRP_MAC_IE_ACCESS_TOKEN);
	zassert_equal(v[3].access_token.nonce, be32(&cb->rx.data[28]));
	zassert_equal(v[4].type, ONRP_MAC_IE_ROUTE_INFO);
	zassert_equal(v[4].route_info.sink_addr, FT_ID);
	zassert_equal(v[4].route_info.app_seq, 0);
	zassert_equal(v[5].type, ONRP_MAC_IE_LOAD_INFO);
	zassert_equal(v[5].load_info.max_assoc, cfg.assoc.max_children);
	/* And the PT's decoder (first beacons it heard: CB 0, NB 100). */
	zassert_true(pt_log.beacons >= 2);
	zassert_equal(pt_log.beacon[0].kind, ONRP_MAC_BEACON_CLUSTER);
	zassert_equal(pt_log.beacon[0].nonce, v[3].access_token.nonce);
	zassert_equal(pt_log.beacon[0].route_cost, 0);
	zassert_equal(pt_log.beacon[0].sink, FT_ID);
	zassert_equal(pt_log.beacon[1].kind, ONRP_MAC_BEACON_NETWORK);
	zassert_equal(pt_log.beacon[1].time_to_next_us, 1000000);
	zassert_equal(pt_log.beacon[1].next_channel, TEST_CARRIER);
}

ZTEST_SUITE(mac_beacon, NULL, NULL, NULL, NULL, NULL);
