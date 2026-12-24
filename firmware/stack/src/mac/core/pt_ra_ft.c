// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core, PT: the FT its random access goes to, and that one's grid
 * (pt_ra.c, pt_ra_plan.c): the one it follows (pt_grid.c), or the one a
 * router tries beside its association (pt_try.c) — frame 0 starts at the
 * Cluster Beacon it was heard with last, at the rate its beacons showed
 * (pt_look_eval.c).
 */

#include <onrp/mac/core.h>

#include "data_priv.h"

const struct onrp_mac_ft_seen *mac_pt_ra_ft(const struct onrp_mac *mac)
{
	return mac->pt->look.trying ? &mac->pt->look.tgt : &mac->pt->ft;
}

uint32_t mac_pt_ra_period(const struct onrp_mac *mac)
{
	return mac->pt->look.trying ? mac_pt_period_of(mac, &mac->pt->look.tgt) : mac->pt->period;
}

uint64_t mac_pt_ra_frame_start(const struct onrp_mac *mac, uint32_t f)
{
	const struct onrp_mac_pt_look *lk = &mac->pt->look;
	int64_t span = (int64_t)f * ONRP_PHY_FRAME_TICKS;

	return lk->trying ? lk->tgt.cb_stf + (uint64_t)(span + span * lk->drift_ppb / 1000000000LL)
			  : mac_pt_frame_start(mac, f);
}

uint32_t mac_pt_ra_frame_of(const struct onrp_mac *mac, uint64_t t)
{
	uint64_t t0 = mac->pt->look.tgt.cb_stf;

	/* The rate over seconds is far below a frame: nominal frames. */
	return !mac->pt->look.trying ? mac_pt_frame_of(mac, t)
	       : t > t0		     ? (uint32_t)((t - t0) / ONRP_PHY_FRAME_TICKS)
				     : 0U;
}

uint16_t mac_pt_ra_carrier(const struct onrp_mac *mac, uint64_t t)
{
	return mac->pt->look.trying ? mac->pt->look.tgt.carrier : mac_pt_carrier(mac, t);
}

uint8_t mac_pt_ra_delay(const struct onrp_mac *mac)
{
	return mac->pt->look.trying ? mac->pt->look.tgt.harq_delay : mac->pt->ra.ft_delay;
}

uint64_t mac_pt_ra_cb(const struct onrp_mac *mac)
{
	return mac->pt->look.trying ? mac->pt->look.tgt.cb_stf
				    : mac_pt_frame_start(mac, mac->pt->cb_frame);
}
