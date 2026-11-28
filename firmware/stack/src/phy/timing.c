// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * HARQ response timing (TS 103 636-4 5.5.1): subslot math on the
 * receiver's grid. No modem access, so a simulated PHY (and unit tests
 * on native_sim) can reuse it.
 */

#include <onrp/phy.h>

uint64_t onrp_phy_harq_resp_time(uint64_t stf_time, uint8_t subslots, uint64_t grid,
				  uint8_t delay)
{
	const uint64_t s = ONRP_PHY_SUBSLOT_TICKS;
	/* n = the subslot in which the reception ended. The packet's last
	 * GI carries no signal, so the reception is taken to end with the
	 * GI's start (impl. — 5.5.1 does not say whether the GI counts):
	 * a sender up to one GI late still maps to the subslot it aimed
	 * at, an early one up to a subslot minus GI. */
	uint64_t last = stf_time + (uint64_t)subslots * s - ONRP_PHY_GI_TICKS - 1;
	uint64_t phase = grid % s;
	/* Start of subslot n in the grid through `phase` (phase < s, so
	 * this stays unsigned even for `last` < phase). */
	uint64_t n_start = last - (last + s - phase) % s;

	return n_start + ((uint64_t)delay + 1U) * s;
}
