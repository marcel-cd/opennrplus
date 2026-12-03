// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: its children's occurrences (TS 103 636-4 5.4.3, 5.5;
 * doc/stack/mac.md "Data on the allocation").
 *
 *  - Every occurrence: a semi-continuous RX over the child's UL part (a
 *    HARQ uplink: format 000 is not received in continuous RX), opened
 *    t2.guard_us early as far as the radio's gap after the previous
 *    block's DL allows, t2.guard_us longer. The answer goes through the
 *    HARQ responder (ft_resp.c). Except: a listen occurrence with a DL TB
 *    ready is a DL occurrence (ft_dl.c); a release takes the DL part of
 *    its occurrence (ft_utx.c).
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

void mac_ft_data_begin(struct onrp_mac *mac, struct onrp_mac_child *c, uint32_t frame)
{
	struct onrp_mac_child_data *d = &c->d;

	mac_ft_resp_withdraw(c);
	mac_ft_dl_flush(mac, c); /* 5.8.6: a new association, no old buffers */
	memset(d, 0, sizeof(*d));
	d->dl_ix = MAC_NO_IX;
	d->dl_busy = UINT32_MAX;
	onrp_sec_rx_init(&d->rx);
	if (c->sec != ONRP_MAC_LINK_PLAIN) {
		/* The request's (HPC, SN): the child's later PDUs are newer. */
		onrp_sec_rx_sync(&d->rx, c->req_hpc, c->req_psn);
	}
	d->next_occ = mac_alloc_next(&c->alloc, frame + 1U);
	mac_ft_resp_prepare(mac, c);
	mac_ft_arm(mac); /* its first occurrence may come before the next work */
}

uint32_t mac_ft_data_next(const struct onrp_mac *mac)
{
	uint32_t f = UINT32_MAX;

	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft.child[i];

		if (c->used && c->alloc.valid && c->d.next_occ < f) {
			f = c->d.next_occ;
		}
	}
	return f;
}

bool mac_ft_data_in(const struct onrp_mac *mac, uint32_t f)
{
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft.child[i];

		if (c->used && (mac_alloc_in(&c->alloc, f) ||
				(c->alloc.block == 0 && mac_alloc_in(&c->alloc, f + 1U)))) {
			return true;
		}
	}
	return false;
}

static void ul_window(struct onrp_mac *mac, struct onrp_mac_child *c, uint32_t f, uint64_t now)
{
	const struct onrp_mac_fmap_info *fm = &mac->ft.fm;
	struct onrp_mac_child_data *d = &c->d;
	uint32_t early = mac_t2_early(mac, (uint32_t)fm->guard * ONRP_PHY_SUBSLOT_TICKS);
	uint64_t t = mac_ft_frame_time(mac, f) + mac_alloc_ul(fm, &c->alloc) * S;
	int ix = mac_ft_child_ix(mac, c);

	if (d->ul_open || t - early < mac_earliest(mac, now, ONRP_PHY_OP_RX)) {
		mac->stats.data.late++;
		return;
	}

	const struct onrp_phy_rx rx = {
		.start_time = t - early,
		.handle = MAC_HANDLE(mac, MAC_H_FT_UL, ((++d->ul_seq & 0x7FFFFU) << 5) | (uint32_t)ix),
		.duration = early + c->alloc.part * ONRP_PHY_SUBSLOT_TICKS + mac_t2_guard(mac),
		.carrier = mac->ft.carrier,
		.mode = ONRP_PHY_RX_SEMICONTINUOUS,
		.receiver_filter = onrp_phy_short_id(mac->env->phy),
	};

	if (onrp_phy_rx(mac->env->phy, &rx) == 0) {
		d->ul_open = true;
		d->ul_frame = f;
	}
}

static void occurrence(struct onrp_mac *mac, struct onrp_mac_child *c, uint32_t f, uint64_t now)
{
	struct onrp_mac_child_data *d = &c->d;

	if (d->dl_busy == f || f == mac->ft.lms_frame) {
		return; /* a release takes the DL part; the radio measures */
	}
	/* A child that listens gets its DL at once instead (ft_ra.c). */
	if (mac_alloc_listen(&c->alloc, f) && d->dl_state == MAC_DL_READY && !d->dlo_open &&
	    !c->lk.always_listen && mac_ft_dl_occasion(mac, c, f)) {
		return;
	}
	ul_window(mac, c, f, now);
}

void mac_ft_data_due(struct onrp_mac *mac, uint64_t now, uint32_t f)
{
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &mac->ft.child[i];

		if (!c->used || !c->alloc.valid) {
			continue;
		}
		while (c->d.next_occ < f) { /* the core ran late */
			c->d.next_occ = mac_alloc_next(&c->alloc, c->d.next_occ + 1U);
			mac->stats.data.late++;
		}
		if (c->d.next_occ == f) {
			c->d.next_occ = mac_alloc_next(&c->alloc, f + 1U);
			occurrence(mac, c, f, now);
		}
	}
}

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
	int err = mac_dpdu_open(mac, &d->rx, c->long_id, !mac_link_sec(mac, c), rx->data, rx->len,
				&dp);

	if (mac_harq_dup(&d->ul_rx, &rx->plcf, err, &dp)) {
		mac->stats.data.dup++; /* 5.5.2: our ACK got lost, it sent again */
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
	mac->stats.rx++;
	c->last_seen = rx->stf_time;
	c->rssi_2 = rx->rssi_2;
	c->snr = rx->snr;
	/* T2: the STF against the block start, in the next answer. */
	d->t2_valid = true;
	d->t2_sn = dp.hdr.sn;
	d->t2_rv = h->rv;
	d->t2_corr = (int32_t)(int64_t)(rx->stf_time - (mac_ft_frame_time(mac, d->ul_frame) +
						      mac_alloc_ul(&mac->ft.fm, &c->alloc) * S));
	mac->ft.t2_valid = true;
	mac->ft.t2_last = d->t2_corr;
	mac->stats.data.t2++;
	mac->stats.data.keepalive += dp.keepalive;
	if (dp.has_ask) {
		mac_ft_route_ask(mac, c, &dp.ask, rx->stf_time); /* 4.5b */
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
	/* Its feedback for our DL TB (in the header, also when the payload
	 * failed); none counts as NACK. Then what the responder sent now. */
	bool has = (fb->format == ONRP_PHY_FB_FORMAT_1 || fb->format == ONRP_PHY_FB_FORMAT_6) &&
		   ONRP_PHY_FB1_PROCESS(fb->info) == MAC_DL_PROCESS;

	mac_ft_dl_feedback(mac, c, has, has && fb->format == ONRP_PHY_FB_FORMAT_1 &&
					   ONRP_PHY_FB1_ACK(fb->info));
	mac_ft_resp_taken(mac, c);
	if (evt->type == ONRP_PHY_EVT_RX) {
		ul_payload(mac, c, rx);
	}
	if (c->used) {
		mac_ft_resp_prepare(mac, c);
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
	struct onrp_mac_child *c = &mac->ft.child[seq & 0x1FU];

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
