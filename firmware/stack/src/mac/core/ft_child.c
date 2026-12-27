// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: the child table — finding, adding, freeing a child, the
 * subslots its blocks use in a frame, what the status shows of it, one
 * that went silent (5.8.7: keepalive.forget_after UL periods) and one that
 * releases itself (5.8.6). Where a child's block goes: ft_alloc.c.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

struct onrp_mac_child *mac_ft_child_find(struct onrp_mac *mac, uint32_t long_id)
{
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		if (mac->ft->child[i].used && mac->ft->child[i].long_id == long_id) {
			return &mac->ft->child[i];
		}
	}
	return NULL;
}

struct onrp_mac_child *mac_ft_child_by_short(struct onrp_mac *mac, uint16_t short_id)
{
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		if (mac->ft->child[i].used && mac->ft->child[i].short_id == short_id) {
			return &mac->ft->child[i];
		}
	}
	return NULL;
}

int mac_ft_child_count(const struct onrp_mac *mac)
{
	int n = 0;

	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		n += mac->ft->child[i].used;
	}
	return n;
}

unsigned int mac_ft_children_max(const struct onrp_mac *mac)
{
	return ONRP_MIN((unsigned int)mac->cfg.assoc.max_children, ONRP_MAC_CHILD_MAX);
}

void mac_ft_child_limit(struct onrp_mac *mac)
{
	int over = -(int)mac_ft_children_max(mac);

	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		over += mac->ft->child[i].used && !mac->ft->child[i].release_pending;
	}
	while (over-- > 0) {
		struct onrp_mac_child *weak = NULL;

		for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
			struct onrp_mac_child *c = &mac->ft->child[i];

			if (c->used && !c->release_pending && c->route == ONRP_MAC_ROUTE_NONE &&
			    (weak == NULL || c->rssi_2 < weak->rssi_2)) {
				weak = c;
			}
		}
		if (weak == NULL) {
			return; /* routers only: their children hang from them */
		}
		mac_log(mac, ONRP_MAC_LOG_INF, "FT: 0x%08x released, more children than "
			"it takes (%u)", (unsigned int)weak->long_id, mac_ft_children_max(mac));
		mac_ft_release_start(mac, weak, ONRP_MAC_RELEASE_NO_HW_RESOURCES);
	}
}

struct onrp_mac_child *mac_ft_child_new(struct onrp_mac *mac)
{
	if (mac_ft_child_count(mac) >= (int)mac_ft_children_max(mac)) {
		return NULL;
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &mac->ft->child[i];

		if (!c->used) {
			memset(c, 0, sizeof(*c));
			c->release_frame = UINT32_MAX;
			/* 5.9.1.1: the link's counter starts at a true random
			 * value (the shell's random()). */
			onrp_sec_tx_init(&c->tx, mac->env->random(mac->env->ctx),
					 (uint16_t)mac->env->random(mac->env->ctx));
			return c;
		}
	}
	return NULL;
}

void mac_ft_child_free(struct onrp_mac *mac, struct onrp_mac_child *c)
{
	/* First out of the HARQ responder's reach, then its DL SDUs. */
	mac_ft_resp_withdraw(c);
	mac_ft_dl_flush(mac, c);
	memset(c, 0, sizeof(*c));
}

bool mac_ft_span_used(const struct onrp_mac *mac, uint32_t f, uint64_t span)
{
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft->child[i];

		if (c->used && mac_alloc_in(&c->alloc, f) &&
		    (mac_alloc_span(&mac->ft->fm, &c->alloc) & span) != 0) {
			return true;
		}
		if (c->used && c->moving && mac_alloc_in(&c->old, f) &&
		    (mac_alloc_span(&mac->ft->fm, &c->old) & span) != 0) {
			return true; /* its old slot, until it took the new one */
		}
	}
	/* A router's parent slot; its broadcast window; the
	 * transfer slots. */
	return mac_ft_resv_hit(mac, f, span) || (mac_ft_win_mask(mac, f) & span) != 0 ||
	       (mac_ft_xfer_mask(mac, f) & span) != 0;
}

bool mac_ft_block_used(const struct onrp_mac *mac, uint32_t f, uint8_t blk)
{
	return mac_ft_span_used(mac, f, mac_fmap_span(&mac->ft->fm, blk));
}

void mac_ft_child_info(const struct onrp_mac *mac, const struct onrp_mac_child *c,
		       struct onrp_mac_child_info *out)
{
	const struct onrp_mac_fmap_info *fm = &mac->ft->fm;
	uint64_t now = mac_now(mac);
	uint32_t f = mac_alloc_next(&c->alloc, mac_ft_frame_of(mac, now) + 1U);

	*out = (struct onrp_mac_child_info){
		.long_id = c->long_id,
		.short_id = c->short_id,
		.power_const = c->power_const,
		.ft_mode = c->ft_mode,
		.profile = c->pol != NULL ? c->pol->name : NULL,
		.link = c->lk,
		.sec = c->sec,
		.pledge = mac_sec_on(mac) && c->sec == ONRP_MAC_LINK_PLAIN,
		.release_pending = c->release_pending,
		.last_seen_ms = (uint32_t)((now - c->last_seen) / ONRP_PHY_TICKS_PER_MS),
		.rssi_2 = c->rssi_2,
		.snr = c->snr,
		.mcs = mac_ft_link_mcs(mac, c),
		.t2_valid = c->d.t2_valid,
		.t2_corr = c->d.t2_corr,
		.queued = mac_ft_dl_queued(mac, c->long_id),
		.alloc = {
			.valid = c->alloc.valid,
			.block = c->alloc.block,
			.ul_start = mac_alloc_ul(fm, &c->alloc),
			.dl_start = mac_alloc_dl(fm, &c->alloc),
			.len = c->alloc.part,
			.repeat = c->alloc.repeat,
			.listen_every = c->alloc.listen_every,
			.first_frame = c->alloc.first,
			.first_sfn = (uint8_t)c->alloc.first,
			.next_sfn = (uint8_t)f,
			.next_time = mac_ft_frame_time(mac, f) +
				     (uint64_t)mac_alloc_ul(fm, &c->alloc) * ONRP_PHY_SUBSLOT_TICKS,
		},
	};
}

/* 5.8.7: the FT "may consider the association lost" after UL_PERIOD and
 * a margin without any UL: keepalive.forget_after UL periods (impl.). */
void mac_ft_child_forget(struct onrp_mac *mac, uint64_t now)
{
	uint64_t limit = (uint64_t)mac->cfg.keepalive.forget_after * mac_ul_period_ticks(mac);
	uint64_t join = ONRP_PHY_MS_TO_TICKS((uint64_t)mac->cfg.join.pledge_time_s * 1000U);

	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &mac->ft->child[i];

		if (!c->used || c->release_pending) {
			continue;
		}
		/* A join link is for the join; a pledge that is still
		 * there after join.pledge_time_s makes room (5.8.6). */
		if (mac_sec_on(mac) && !mac_link_sec(mac, c) && now > c->since + join) {
			mac_log(mac, ONRP_MAC_LOG_INF, "pledge 0x%08x here for %u s: released",
				(unsigned int)c->long_id, mac->cfg.join.pledge_time_s);
			mac_ft_release_start(mac, c, ONRP_MAC_RELEASE_TERMINATION);
			continue;
		}
		/* S1, 5.9.1.1: our counter for it is at its end (onrp/mac/sec.h):
		 * nothing can be sealed for it any more. Lost like a silent
		 * one; its next association gets a new counter. */
		bool spent = onrp_sec_tx_spent(&c->tx);

		if (now <= c->last_seen + limit && !spent) {
			continue;
		}

		const struct onrp_mac_assoc_ind a = {
			.event = ONRP_MAC_ASSOC_LOST,
			.peer_long_id = c->long_id,
			.peer_short_id = c->short_id,
			.power_const = c->power_const,
			.ft_mode = c->ft_mode,
			.pledge = mac_sec_on(mac) && !mac_link_sec(mac, c),
		};

		if (spent) {
			mac_log(mac, ONRP_MAC_LOG_WRN, "child 0x%08x: the link's counter is at its "
				"end: lost", (unsigned int)c->long_id);
		} else {
			mac->stats.data.forgotten++;
			mac_log(mac, ONRP_MAC_LOG_INF, "child 0x%08x silent for %u UL periods: lost",
				(unsigned int)c->long_id, mac->cfg.keepalive.forget_after);
		}
		mac_ft_child_free(mac, c);
		mac_assoc_indicate(mac, &a);
	}
}

/* Association Release from a child (5.8.6). */
void mac_ft_child_release_rx(struct onrp_mac *mac, const struct mac_updu *u)
{
	struct onrp_mac_child *c = mac_ft_child_find(mac, u->hdr.tx_addr);

	if (c == NULL) {
		return;
	}
	/* A plain release ends a join link only, a sealed one a secured link
	 * only: of this association, newer than all the child sent (S1). */
	if (u->secured != mac_link_sec(mac, c)) {
		mac->stats.sec_err++;
		return;
	}
	if (u->secured && onrp_sec_link_check(&c->d.rx, &c->tx, u->hpc, u->hdr.sn) != 0) {
		mac->stats.replay++;
		return;
	}

	struct onrp_mac_assoc_ind a = {
		.event = ONRP_MAC_ASSOC_RELEASED,
		.peer_long_id = c->long_id,
		.peer_short_id = c->short_id,
		.cause = u->rel.cause,
		.by_peer = true,
		.power_const = c->power_const,
		.ft_mode = c->ft_mode,
		.pledge = mac_sec_on(mac) && !mac_link_sec(mac, c),
	};

	mac->stats.releases++;
	mac_ft_child_free(mac, c);
	mac_assoc_indicate(mac, &a);
}
