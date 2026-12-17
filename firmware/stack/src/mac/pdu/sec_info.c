// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC Security Info IE — TS 103 636-4 cl. 6.4.3.1. The payload-length-0
 * form (short type 10000, cl. 5.9.1.3) has no payload; pdu.c handles it.
 */

#include "codec.h"

/* Table 6.4.3.1-1: only Version 00 (Mode 1); Table 6.4.3.1-2: IV types
 * 0011..1111 reserved. */
static bool sec_info_valid(const struct onrp_mac_sec_info *x)
{
	return x->version == 0 && x->key_index <= 3 &&
	       x->iv_type <= ONRP_MAC_IV_ONE_TIME_HPC_REQ;
}

int mac_enc_sec_info(const struct onrp_mac_sec_info *x, struct mac_wr *w)
{
	TX_CHECK(sec_info_valid(x));
	/* Fig. 6.4.3.1-1: Version (0-1), Key Index (2-3), Security IV type
	 * (4-7), HPC (32). */
	w8(w, ((uint32_t)x->version << 6) | ((uint32_t)x->key_index << 4) | x->iv_type);
	w32(w, x->hpc);
	return 0;
}

int mac_dec_sec_info(struct mac_rd *r, struct onrp_mac_sec_info *x)
{
	uint8_t o = r8(r);

	x->version = o >> 6;
	x->key_index = (o >> 4) & 0x3;
	x->iv_type = o & 0xF;
	x->hpc = r32(r);
	RX_CHECK(sec_info_valid(x));
	return 0;
}
