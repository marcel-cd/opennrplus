// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Application data through DLC + CVG on the MAC (4.3c, onrp/net.h,
 * doc/stack/dlc.md): a PT and the sink FT exchange payloads both ways on
 * the application and the CoJP endpoint (numbered, duplicates removed);
 * longer ones in CVG segments, one per occurrence, for a mains and a
 * battery PT (the times are printed: doc/stack/dlc.md, "Timing"); the
 * limits. The DLC sending a PDU again: test_net_arq.c.
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/mac.h>
#include <onrp/net.h>

#include "scenario.h"

#define FT_ID   0x00000101U
#define PT_ID   0x00000201U
#define BACKEND 0xFFFFFFFEU
#define GOT_MAX 4

struct side {
	struct onrp_mac *mac;
	struct onrp_net net;
	int n;                 /* SDUs delivered */
	uint8_t data[GOT_MAX][ONRP_NET_SDU_MAX];
	struct onrp_net_rx rx[GOT_MAX];
	uint64_t at[GOT_MAX];
	int done, delivered;   /* our SDUs finished */
	struct onrp_net_tx last;
	uint64_t done_at;
};

static struct onrp_sim w;
static struct onrp_mac ft, pt;
static struct ind_log ft_log, pt_log;
static struct side fs, ps;

static const struct onrp_net_ep eps[] = {
	{ONRP_CVG_EP_APP},
	{ONRP_CVG_EP_COJP},
};

/* The indication: data up through the service, segments pumped. */
static void hook(struct ind_log *log, const struct onrp_mac_ind *ind)
{
	struct side *s = log->hook_user;
	struct onrp_net_rx rx;
	struct onrp_net_tx t;

	if (ind->type == ONRP_MAC_IND_DATA &&
	    onrp_net_on_mac_data(&s->net, s->mac, &ind->data, &rx) == 0 && s->n < GOT_MAX) {
		memcpy(s->data[s->n], rx.data, rx.len);
		s->rx[s->n] = rx;
		s->rx[s->n].data = s->data[s->n];
		s->at[s->n++] = onrp_sim_now(&w);
	}
	if (ind->type == ONRP_MAC_IND_DATA_TX && onrp_net_on_mac_tx(&s->net, s->mac, &ind->data_tx,
								      &t) == 1) {
		s->done++;
		s->delivered += t.delivered;
		s->last = t;
		s->done_at = onrp_sim_now(&w);
	}
}

static void world(uint64_t seed, bool battery)
{
	struct onrp_mac_cfg cfg = cfg_firmware(); /* MCS3, parts of 4 subslots */

	world_init(&w, seed, 0);
	/* The tests' battery policy with the gateway's length. */
	zassert_ok(onrp_mac_cfg_key_set(&cfg, "airtime.battery.length", ONRP_AIRTIME_LENGTH_DEFAULT));
	memset(&fs, 0, sizeof(fs));
	memset(&ps, 0, sizeof(ps));
	mac_node_keyed(&w, node_at(&w, 0, 0), &ft, ONRP_MAC_ROLE_FT, FT_ID, &cfg, &ft_log);
	onrp_sim_run_for(&w, MS(10));
	mac_attach(&w, node_at(&w, 10, 0), &pt, ONRP_MAC_ROLE_PT, PT_ID, &cfg, &pt_log);
	zassert_ok(onrp_mac_keys_set(&pt, test_cipher_key, test_integrity_key));
	zassert_ok(onrp_mac_power_constrained_set(&pt, battery));
	zassert_ok(onrp_mac_start(&pt));
	fs.mac = &ft;
	ps.mac = &pt;
	onrp_net_init(&fs.net, FT_ID, true, eps, ARRAY_SIZE(eps), NULL);
	onrp_net_init(&ps.net, PT_ID, false, eps, ARRAY_SIZE(eps), NULL);
	onrp_net_sn_seed(&fs.net, 4000);
	onrp_net_sn_seed(&ps.net, 4095);
	ft_log.hook = pt_log.hook = hook;
	ft_log.hook_user = &fs;
	pt_log.hook_user = &ps;
	until_link(&w, &pt, 8000);
}

static int up(uint16_t ep, const void *p, size_t len)
{
	return onrp_net_send(&ps.net, &pt, BACKEND, ep, p, len);
}

static int down(uint16_t ep, const void *p, size_t len)
{
	return onrp_net_send(&fs.net, &ft, PT_ID, ep, p, len);
}

ZTEST(net_data, test_both_ways)
{
	world(51, false);
	/* MCS3, 4 subslots: MAC SDU 199 up, 192 down; DLC 2 + routing 11 + CVG 6. */
	zassert_equal(onrp_net_send_one_max(&ps.net, &pt, BACKEND, ONRP_CVG_EP_APP), 180, "199-19");
	zassert_equal(onrp_net_send_one_max(&fs.net, &ft, PT_ID, ONRP_CVG_EP_APP), 173, "192-19");
	zassert_true(up(ONRP_CVG_EP_APP, "hello", 5) > 0);
	onrp_sim_run_for(&w, MS(2000));
	zassert_equal(ft_log.data_rx, 1);
	zassert_equal(ft_log.data[0].len, 24, "MAC SDU: DLC 2 + routing 11 + CVG 6 + 5");
	zassert_equal(fs.n, 1);
	zassert_equal(fs.rx[0].src, PT_ID);
	zassert_equal(fs.rx[0].ep, ONRP_CVG_EP_APP);
	zassert_equal(fs.rx[0].sn, 4095, "the seed");
	zassert_mem_equal(fs.rx[0].data, "hello", 5);
	zassert_equal(ps.delivered, 1);

	/* The same MAC SDU once more (as after a lost HARQ ACK): removed (6.2.5). */
	struct onrp_net_rx rx;

	zassert_equal(onrp_net_rx(&fs.net, PT_ID, ft_log.data[0].sdu, ft_log.data[0].len, 0, &rx),
		      -EALREADY);
	zassert_equal(fs.net.stats.dup, 1);

	/* 174 octets down: one more than one PDU holds, two segments. Up: the
	 * next number (across the wrap) and CoJP, a flow of its own. */
	static uint8_t msg[174];

	for (size_t i = 0; i < sizeof(msg); i++) {
		msg[i] = (uint8_t)(i * 7U);
	}
	zassert_true(down(ONRP_CVG_EP_APP, msg, sizeof(msg)) > 0);
	zassert_true(up(ONRP_CVG_EP_APP, "again", 5) > 0);
	zassert_true(up(ONRP_CVG_EP_COJP, "join", 4) > 0);
	onrp_sim_run_for(&w, MS(4000));
	zassert_equal(ps.n, 1);
	zassert_equal(ps.rx[0].src, BACKEND);
	zassert_equal(ps.rx[0].peer, FT_ID);
	zassert_equal(ps.rx[0].sn, 4000);
	zassert_equal(ps.rx[0].segs, 2);
	zassert_equal(ps.rx[0].len, sizeof(msg));
	zassert_mem_equal(ps.rx[0].data, msg, sizeof(msg));
	zassert_equal(fs.n, 3);
	zassert_equal(fs.rx[1].sn, 0, "one higher, across the wrap");
	zassert_mem_equal(fs.rx[1].data, "again", 5);
	zassert_equal(fs.rx[2].ep, ONRP_CVG_EP_COJP);
	zassert_equal(fs.rx[2].sn, 4095, "the CoJP flow starts at the seed too");
	zassert_true(fs.rx[2].route.has_delay);
	zassert_equal(fs.rx[2].route.hop_count, 1);
	zassert_equal(fs.rx[2].route.qos, ONRP_DLC_QOS_SIGNALLING);
	zassert_mem_equal(fs.rx[2].data, "join", 4);
	zassert_equal(fs.delivered, 1);
	zassert_equal(fs.last.segs, 2);
	zassert_equal(ps.net.stats.out, 3);
	zassert_equal(fs.net.stats.pdu_out, 2);
	zassert_equal(fs.net.stats.retx + ps.net.stats.retx, 0);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

/* 250 octets one way (up: PT to the backend), on its own; the time in ms
 * from the send to the delivery of the reassembled SDU. */
static uint32_t long_sdu(bool battery, bool up_dir)
{
	uint8_t msg[250];
	uint64_t t0;
	struct side *rx_side = up_dir ? &fs : &ps;
	struct side *tx_side = up_dir ? &ps : &fs;

	for (size_t i = 0; i < sizeof(msg); i++) {
		msg[i] = (uint8_t)(0xA0 + i);
	}
	world(battery ? 54 : 53, battery);
	t0 = onrp_sim_now(&w);
	zassert_true((up_dir ? up : down)(ONRP_CVG_EP_APP, msg, sizeof(msg)) > 0);
	onrp_sim_run_for(&w, MS(battery ? 90000 : 30000));
	zassert_equal(rx_side->n, 1, "delivered %d", rx_side->n);
	zassert_equal(rx_side->rx[0].len, sizeof(msg));
	zassert_mem_equal(rx_side->data[0], msg, sizeof(msg));
	/* MCS3, 4 subslots: 180 + 70 up (199-octet PDUs), 173 + 77 down (192). */
	zassert_equal(rx_side->rx[0].segs, 2);
	zassert_equal(tx_side->delivered, 1);
	zassert_equal(rx_side->net.stats.discarded, 0);

	uint32_t ms = (uint32_t)((rx_side->at[0] - t0) / ONRP_PHY_TICKS_PER_MS);

	TC_PRINT("%s PT, 250 octets %s: %u ms (%u segments)\n", battery ? "battery" : "mains",
		 up_dir ? "up" : "down", ms, rx_side->rx[0].segs);
	return ms;
}

ZTEST(net_data, test_long_sdu)
{
	/* Up: one segment per occurrence (mains every second, battery every
	 * 2.5 s). Down: the next TB only after the PT's feedback, which comes
	 * in its next uplink; the answer to that uplink was sealed before it,
	 * so the TB waits for the next listen occurrence: every 2nd
	 * occurrence (mains, 2 s), every 4th (battery, 10 s). */
	uint32_t up_m = long_sdu(false, true), down_m = long_sdu(false, false);
	uint32_t up_b = long_sdu(true, true), down_b = long_sdu(true, false);

	zassert_true(up_m <= 6000 && down_m <= 15000, "mains %u / %u", up_m, down_m);
	zassert_true(up_b <= 15000 && down_b <= 75000, "battery %u / %u", up_b, down_b);
}

ZTEST(net_data, test_limits_refused)
{
	uint8_t big[ONRP_NET_SDU_MAX + 1];

	memset(big, 'x', sizeof(big));
	world(52, false);
	/* Past the reassembly buffer: refused before the MAC, counted. */
	zassert_equal(onrp_net_payload_max(&ps.net, BACKEND, ONRP_CVG_EP_APP), ONRP_NET_SDU_MAX);
	zassert_equal(up(ONRP_CVG_EP_APP, big, sizeof(big)), -EMSGSIZE);
	zassert_equal(down(ONRP_CVG_EP_APP, big, sizeof(big)), -EMSGSIZE);
	zassert_equal(ps.net.stats.too_long, 1);
	/* The TX buffers: ONRP_NET_TX_BUFS SDUs waiting at most. */
	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		zassert_true(up(ONRP_CVG_EP_APP, big, 30) > 0);
	}
	zassert_equal(up(ONRP_CVG_EP_APP, big, 30), -ENOBUFS);
	/* A PT sends only to the backend; the sink not to itself. */
	zassert_equal(onrp_net_send(&ps.net, &pt, FT_ID, ONRP_CVG_EP_APP, big, 1), -EINVAL);
	zassert_equal(onrp_net_send(&fs.net, &ft, BACKEND, ONRP_CVG_EP_APP, big, 1), -EINVAL);
	/* No such child: the MAC says so. */
	zassert_equal(onrp_net_send(&fs.net, &ft, 0x0BADBEEF, ONRP_CVG_EP_APP, big, 1), -EAGAIN);
	onrp_sim_run_for(&w, MS(12000));
	zassert_equal(fs.n, GOT_MAX, "all four");
	zassert_equal(ps.delivered, (int)ONRP_NET_TX_BUFS);
}

ZTEST_SUITE(net_data, NULL, NULL, NULL, NULL, NULL);
