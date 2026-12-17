// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Transport block sizes (TS 103 636-3 5.3) and packet length for a
 * payload. Plain C, no radio access:
 * every backend and the simulator use it.
 */

#include <errno.h>

#include <onrp/phy.h>
#include <onrp/phy/tbs_table.h>
#include <onrp/util.h>

/* MCS 0..4: the table of <onrp/phy/tbs_table.h>. */
#define MCS_MAX 4U

int onrp_phy_tbs_bytes(uint8_t mcs, uint8_t subslots)
{
	if (mcs > MCS_MAX || subslots == 0 || subslots > ONRP_PHY_MAX_SUBSLOTS) {
		return -EINVAL;
	}

	int bits = ONRP_PHY_TBS_BITS(mcs, subslots);

	return bits < 0 ? -ENOTSUP : bits / 8;
}

int onrp_phy_subslots_for(uint8_t mcs, size_t len)
{
	if (mcs > MCS_MAX) {
		return -EINVAL;
	}
	for (uint8_t n = 1; n <= ONRP_PHY_MAX_SUBSLOTS; n++) {
		int bytes = onrp_phy_tbs_bytes(mcs, n);

		if (bytes < 0) {
			break;
		}
		if ((size_t)bytes >= len && bytes > 0) {
			return n;
		}
	}
	return -EMSGSIZE;
}
