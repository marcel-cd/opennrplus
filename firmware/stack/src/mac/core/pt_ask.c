// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: "route for me" (rule E1; doc/stack/mesh.org
 * section 1, case 2: an ask that names nobody).
 *
 *  - Without a parent: after a search pass that found no FT of its
 *    network — or at once, when a parent had no room for it (pt_lost.c)
 *    — it asks in every later pass, on each channel right before
 *    that channel's search window — an RD Broadcast (-4 6.3.3.4) with the
 *    OpenNR+ "route for me" IE, sealed with the network keys (5.9.1.3:
 *    the broadcast address as the receiver in the IV; a One time HPC of
 *    its own counter), plain from a pledge. PLCF type 2 format 001 to the
 *    broadcast Short RD ID, which a continuous RX receives, with LBT as
 *    random access (5.3.3; any device may broadcast once it chose a
 *    channel, 5.2.2), at a random moment of the first 200 ms (rule N1:
 *    nodes that lost their parent together ask apart); the channel's
 *    search window opens after it. Not while its own FT runs (T3), not in a network
 *    without routers (mesh.routers_per_parent 0), not a pledge searching
 *    every network (it has no Network ID to send with).
 *  - A member that listens always (its link's always_listen,
 *    pt_lis.c), may route (mesh_cost.c) and does not: keeps the ask it
 *    heard last, and its next uplink passes it on (dpdu.c) — the asker,
 *    the RSSI it heard it with, plain or sealed. Its parent decides
 *    (ft_route.c). No answer goes back: the asker finds the new cell in
 *    its search, or asks on.
 *  - A replayed ask (impl.): at worst a spare routes until it gives the
 *    role back (mesh.router_idle_s); its parent's limit still holds.
 */

#include <errno.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define S ((uint64_t)ONRP_PHY_SUBSLOT_TICKS)
/* The ask goes up to this much after the earliest moment (rule N1). */
#define ASK_SPREAD ((uint32_t)(20U * ONRP_PHY_FRAME_TICKS))

static bool ft_runs(const struct onrp_mac *mac)
{
	return MAC_CELL(mac) != NULL && MAC_CELL(mac)->running;
}

static bool may_ask(const struct onrp_mac *mac)
{
	return (mac->pt->passes > 0 || mac_pt_waits(mac)) && mac->cfg.mesh.routers_per_parent > 0 &&
	       !ft_runs(mac) && !mac_pt_search_any(mac) &&
	       (!mac_sec_on(mac) || mac_keys_ready(mac));
}

static int build(struct onrp_mac *mac)
{
	struct onrp_mac_pt_state *pt = mac->pt;
	bool sec = mac_sec_on(mac);
	struct onrp_mac_pdu_builder b;
	const struct onrp_mac_ie_val v = {
		.type = ONRP_MAC_IE_ESCAPE,
		.prop = ONRP_MAC_PROP_ASK,
		.ask = {.asker = mac->long_id},
	};
	uint16_t sn;
	uint32_t hpc;

	if (!pt->ask_tx_ready) {
		/* 5.9.1.1: a true random initial HPC. */
		onrp_sec_tx_init(&pt->ask_tx, mac->env->random(mac->env->ctx),
				 (uint16_t)mac->env->random(mac->env->ctx));
		pt->ask_tx_ready = true;
	}
	if (onrp_sec_tx_next(&pt->ask_tx, &sn, &hpc) != 0) {
		return -EOVERFLOW; /* the counter at its end (S1, sec.h) */
	}

	int err = mac_updu_begin(mac, &b, pt->ask_pdu, sizeof(pt->ask_pdu),
				 ONRP_MAC_LONG_ID_BROADCAST, sn, hpc, sec);

	err = err < 0 ? err : onrp_mac_pdu_add(&b, &v);
	return err < 0 ? err : mac_updu_end(mac, &b, ONRP_MAC_LONG_ID_BROADCAST, sn, hpc, sec);
}

uint64_t mac_pt_ask_lead(const struct onrp_mac *mac)
{
	/* Before the channel's window: the spread, a request of a few
	 * subslots, the radio's gap. */
	return may_ask(mac) ? ASK_SPREAD + 8U * S + mac_earliest(mac, 0, ONRP_PHY_OP_RX) : 0U;
}

uint64_t mac_pt_ask(struct onrp_mac *mac, uint64_t now, uint64_t t, uint64_t until)
{
	struct onrp_mac_pt_state *pt = mac->pt;
	struct onrp_phy *phy = mac->env->phy;
	const struct onrp_phy_caps *c = onrp_phy_caps(phy);
	uint32_t gap = c->timing_valid ? c->timing[onrp_phy_profile(phy)].gap : 0;
	uint16_t carrier = pt->chan[pt->ch_ix];
	int len;

	if (!may_ask(mac) || until < t + mac_pt_ask_lead(mac)) {
		return t; /* no room before the window's end (rule T3 a) */
	}
	len = build(mac);
	if (len < 0) {
		mac_log(mac, ONRP_MAC_LOG_ERR, "PT: route for me not built (%d)", len);
		return t;
	}

	const struct onrp_phy_tx tx = {
		/* N1: nodes that search in step do not ask at one moment. */
		.start_time = ONRP_MAX(t, mac_earliest(mac, now, ONRP_PHY_OP_TX)) + MAC_STF_GI_TICKS +
			      mac->env->random(mac->env->ctx) % ASK_SPREAD,
		.handle = MAC_HANDLE(mac, MAC_H_PT_ASK, ++pt->ask_seq),
		.carrier = carrier,
		.receiver_id = ONRP_PHY_SHORT_ID_BROADCAST,
		.mcs = mac_sig_mcs(mac),
		.tx_power = mac->par.tx_power_code,
		.lbt_period = MAC_STF_GI_TICKS, /* MINIMUM_LBT_PERIOD (7.2) */
		.lbt_threshold_dbm = mac_chan_thr_max(c, carrier),
		.hdr = ONRP_PHY_HDR_T2_NO_HARQ,
		.data = pt->ask_pdu,
		.len = (uint16_t)len,
	};
	int ss = onrp_phy_subslots_for(mac_sig_mcs(mac), (size_t)len);

	if (ss <= 0 || onrp_phy_tx(phy, &tx) != 0) {
		return t;
	}
	/* Once a pass, at its first ask; one that waits for a router said so
	 * (pt_lost.c). */
	if (!mac_pt_waits(mac) && pt->ch_ix == 0) {
		mac_log(mac, ONRP_MAC_LOG_INF,
			"PT: no parent of network 0x%08x, asks for a router (pass %u)",
			(unsigned int)onrp_phy_network_id(phy), (unsigned int)pt->passes);
	}
	/* The search window opens when the radio is back (T3: one plan). */
	return ONRP_MAX(t, tx.start_time + (uint64_t)ss * S + gap + mac->env->margin);
}

void mac_pt_ask_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	if (evt->type != ONRP_PHY_EVT_OP_DONE) {
		return;
	}
	if (evt->result == ONRP_PHY_OK) {
		mac->stats.asks++;
	} else if (evt->result == ONRP_PHY_ERR_LBT_BUSY) {
		mac->stats.ra_busy++; /* 5.3.3: not sent; the next pass asks again */
	} else {
		mac->stats.tx_err++;
	}
}

bool mac_pt_ask_listens(const struct onrp_mac *mac)
{
	return !mac->pt->as.appointed && !ft_runs(mac); /* a router's FT has the gaps (T3) */
}

void mac_pt_ask_heard(struct onrp_mac *mac, const struct onrp_phy_rx_info *rx)
{
	struct onrp_mac_pt_state *pt = mac->pt;
	struct mac_updu u;
	int err;

	if (rx->truncated || !mac_pt_ask_listens(mac) || !mac_pt_can_route(mac)) {
		return;
	}
	/* -EACCES: plain where the network seals — a pledge's ask (its IEs
	 * are read); the parent takes it only while joining is open. */
	err = mac_bpdu_open(mac, rx->data, rx->len, &u);
	if ((err != 0 && err != -EACCES) || !u.has_ask || u.ask.asker != u.hdr.tx_addr ||
	    u.hdr.tx_addr == mac->long_id) {
		return;
	}
	if (!pt->ask_pending || pt->ask.asker != u.hdr.tx_addr) {
		mac_log(mac, ONRP_MAC_LOG_INF, "PT: 0x%08x asks for a router (%d dBm%s)",
			(unsigned int)u.hdr.tx_addr, rx->rssi_2 / 2, err != 0 ? ", plain" : "");
	}
	pt->ask = (struct onrp_mac_ask_ie){
		.asker = u.hdr.tx_addr,
		.rssi_dbm = (int8_t)ONRP_CLAMP(rx->rssi_2 / 2, INT8_MIN, INT8_MAX),
		.plain = err != 0,
	};
	pt->ask_pending = true; /* the next uplink (mac_pt_ul_wanted()) */
}
