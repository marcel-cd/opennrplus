// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The physical header of a TX request (TS 103 636-4 6.2.1). Plain C, no
 * radio access: every backend builds its headers here, so all of them
 * put the same fields on air.
 */

#include <errno.h>
#include <string.h>

#include <onrp/phy.h>

int onrp_phy_tx_plcf(const struct onrp_phy_tx *tx, uint32_t network_id, uint16_t short_id,
		     struct onrp_phy_plcf *h)
{
	if (tx == NULL || h == NULL || tx->data == NULL || tx->len == 0 || tx->mcs > 4 ||
	    tx->tx_power > 15 || tx->hdr >= ONRP_PHY_HDR_COUNT) {
		return -EINVAL;
	}

	int subslots = onrp_phy_subslots_for(tx->mcs, tx->len);

	if (subslots < 0) {
		return -EMSGSIZE;
	}

	bool t1 = tx->hdr == ONRP_PHY_HDR_T1;

	/* Tables 6.2.1-1 (type 1), 6.2.1-2 (type 2, format 000), 6.2.1-2a
	 * (type 2, format 001). */
	memset(h, 0, sizeof(*h));
	h->type = t1 ? ONRP_PHY_PLCF_TYPE_1 : ONRP_PHY_PLCF_TYPE_2;
	h->format = tx->hdr == ONRP_PHY_HDR_T2_HARQ ? ONRP_PHY_FMT_HARQ
		    : t1                            ? 0U
						    : ONRP_PHY_FMT_NO_HARQ;
	h->short_network_id = network_id & 0xFF; /* 4.2.3.1 */
	h->tx_power = tx->tx_power;
	h->transmitter_id = short_id;
	h->receiver_id = t1 ? ONRP_PHY_SHORT_ID_BROADCAST : tx->receiver_id;
	h->mcs = tx->mcs;
	h->subslots = (uint8_t)subslots;
	h->nss = 0; /* one spatial stream */
	if (tx->hdr == ONRP_PHY_HDR_T2_HARQ) {
		h->harq = tx->harq;
	}
	if (!t1) {
		h->fb = tx->fb; /* 6.2.2 */
	}
	return 0;
}
