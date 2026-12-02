// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: the child table and where a child's block goes (R1;
 * TS 103 636-4 5.4.2; doc/stack/mac.md "Allocation per child").
 *
 * A position is a phase (frame mod repeat) and a block of the grid of
 * its link's length (fmap.c): repeat × blocks positions per grid
 * (repetition 250, length 2: 250 × 6 = 1500). The first one tried is
 * hash(Long RD ID) mod that count; on a clash the next one (impl.). A
 * position is usable when
 *   - its UL and DL subslots are not busy (5.1.2 step 8), all-free
 *     ones first, then "possible" (5.4.2);
 *   - a block overlapping the beacon area never meets a beacon frame,
 *     one overlapping the door or the response block never a door frame
 *     (decision c: skipped only in those frames — with periodic beacons
 *     and doors that is a property of the phase);
 *   - no other child's block meets it in any frame.
 * A child silent for keepalive.forget_after UL periods is lost (5.8.7).
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>

#include "data_priv.h"

struct onrp_mac_child *mac_ft_child_find(struct onrp_mac *mac, uint32_t long_id)
{
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		if (mac->ft.child[i].used && mac->ft.child[i].long_id == long_id) {
			return &mac->ft.child[i];
		}
	}
	return NULL;
}

struct onrp_mac_child *mac_ft_child_by_short(struct onrp_mac *mac, uint16_t short_id)
{
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		if (mac->ft.child[i].used && mac->ft.child[i].short_id == short_id) {
			return &mac->ft.child[i];
		}
	}
	return NULL;
}

int mac_ft_child_count(const struct onrp_mac *mac)
{
	int n = 0;

	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		n += mac->ft.child[i].used;
	}
	return n;
}

struct onrp_mac_child *mac_ft_child_new(struct onrp_mac *mac)
{
	if (mac_ft_child_count(mac) >= mac->cfg.assoc.max_children) {
		return NULL;
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &mac->ft.child[i];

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
		const struct onrp_mac_child *c = &mac->ft.child[i];

		if (c->used && mac_alloc_in(&c->alloc, f) &&
		    (mac_alloc_span(&mac->ft.fm, &c->alloc) & span) != 0) {
			return true;
		}
	}
	return false;
}

bool mac_ft_block_used(const struct onrp_mac *mac, uint32_t f, uint8_t blk)
{
	return mac_ft_span_used(mac, f, mac_fmap_span(&mac->ft.fm, blk));
}

static bool usable(const struct onrp_mac *mac, const struct onrp_mac_alloc *a, bool strict,
		   const struct onrp_mac_child *self)
{
	const struct onrp_mac_ft_state *ft = &mac->ft;
	uint64_t mask = mac_alloc_mask(&ft->fm, a);

	if (!mac_ft_lms_free(mac, mask) || (strict && (ft->lms_possible & mask) != 0)) {
		return false;
	}
	if (mac_alloc_hits_beacon(&ft->fm, a) &&
	    (mac_alloc_meets(a, ft->next_cb, mac->par.cluster_period_frames) ||
	     mac_alloc_meets(a, ft->next_nb, mac->par.network_period_frames))) {
		return false;
	}
	if (mac_alloc_hits_door(&ft->fm, a) &&
	    mac_alloc_meets(a, 0, mac->cfg.rach.every_frames)) {
		return false;
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &ft->child[i];

		if (c->used && c != self && mac_alloc_clash(&ft->fm, a, &c->alloc)) {
			return false;
		}
	}
	return true;
}

int mac_ft_alloc_pick(const struct onrp_mac *mac, uint32_t long_id,
		      const struct onrp_airtime_link *k, uint32_t after,
		      const struct onrp_mac_child *self, struct onrp_mac_alloc *out)
{
	uint8_t r = k->repetition;
	uint32_t blocks = mac_fmap_blocks(&mac->ft.fm, k->length);
	uint32_t total = (uint32_t)r * blocks;

	if (r == 0) {
		return -ENOENT;
	}
	if (total == 0) {
		return -ENOSPC;
	}

	uint32_t p0 = mac_alloc_hash(long_id) % total;

	for (int strict = 1; strict >= 0; strict--) {
		for (uint32_t i = 0; i < total; i++) {
			uint32_t p = (p0 + i) % total;
			struct onrp_mac_alloc a = {
				.valid = true,
				.block = (uint8_t)(p % blocks),
				.part = k->length,
				.repeat = r,
				.listen_every = k->listen_every,
				.first = p / blocks, /* the phase */
			};

			if (!usable(mac, &a, strict != 0, self)) {
				continue;
			}
			/* The first occurrence after the response's frame,
			 * at most `repeat` frames on (one SFN value names it). */
			a.first = after + 1U + (a.first + r - (after + 1U) % r) % r;
			*out = a;
			return 0;
		}
	}
	return -ENOSPC;
}

void mac_ft_child_info(const struct onrp_mac *mac, const struct onrp_mac_child *c,
		       struct onrp_mac_child_info *out)
{
	const struct onrp_mac_fmap_info *fm = &mac->ft.fm;
	uint64_t now = mac_now(mac);
	uint32_t f = mac_alloc_next(&c->alloc, mac_ft_frame_of(mac, now) + 1U);

	*out = (struct onrp_mac_child_info){
		.long_id = c->long_id,
		.short_id = c->short_id,
		.power_const = c->power_const,
		.ft_mode = c->ft_mode,
		.policy = c->pol != NULL ? c->pol->name : NULL,
		.link = c->lk,
		.sec = c->sec,
		.pledge = mac_sec_on(mac) && c->sec == ONRP_MAC_LINK_PLAIN,
		.release_pending = c->release_pending,
		.last_seen_ms = (uint32_t)((now - c->last_seen) / ONRP_PHY_TICKS_PER_MS),
		.rssi_2 = c->rssi_2,
		.snr = c->snr,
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
		struct onrp_mac_child *c = &mac->ft.child[i];

		if (!c->used || c->release_pending) {
			continue;
		}
		/* 4.3b: a join link is for the join; a pledge that is still
		 * there after join.pledge_time_s makes room (5.8.6). */
		if (mac_sec_on(mac) && !mac_link_sec(mac, c) && now > c->since + join) {
			mac_log(mac, ONRP_MAC_LOG_INF, "pledge 0x%08x here for %u s: released",
				(unsigned int)c->long_id, mac->cfg.join.pledge_time_s);
			mac_ft_release_start(mac, c, ONRP_MAC_RELEASE_TERMINATION);
			continue;
		}
		if (now <= c->last_seen + limit) {
			continue;
		}

		const struct onrp_mac_assoc_ind a = {
			.event = ONRP_MAC_ASSOC_LOST,
			.peer_long_id = c->long_id,
			.peer_short_id = c->short_id,
			.power_const = c->power_const,
			.ft_mode = c->ft_mode,
		};

		mac->stats.data.forgotten++;
		mac_log(mac, ONRP_MAC_LOG_INF, "child 0x%08x silent for %u UL periods: lost",
			(unsigned int)c->long_id, mac->cfg.keepalive.forget_after);
		mac_ft_child_free(mac, c);
		mac_assoc_indicate(mac, &a);
	}
}
