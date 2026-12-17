// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * pingpong settings: the defaults, the check of a role's settings
 * against each other and the power profile, and the profile per role.
 */

#include <stddef.h>

#include <zephyr/sys/util.h>

#include <onrp/phy.h>

#include "pingpong.h"
#include "pingpong_priv.h"
#include "pingpong_sync.h"

struct pingpong_cfg pp_cfg = {
	.interval_ms = 1000,
	.offset_slots = 12, /* 5 ms */
	.guard_us = 200,
	.lead_us = 2000,
	.size = PP_MSG_LEN,
	.peer = ONRP_PHY_SHORT_ID_BROADCAST,
	.beacon_ms = 1000,
	.mcs = 1,
	.tx_power = 7, /* 0 dBm — bench distance */
	.profile = PINGPONG_PROFILE_AUTO,
	.lbt = false,
	.verbose = true,
};

struct pingpong_cfg *pingpong_cfg(void)
{
	return &pp_cfg;
}

/* Beacon mode (ft / pt). */
static const char *sync_cfg_check(enum pingpong_role r)
{
	uint32_t transition = pp_gap_ticks();
	uint64_t guard = ONRP_PHY_US_TO_TICKS(pp_cfg.guard_us);
	uint32_t up = pp_pkt_ticks(pp_cfg.mcs, uplink_size());
	uint32_t ack = pp_pkt_ticks(pp_cfg.mcs, ack_size());
	uint64_t lead = pingpong_lead_ticks();

	if (up == 0 || ack == 0 || uplink_size() > PP_MAX_SIZE) {
		return "size doesn't fit a packet at this MCS (see 'pp tbs')";
	}
	if (pp_offset_ticks() < (uint64_t)up + guard + transition) {
		return "offset too short: the ACK window would overlap the uplink";
	}
	if (r == PINGPONG_FT) {
		if (pp_cfg.beacon_ms < 50 || pp_cfg.beacon_ms % 10 != 0) {
			return "beacon period must be a multiple of 10 ms, at least 50 ms";
		}
		/* The uplink sits halfway between beacons; its ACK must fit
		 * before the next beacon's scheduling margin. */
		if (ONRP_PHY_MS_TO_TICKS(pp_cfg.beacon_ms) / 2 <
		    pp_offset_ticks() + ack + 2 * lead + FT_MARGIN_TICKS) {
			return "beacon period too short for this offset";
		}
	}
	return NULL;
}

int pingpong_cfg_check(enum pingpong_role r, const char **why)
{
	const char *w = NULL;
	enum onrp_phy_profile m = onrp_phy_profile(pp_phy);

	if (pp_cfg.lbt && m == ONRP_PHY_PROFILE_STANDBY_NO_LBT) {
		w = "LBT is not available in the standby-no-lbt profile";
	} else if (r == PINGPONG_FT || r == PINGPONG_PT) {
		w = sync_cfg_check(r);
	} else if (r == PINGPONG_PING) {
		uint32_t pkt = pp_pkt_ticks(pp_cfg.mcs, pp_cfg.size);
		uint64_t guard = ONRP_PHY_US_TO_TICKS(pp_cfg.guard_us);
		uint32_t transition = pp_gap_ticks();

		if (pp_cfg.size < PP_MSG_LEN || pp_cfg.size > PP_MAX_SIZE || pkt == 0) {
			w = "size doesn't fit a packet at this MCS (see 'pp tbs')";
		} else if (pp_offset_ticks() < (uint64_t)pkt + guard + transition) {
			w = "offset too short: the RX window would overlap the ping";
		} else if (ONRP_PHY_MS_TO_TICKS(pp_cfg.interval_ms) <
			   pp_offset_ticks() + pkt + guard + pingpong_lead_ticks()) {
			w = "interval shorter than one exchange";
		}
	}

	if (why != NULL) {
		*why = w;
	}
	return w != NULL ? -EINVAL : 0;
}

enum onrp_phy_profile pingpong_profile_for(enum pingpong_role r)
{
	if (pp_cfg.profile < ONRP_PHY_PROFILE_COUNT) {
		return (enum onrp_phy_profile)pp_cfg.profile;
	}
	switch (r) {
	case PINGPONG_FT:
	case PINGPONG_PONG:
		return ONRP_PHY_PROFILE_IMMEDIATE;
	default:
		return pp_cfg.lbt ? ONRP_PHY_PROFILE_STANDBY_LBT : ONRP_PHY_PROFILE_STANDBY_NO_LBT;
	}
}
