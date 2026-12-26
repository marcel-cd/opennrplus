// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, data on the allocation: the public calls
 * (<onrp/mac/data.h>), the SDU queues, the indications and the values
 * both roles share (RV order, UL period, the T2 guard).
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/codes.h>
#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

uint8_t mac_rv(uint8_t transmission)
{
	static const uint8_t order[4] = {0, 2, 3, 1}; /* 5.5.1 */

	return order[transmission & 3U];
}

uint64_t mac_ul_period_ticks(const struct onrp_mac *mac)
{
	/* PT: the FT's ULPeriod of the Association Response is binding
	 * (5.8.5, 6.4.3.18); FT: its configuration. */
	uint32_t s = !MAC_FT(mac) && mac->pt->d.ul_period_s != 0
			     ? mac->pt->d.ul_period_s
			     : mac->cfg.keepalive.ul_period_s;

	return ONRP_PHY_MS_TO_TICKS((uint64_t)s * 1000U);
}

uint32_t mac_ul_period_frames(const struct onrp_mac *mac)
{
	return (uint32_t)(mac_ul_period_ticks(mac) / ONRP_PHY_FRAME_TICKS);
}

uint32_t mac_t2_guard(const struct onrp_mac *mac)
{
	return (uint32_t)ONRP_PHY_US_TO_TICKS(mac->cfg.t2.guard_us);
}

uint32_t mac_t2_early(const struct onrp_mac *mac, uint32_t room)
{
	const struct onrp_phy_caps *c = onrp_phy_caps(mac->env->phy);
	uint32_t gap = c->timing_valid ? c->timing[onrp_phy_profile(mac->env->phy)].gap : 0;

	return room > gap ? ONRP_MIN(room - gap, mac_t2_guard(mac)) : 0;
}

void mac_data_ind_rx(const struct onrp_mac *mac, uint32_t peer, uint16_t peer_short,
		     bool pledge, const struct onrp_phy_rx_info *rx, const struct mac_dpdu_rx *d)
{
	const struct onrp_mac_ind ind = {
		.type = ONRP_MAC_IND_DATA,
		.data = {
			.peer_long_id = peer,
			.peer_short_id = peer_short,
			.flow = ONRP_MAC_IE_UP_FLOW1,
			.rssi_2 = rx->rssi_2,
			.snr = rx->snr,
			.tx_power_dbm = (int8_t)onrp_phy_tx_power_dbm(rx->plcf.tx_power),
			.repeat_us = mac_data_repeat_us(mac, peer, rx),
			.pledge = pledge,
			.sdu = d->sdu,
			.len = d->sdu_len,
		},
	};

	mac_indicate(mac, &ind);
}

void mac_data_ind_tx(const struct onrp_mac *mac, uint32_t peer, uint32_t handle,
		     enum mac_data_end end, uint8_t transmissions)
{
	const struct onrp_mac_ind ind = {
		.type = ONRP_MAC_IND_DATA_TX,
		.data_tx = {.peer_long_id = peer, .handle = handle,
			    .delivered = end == MAC_DATA_DELIVERED,
			    .flushed = end == MAC_DATA_FLUSHED, .transmissions = transmissions},
	};

	mac_indicate(mac, &ind);
}

/* The MCS of the PT's next block, none started. */
uint8_t mac_pt_link_mcs(const struct onrp_mac *mac)
{
	uint8_t ceil = (uint8_t)ONRP_MAX(mac->par.mcs, mac_sig_mcs(mac));
	uint8_t n = mac_pt_ra_ul(mac)	      ? mac_pt_ra_len(mac)
		    : mac->pt->as.alloc.valid ? mac->pt->as.len
					     : ONRP_MAC_PART_MIN;

	return mac_la_peek(&mac->pt->d.la, mac_la_floor(mac, false, n, ceil), ceil);
}

size_t onrp_mac_data_max(const struct onrp_mac *mac)
{
	if (mac == NULL || mac->env == NULL) {
		return 0;
	}
	/* The PT's part from its allocation; by random access what
	 * the door takes; not associated: the shortest. FT: the
	 * shortest, a child's own with onrp_mac_data_max_to(). */
	if (!MAC_FT(mac)) {
		uint8_t n = mac_pt_ra_ul(mac)	      ? mac_pt_ra_len(mac)
			    : mac->pt->as.alloc.valid ? mac->pt->as.len
						     : ONRP_MAC_PART_MIN;

		/* At the link's MCS now (link adaptation): an SDU sized for more than a
		 * later block carries goes out with the MCS it needs. */
		return (size_t)mac_dpdu_room(mac, mac_pt_link_mcs(mac), MAC_DH_DATA, false, n);
	}
	/* No child named: the shortest part at the network's MCS, without
	 * link adaptation — the next hop of a path is not known here; a block for a link
	 * that is lower just now goes out with the MCS it needs (la.c). */
	return (size_t)mac_dpdu_room(mac, mac->par.mcs, MAC_DH_DATA, true, ONRP_MAC_PART_MIN);
}

size_t onrp_mac_data_max_to(const struct onrp_mac *mac, uint32_t peer)
{
	const struct onrp_mac_child *c;

	if (mac == NULL || mac->env == NULL || !MAC_FT(mac)) {
		return onrp_mac_data_max(mac);
	}
	c = mac_ft_child_find((struct onrp_mac *)mac, peer);
	if (c == NULL) {
		return onrp_mac_data_max(mac);
	}
	return (size_t)mac_dpdu_room(mac, mac_ft_link_mcs(mac, c), MAC_DH_DATA, true,
				     c->lk.length != 0 ? c->lk.length : ONRP_MAC_PART_MIN);
}

static int enqueue(struct onrp_mac *mac, struct onrp_mac_sdu_q *q, unsigned int n, uint32_t peer,
		   const uint8_t *sdu, size_t len)
{
	for (unsigned int i = 0; i < n; i++) {
		struct onrp_mac_sdu_q *e = &q[i];

		if (e->used) {
			continue;
		}
		/* Handles 1 .. INT32_MAX, so they fit the return value. */
		mac->data_seq = mac->data_seq >= 0x7FFFFFFFU ? 1U : mac->data_seq + 1U;
		*e = (struct onrp_mac_sdu_q){
			.used = true, .handle = mac->data_seq, .peer = peer, .len = (uint16_t)len,
		};
		memcpy(e->sdu, sdu, len);
		return (int)e->handle;
	}
	return -ENOBUFS;
}

static int send(struct onrp_mac *mac, uint32_t peer, const uint8_t *sdu, size_t len, bool join)
{
	if (mac == NULL || mac->env == NULL || sdu == NULL || len == 0) {
		return -EINVAL;
	}
	if (!mac->running) {
		return -EAGAIN;
	}
	/* A join link has no MAC security: only what is meant for one goes
	 * out over it, and that over nothing else (J1). */
	if (onrp_mac_link_pledge(mac, peer) != join) {
		return -EPERM;
	}
	if (len > onrp_mac_data_max_to(mac, peer)) {
		return -EMSGSIZE;
	}
	if (!MAC_FT(mac)) {
		if (mac->pt->as.state != ONRP_MAC_ASSOC_DONE) {
			return -EAGAIN;
		}
		/* Picked up by the next occurrence (pt_data.c), or by random
		 * access (pt_ra_data.c, from the PT's timer). */
		int h = enqueue(mac, mac->pt->d.q, ONRP_MAC_UL_QUEUE, mac->pt->ft.long_id, sdu, len);

		mac_pt_timer_arm(mac);
		return h;
	}

	struct onrp_mac_child *c = mac_ft_child_find(mac, peer);

	if (c == NULL || c->release_pending) {
		return -EAGAIN;
	}

	int h = enqueue(mac, mac->ft->dlq, ONRP_MAC_DL_QUEUE, peer, sdu, len);

	if (h > 0 && c->d.dl_state == MAC_DL_NONE) {
		mac_ft_dl_next(mac, c);
		if (c->lk.always_listen) {
			mac_ft_arm(mac); /* it listens: its TB at once */
		}
	}
	return h;
}

int onrp_mac_data_send(struct onrp_mac *mac, uint32_t peer, const uint8_t *sdu, size_t len)
{
	return send(mac, peer, sdu, len, false);
}

int onrp_mac_data_send_join(struct onrp_mac *mac, uint32_t peer, const uint8_t *sdu, size_t len)
{
	return send(mac, peer, sdu, len, true);
}
