// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Transport block sizes (TS 103 636-3 5.3) and packet length for a
 * payload. No modem access, so a simulated PHY (and unit tests on
 * native_sim) can reuse it.
 */

#include <errno.h>

#include <zephyr/sys/util.h>

#include <onrp/phy.h>

/* Transport block size in bits, μ = 1, β = 1, one spatial stream,
 * TS 103 636-3 5.3. Row = MCS 0..4, column = packet length 1..16
 * subslots. 0 = nothing fits, -1 = not supported. */
static const int16_t tbs_bits[5][ONRP_PHY_MAX_SUBSLOTS] = {
	/* MCS0 */ {0, 136, 264, 400, 536, 664, 792, 920,
		    1064, 1192, 1320, 1448, 1576, 1704, 1864, 1992},
	/* MCS1 */ {32, 296, 552, 824, 1096, 1352, 1608, 1864,
		    2104, 2360, 2616, 2872, 3128, 3384, 3704, 3960},
	/* MCS2 */ {56, 456, 856, 1256, 1640, 2024, 2360, 2744,
		    3192, 3576, 3960, 4320, 4768, 5152, 5536, -1},
	/* MCS3 */ {88, 616, 1128, 1672, 2168, 2680, 3192, 3704,
		    4256, 4768, 5280, -1, -1, -1, -1, -1},
	/* MCS4 */ {144, 936, 1736, 2488, 3256, 4024, 4832, 5600,
		    -1, -1, -1, -1, -1, -1, -1, -1},
};

int onrp_phy_tbs_bytes(uint8_t mcs, uint8_t subslots)
{
	if (mcs >= ARRAY_SIZE(tbs_bits) || subslots == 0 ||
	    subslots > ONRP_PHY_MAX_SUBSLOTS) {
		return -EINVAL;
	}

	int16_t bits = tbs_bits[mcs][subslots - 1];

	return bits < 0 ? -ENOTSUP : bits / 8;
}

int onrp_phy_subslots_for(uint8_t mcs, size_t len)
{
	if (mcs >= ARRAY_SIZE(tbs_bits)) {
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
