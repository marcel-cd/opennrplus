// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC PDU codec: the Load Info IE (TS 103 636-4 6.4.3.10), in a Network
 * or Cluster Beacon. Octet 0: 4 reserved bits, then Max assoc (the
 * maximum is a 16 bit field), RD PT load, RACH load and Channel load
 * (their fields are present). Then the traffic load, the maximum number
 * of associated RDs, the share of them in FT mode, and the fields the
 * flags name. A share is 0x00 (0 %) to 0xFF (100 %).
 */

#include <onrp/util.h>

#include "codec.h"

#define F_MAX16   0x08U
#define F_PT      0x04U
#define F_RACH    0x02U
#define F_CHANNEL 0x01U

int mac_enc_load_info(const struct onrp_mac_load_info *x, struct mac_wr *w)
{
	bool max16 = x->max_assoc > 0xFFU;

	w8(w, (max16 ? F_MAX16 : 0U) | (x->has_pt ? F_PT : 0U) | (x->has_rach ? F_RACH : 0U) |
		      (x->has_channel ? F_CHANNEL : 0U));
	w8(w, x->traffic);
	if (max16) {
		w16(w, x->max_assoc);
	} else {
		w8(w, x->max_assoc);
	}
	w8(w, x->ft_share);
	if (x->has_pt) {
		w8(w, x->pt_share);
	}
	if (x->has_rach) {
		w8(w, x->rach);
	}
	if (x->has_channel) {
		w8(w, x->free);
		w8(w, x->busy);
	}
	return 0;
}

int mac_dec_load_info(struct mac_rd *r, struct onrp_mac_load_info *x)
{
	uint8_t f = r8(r); /* the reserved bits: ignored */

	*x = (struct onrp_mac_load_info){.has_pt = (f & F_PT) != 0U,
					 .has_rach = (f & F_RACH) != 0U,
					 .has_channel = (f & F_CHANNEL) != 0U};
	x->traffic = r8(r);
	x->max_assoc = (f & F_MAX16) != 0U ? r16(r) : r8(r);
	x->ft_share = r8(r);
	if (x->has_pt) {
		x->pt_share = r8(r);
	}
	if (x->has_rach) {
		x->rach = r8(r);
	}
	if (x->has_channel) {
		x->free = r8(r);
		x->busy = r8(r);
	}
	return 0;
}

uint8_t onrp_mac_load_share(unsigned int n, unsigned int max)
{
	return max == 0U ? 0xFFU : (uint8_t)ONRP_MIN((n * 255U + max / 2U) / max, 255U);
}

unsigned int onrp_mac_load_count(uint8_t share, unsigned int max)
{
	return (share * max + 127U) / 255U;
}
