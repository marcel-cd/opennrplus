// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * DLC service type 2 on the MAC (4.3c, net_mac.c; TS 103 636-5 5.2.6,
 * 5.2.7.2): a DLC PDU the MAC gave up (HARQ, harq.max_retx) is sent
 * again with its sequence number until dlc.tx_discard_ms is over; the
 * receiver takes the SDU once (6.2.5); an SDU whose association ended is
 * not sent again.
 *
 * The link is cut by the path loss; loss.max_missed is raised so that
 * the PT keeps its association while it gets no answers. (An FT hears no
 * feedback at all from a child it cannot hear, so its TB waits for the
 * child's next uplink; its DLC is driven here by a failed indication.)
 */

#include <string.h>

#include <zephyr/ztest.h>

#include <onrp/mac.h>
#include <onrp/net.h>

#include "scenario.h"

#define FT_ID   0x00000101U
#define PT_ID   0x00000201U
#define BACKEND 0xFFFFFFFEU

struct side {
	struct onrp_mac *mac;
	struct onrp_net net;
	int n, done;
	char text[32];
	struct onrp_net_tx last;
};

static struct onrp_sim w;
static struct onrp_mac ft, pt;
static struct ind_log ft_log, pt_log;
static struct side fs, ps;
static int16_t loss;

static const struct onrp_net_ep eps[] = {{ONRP_CVG_EP_APP}};

static void hook(struct ind_log *log, const struct onrp_mac_ind *ind)
{
	struct side *s = log->hook_user;
	struct onrp_net_rx rx;
	struct onrp_net_tx t;

	if (ind->type == ONRP_MAC_IND_DATA &&
	    onrp_net_on_mac_data(&s->net, s->mac, &ind->data, &rx) == 0) {
		memcpy(s->text, rx.data, MIN(rx.len, sizeof(s->text) - 1U));
		s->n++;
	}
	if (ind->type == ONRP_MAC_IND_DATA_TX &&
	    onrp_net_on_mac_tx(&s->net, s->mac, &ind->data_tx, &t) == 1) {
		s->done++;
		s->last = t;
	}
	if (ind->type == ONRP_MAC_IND_ASSOC && ind->assoc.event == ONRP_MAC_ASSOC_ACCEPTED &&
	    s->mac->role == ONRP_MAC_ROLE_PT) {
		onrp_net_on_mac_assoc(&s->net, s->mac); /* what waited for it */
	}
}

/* keep: the MAC gives a TB up after 2 transmissions and keeps the
 * association while nothing is answered; else the defaults (the link is
 * lost after loss.max_missed occurrences, before the TB is given up). */
static void world(uint64_t seed, uint32_t tx_discard_ms, bool keep)
{
	struct onrp_mac_cfg cfg = cfg_on_carrier();
	struct onrp_net_cfg nc;

	test_fixed.mcs = 3; /* the firmware's MCS (4.10) */
	if (keep) {
		cfg.harq.max_retx = 1;
		cfg.loss.max_missed = 60;
	}
	onrp_net_cfg_defaults(&nc);
	nc.tx_discard_ms = tx_discard_ms;
	world_init(&w, seed, 0);
	memset(&fs, 0, sizeof(fs));
	memset(&ps, 0, sizeof(ps));
	mac_node_keyed(&w, node_at(&w, 0, 0), &ft, ONRP_MAC_ROLE_FT, FT_ID, &cfg, &ft_log);
	onrp_sim_run_for(&w, MS(10));
	mac_attach(&w, node_at(&w, 10, 0), &pt, ONRP_MAC_ROLE_PT, PT_ID, &cfg, &pt_log);
	zassert_ok(onrp_mac_keys_set(&pt, test_cipher_key, test_integrity_key));
	zassert_ok(onrp_mac_start(&pt));
	fs.mac = &ft;
	ps.mac = &pt;
	onrp_net_init(&fs.net, FT_ID, true, eps, ARRAY_SIZE(eps), &nc);
	onrp_net_init(&ps.net, PT_ID, false, eps, ARRAY_SIZE(eps), &nc);
	ft_log.hook = pt_log.hook = hook;
	ft_log.hook_user = &fs;
	pt_log.hook_user = &ps;
	until_link(&w, &pt, 8000);
	loss = onrp_sim_link_loss(&w, 0, 1);
}

static void cut(bool on)
{
	onrp_sim_link_loss_set(&w, 0, 1, on ? ONRP_SIM_LOSS_BLOCKED : loss);
}

ZTEST(net_arq, test_sent_again_until_delivered)
{
	world(61, 60000, true);
	cut(true);
	zassert_true(onrp_net_send(&ps.net, &pt, BACKEND, ONRP_CVG_EP_APP, "again", 5) > 0);
	/* A mains PT: an occurrence a second, 2 transmissions per TB. */
	onrp_sim_run_for(&w, MS(7000));
	zassert_true(pt.stats.data.failed >= 2, "TBs given up: %u", pt.stats.data.failed);
	zassert_true(ps.net.stats.retx >= 2, "DLC PDUs again: %u", ps.net.stats.retx);
	zassert_equal(ps.net.stats.pdu_out, 1, "one DLC SDU, the same sequence number");
	zassert_equal(ps.done, 0, "still on its way");
	zassert_equal(fs.n, 0);
	cut(false);
	onrp_sim_run_for(&w, MS(4000));
	zassert_equal(fs.n, 1);
	zassert_str_equal(fs.text, "again");
	zassert_equal(ps.done, 1);
	zassert_true(ps.last.delivered);
	zassert_false(ps.last.expired);
	zassert_true(ps.last.retx >= 2);
	zassert_equal(ps.last.segs, 1);
	zassert_equal(ps.net.stats.out, 1);
	zassert_equal(ps.net.stats.lost, 0);
	zassert_equal(pt.state, ONRP_MAC_STATE_SYNCED);
	zassert_equal(onrp_sim_overflows(&w), 0);
}

ZTEST(net_arq, test_downlink_again_taken_once)
{
	struct onrp_net_tx t;

	world(62, 60000, true);
	zassert_true(onrp_net_send(&fs.net, &ft, PT_ID, ONRP_CVG_EP_APP, "down", 4) > 0);
	/* As if the MAC had given the PDU up (it is still on its way there):
	 * the DLC hands it over again, the PT gets both. */
	const struct onrp_mac_data_tx failed = {
		.peer_long_id = PT_ID, .handle = fs.net.tx[0].mac_handle, .delivered = false,
	};

	zassert_equal(onrp_net_on_mac_tx(&fs.net, &ft, &failed, &t), 0, "not finished");
	zassert_equal(fs.net.stats.retx, 1);
	zassert_equal(fs.net.stats.pdu_out, 1);
	onrp_sim_run_for(&w, MS(8000));
	zassert_equal(ps.n, 1, "once, however often it was sent (6.2.5)");
	zassert_str_equal(ps.text, "down");
	zassert_equal(ps.net.stats.dup, 1);
	zassert_equal(fs.done, 1);
	zassert_true(fs.last.delivered);
	zassert_equal(fs.last.retx, 1);
}

ZTEST(net_arq, test_lifetime_over)
{
	world(63, 3000, true);
	cut(true);
	zassert_true(onrp_net_send(&ps.net, &pt, BACKEND, ONRP_CVG_EP_APP, "late", 4) > 0);
	onrp_sim_run_for(&w, MS(8000));
	/* 5.2.7.2: 3 s after the DLC SDU was formed it is not sent again. */
	zassert_equal(ps.done, 1);
	zassert_false(ps.last.delivered);
	zassert_true(ps.last.expired);
	zassert_equal(ps.net.stats.expired, 1);
	zassert_equal(ps.net.stats.lost, 1);
	cut(false);
	onrp_sim_run_for(&w, MS(4000));
	zassert_equal(fs.n, 0, "it is gone");
	/* The link itself is fine again. */
	zassert_true(onrp_net_send(&ps.net, &pt, BACKEND, ONRP_CVG_EP_APP, "next", 4) > 0);
	onrp_sim_run_for(&w, MS(3000));
	zassert_equal(fs.n, 1);
	zassert_str_equal(fs.text, "next");
}

/* Back after a blocked minute: a search and an association. */
static void until_back(void)
{
	for (int s = 0; s < 90 && !(pt.state == ONRP_MAC_STATE_SYNCED &&
				    pt.pt.as.state == ONRP_MAC_ASSOC_DONE); s++) {
		onrp_sim_run_for(&w, MS(1000));
	}
	onrp_sim_run_for(&w, MS(3000));
}

ZTEST(net_arq, test_kept_for_the_next_association)
{
	world(64, 60000, false);
	cut(true);
	zassert_true(onrp_net_send(&ps.net, &pt, BACKEND, ONRP_CVG_EP_APP, "kept", 4) > 0);
	/* loss.max_missed occurrences without an answer: the PT gives the
	 * link up, the MAC's buffers go with the association (-4 5.8.6); the
	 * DLC SDU waits for the next one, within its lifetime (-5 5.2.6,
	 * 5.2.7.2; 4.5c-2: a router that moves keeps what it queued). */
	onrp_sim_run_for(&w, MS(8000));
	zassert_equal(ps.done, 0, "kept");
	zassert_equal(ps.net.stats.lost, 0);
	zassert_equal(pt.stats.data.failed, 0);
	cut(false);
	until_back();
	zassert_equal(fs.n, 1, "sent over the next association");
	zassert_str_equal(fs.text, "kept");
	zassert_equal(ps.done, 1);
	zassert_true(ps.last.delivered);
}

ZTEST(net_arq, test_kept_no_longer_than_its_lifetime)
{
	world(65, 3000, false);
	cut(true);
	zassert_true(onrp_net_send(&ps.net, &pt, BACKEND, ONRP_CVG_EP_APP, "old", 3) > 0);
	onrp_sim_run_for(&w, MS(8000));
	cut(false);
	until_back();
	/* 5.2.7.2: 3 s after the DLC SDU was formed it is not sent again. */
	zassert_equal(fs.n, 0, "not sent after its lifetime");
	zassert_equal(ps.net.stats.expired, 1);
	zassert_equal(ps.net.stats.lost, 1);
	for (unsigned int i = 0; i < ONRP_NET_TX_BUFS; i++) {
		zassert_false(ps.net.tx[i].used);
	}
}

ZTEST_SUITE(net_arq, NULL, NULL, NULL, NULL, NULL);
