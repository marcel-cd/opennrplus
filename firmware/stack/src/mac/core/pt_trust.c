// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: the FTs it believes in (doc/stack/mesh.org section 6;
 * impl.; TS 103 636-4 5.8.5 NOTE 2 allows it for an FT whose answer had a
 * wrong Association Nonce). Anyone can send beacons with our Network ID and route cost
 * 0; only an answer with a valid seal shows that an FT is of the network.
 *
 *  - An FT that was followed and gave none — no answer, one it could not
 *    open, no door to ask at — is doubted for MAC_DOUBT_S: behind every
 *    other one the node may take, no backup, but asked all the same when
 *    there is no other. ONRP_MAC_DOUBTS of them, the one that ends first
 *    gives its place.
 *  - After one such FT the choice goes by what the node knows before it
 *    goes by cost: its last parent with a valid seal, then the backups,
 *    then the others. After two in a row only that parent stands out, one
 *    of the others is drawn: against a sender that takes a new ID each
 *    time no list helps, chance does — among those with room that meet the
 *    quality level, if there are any (rule A1, 5.1.4). A valid answer ends
 *    both. As long as every FT answers, nothing of this shows.
 *  - A member's way back in (rule K2) is a pledge: its link has no seal,
 *    anyone can take it. It goes by what the node knows from the start.
 *  - The last proven parent outlives a stop of the MAC and is passed on
 *    over a new start (onrp_mac_proven_set()); the rest starts anew.
 */

#include <errno.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "assoc_priv.h"

#define DRAW_AFTER 2U /* FTs in a row without a valid answer */

static bool doubted(const struct onrp_mac *mac, uint32_t long_id)
{
	for (unsigned int i = 0; i < ONRP_MAC_DOUBTS; i++) {
		const struct onrp_mac_pt_doubt *d = &mac->pt->doubt[i];

		if (d->long_id == long_id && d->until_s > mac_now_s(mac)) {
			return true;
		}
	}
	return false;
}

enum mac_trust mac_pt_trust(const struct onrp_mac *mac, uint32_t long_id)
{
	if (long_id == mac->proven) {
		return MAC_TRUST_PROVEN;
	}
	if (doubted(mac, long_id)) {
		return MAC_TRUST_DOUBT;
	}
	for (uint8_t b = 0; b < mac->pt->n_backup; b++) {
		if (mac->pt->backup[b].long_id == long_id) {
			return MAC_TRUST_BACKUP;
		}
	}
	return MAC_TRUST_NEW;
}

/* On its way back in (K2). */
static bool back_in(const struct onrp_mac *mac)
{
	return mac->pledge && mac->pledge_search.member;
}

/* Cost says nothing about an unknown FT any more. */
static bool draws(const struct onrp_mac *mac)
{
	return mac->pt->unproven >= DRAW_AFTER || back_in(mac);
}

enum mac_trust mac_pt_trust_rank(const struct onrp_mac *mac, uint32_t long_id)
{
	enum mac_trust t = mac_pt_trust(mac, long_id);

	/* Its own parent did not answer either (a key change missed, a link
	 * one way only): one among the others, not behind them. */
	if ((t == MAC_TRUST_PROVEN && doubted(mac, long_id)) ||
	    /* The backups may be of the kind that did not answer. */
	    (t == MAC_TRUST_BACKUP && draws(mac))) {
		t = MAC_TRUST_NEW;
	}
	if (t != MAC_TRUST_DOUBT && mac->pt->unproven == 0U && !back_in(mac)) {
		return MAC_TRUST_PROVEN;
	}
	return t;
}

struct onrp_mac_ft_seen *mac_pt_trust_place(struct onrp_mac *mac, uint32_t long_id)
{
	enum mac_trust t = mac_pt_trust(mac, long_id);
	struct onrp_mac_ft_seen *c = NULL;

	for (unsigned int i = 0; i < ONRP_MAC_CAND_MAX; i++) {
		enum mac_trust o = mac_pt_trust(mac, mac->pt->cand[i].long_id);

		if (o > t) {
			c = &mac->pt->cand[i];
			t = o;
		}
	}
	return c;
}

int mac_pt_trust_draw(const struct onrp_mac *mac, int best)
{
	const struct onrp_mac_pt_state *pt = mac->pt;
	int of[ONRP_MAC_CAND_MAX];
	uint32_t skip = 0;
	unsigned int n = 0, k;

	if (best < 0 || !draws(mac)) {
		return best;
	}
	k = mac_pt_class(mac, &pt->cand[best]);
	for (int i = best; i >= 0 && mac_pt_class(mac, &pt->cand[i]) == k;
	     i = mac_pt_pick(mac, skip)) {
		of[n++] = i;
		skip |= 1U << i;
	}
	return of[mac->env->random(mac->env->ctx) % n];
}

void mac_pt_trust_doubt(struct onrp_mac *mac, uint32_t long_id, uint32_t secs)
{
	struct onrp_mac_pt_state *pt = mac->pt;
	struct onrp_mac_pt_doubt *d = &pt->doubt[0];

	for (unsigned int i = 0; i < ONRP_MAC_DOUBTS; i++) {
		if (pt->doubt[i].long_id == long_id) {
			d = &pt->doubt[i];
			break;
		}
		if (pt->doubt[i].until_s < d->until_s) {
			d = &pt->doubt[i];
		}
	}
	*d = (struct onrp_mac_pt_doubt){.long_id = long_id, .until_s = mac_now_s(mac) + secs};
	for (uint8_t b = 0; b < pt->n_backup; b++) {
		if (pt->backup[b].long_id == long_id) {
			pt->backup[b] = pt->backup[--pt->n_backup];
			break;
		}
	}
}

void mac_pt_trust_left(struct onrp_mac *mac)
{
	struct onrp_mac_pt_state *pt = mac->pt;
	uint8_t st = pt->as.state;

	/* Associated, or it said no itself (a valid seal either way), or
	 * switched off: no word about the FT. */
	if ((mac->state != ONRP_MAC_STATE_SYNCED && mac->state != ONRP_MAC_STATE_ACQUIRE) ||
	    !mac_pt_assoc_wants(mac) ||
	    (st != ONRP_MAC_ASSOC_NONE && st != ONRP_MAC_ASSOC_RA && st != ONRP_MAC_ASSOC_WAIT)) {
		return;
	}
	pt->unproven += pt->unproven < UINT8_MAX;
	mac_pt_trust_doubt(mac, pt->ft.long_id, MAC_DOUBT_S);
	mac_log(mac, ONRP_MAC_LOG_INF, "PT: 0x%08x gave no valid answer: behind the others for %u s",
		(unsigned int)pt->ft.long_id, MAC_DOUBT_S);
}

void mac_pt_trust_took(struct onrp_mac *mac)
{
	struct onrp_mac_pt_state *pt = mac->pt;

	pt->unproven = 0;
	mac_pt_cheaper_not(mac, 0U);
	for (unsigned int i = 0; i < ONRP_MAC_DOUBTS; i++) {
		if (pt->doubt[i].long_id == pt->ft.long_id) {
			pt->doubt[i] = (struct onrp_mac_pt_doubt){0};
		}
	}
	if (mac_sec_on(mac)) {
		mac->proven = pt->ft.long_id;
	}
}

void mac_pt_trust_reset(struct onrp_mac *mac)
{
	struct onrp_mac_pt_state *pt = mac->pt;

	if (pt == NULL) {
		return; /* an FT */
	}
	for (unsigned int i = 0; i < ONRP_MAC_DOUBTS; i++) {
		pt->doubt[i] = (struct onrp_mac_pt_doubt){0};
	}
	pt->unproven = 0;
	pt->look.fails = 0;
	pt->look.not_before = 0;
}

int onrp_mac_proven_set(struct onrp_mac *mac, uint32_t long_id)
{
	if (mac == NULL) {
		return -EINVAL;
	}
	mac->proven = long_id;
	return 0;
}

uint32_t onrp_mac_proven(const struct onrp_mac *mac)
{
	return mac != NULL ? mac->proven : 0U;
}
