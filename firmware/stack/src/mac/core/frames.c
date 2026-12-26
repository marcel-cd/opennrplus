// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core: the frame counts taken back (impl.). A cell numbers its frames
 * of 10 ms from its start, a PT the ones since its lock, in 32 bits: after
 * 497 days they would wrap, and what is planned "after frame f" would lie
 * in the past. So long before that a count goes back by a multiple of
 * what it is divided by, together with every frame number the state holds:
 * nothing on air or planned changes.
 *
 *  - Back by a multiple of 256 (the SFN, 6.3.3.2) and of the door's period.
 *    An occurrence's phase (first + j × Repetition) moves by its own
 *    multiples; a reservation's and a router child's beacon phase are taken
 *    modulo their periods.
 *  - A number further back than MAC_FRAMES_KEEP becomes 0: "long ago", as
 *    before. UINT32_MAX ("never") stays.
 *  - At a timer, not in the middle of a channel change, a re-scan or an ask
 *    at another FT: those are over in seconds, there are months left.
 *  - The simulator's tests are built with small limits, so that every test
 *    runs across many of these steps (tests/sim/CMakeLists.txt).
 */

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

#ifndef MAC_FRAMES_MAX
#define MAC_FRAMES_MAX  (1UL << 30) /* 124 days */
#define MAC_FRAMES_KEEP (1UL << 20) /* 2.9 hours; more than any Repetition × listen_every */
#endif

/* By how much a count at frame f goes back, a multiple of m; 0: not yet. */
static uint32_t step(uint32_t f, uint32_t m)
{
	return f < MAC_FRAMES_MAX ? 0U : (f - (uint32_t)MAC_FRAMES_KEEP) / m * m;
}

static void back(uint32_t *f, uint32_t d)
{
	if (*f != UINT32_MAX) {
		*f = *f > d ? *f - d : 0U;
	}
}

/* A phase within its period p. */
static uint32_t phase(uint32_t first, uint32_t p, uint32_t d)
{
	return p == 0U ? first : (first % p + p - d % p) % p;
}

static void alloc_back(struct onrp_mac_alloc *a, uint32_t d)
{
	uint32_t p = (uint32_t)a->repeat * ONRP_MAX(a->listen_every, 1U);

	if (a->first >= d || p == 0U) {
		back(&a->first, d);
	} else {
		/* It began before: the same occurrences, listened to alike. */
		a->first = phase(a->first, p, d);
	}
}

static void child_back(struct onrp_mac_child *c, uint32_t d)
{
	struct onrp_mac_child_data *k = &c->d;

	alloc_back(&c->alloc, d);
	alloc_back(&c->old, d);
	alloc_back(&c->xa, d);
	c->cb_phase = phase(c->cb_phase, c->cb_period, d);
	back(&c->release_frame, d);
	back(&k->next_occ, d);
	back(&k->old_occ, d);
	back(&k->move_ref, d);
	back(&k->move_first, d);
	back(&k->x_occ, d);
	back(&k->x_heard, d);
	back(&k->ul_frame, d);
	back(&k->dl_busy, d);
}

void mac_ft_frames_back(struct onrp_mac *mac, uint64_t now)
{
	struct onrp_mac_ft_state *ft = mac->ft;
	uint32_t d = step(mac_ft_frame_of(mac, now), 256U * mac->cfg.rach.every_frames);
	uint64_t t0;

	if (d == 0U || ft->mv_on || ft->rescan) {
		return;
	}
	t0 = mac_ft_frame_time(mac, d);
	ft->frame0 = t0;
	if (ft->anc.frame >= d) {
		ft->anc.frame -= d;
	} else {
		ft->anc.frame = 0U;
		ft->anc.t = t0;
	}
	ft->off += d; /* its PT's frame of ours */
	for (unsigned int i = 0; i < ONRP_MAC_FT_RESV; i++) {
		ft->resv[i].first = phase(ft->resv[i].first, ft->resv[i].repeat, d);
	}
	back(&ft->next_cb, d);
	back(&ft->next_nb, d);
	back(&ft->tx_frame, d);
	back(&ft->nbc_frame, d);
	back(&ft->scan_frame, d);
	back(&ft->mv_frame, d);
	back(&ft->next_door, d);
	back(&ft->next_lms, d);
	back(&ft->lms_frame, d);
	for (unsigned int i = 0; i < ONRP_MAC_FT_TX_SLOTS; i++) {
		back(&ft->utx[i].frame, d);
	}
	back(&ft->win.first, d);
	back(&ft->win.next, d);
	back(&ft->win.tx_frame, d);
	for (unsigned int i = 0; i < ONRP_MAC_XFER_PROCS; i++) {
		back(&ft->xtx.p[i].sent_frame, d);
	}
	for (unsigned int i = 0; i < ONRP_MAC_DL_QUEUE; i++) {
		back(&ft->dlq[i].win_ref, d);
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		child_back(&ft->child[i], d);
	}
	mac_log(mac, ONRP_MAC_LOG_DBG, "FT: frame count back by %u", (unsigned int)d);
}

void mac_pt_frames_back(struct onrp_mac *mac)
{
	struct onrp_mac_pt_state *pt = mac->pt;
	struct onrp_mac_pt_data *k = &pt->d;
	uint32_t d = step(pt->base_frame, 256U);

	if (d == 0U || pt->mv_on || pt->look.trying) {
		return;
	}
	pt->base_frame -= d;
	back(&pt->cb_frame, d);
	back(&pt->mv_frame, d);
	back(&pt->ra.rach_frame, d);
	back(&pt->ra.cur_frame, d);
	back(&pt->ra.tx_frame, d);
	alloc_back(&pt->as.alloc, d);
	back(&pt->win.first, d);
	back(&pt->win.next, d);
	back(&pt->xfer.first, d);
	back(&k->occ_frame, d);
	back(&k->ka_frame, d);
	back(&k->moved_frame, d);
	back(&k->t2_frame, d);
	for (unsigned int i = 0; i < ONRP_MAC_UL_HIST; i++) {
		back(&k->hist[i].frame, d);
		back(&k->hist[i].anchor_frame, d);
	}
	if (MAC_CELL(mac) != NULL) {
		MAC_CELL(mac)->ft->off -= d; /* its cell's frames stay */
	}
	mac_log(mac, ONRP_MAC_LOG_DBG, "PT: frame count back by %u", (unsigned int)d);
}
