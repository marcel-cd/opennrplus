// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, the PT of a router: which FTs its looks heard cheaper than its
 * parent, and since when (mesh.move_after_s; doc/stack/mesh.org section 7,
 * impl.). Each FT has a time of its own: a look hears one channel, so
 * another FT in the next look says nothing about this one — with one time
 * for the cheapest, three FTs on three channels started it anew at every
 * look, and the router stayed for hours (simulator, strangers' FTs beside
 * a better parent).
 *
 *  - Heard and not cheaper: its time ends. Not heard: only after
 *    LOOKS_MISSED looks on its channel in a row — a look misses what its
 *    cell has the time of (rule T3 a).
 *  - ONRP_MAC_CHEAPER of them. A new one takes the place of one its
 *    channel's last looks did not hear, else of the newest: a sender that
 *    takes a new ID each time only drives out itself.
 */

#include <onrp/mac/core.h>

#include "data_priv.h"

#define LOOKS_MISSED 3U

void mac_pt_cheaper_looked(struct onrp_mac *mac)
{
	struct onrp_mac_pt_look *lk = &mac->pt->look;

	for (unsigned int i = 0; i < ONRP_MAC_CHEAPER; i++) {
		struct onrp_mac_pt_cheap *e = &lk->cheap[i];
		bool heard = false;

		for (int k = 0; k < mac->pt->n_cand; k++) {
			heard = heard || mac->pt->cand[k].long_id == e->long_id;
		}
		if (heard) {
			e->missed = 0;
		} else if (e->carrier == lk->carrier && ++e->missed >= LOOKS_MISSED) {
			*e = (struct onrp_mac_pt_cheap){0};
		}
	}
}

/* a gives its place before b. */
static bool before(const struct onrp_mac_pt_cheap *a, const struct onrp_mac_pt_cheap *b)
{
	if ((a->long_id == 0U) != (b->long_id == 0U)) {
		return a->long_id == 0U;
	}
	return a->missed != b->missed ? a->missed > b->missed : a->since_s > b->since_s;
}

bool mac_pt_cheaper_long(struct onrp_mac *mac, const struct onrp_mac_ft_seen *c)
{
	struct onrp_mac_pt_cheap *t = mac->pt->look.cheap, *e = &t[0];

	for (unsigned int i = 0; i < ONRP_MAC_CHEAPER; i++) {
		if (t[i].long_id == c->long_id) {
			e = &t[i];
			break;
		}
		e = before(&t[i], e) ? &t[i] : e;
	}
	if (e->long_id != c->long_id) {
		*e = (struct onrp_mac_pt_cheap){.long_id = c->long_id, .since_s = mac_now_s(mac)};
	}
	e->carrier = c->carrier;
	return mac_now_s(mac) - e->since_s >= mac->cfg.mesh.move_after_s;
}

void mac_pt_cheaper_not(struct onrp_mac *mac, uint32_t long_id)
{
	for (unsigned int i = 0; i < ONRP_MAC_CHEAPER; i++) {
		if (long_id == 0U || mac->pt->look.cheap[i].long_id == long_id) {
			mac->pt->look.cheap[i] = (struct onrp_mac_pt_cheap){0};
		}
	}
}
