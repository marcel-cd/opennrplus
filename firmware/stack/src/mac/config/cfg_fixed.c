// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The network's fixed settings (plan 4.10, <onrp/mac/config.h>): whether
 * they fit together. The Zephyr build checks the same from the settings
 * file (src/conf/); the MAC refuses an environment that does not pass.
 * Plain C.
 */

#include <errno.h>
#include <stddef.h>

#include <onrp/mac/config.h>
#include <onrp/mac/state.h>
#include <onrp/phy/types.h>
#include <onrp/phy/util.h>

static const char *check(const struct onrp_mac_fixed *f)
{
	/* The PHY sizes MCS 0..4 (TS 103 636-3 Table A-1, the nRF9151's). */
	if (f->mcs > 4) {
		return "MCS out of 0..4";
	}
	if (f->part_len < ONRP_MAC_PART_MIN || f->part_len > ONRP_MAC_PART_MAX) {
		return "part length out of 2..8 subslots";
	}
	if (onrp_phy_tbs_bytes(f->mcs, f->part_len) > (int)ONRP_PHY_RX_MAX_LEN) {
		return "the transport block of MCS and part length exceeds ONRP_PHY_RX_MAX_LEN";
	}
	/* Two parts: one by random access takes at most half the door; an
	 * Association Request fits it too. */
	if (f->door < 2U * f->part_len ||
	    onrp_phy_subslots_for(f->mcs, ONRP_MAC_PDU_MAX) > (int)f->door) {
		return "the door holds fewer than two parts";
	}
	/* The FT's grid: the door ends before the response block (fmap.c). */
	if (f->door > 32U) {
		return "door longer than 32 subslots";
	}
	if (f->security > 1) {
		return "security mode must be 0 or 1";
	}
	return NULL;
}

int onrp_mac_fixed_check(const struct onrp_mac_fixed *f, const char **why)
{
	const char *w = f != NULL ? check(f) : "no fixed settings";

	if (why != NULL) {
		*why = w;
	}
	return w != NULL ? -EINVAL : 0;
}
