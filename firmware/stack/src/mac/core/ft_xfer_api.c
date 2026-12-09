// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core: the update's transfer slot, its API (<onrp/mac/xfer.h>; rule
 * O1, plan 7.1c). The FT opens one for a child it serves — in the region,
 * once the child before it got its end; -EBUSY no room — and closes it
 * (its end told by unicast, ft_win_tell.c); the transfer's buffers and
 * fill; the status of either role; the IE that tells it; a child that
 * associates again. The region: ft_xfer.c; the child: pt_xfer.c.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

static struct onrp_mac_child *find(struct onrp_mac *mac, uint32_t id)
{
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &mac->ft.child[i];

		if (c->used && c->long_id == id) {
			return c;
		}
	}
	return NULL;
}

int onrp_mac_xfer_open(struct onrp_mac *mac, uint32_t child)
{
	struct onrp_mac_child *c;
	unsigned int n = 0;

	if (mac == NULL || mac->env == NULL || mac->role != ONRP_MAC_ROLE_FT || !mac->running ||
	    mac->state != ONRP_MAC_STATE_BEACON) {
		return -EINVAL;
	}
	c = find(mac, child);
	if (c == NULL || !c->alloc.valid || (mac_sec_on(mac) && !mac_link_sec(mac, c))) {
		return -ENOENT; /* a pledge's link carries the join only (J1) */
	}
	bool ending = false;

	if (c->xfer != ONRP_MAC_XFER_NONE && c->xfer != ONRP_MAC_XFER_END) {
		return -EALREADY;
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *d = &mac->ft.child[i];

		n += d->used && d->xfer != ONRP_MAC_XFER_NONE && d->xfer != ONRP_MAC_XFER_END;
		ending |= d != c && d->used && d->xfer == ONRP_MAC_XFER_END;
	}
	if (n >= ONRP_MAC_XFER_MAX) {
		return -ENOSPC;
	}
	c->xfer = ONRP_MAC_XFER_WAIT;
	c->xa.valid = false;
	mac_ft_xfer_place(mac, c);
	if (!c->xa.valid && !ending) {
		c->xfer = ONRP_MAC_XFER_NONE;
		return -EBUSY; /* no room for one now */
	}
	/* The one before it not told its end yet: this one waits for the
	 * region, placed by the frame's work once it is free. */
	mac_ft_win_tick(mac);
	mac_ft_arm(mac);
	return 0;
}

int onrp_mac_xfer_close(struct onrp_mac *mac, uint32_t child)
{
	struct onrp_mac_child *c;

	if (mac == NULL || mac->env == NULL || mac->role != ONRP_MAC_ROLE_FT) {
		return -EINVAL;
	}
	c = find(mac, child);
	if (c == NULL || c->xfer == ONRP_MAC_XFER_NONE) {
		return -ENOENT;
	}
	mac_ft_xtx_end(mac, c); /* no more of its TBs (ft_xtx.c) */
	if (c->xfer == ONRP_MAC_XFER_WAIT) {
		c->xfer = ONRP_MAC_XFER_NONE; /* never told */
		c->xa.valid = false;
	} else {
		c->xfer = ONRP_MAC_XFER_END; /* -4 6.4.3.3: its slot restated (Add 0) */
		/* Its own slot in the region (kept for the next child): the end
		 * names a new one off it — the same Add 0, a move (4.5c; ft_move.c:
		 * the old one served until it is heard in the new one). */
		if (c->alloc.valid &&
		    (mac_alloc_span(&mac->ft.fm, &c->alloc) & mac->ft.xg.span) != 0U) {
			(void)mac_ft_move(mac, c, "it leaves the update's transfer region (7.1c)");
		}
	}
	if (mac->running && mac->state == ONRP_MAC_STATE_BEACON) {
		mac_ft_win_tick(mac);
		mac_ft_arm(mac);
	}
	return 0;
}

int onrp_mac_xfer_buf_set(struct onrp_mac *mac, uint8_t *buf, size_t cap)
{
	if (mac == NULL || (buf != NULL && (cap < 64U || cap > ONRP_MAC_XFER_TB_MAX))) {
		return -EINVAL;
	}
	mac_ft_xtx_reset(mac);
	mac->ft.xtx.buf = buf;
	mac->ft.xtx.cap = buf != NULL ? (uint16_t)cap : 0U;
	return 0;
}

int onrp_mac_xfer_fill_set(struct onrp_mac *mac,
			   int (*fill)(void *ctx, uint32_t child, uint8_t *sdu, size_t cap),
			   void *ctx)
{
	if (mac == NULL) {
		return -EINVAL;
	}
	mac->ft.xtx.fill = fill;
	mac->ft.xtx.fill_ctx = ctx;
	return 0;
}

static void ft_status(const struct onrp_mac *mac, struct onrp_mac_xfer_status *st)
{
	const struct onrp_mac_ft_xtx *x = &mac->ft.xtx;
	const struct onrp_mac_ft_xg *g = &mac->ft.xg;

	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft.child[i];

		st->open += c->used && c->xfer != ONRP_MAC_XFER_NONE && c->xfer != ONRP_MAC_XFER_END;
		st->told += c->used && c->xfer == ONRP_MAC_XFER_TOLD;
		st->waiting += c->used && c->xfer == ONRP_MAC_XFER_WAIT;
	}
	st->child = x->ix >= 0 ? mac->ft.child[x->ix].long_id : 0U;
	st->tbs = x->tbs;
	st->acked = x->acked;
	st->retx = x->retx;
	st->lost = x->lost;
	st->octets = x->octets;
	if (g->valid) {
		st->ul = g->ul;
		st->dl = g->dl;
		st->len = g->ulen;
		st->dlen = g->dlen;
	}
}

int onrp_mac_xfer_status(const struct onrp_mac *mac, struct onrp_mac_xfer_status *st)
{
	const struct onrp_mac_pt_xfer *x;

	if (mac == NULL || st == NULL) {
		return -EINVAL;
	}
	memset(st, 0, sizeof(*st));
	if (mac->role == ONRP_MAC_ROLE_FT) {
		ft_status(mac, st);
	}
	x = &mac->pt.xfer;
	if (mac->role == ONRP_MAC_ROLE_PT) {
		st->on = x->on;
		st->ul = x->ul;
		st->dl = x->dl;
		st->len = x->len;
		st->dlen = x->dlen;
		st->sent = x->sent;
		st->answered = x->answered;
		st->got = x->got;
	}
	return 0;
}

void mac_ft_xfer_child(struct onrp_mac *mac, struct onrp_mac_child *c)
{
	/* A new association has no additional allocation (6.4.3.3): its
	 * slot again from the start, if it still has one. */
	if (c->xfer == ONRP_MAC_XFER_END) {
		c->xfer = ONRP_MAC_XFER_NONE;
	} else if (c->xfer != ONRP_MAC_XFER_NONE) {
		c->xfer = ONRP_MAC_XFER_WAIT;
	}
	c->xa.valid = false;
	mac_ft_xtx_end(mac, c); /* its TBs of the old link go (ft_xtx.c) */
}

void mac_ft_xfer_ie(const struct onrp_mac *mac, const struct onrp_mac_child *c, uint32_t ref,
		    struct onrp_mac_ie_val *v)
{
	const struct onrp_mac_ft_xg *g = &mac->ft.xg;

	/* -4 6.4.3.3: Table 6.4.3.3-1 11 (the first resource DL), Add 1,
	 * Repeat 001 every frame from the frame with that SFN after the one
	 * the TB goes in; lengths in subslots — the DL part longer than the
	 * UL part (impl.: the update's TBs); Validity 0xFF. */
	*v = (struct onrp_mac_ie_val){.type = ONRP_MAC_IE_RES_ALLOC};
	v->res_alloc = (struct onrp_mac_res_alloc){
		.alloc_type = ONRP_MAC_ALLOC_DL_UL,
		.add = true,
		.repeat = ONRP_MAC_REPEAT_FRAMES,
		.sfn = true,
		.res = {{.start_subslot = g->dl, .length = g->dlen},
			{.start_subslot = g->ul, .length = g->ulen}},
		.repetition = 1,
		.validity = 0xFF,
		.sfn_value = (uint8_t)ONRP_MAX(ref + 1U, c->xa.first),
	};
}
