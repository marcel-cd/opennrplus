// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core: the text of association — the status line, a child, the
 * ONRP_MAC_IND_ASSOC indication. Plain C, times in ms / µs modulo 2^32
 * (no 64-bit printf conversions, status.c).
 */

#include <stdarg.h>
#include <stdio.h>

#include <onrp/mac/core.h>
#include <onrp/mac/msg.h>

#include "assoc_priv.h"

size_t mac_fmt(char *buf, size_t cap, size_t at, const char *fmt, ...)
{
	va_list ap;
	int n;

	va_start(ap, fmt);
	n = vsnprintf(at < cap ? buf + at : NULL, at < cap ? cap - at : 0, fmt, ap);
	va_end(ap);
	return n > 0 ? (size_t)n : 0;
}

static const char *reject_str(uint8_t cause)
{
	static const char *const names[] = {
		"no radio capacity", "no HW capacity", "Short RD ID conflict",
		"non-secured not accepted", "other", "security error",
	};

	return cause < sizeof(names) / sizeof(names[0]) ? names[cause] : "reserved";
}

/* What its Association Request said (6.4.2.4). */
static const char *facts_str(bool power_const, bool ft_mode)
{
	return power_const && ft_mode ? "power constrained, FT mode"
	       : power_const	      ? "power constrained"
	       : ft_mode	      ? "FT mode"
				      : "no power constraints";
}

/* The link beyond its allocation. */
static size_t link_fmt(const struct onrp_airtime_link *l, char *buf, size_t cap, size_t at)
{
	return mac_fmt(buf, cap, at, "%s%s",
		       l->repetition == 0 ? ", random access only" : "",
		       l->always_listen ? ", always listening" : "");
}

static size_t alloc_fmt(const struct onrp_mac_alloc_info *a, char *buf, size_t cap, size_t at)
{
	if (!a->valid) {
		return mac_fmt(buf, cap, at, "no allocation");
	}
	return mac_fmt(buf, cap, at,
		       "UL subslot %u, DL subslot %u (%u each), every %u frames, listen every %u, "
		       "first SFN %u, next SFN %u at %u us",
		       a->ul_start, a->dl_start, a->len, a->repeat, a->listen_every, a->first_sfn,
		       a->next_sfn, (unsigned int)ONRP_PHY_TICKS_TO_US(a->next_time));
}

int mac_status_assoc_format(const struct onrp_mac_status *st, char *buf, size_t cap)
{
	const struct onrp_mac_stats *x = &st->stats;
	size_t n = 0;

	if (st->role == ONRP_MAC_ROLE_FT) {
		const struct onrp_mac_fmap_info *f = &st->fmap;

		n += mac_fmt(buf, cap, n,
			     "children %u/%u, requests %u (accepted %u, rejected %u), releases %u, "
			     "MIC errors %u, replays %u; ",
			     st->children, st->children_max, (unsigned int)x->assoc_req,
			     (unsigned int)x->assoc_ok, (unsigned int)x->assoc_rej,
			     (unsigned int)x->releases, (unsigned int)x->sec_err,
			     (unsigned int)x->replay);
		/* No door before the cell has its frame map (a MAC still down). */
		if (f->door_len == 0U) {
			n += mac_fmt(buf, cap, n, "no door subslots");
		} else {
			n += mac_fmt(buf, cap, n, "door subslots %u-%u (%u announced), %u blocks of %u",
				     f->door_start, f->door_start + f->door_len - 1U,
				     f->door_ann_len, f->blocks, f->pitch);
		}
		if (st->join_left_s == ONRP_MAC_JOIN_UNTIL_CLOSED) {
			n += mac_fmt(buf, cap, n, "; joining open until closed");
		} else if (st->join_left_s > 0U) {
			n += mac_fmt(buf, cap, n, "; joining open, %u s left",
				     (unsigned int)st->join_left_s);
		} else {
			n += mac_fmt(buf, cap, n, "; joining closed");
		}
		return (int)n;
	}
	n += mac_fmt(buf, cap, n, "association %s", onrp_mac_assoc_state_str(st->assoc));
	if (st->assoc == ONRP_MAC_ASSOC_DONE) {
		n += mac_fmt(buf, cap, n, ": ");
		n += alloc_fmt(&st->alloc, buf, cap, n);
	} else if (st->assoc == ONRP_MAC_ASSOC_HOLD) {
		n += mac_fmt(buf, cap, n, " (%u ms)", (unsigned int)st->hold_ms);
	}
	n += mac_fmt(buf, cap, n, "; RA sent %u, LBT busy %u, no response %u, CW %u, MIC errors %u",
		     (unsigned int)x->ra_tx, (unsigned int)x->ra_busy, (unsigned int)x->ra_noresp,
		     st->cw, (unsigned int)x->sec_err);
	/* Answers that came and were not taken, by why. */
	n += mac_fmt(buf, cap, n,
		     "; answers dropped: %u late, %u not waited for, %u from another FT",
		     (unsigned int)x->resp_late, (unsigned int)x->resp_state,
		     (unsigned int)x->resp_sender);
	return (int)n;
}

int onrp_mac_child_format(const struct onrp_mac_child_info *c, char *buf, size_t cap)
{
	size_t n = mac_fmt(buf, cap, 0, "0x%08x (0x%04x) %s, profile %s",
			   (unsigned int)c->long_id, c->short_id,
			   facts_str(c->power_const, c->ft_mode),
			   c->profile != NULL ? c->profile : "-");

	n += link_fmt(&c->link, buf, cap, n);
	n += mac_fmt(buf, cap, n, ", %s, block %u: ",
		     c->sec != ONRP_MAC_LINK_PLAIN ? "mode 1" : c->pledge ? "pledge, plain" : "plain",
		     c->alloc.block);
	n += alloc_fmt(&c->alloc, buf, cap, n);
	n += mac_fmt(buf, cap, n, "; seen %u ms ago, RSSI %d dBm, SNR %d dB, downlink MCS%u%s",
		     (unsigned int)c->last_seen_ms, c->rssi_2 / 2, c->snr / 4, c->mcs,
		     c->release_pending ? ", release pending" : "");
	if (c->sec == ONRP_MAC_LINK_HPC) {
		n += mac_fmt(buf, cap, n, ", link HPC");
	}
	if (c->t2_valid) {
		n += mac_fmt(buf, cap, n, ", T2 %d ticks", (int)c->t2_corr);
	}
	if (c->queued != 0) {
		n += mac_fmt(buf, cap, n, ", %u DL queued", c->queued);
	}
	return (int)n;
}

int mac_assoc_ind_format(const struct onrp_mac_assoc_ind *a, char *buf, size_t cap)
{
	bool ft = a->role == ONRP_MAC_ROLE_FT;
	size_t n;

	switch (a->event) {
	case ONRP_MAC_ASSOC_ACCEPTED:
		n = mac_fmt(buf, cap, 0,
			    ft ? "child 0x%08x (0x%04x) joined, %s, profile %s"
			       : "associated to FT 0x%08x (0x%04x), %s",
			    (unsigned int)a->peer_long_id, a->peer_short_id,
			    facts_str(a->power_const, a->ft_mode),
			    a->profile != NULL ? a->profile : "-");
		n += link_fmt(&a->link, buf, cap, n);
		n += mac_fmt(buf, cap, n, "%s: ",
			     a->pledge ? ", as a pledge (no MAC security, join only)" : "");
		return (int)(n + alloc_fmt(&a->alloc, buf, cap, n));
	case ONRP_MAC_ASSOC_REJECTED:
		return (int)mac_fmt(buf, cap, 0,
				    ft ? "request of 0x%08x (0x%04x) rejected: %s, rejectTime %u s"
				       : "FT 0x%08x (0x%04x) rejected us: %s, again in %u s",
				    (unsigned int)a->peer_long_id, a->peer_short_id,
				    reject_str(a->cause), a->reject_time_s);
	case ONRP_MAC_ASSOC_UNANSWERED:
		return (int)mac_fmt(buf, cap, 0,
				    "FT 0x%08x (0x%04x) answered none of its Association Requests",
				    (unsigned int)a->peer_long_id, a->peer_short_id);
	case ONRP_MAC_ASSOC_RELEASED:
		return (int)mac_fmt(buf, cap, 0, "association with 0x%08x released by %s, cause %u",
				    (unsigned int)a->peer_long_id, a->by_peer ? "the peer" : "us",
				    a->cause);
	default:
		return (int)mac_fmt(buf, cap, 0,
				    ft ? "child 0x%08x (0x%04x) lost: silent too long"
				       : "association with FT 0x%08x (0x%04x) lost",
				    (unsigned int)a->peer_long_id, a->peer_short_id);
	}
}
