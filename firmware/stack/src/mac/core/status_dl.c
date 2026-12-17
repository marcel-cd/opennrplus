// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, FT: where its data to one child stands, as text for a shell
 * (<onrp/mac/assoc.h>): the TB in its HARQ process, what waits behind it,
 * the update's transfer slot, a move. A message that never reaches its
 * child shows here first.
 */

#include <errno.h>
#include <stdio.h>

#include <onrp/mac/core.h>

#include <onrp/util.h>

#include "data_priv.h"

int onrp_mac_child_dl_format(const struct onrp_mac *mac, uint32_t long_id, char *buf, size_t cap)
{
	static const char *const dl[] = {"none", "ready", "sent, its feedback awaited"};
	static const char *const xfer[] = {"none", "asked for", "to be told", "told",
					   "its end to be told"};
	const struct onrp_mac_child *c = NULL;
	unsigned int queued = 0;

	if (mac == NULL || mac->role != ONRP_MAC_ROLE_FT) {
		return -EINVAL;
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX && c == NULL; i++) {
		c = mac->ft.child[i].used && mac->ft.child[i].long_id == long_id ? &mac->ft.child[i]
										   : NULL;
	}
	if (c == NULL) {
		return -ENOENT;
	}
	for (unsigned int i = 0; i < ONRP_MAC_DL_QUEUE; i++) {
		queued += mac->ft.dlq[i].used && mac->ft.dlq[i].peer == long_id ? 1U : 0U;
	}
	int n = snprintf(buf, cap,
			 "DL TB %s (sent %u times, %u of them uncounted), %u queued; listened to "
			 "every %u from frame %u; transfer slot %s; %s",
			 c->d.dl_state < 3U ? dl[c->d.dl_state] : "?", c->d.dl_tx, c->d.dl_free,
			 queued, c->alloc.listen_every != 0U ? c->alloc.listen_every : 1U,
			 (unsigned int)c->alloc.first, c->xfer < 5U ? xfer[c->xfer] : "?",
			 c->moving ? "moving to a new slot" : "in its slot");

	if (n < 0 || !c->lk.always_listen) {
		return n;
	}
	/* A child that listens: its TB at once (ft_ra.c). */
	return n + snprintf(buf + ONRP_MIN((size_t)n, cap), cap > (size_t)n ? cap - (size_t)n : 0U,
			    "; at once: %s, %u tries without a free block, %u failed (last %d)",
			    c->d.dl_utx ? "a TB with the radio"
			    : c->d.held ? "held (its memory full)"
			    : c->d.dl_try != 0U ? "due" : "nothing due",
			    c->d.dl_noblock, c->d.dl_fails, c->d.dl_err);
}
