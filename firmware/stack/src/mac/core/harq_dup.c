// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core: a HARQ duplicate (TS 103 636-4 5.5.2: our ACK got lost, the
 * sender repeats the TB) — the same NDI and the same MAC SN as the TB
 * accepted last on its process; the 1-bit NDI alone aliases after two
 * lost TBs (dpdu.h).
 */

#include <errno.h>

#include "data_priv.h"

bool mac_harq_dup(const struct onrp_mac_harq_rx *s, const struct onrp_phy_plcf *h, int err,
		  const struct mac_dpdu_rx *d)
{
	uint8_t p = h->harq.process & 7U;
	uint8_t bit = (uint8_t)(1U << p);

	if (h->format != ONRP_PHY_FMT_HARQ || (s->valid & bit) == 0 ||
	    ((s->ndi & bit) != 0) != (h->harq.ndi != 0)) {
		return false;
	}
	return err == -EALREADY || (err == 0 && !d->secured && d->hdr.sn == s->sn[p]);
}

void mac_harq_took(struct onrp_mac_harq_rx *s, const struct onrp_phy_plcf *h, uint16_t sn)
{
	uint8_t p = h->harq.process & 7U;
	uint8_t bit = (uint8_t)(1U << p);

	if (h->format == ONRP_PHY_FMT_HARQ) {
		s->ndi = (uint8_t)((s->ndi & ~bit) | (h->harq.ndi ? bit : 0U));
		s->valid |= bit;
		s->sn[p] = sn;
	}
}
