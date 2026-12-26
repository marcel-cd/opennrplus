// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: what it receives in the door and the unicast PDUs it
 * sends — RA responses (5.3.2, 5.8.5) and Association Releases (5.8.6).
 *
 *  - Door RX: continuous over the door area (format 001 requests; the
 *    modem drops format 000 in continuous RX, ops.h), opened as early as
 *    the guard after block 0 allows, to us only (Receiver ID filter). A
 *    router whose PT listens in its parent's broadcast window: over the
 *    longest run of it outside that window (T3; announced so,
 *    ft_lms.c).
 *  - Unicast TX at a block start, PLCF type 2 format 001 (5.8.5). A
 *    response takes the first block in its window that is free in that
 *    frame: the response block of a door frame, or any block no child,
 *    beacon, door, scan or other TX uses there.
 *  - A release goes into the child's next DL listen occurrence, the only
 *    time it listens (impl.); after the PHY sent it the child is gone
 *    (5.8.6), also when it could not be sent (local release).
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "data_priv.h"

static uint64_t ss_time(const struct onrp_mac *mac, uint32_t f, uint32_t ss)
{
	return mac_ft_frame_time(mac, f) + (uint64_t)ss * ONRP_PHY_SUBSLOT_TICKS;
}

/* The door's subslots received: the area, or its run outside the parent's
 * window. */
static void door_run(const struct onrp_mac *mac, uint8_t *a, uint8_t *n)
{
	const struct onrp_mac_fmap_info *fm = &mac->ft->fm;

	mac_ft_resv_run(mac_ft_resv_win_keep(mac), fm->door_start,
			(uint8_t)(fm->door_start + fm->door_len), a, n);
}

uint64_t mac_ft_door_rx_mask(const struct onrp_mac *mac)
{
	uint8_t a, n;

	door_run(mac, &a, &n);
	return n == 0U ? 0U : ((1ULL << n) - 1U) << a;
}

void mac_ft_door_open(struct onrp_mac *mac, uint32_t f)
{
	struct onrp_mac_ft_state *ft = mac->ft;
	uint8_t a, n;
	const struct onrp_phy_caps *c = onrp_phy_caps(mac->env->phy);
	uint32_t gap = c->timing_valid ? c->timing[onrp_phy_profile(mac->env->phy)].gap : 0;
	/* The block before the door ends with its guard: open early by
	 * what the guard leaves after the radio's gap, at most the RX guard. */
	uint32_t guard = (uint32_t)ft->fm.guard * ONRP_PHY_SUBSLOT_TICKS;
	uint32_t early = guard > gap ? ONRP_MIN(guard - gap, MAC_RX_GUARD_TICKS) : 0;

	door_run(mac, &a, &n);
	if (n == 0U || (mac_ft_claim_mask(mac, f) & mac_ft_door_rx_mask(mac)) != 0) {
		/* All in the parent's window; or its PT asks another parent
		 * there (pt_try.c): who came to this door comes to the next. */
		return;
	}

	const struct onrp_phy_rx rx = {
		.start_time = ss_time(mac, f, a) - early,
		.handle = MAC_HANDLE(mac, MAC_H_FT_DOOR, ++ft->door_seq),
		.duration = (uint32_t)n * ONRP_PHY_SUBSLOT_TICKS + early + MAC_RX_GUARD_TICKS,
		.carrier = mac_ft_carrier(mac, f),
		.mode = ONRP_PHY_RX_CONTINUOUS,
		.receiver_filter = onrp_phy_short_id(mac->env->phy),
	};
	int err = onrp_phy_rx(mac->env->phy, &rx);

	if (err) {
		mac_log(mac, ONRP_MAC_LOG_WRN, "door of frame %u: RX refused (%d)", (unsigned int)f,
			err);
	}
}

void mac_ft_door_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	if (evt->type == ONRP_PHY_EVT_RX) {
		mac_ft_door_rx(mac, &evt->rx); /* data or association */
	} else if (evt->type == ONRP_PHY_EVT_RX_ERR) {
		mac->stats.rx_err++;
	} else if (evt->type == ONRP_PHY_EVT_OP_DONE && evt->result != ONRP_PHY_OK &&
		   evt->result != ONRP_PHY_ERR_CANCELED) {
		mac_log(mac, ONRP_MAC_LOG_DBG, "door RX: %s", onrp_phy_result_str(evt->result));
	}
}

/* Subslots [ss, ss + n) and the guard after them (the radio's gap). */
static uint64_t tx_span(const struct onrp_mac_fmap_info *fm, uint32_t ss, uint32_t n)
{
	uint32_t w = ONRP_MIN(n + fm->guard, ONRP_PHY_SUBSLOTS_PER_FRAME - ss);

	return w >= 64U ? ~0ULL : ((1ULL << w) - 1U) << ss;
}

/* Block blk of frame f is free for an FT transmission. */
static bool block_free(const struct onrp_mac *mac, uint32_t f, uint8_t blk, uint8_t subslots)
{
	const struct onrp_mac_ft_state *ft = mac->ft;
	const struct onrp_mac_fmap_info *fm = &ft->fm;
	uint32_t lo = mac_fmap_ul(fm, blk);
	uint64_t span = ((1ULL << subslots) - 1U) << lo;
	uint64_t with_gap = tx_span(fm, lo, subslots);

	if (subslots > fm->pitch || f == ft->lms_frame ||
	    (mac_ft_door_frame(mac, f) && blk != fm->resp_block && mac_fmap_hits_door(fm, blk)) ||
	    (mac_ft_beacon_in(mac, f) && mac_fmap_hits_beacon(fm, blk)) ||
	    mac_ft_block_used(mac, f, blk) || !mac_ft_lms_free(mac, span)) {
		return false;
	}
	for (unsigned int i = 0; i < ONRP_MAC_FT_TX_SLOTS; i++) {
		if (ft->utx[i].busy && ft->utx[i].frame == f && (ft->utx[i].span & with_gap) != 0) {
			return false;
		}
	}
	return true;
}

bool mac_ft_utx_slot(struct onrp_mac *mac, uint64_t from, uint64_t until, uint8_t subslots,
		     uint32_t *frame, uint8_t *blk)
{
	const struct onrp_mac_fmap_info *fm = &mac->ft->fm;

	for (uint32_t f = mac_ft_frame_of(mac, from); f <= mac_ft_frame_of(mac, until); f++) {
		for (uint8_t b = 0; b < fm->blocks; b++) {
			uint64_t t = ss_time(mac, f, mac_fmap_ul(fm, b));

			if (t >= from && t <= until && block_free(mac, f, b, subslots)) {
				*frame = f;
				*blk = b;
				return true;
			}
		}
	}
	return false;
}

int mac_ft_utx_send(struct onrp_mac *mac, uint8_t kind, uint32_t peer, uint16_t peer_short,
		    const uint8_t *pdu, uint16_t len, uint8_t mcs, uint32_t f, uint8_t blk,
		    uint8_t ss)
{
	struct onrp_mac_ft_state *ft = mac->ft;
	unsigned int i;

	for (i = 0; i < ONRP_MAC_FT_TX_SLOTS && ft->utx[i].busy; i++) {
	}
	if (i == ONRP_MAC_FT_TX_SLOTS || len > sizeof(ft->utx[i].buf)) {
		return -EBUSY;
	}

	struct onrp_mac_ft_tx *u = &ft->utx[i];

	*u = (struct onrp_mac_ft_tx){
		.kind = kind, .seq = ++ft->utx_seq, .frame = f, .block = blk, .peer = peer, .len = len,
		.span = tx_span(&ft->fm, ss,
				(uint32_t)onrp_phy_subslots_for(mcs, len)),
	};
	memcpy(u->buf, pdu, len);

	/* 5.8.5: PLCF type 2 format 001, receiver = the PT's Short RD ID. */
	const struct onrp_phy_tx tx = {
		.start_time = ss_time(mac, f, ss),
		.handle = MAC_HANDLE(mac, MAC_H_FT_UTX, (u->seq << 1) | i),
		.carrier = mac_ft_carrier(mac, f),
		.receiver_id = peer_short,
		.mcs = mcs, /* a response, a release: signalling; data: the link's */
		.tx_power = mac->par.tx_power_code,
		.hdr = ONRP_PHY_HDR_T2_NO_HARQ,
		.data = u->buf,
		.len = len,
	};
	int err = onrp_phy_tx(mac->env->phy, &tx);

	if (err == 0) {
		u->busy = true;
	}
	return err;
}

static void release_done(struct onrp_mac *mac, uint32_t peer, uint8_t result)
{
	struct onrp_mac_child *c = mac_ft_child_find(mac, peer);

	if (c == NULL || !c->release_pending) {
		return;
	}

	struct onrp_mac_assoc_ind a = {
		.event = ONRP_MAC_ASSOC_RELEASED,
		.peer_long_id = c->long_id,
		.peer_short_id = c->short_id,
		.cause = c->release_cause,
		.power_const = c->power_const,
		.ft_mode = c->ft_mode,
		.pledge = mac_sec_on(mac) && !mac_link_sec(mac, c),
	};

	if (result != ONRP_PHY_OK) {
		mac_log(mac, ONRP_MAC_LOG_WRN, "release of 0x%08x: TX %s, released locally",
			(unsigned int)peer, onrp_phy_result_str(result));
	}
	mac->stats.releases++;
	mac_ft_child_free(mac, c);
	mac_assoc_indicate(mac, &a);
}

void mac_ft_utx_on_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	uint32_t seq = MAC_H_SEQ(evt->handle);
	struct onrp_mac_ft_tx *u = &mac->ft->utx[seq & 1U];

	if (evt->type != ONRP_PHY_EVT_OP_DONE || !u->busy || (u->seq & 0x7FFFFFU) != (seq >> 1)) {
		return;
	}
	u->busy = false;
	if (evt->result != ONRP_PHY_OK) {
		mac->stats.tx_err++;
		mac_log(mac, ONRP_MAC_LOG_WRN, "%s to 0x%08x: TX %s",
			u->kind == MAC_UTX_RESP	   ? "response"
			: u->kind == MAC_UTX_DATA ? "data"
						  : "release",
			(unsigned int)u->peer, onrp_phy_result_str(evt->result));
	}
	if (u->kind == MAC_UTX_RELEASE) {
		release_done(mac, u->peer, evt->result);
	} else if (u->kind == MAC_UTX_DATA) {
		mac_ft_ra_utx_done(mac, u->peer, u->seq, evt->result);
	}
}

uint32_t mac_ft_release_next(const struct onrp_mac *mac)
{
	uint32_t f = UINT32_MAX;

	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft->child[i];

		if (c->used && c->release_pending && c->release_frame < f) {
			f = c->release_frame;
		}
	}
	return f;
}

void mac_ft_release_due(struct onrp_mac *mac, uint32_t f)
{
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		struct onrp_mac_child *c = &mac->ft->child[i];
		uint8_t pdu[ONRP_MAC_TB_MAX];

		if (!c->used || !c->release_pending || c->release_frame > f) {
			continue;
		}

		int len = mac_release_build(mac, &c->tx, c->long_id, c->release_cause,
					    mac_link_sec(mac, c), pdu, sizeof(pdu));
		uint8_t blk = c->alloc.block;
		int err = len < 0 ? len
				  : mac_ft_utx_send(mac, MAC_UTX_RELEASE, c->long_id, c->short_id, pdu,
						    (uint16_t)len, mac_sig_mcs(mac), c->release_frame, blk,
						    mac_alloc_dl(&mac->ft->fm, &c->alloc));

		if (err) {
			c->release_frame = UINT32_MAX; /* not again */
			release_done(mac, c->long_id, ONRP_PHY_ERR_NOT_SENT);
		} else {
			c->d.dl_busy = c->release_frame; /* no UL window there */
			c->release_frame = UINT32_MAX;   /* with the PHY */
		}
	}
}
