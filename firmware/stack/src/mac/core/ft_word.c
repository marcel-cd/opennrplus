// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: the control answer to a child's uplink (ft_resp.c) and
 * what it says of the cell. Beacons are plain text; a child with a secured
 * link believes its parent here (rule S1, pt_word.c):
 *
 *  - In every one: the cell's route with the CDC's number (C1), as Route
 *    Info IE; whether joining is open (J2), in the T2 IE.
 *  - By a Cluster Beacon message (6.4.2.3: an RD "may use a unicast
 *    transmission for transmitting a cluster beacon message to a specific
 *    RD"; the Random Access Resource IE follows its Cluster Beacon IE):
 *    the cell's next channel and the time to it, as long as a change is
 *    announced (F1). Else its Cluster Beacon period (impl.): in the first
 *    CB_TELL answers of a link, and in as many, with the Time to next of
 *    the next Cluster Beacon, after a change and when the child asked — a
 *    keep-alive sooner than any ULPeriod wants one is a child that heard a
 *    beacon say something else.
 *  - What changed since it was prepared, and what counts from the frame it
 *    goes in: built again right before the uplink (ft_occ.c). Never in a
 *    DL TB, which may go again later.
 */

#include <errno.h>

#include <onrp/mac/core.h>

#include "data_priv.h"
#include "mesh_priv.h"

#define CB_TELL 2U /* answers that name the beacon period: one may be lost */
/* The shortest ULPeriod (Table 6.4.3.18-1), a frame less for the clocks. */
#define KA_SOONEST (ONRP_PHY_MS_TO_TICKS(10000U) - ONRP_PHY_FRAME_TICKS)

static struct onrp_mac_ft_word cell_word(struct onrp_mac *mac)
{
	return (struct onrp_mac_ft_word){
		.route = {.sink_addr = mac->ft->route_sink,
			  .route_cost = mac->ft->route_cost,
			  .app_seq = mac->ft->app_seq},
		.joining = mac_ft_join_on(mac, mac_now(mac)) ? ONRP_MAC_JOINING_OPEN
							     : ONRP_MAC_JOINING_CLOSED,
		.cb_period = mac->par.cb_period_code,
	};
}

void mac_ft_word_begin(const struct onrp_mac *mac, struct onrp_mac_child *c)
{
	c->d.word.cb_period = mac->par.cb_period_code;
	c->d.cb_tell = CB_TELL;
}

bool mac_ft_word_stale(struct onrp_mac *mac, const struct onrp_mac_child *c)
{
	const struct onrp_mac_ft_word now = cell_word(mac), *was = &c->d.word;

	return mac_link_sec(mac, c) &&
	       ((c->d.cb_new && c->d.cb_tell != 0U) || was->route.sink_addr != now.route.sink_addr ||
		was->route.route_cost != now.route.route_cost ||
		was->route.app_seq != now.route.app_seq || was->joining != now.joining ||
		was->cb_period != now.cb_period);
}

void mac_ft_word_went(struct onrp_mac_child *c, const struct onrp_mac_resp *r)
{
	c->d.mv_told += r->cb == ONRP_MAC_RESP_CB_MOVE && c->d.mv_told < UINT8_MAX;
	c->d.cb_tell -= r->cb == ONRP_MAC_RESP_CB_PERIOD && c->d.cb_tell != 0U;
}

void mac_ft_word_asked(struct onrp_mac_child *c, uint64_t now)
{
	if (now < c->last_seen + KA_SOONEST) {
		c->d.cb_tell = CB_TELL;
		c->d.cb_new = true;
	}
}

/* The Cluster Beacon message of an answer off_us into frame f. */
static void cluster_ies(const struct onrp_mac *mac, uint32_t f, uint32_t off_us, bool next_cb,
			struct onrp_mac_ie_val *cb, struct onrp_mac_ie_val *rach)
{
	mac_ft_cb_ie(mac, f, off_us, cb); /* with a channel change announced (F1) */
	if (next_cb) {
		uint32_t p = mac->par.cluster_period_frames;
		int32_t ahead = (int32_t)(mac->ft->next_cb - f); /* the count wraps */

		if (ahead <= 0) {
			ahead = (int32_t)(p - (0U - (uint32_t)ahead) % p);
		}
		cb->cb.time_to_next = true;
		cb->cb.time_to_next_us = (uint32_t)ahead * 10000U - off_us; /* frames of 10 ms */
	}
	mac_ft_rach_ie(mac, f, rach);
}

int mac_ft_word_build(struct onrp_mac *mac, struct onrp_mac_child *c, struct onrp_mac_resp *r)
{
	struct onrp_mac_child_data *d = &c->d;
	const struct onrp_mac_ft_word word = cell_word(mac);
	struct onrp_mac_route_ie ch;
	struct onrp_mac_ie_val alloc, cb, rach;
	struct onrp_mac_alloc next = c->alloc;
	bool sec = mac_link_sec(mac, c);

	if (word.cb_period != d->word.cb_period) {
		d->cb_tell = CB_TELL;
		d->cb_new = true;
	}
	d->word = word;
	if (mac->ft->mv_on) {
		r->cb = d->move_ref < mac->ft->mv_frame ? ONRP_MAC_RESP_CB_MOVE
							: ONRP_MAC_RESP_CB_NONE;
	} else {
		r->cb = sec && d->cb_tell != 0U ? ONRP_MAC_RESP_CB_PERIOD : ONRP_MAC_RESP_CB_NONE;
	}
	if (r->cb != ONRP_MAC_RESP_CB_NONE) {
		/* The answer goes in frame move_ref, in its block's DL part. */
		cluster_ies(mac, d->move_ref,
			    (uint32_t)mac_alloc_dl(&mac->ft->fm, &c->alloc) * 10000U /
				    ONRP_PHY_SUBSLOTS_PER_FRAME,
			    r->cb == ONRP_MAC_RESP_CB_PERIOD && d->cb_new, &cb, &rach);
	}

	mac_ft_route_channels(mac, &ch);
	ch.need = c->route_for != 0U; /* made for a node that asked (E1) */
	if (c->moving) {
		/* A move: its new slot, named by its first occurrence after
		 * the frame this answer goes in (an SFN value names one within
		 * 255 frames, ft_occ.c). */
		next.first = mac_alloc_next(&c->alloc, d->move_ref + 1U);
		d->move_first = next.first;
		mac_alloc_ie(&next, &mac->ft->fm, &alloc);
	}

	struct mac_dpdu_tx in = {
		.hdr = mac_ft_hdr_kind(mac, c),
		.mcs = mac_ft_link_mcs(mac, c),
		.plain = !sec,
		.peer = c->long_id,
		.t2 = d->t2_valid,
		.t2_sn = d->t2_sn,
		.t2_rv = d->t2_rv,
		.t2_ticks = d->t2_corr,
		.joining = sec ? word.joining : ONRP_MAC_JOINING_NOT_SAID,
		.route = mac_ft_route_ie(c), /* E1: until it says FT Mode */
		.route_ch = &ch,
		.mem_full = mac->ft->mem_full, /* H1 */
		.route_info = sec && word.route.sink_addr != 0U ? &word.route : NULL,
		.alloc = c->moving ? &alloc : NULL,
		.cb = r->cb != ONRP_MAC_RESP_CB_NONE ? &cb : NULL,
		.cb_rach = r->cb != ONRP_MAC_RESP_CB_NONE ? &rach : NULL,
		.subslots = c->alloc.part,
		.key_pref = d->key_pref,
	};
	uint16_t sn;
	uint32_t hpc;
	int len = mac_dpdu_build(mac, &c->tx, &in, r->buf, sizeof(r->buf), &sn, &hpc);

	if (len == -EMSGSIZE && r->cb == ONRP_MAC_RESP_CB_PERIOD) {
		/* A link with parts of 2 subslots has no room for the period at
		 * MCS1: its child goes by the beacons for it (pt_word.c). */
		r->cb = ONRP_MAC_RESP_CB_NONE;
		d->cb_tell = 0;
		in.cb = in.cb_rach = NULL;
		len = mac_dpdu_build(mac, &c->tx, &in, r->buf, sizeof(r->buf), &sn, &hpc);
	}
	r->hdr = ONRP_PHY_HDR_T2_NO_HARQ;
	r->harq = (struct onrp_phy_harq){0};
	r->mcs = in.mcs;
	return len;
}
