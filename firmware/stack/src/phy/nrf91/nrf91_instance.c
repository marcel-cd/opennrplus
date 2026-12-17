// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The nrf91 backend's instance: the operations table of the PHY port
 * (onrp/phy/port.h) over the nrf91_op_* functions, and the getter. The
 * chip has one modem, so there is one instance; its state is the
 * nrf91_phy singleton (nrf91_core.c).
 */

#include <onrp/phy.h>
#include <onrp/phy/nrf91.h>

#include "nrf91_priv.h"

static const struct onrp_phy_ops nrf91_ops = {
	.init = nrf91_op_init,
	.power_set = nrf91_op_power_set,
	.power = nrf91_op_power,
	.profile_set = nrf91_op_profile_set,
	.profile = nrf91_op_profile,
	.time_get = nrf91_op_time_get,
	.tx = nrf91_op_tx,
	.rx = nrf91_op_rx,
	.rssi = nrf91_op_rssi,
	.cancel = nrf91_op_cancel,
	.short_id = nrf91_op_short_id,
	.short_id_set = nrf91_op_short_id_set,
	.network_id = nrf91_op_network_id,
	.network_id_set = nrf91_op_network_id_set,
	.carrier = nrf91_op_carrier,
	.carrier_set = nrf91_op_carrier_set,
	.caps = nrf91_op_caps,
	.harq_responder_set = nrf91_op_harq_responder_set,
	.harq_timing_set = nrf91_op_harq_timing_set,
	.harq_delay = nrf91_op_harq_delay,
	.dropped_events = nrf91_op_dropped_events,
};

struct onrp_phy nrf91_inst = {
	.ops = &nrf91_ops,
	.ctx = &nrf91_phy,
};

struct onrp_phy *onrp_phy_nrf91(void)
{
	return &nrf91_inst;
}

/* The power profiles in the modem's radio modes (onrp/phy/nrf91.h). */
enum nrf_modem_dect_phy_radio_mode nrf91_radio_mode(enum onrp_phy_profile p)
{
	switch (p) {
	case ONRP_PHY_PROFILE_STANDBY_LBT:
		return NRF_MODEM_DECT_PHY_RADIO_MODE_LOW_LATENCY_WITH_STANDBY;
	case ONRP_PHY_PROFILE_STANDBY_NO_LBT:
		return NRF_MODEM_DECT_PHY_RADIO_MODE_NON_LBT_WITH_STANDBY;
	case ONRP_PHY_PROFILE_IMMEDIATE:
	default:
		return NRF_MODEM_DECT_PHY_RADIO_MODE_LOW_LATENCY;
	}
}
