// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: its children's occurrences (TS 103 636-4 5.4.3, 5.5;
 * doc/stack/mac.org "Data on the allocation").
 *
 *  - Its occurrences: ft_occ.c.
 *  - An uplink: its feedback for our DL TB; HARQ duplicates (NDI and
 *    MAC SN of the TB accepted last on that process, 5.5.2) not
 *    delivered again; opened on the link's counter (S1: a Resynchronizing HPC sets
 *    the link HPC up for both directions, Table 6.4.3.1-2); T2: its STF
 *    against the block start (> 0: late), for the next answer; Keep
 *    alive IE; the SDU up. Then the next answer is sealed.
 * A child silent for keepalive.forget_after UL periods: ft_child.c.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define S ((uint64_t)ONRP_PHY_SUBSLOT_TICKS)

/* Its Resynchronizing HPC: the link HPC, both directions (Table
 * 6.4.3.1-2, 5.9.1.3 "use the obtained HPC for receiving and
 * transmitting"). */
void mac_ft_link_setup(struct onrp_mac *mac, struct onrp_mac_child *c, uint32_t hpc, uint16_t sn)
{
	struct onrp_mac_child_data *d = &c->d;

	onrp_sec_rx_sync(&d->rx, hpc, sn);
	d->link = onrp_sec_tx_adopt(&c->tx, hpc) == 0;
	d->hpc_req = !d->link; /* ours is higher (impl.): it must resync again */
	d->epoch++;
	if (d->link && c->lk.always_listen && d->dl_state == MAC_DL_READY) {
		d->dl_try = mac_now(mac); /* a TB that waited for the link (ft_dl.c) */
	}
	c->sec = d->link ? ONRP_MAC_LINK_HPC : ONRP_MAC_LINK_MODE1;
	mac_log(mac, ONRP_MAC_LOG_INF, "link HPC with 0x%08x %s (HPC %u)", (unsigned int)c->long_id,
		d->link ? "set up" : "refused, ours is higher", (unsigned int)hpc);
}

/* Its Association Release on the allocation (5.8.6). */
void mac_ft_released(struct onrp_mac *mac, struct onrp_mac_child *c, uint8_t cause)
{
	const struct onrp_mac_assoc_ind a = {
		.event = ONRP_MAC_ASSOC_RELEASED,
		.peer_long_id = c->long_id,
		.peer_short_id = c->short_id,
		.cause = cause,
		.by_peer = true,
		.power_const = c->power_const,
		.ft_mode = c->ft_mode,
		.pledge = mac_sec_on(mac) && !mac_link_sec(mac, c),
	};

	mac->stats.releases++;
	mac_ft_child_free(mac, c);
	mac_assoc_indicate(mac, &a);
}

/* A decoded uplink: duplicate, security, T2, content. */
static void ul_payload(struct onrp_mac *mac, struct onrp_mac_child *c, const struct onrp_phy_rx_info *rx)
{
	struct onrp_mac_child_data *d = &c->d;
	const struct onrp_phy_harq *h = &rx->plcf.harq;
	struct mac_dpdu_rx dp;
	int err = mac_dpdu_open(mac, &d->rx, &c->tx, c->long_id, !mac_link_sec(mac, c), rx->data,
				rx->len, &dp);

	if (mac_harq_dup(&d->ul_rx, &rx->plcf, err, &dp)) {
		mac->stats.data.dup++; /* 5.5.2: our ACK got lost, it sent again */
		mac_ft_slot_quality(mac, c, true, rx->rssi_2); /* 5.4.3 */
		return;
	}
	if (err == -EALREADY) {
		mac->stats.replay++;
		return;
	}
	if (err == -EBADMSG || err == -ENOENT || err == -EACCES) {
		mac->stats.sec_err++;
		d->hpc_req = mac_link_sec(mac, c); /* 5.9.1.3: ask for a resync */
		return;
	}
	if (err) {
		mac->stats.rx_bad++;
		return;
	}
	if (dp.secured && dp.has_iv && dp.iv_type == ONRP_MAC_IV_RESYNC_HPC) {
		mac_ft_link_setup(mac, c, dp.hpc, dp.hdr.sn);
	} else if (dp.secured) {
		onrp_sec_rx_accept(&d->rx, dp.hpc, dp.hdr.sn);
	}
	if (dp.secured) {
		d->key_pref = (uint8_t)(dp.key_index + 1U); /* its pair, while we hold it (K2) */
	}
	mac_harq_took(&d->ul_rx, &rx->plcf, dp.hdr.sn);
	mac_ft_link_count(c, h->rv); /* A1: its link as heard here */
	/* 5.4.3: a retransmission says the slot failed it; heard in its new
	 * slot, a move is done. Not its transfer slot: there a
	 * frame the FT took for its own work costs a retransmission. */
	if (!d->ul_x) {
		mac_ft_slot_quality(mac, c, h->rv != 0, rx->rssi_2);
	} else {
		d->x_heard = d->ul_frame; /* It uses its transfer slot */
	}
	if (c->moving && !d->ul_old && !d->ul_x) {
		mac_ft_moved(mac, c);
	}
	mac->stats.rx++;
	if (dp.keepalive) {
		mac_ft_word_asked(c, rx->stf_time); /* it asks: the period again (S1) */
	}
	c->last_seen = rx->stf_time;
	c->rssi_2 = rx->rssi_2;
	c->snr = rx->snr;
	mac_la_heard(&d->la, rx->snr); /* link adaptation: the CQI of the next answers */
	mac_st(&d->cqi_pub, mac_la_cqi(&d->la));
	/* T2: the STF against the block start, in the next answer. */
	d->t2_valid = true;
	d->t2_sn = dp.hdr.sn;
	d->t2_rv = h->rv;
	d->t2_corr = (int32_t)(int64_t)(rx->stf_time -
					(mac_ft_frame_time(mac, d->ul_frame) +
					 (d->ul_x ? mac->ft->xg.ul /* its transfer slot */
						  : mac_alloc_ul(&mac->ft->fm,
								 d->ul_old ? &c->old : &c->alloc)) *
						 S));
	mac->ft->t2_valid = true;
	mac->ft->t2_last = d->t2_corr;
	mac->stats.data.t2++;
	mac->stats.data.keepalive += dp.keepalive;
	mac_ft_child_held(mac, c, dp.mem_full); /* H1, from a router below */
	if (dp.has_ask) {
		mac_ft_route_ask(mac, c, &dp.ask, rx->stf_time);
	}
	if (dp.sdu != NULL) {
		mac->stats.data.rx++;
		mac_data_ind_rx(mac, c->long_id, c->short_id, onrp_mac_link_pledge(mac, c->long_id),
				rx, &dp);
	}
	if (dp.has_rel) {
		mac_ft_released(mac, c, dp.rel_cause);
	}
}

static void ul_rx(struct onrp_mac *mac, struct onrp_mac_child *c, const struct onrp_phy_evt *evt)
{
	const struct onrp_phy_rx_info *rx = &evt->rx;
	const struct onrp_phy_fb *fb = &rx->plcf.fb;

	if (evt->type == ONRP_PHY_EVT_RX_ERR) {
		mac->stats.rx_err++;
		if (evt->rx_err != ONRP_PHY_RX_ERR_PAYLOAD) {
			return; /* no header: no feedback, no answer */
		}
	}
	if (rx->plcf.transmitter_id != c->short_id) {
		return;
	}
	if (evt->type == ONRP_PHY_EVT_RX_ERR && !c->d.ul_x) {
		mac_ft_slot_quality(mac, c, true, rx->rssi_2); /* 5.4.3: its payload failed */
	}
	/* Its feedback for our DL TB (in the header, also when the payload
	 * failed); none counts as NACK — the link's process 0, the update's
	 * 1 and 2 (ft_xtx.c). Then what the responder sent now. */
	bool any = fb->format == ONRP_PHY_FB_FORMAT_1 || fb->format == ONRP_PHY_FB_FORMAT_6;
	uint8_t proc = any ? (uint8_t)ONRP_PHY_FB1_PROCESS(fb->info) : 0xFFU;
	bool ack = fb->format == ONRP_PHY_FB_FORMAT_1 && ONRP_PHY_FB1_ACK(fb->info);
	bool has = proc == MAC_DL_PROCESS;

	if (any) {
		mac_la_fb(&c->d.la, ONRP_PHY_FB1_CQI(fb->info)); /* what it can take */
	}
	mac_ft_dl_feedback(mac, c, has, has && ack);
	mac_ft_xtx_feedback(mac, c, has ? 0xFFU : proc, ack, c->d.ul_frame);
	mac_ft_resp_taken(mac, c);
	mac_ft_xtx_taken(mac, c, c->d.ul_frame);
	if (evt->type == ONRP_PHY_EVT_RX) {
		ul_payload(mac, c, rx);
	}
	if (c->used) {
		mac_ft_resp_prepare(mac, c);
		mac_ft_xtx_prepare(mac, c);
		mac_harq_first(&c->d.ul_rx, rx, evt->type == ONRP_PHY_EVT_RX);
	}
}

void mac_ft_data_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	switch (MAC_H_KIND(evt->handle)) {
	case MAC_H_FT_RESP:
		mac_ft_resp_on_evt(mac, evt);
		return;
	case MAC_H_FT_DLO:
		mac_ft_dl_on_evt(mac, evt);
		return;
	default:
		break;
	}

	uint32_t seq = MAC_H_SEQ(evt->handle);
	struct onrp_mac_child *c = &mac->ft->child[seq & 0x1FU];

	if (!c->used || !c->d.ul_open || (seq >> 5) != (c->d.ul_seq & 0x7FFFFU)) {
		return;
	}
	if (evt->type == ONRP_PHY_EVT_OP_DONE) {
		c->d.ul_open = false;
		mac->stats.data.win_err += !mac_ran(evt->result);
	} else if (evt->type == ONRP_PHY_EVT_RX || evt->type == ONRP_PHY_EVT_RX_ERR) {
		ul_rx(mac, c, evt);
	}
}
