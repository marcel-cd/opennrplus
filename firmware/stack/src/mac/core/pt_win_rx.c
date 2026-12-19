// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: listening in its parent's broadcast window
 * (rules R2, T3).
 *
 *  - Its own operations keep priority. In every frame they leave free it
 *    opens a continuous RX over the window's DL part, t2.guard_us either
 *    side (as a DL window on its slot), without a receiver filter (PLCF
 *    type 1 has no Receiver Identity; the MAC checks the transmitter),
 *    handed to the radio just in time. Not in a frame where another of
 *    its operations is with the radio, or planned within the radio's gap
 *    of it: its slot's occurrence, a Cluster Beacon window, random
 *    access (one that follows on the grid shortens the RX's end guard);
 *    an operation planned later ends the RX first (mac_pt_win_before(),
 *    with the always-listening RX's).
 *  - A router: nor where its cell has something (ft_claim.c: beacons,
 *    door, scans, children's blocks, answers, its own window, claims) —
 *    its cell keeps the window's time free where it can (T3, ft_resv.c).
 *  - A PT that listens always hears the window in that RX
 *    (pt_lis.c): no RX of its own.
 *  - Nothing for MAC_WIN_IDLE_S: it drops the window (pt_win.c).
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#define S ((uint64_t)ONRP_PHY_SUBSLOT_TICKS)

static uint64_t idle_at(const struct onrp_mac_pt_win *w)
{
	return w->heard_at + ONRP_PHY_MS_TO_TICKS((uint64_t)MAC_WIN_IDLE_S * 1000U);
}

static bool active(const struct onrp_mac *mac)
{
	return mac->pt->win.on && mac->state == ONRP_MAC_STATE_SYNCED &&
	       mac->pt->as.state == ONRP_MAC_ASSOC_DONE;
}

/* An operation [a, e) of the PT around the window's RX [t0, *t1) whose
 * DL part ends at dl: apart by the radio's gap, or one that follows on
 * the grid with the RX's end guard shortened to fit before it (as its DL
 * windows do, mac_t2_early(): two blocks are a guard of G subslots apart,
 * 1 844 ticks more than the nRF9151's gap, fmap.c). */
static bool fit(uint64_t a, uint64_t e, uint64_t gap, uint64_t t0, uint64_t *t1, uint64_t dl)
{
	if (e + gap <= t0 || a >= *t1 + gap) {
		return true;
	}
	if (a >= dl + gap) {
		*t1 = a - gap;
		return true;
	}
	return false;
}

/* Its own operations leave [t0, *t1) free — with the radio, or planned:
 * the slot's occurrence (its UL goes on time), a Cluster Beacon window,
 * random access. A look's windows are claimed from its cell (T3 a): the
 * cell's check has them. */
static bool own_free(const struct onrp_mac *mac, uint64_t t0, uint64_t *t1, uint64_t dl)
{
	const struct onrp_mac_pt_state *pt = mac->pt;
	const struct onrp_mac_pt_data *d = &pt->d;
	uint64_t gap = mac_radio_gap(mac);
	uint64_t a, e;

	if (pt->cb_open || pt->ra.on_air || pt->ra.rx_open || d->lis_open) {
		return false;
	}
	if (mac_pt_cb_window(mac, &a, &e) && !fit(a, e, 0U, t0, t1, dl)) {
		return false; /* its gap included */
	}
	if ((d->occ_ul || d->occ_rx || d->occ_wake != 0) && pt->as.alloc.valid) {
		uint64_t fs = mac_pt_frame_start(mac, d->occ_frame);
		uint8_t o_ul, o_dl, o_ulen, o_dlen; /* subslots: apart from the times dl, t0, t1 */

		mac_pt_occ_parts(mac, &o_ul, &o_dl, &o_ulen, &o_dlen); /* its slot's or the transfer slot's */
		a = fs + (uint64_t)o_ul * S;
		e = fs + (uint64_t)(o_dl + o_dlen) * S + mac_t2_guard(mac);
		if (!fit(a, e, gap, t0, t1, dl)) {
			return false;
		}
	}
	/* Random access planned: its LBT, the request, an answer within a
	 * frame (impl.). */
	return pt->ra.job == MAC_RA_NONE || pt->ra.need_plan || pt->ra.wake == 0 ||
	       fit(pt->ra.tx_time - MAC_STF_GI_TICKS, pt->ra.tx_time + ONRP_PHY_FRAME_TICKS, gap,
		   t0, t1, dl);
}

static bool free_at(const struct onrp_mac *mac, uint64_t t0, uint64_t *t1, uint64_t dl)
{
	const struct onrp_mac *ft = MAC_CELL(mac);

	return own_free(mac, t0, t1, dl) &&
	       (ft == NULL || !ft->running || mac_ft_cell_free(ft, t0, *t1)); /* T3 */
}

/* Plan the next RX (wake), or open it if it is due. */
static void next_rx(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_win *w = &mac->pt->win;
	uint32_t g = mac_t2_guard(mac);
	uint64_t earliest = mac_earliest(mac, now, ONRP_PHY_OP_RX);
	uint64_t ahead = mac_wake_ahead(mac, ONRP_PHY_OP_RX);
	uint32_t f = ONRP_MAX(ONRP_MAX(w->next, w->first), mac_pt_frame_of(mac, earliest));

	for (int i = 0; i < 4; i++, f++) {
		uint64_t t0 = mac_pt_frame_start(mac, f) + (uint64_t)w->start * S - g;
		uint64_t t1 = t0 + 2U * g + (uint64_t)w->len * S;

		if (t0 < earliest) {
			continue; /* gone by */
		}
		w->next = f;
		if (t0 > now + ahead + mac->env->margin) {
			w->wake = t0 - ahead; /* just in time */
			return;
		}
		w->next = f + 1U;
		if (!free_at(mac, t0, &t1, t1 - g)) {
			continue; /* its own operations first */
		}

		w->seq = (w->seq + 1U) & (MAC_WIN_SEQ - 1U);

		const struct onrp_phy_rx rx = {
			.start_time = t0,
			.handle = MAC_HANDLE(mac, MAC_H_PT_RX, MAC_WIN_SEQ | w->seq),
			.duration = (uint32_t)(t1 - t0),
			.carrier = mac_pt_carrier(mac, t0 + g),
			.mode = ONRP_PHY_RX_CONTINUOUS,
			.receiver_filter = 0, /* PLCF type 1: no Receiver Identity */
		};

		if (onrp_phy_rx(mac->env->phy, &rx) != 0) {
			mac->stats.data.win_err++; /* the radio says it was not free */
			continue;
		}
		w->open = true;
		w->t0 = t0;
		w->t1 = t1;
		w->rx_n++;
		w->wake = 0;
		return;
	}
	/* Frames gone by or taken: again for the next. */
	w->next = f;
	w->wake = mac_pt_frame_start(mac, f) + (uint64_t)w->start * S - g - ahead;
}

void mac_pt_win_tick(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_pt_win *w = &mac->pt->win;

	if (!active(mac)) {
		return;
	}
	if (now >= idle_at(w)) {
		mac_pt_win_drop(mac, "nothing in it for a minute");
		w->stale = true;
		return;
	}
	if (w->open || mac_pt_lis_wanted(mac)) {
		return; /* listening already (pt_lis.c: there) */
	}
	if (w->wake == 0 || mac_due(mac, w->wake, now)) {
		next_rx(mac, now);
	}
}

uint64_t mac_pt_win_wake(const struct onrp_mac *mac)
{
	const struct onrp_mac_pt_win *w = &mac->pt->win;

	if (!active(mac)) {
		return 0;
	}
	if (w->open || mac_pt_lis_wanted(mac)) {
		return idle_at(w);
	}
	return ONRP_MIN(w->wake != 0 ? w->wake : mac_now(mac), idle_at(w));
}

void mac_pt_win_before(struct onrp_mac *mac, uint64_t t)
{
	struct onrp_mac_pt_win *w = &mac->pt->win;

	if (w->open && w->t1 + mac_radio_gap(mac) > t) {
		(void)onrp_phy_cancel(mac->env->phy,
				      MAC_HANDLE(mac, MAC_H_PT_RX, MAC_WIN_SEQ | w->seq));
		w->seq = (w->seq + 1U) & (MAC_WIN_SEQ - 1U); /* its OP_DONE is ignored */
		w->open = false;
		w->wake = 0;
	}
}

bool mac_pt_win_meets(const struct onrp_mac *mac, uint64_t t0, uint64_t t1)
{
	const struct onrp_mac_pt_win *w = &mac->pt->win;

	return w->open && w->t0 < t1 && t0 < w->t1;
}

void mac_pt_win_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	struct onrp_mac_pt_win *w = &mac->pt->win;

	if (MAC_H_SEQ(evt->handle) != (MAC_WIN_SEQ | w->seq)) {
		return;
	}
	if (evt->type == ONRP_PHY_EVT_RX) {
		mac_pt_win_rx(mac, &evt->rx, evt->time);
	} else if (evt->type == ONRP_PHY_EVT_RX_ERR) {
		mac->stats.rx_err++;
	} else if (evt->type == ONRP_PHY_EVT_OP_DONE) {
		w->open = false;
		w->wake = 0;
		mac->stats.data.win_err +=
			!mac_ran(evt->result) && evt->result != ONRP_PHY_ERR_CANCELED;
	}
	mac_pt_timer_arm(mac);
}
