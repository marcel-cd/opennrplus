// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core: the public calls of association (<onrp/mac/core.h>,
 * <onrp/mac/assoc.h>) — keys, the PT's switches, the FT's release and
 * children — and what the status shows of them.
 */

#include <errno.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "assoc_priv.h"

const char *onrp_mac_assoc_state_str(uint8_t state)
{
	static const char *const names[] = {"none", "random access", "waiting", "associated",
					    "hold", "releasing"};

	return state < ONRP_ARRAY_SIZE(names) ? names[state] : "?";
}

static bool ok(const struct onrp_mac *mac)
{
	return mac != NULL && mac->env != NULL;
}

int onrp_mac_power_constrained_set(struct onrp_mac *mac, bool on)
{
	if (!ok(mac)) {
		return -EINVAL;
	}
	mac->power_const = on;
	return 0;
}

int onrp_mac_search_on_set(struct onrp_mac *mac, bool on)
{
	if (!ok(mac) || MAC_FT(mac)) {
		return -EINVAL;
	}
	mac->search_on = on;
	return 0;
}

int onrp_mac_pledge_set(struct onrp_mac *mac, bool on)
{
	if (!ok(mac) || MAC_FT(mac) || mac->running) {
		return -EINVAL;
	}
	mac->pledge = on;
	return 0;
}

int onrp_mac_pt_ignore_set(struct onrp_mac *mac, uint32_t long_id)
{
	if (!ok(mac) || MAC_FT(mac)) {
		return -EINVAL;
	}
	mac->ignore_ft = long_id;
	return 0;
}

int onrp_mac_pledge_search_set(struct onrp_mac *mac, const struct onrp_mac_pledge_search *s)
{
	if (!ok(mac) || s == NULL || MAC_FT(mac) || mac->running ||
	    s->n_exclude > ONRP_MAC_PLEDGE_EXCLUDE_MAX) {
		return -EINVAL;
	}
	mac->pledge_search = *s;
	return 0;
}

bool onrp_mac_link_pledge(const struct onrp_mac *mac, uint32_t peer)
{
	const struct onrp_mac_child *c;

	if (!ok(mac)) {
		return false;
	}
	if (!MAC_FT(mac)) {
		return mac->pledge;
	}
	c = mac_ft_child_find((struct onrp_mac *)mac, peer);
	return c != NULL && mac_sec_on(mac) && c->sec == ONRP_MAC_LINK_PLAIN;
}

/* A pledge is no member (J1): whatever its request claims — a member's
 * Long RD ID, FT Mode — nothing of the network's goes to it. */
static bool is_member(const struct onrp_mac *mac, const struct onrp_mac_child *c)
{
	return c->used && (!mac_sec_on(mac) || c->sec != ONRP_MAC_LINK_PLAIN);
}

static const struct onrp_mac_child *member(const struct onrp_mac *mac, uint32_t long_id)
{
	const struct onrp_mac_child *c = ok(mac) && MAC_FT(mac)
						 ? mac_ft_child_find((struct onrp_mac *)mac, long_id)
						 : NULL;

	return c != NULL && is_member(mac, c) ? c : NULL;
}

bool onrp_mac_child_routes(const struct onrp_mac *mac, uint32_t long_id)
{
	const struct onrp_mac_child *c = member(mac, long_id);

	return c != NULL && c->ft_mode;
}

bool onrp_mac_child_is(const struct onrp_mac *mac, uint32_t long_id)
{
	return member(mac, long_id) != NULL;
}

uint32_t onrp_mac_child_silent_ms(const struct onrp_mac *mac, uint32_t long_id)
{
	const struct onrp_mac_child *c = member(mac, long_id);

	return c != NULL ? (uint32_t)((mac_now(mac) - c->last_seen) / ONRP_PHY_TICKS_PER_MS)
			 : UINT32_MAX;
}

int onrp_mac_child_routers(const struct onrp_mac *mac, uint32_t *ids, int max)
{
	int n = 0;

	for (unsigned int i = 0; ok(mac) && MAC_FT(mac) && i < ONRP_MAC_CHILD_MAX;
	     i++) {
		const struct onrp_mac_child *c = &mac->ft->child[i];

		if (is_member(mac, c) && c->ft_mode && c->alloc.valid && n < max) {
			ids[n++] = c->long_id;
		}
	}
	return n;
}

int onrp_mac_pt_assoc_set(struct onrp_mac *mac, bool on)
{
	if (!ok(mac) || MAC_FT(mac)) {
		return -EINVAL;
	}

	struct onrp_mac_pt_assoc *as = &mac->pt->as;
	uint64_t now = mac_now(mac);

	mac->assoc_off = !on;
	if (!mac->running || mac->state != ONRP_MAC_STATE_SYNCED) {
		return 0;
	}
	if (!on && as->state == ONRP_MAC_ASSOC_DONE) {
		mac_pt_assoc_release(mac, now);
	} else if (!on && as->state != ONRP_MAC_ASSOC_RELEASING) {
		mac_pt_ra_stop(mac);
		mac_pt_assoc_state(mac, ONRP_MAC_ASSOC_NONE);
	} else if (on && as->state == ONRP_MAC_ASSOC_NONE) {
		mac_pt_assoc_hold_over(mac, now);
	}
	mac_pt_ra_tick(mac, now);
	mac_pt_timer_arm(mac);
	return 0;
}

int onrp_mac_ft_release(struct onrp_mac *mac, uint32_t child_long_id, uint8_t cause)
{
	if (!ok(mac) || !MAC_FT(mac) || !mac->running) {
		return -EINVAL;
	}

	struct onrp_mac_child *c = mac_ft_child_find(mac, child_long_id);

	if (c == NULL) {
		return -ENOENT;
	}
	mac_ft_release_start(mac, c, cause);
	return 0;
}

void mac_ft_release_start(struct onrp_mac *mac, struct onrp_mac_child *c, uint8_t cause)
{
	uint64_t ready = mac_now(mac) + 2U * mac_wake_ahead(mac, ONRP_PHY_OP_TX);
	uint32_t f = mac_alloc_next(&c->alloc, mac_ft_frame_of(mac, ready) + 1U);

	/* Its next listen occurrence (impl.: the only time it listens). */
	for (int i = 0; i < 256 && !mac_alloc_listen(&c->alloc, f); i++) {
		f = mac_alloc_next(&c->alloc, f + 1U);
	}
	c->release_pending = true;
	c->release_cause = cause;
	c->release_frame = f;
	mac_ft_arm(mac);
}

int onrp_mac_child_get(const struct onrp_mac *mac, unsigned int i,
		       struct onrp_mac_child_info *out)
{
	if (!ok(mac) || out == NULL || !MAC_FT(mac)) {
		return -EINVAL;
	}
	for (unsigned int k = 0; k < ONRP_MAC_CHILD_MAX; k++) {
		if (mac->ft->child[k].used && i-- == 0) {
			mac_ft_child_info(mac, &mac->ft->child[k], out);
			return 0;
		}
	}
	return -ENOENT;
}

void mac_pt_alloc_info(const struct onrp_mac *mac, struct onrp_mac_alloc_info *out)
{
	const struct onrp_mac_pt_assoc *as = &mac->pt->as;

	*out = (struct onrp_mac_alloc_info){0};
	if (!as->alloc.valid) {
		return;
	}

	uint32_t f = mac_alloc_next(&as->alloc, mac_pt_frame_of(mac, mac_now(mac)) + 1U);

	*out = (struct onrp_mac_alloc_info){
		.valid = true,
		.block = 0xFF, /* the PT does not know the FT's frame map */
		.ul_start = as->ul_start,
		.dl_start = as->dl_start,
		.len = as->len,
		.repeat = as->alloc.repeat,
		.listen_every = as->alloc.listen_every,
		.first_frame = as->alloc.first,
		.first_sfn = as->first_sfn,
		.next_sfn = mac_pt_frame_sfn(mac, f),
		.next_time = mac_pt_frame_start(mac, f) +
			     (uint64_t)as->ul_start * ONRP_PHY_SUBSLOT_TICKS,
	};
}

void mac_status_assoc(const struct onrp_mac *mac, struct onrp_mac_status *st)
{
	if (MAC_FT(mac)) {
		st->children = (uint8_t)mac_ft_child_count(mac);
		st->children_max = (uint8_t)mac_ft_children_max(mac);
		st->fmap = mac->ft->fm;
		st->door_phase = (uint8_t)mac->ft->door_phase;
		return;
	}

	const struct onrp_mac_pt_assoc *as = &mac->pt->as;
	uint64_t now = mac_now(mac);

	st->assoc = as->state;
	st->cw = mac->pt->ra.cw;
	if (as->state == ONRP_MAC_ASSOC_HOLD && as->hold_until > now) {
		st->hold_ms = (uint32_t)((as->hold_until - now) / ONRP_PHY_TICKS_PER_MS);
	}
	mac_pt_alloc_info(mac, &st->alloc);
}
