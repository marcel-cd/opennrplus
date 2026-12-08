// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core: the update's transfer slot, its API (<onrp/mac/xfer.h>; rule
 * O1, plan 7.1c). The FT opens one for a child it serves — in a block
 * free now, else -EBUSY — and closes it (its end told by unicast,
 * ft_win_tell.c); the status of either role. The slot itself: ft_xfer.c,
 * pt_xfer.c.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>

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
	if (c->xfer != ONRP_MAC_XFER_NONE && c->xfer != ONRP_MAC_XFER_END) {
		return -EALREADY;
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *d = &mac->ft.child[i];

		n += d->used && d->xfer != ONRP_MAC_XFER_NONE && d->xfer != ONRP_MAC_XFER_END;
	}
	if (n >= ONRP_MAC_XFER_MAX) {
		return -ENOSPC;
	}
	c->xfer = ONRP_MAC_XFER_WAIT;
	c->xa.valid = false;
	mac_ft_xfer_place(mac, c);
	if (!c->xa.valid) {
		c->xfer = ONRP_MAC_XFER_NONE;
		return -EBUSY; /* no block free for one now */
	}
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
	if (c->xfer == ONRP_MAC_XFER_WAIT) {
		c->xfer = ONRP_MAC_XFER_NONE; /* never told */
		c->xa.valid = false;
	} else {
		c->xfer = ONRP_MAC_XFER_END; /* -4 6.4.3.3: its slot restated (Add 0) */
	}
	if (mac->running && mac->state == ONRP_MAC_STATE_BEACON) {
		mac_ft_win_tick(mac);
		mac_ft_arm(mac);
	}
	return 0;
}

int onrp_mac_xfer_status(const struct onrp_mac *mac, struct onrp_mac_xfer_status *st)
{
	const struct onrp_mac_pt_xfer *x;

	if (mac == NULL || st == NULL) {
		return -EINVAL;
	}
	memset(st, 0, sizeof(*st));
	for (unsigned int i = 0; mac->role == ONRP_MAC_ROLE_FT && i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft.child[i];

		st->open += c->used && c->xfer != ONRP_MAC_XFER_NONE && c->xfer != ONRP_MAC_XFER_END;
		st->told += c->used && c->xfer == ONRP_MAC_XFER_TOLD;
		st->waiting += c->used && c->xfer == ONRP_MAC_XFER_WAIT;
	}
	x = &mac->pt.xfer;
	if (mac->role == ONRP_MAC_ROLE_PT) {
		st->on = x->on;
		st->ul = x->ul;
		st->dl = x->dl;
		st->len = x->len;
		st->sent = x->sent;
		st->answered = x->answered;
	}
	return 0;
}
