// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The sim PHY backend: the operations table (onrp/phy/port.h), the
 * radio's defaults and its control calls — init, power, profile,
 * identities, capabilities, HARQ settings, time. Operations are in
 * sim_ops.c, receptions in sim_rx.c.
 */

#include <errno.h>

#include "sim_priv.h"

/* The nRF9151 with the PHY firmware as measured on the bench
 * (2026-11-28, doc/stack/mac.org "Hardware values"): band 1 (carriers
 * 1657..1677, TS 103 636-2) at power class II = 21 dBm, HARQ D = 2,
 * 8 processes, 25 344 B soft buffer; the scheduling lead per power
 * profile and the largest gap between two operations it reported. */
static const struct onrp_phy_caps sim_caps_default = {
	.release = 2,
	.mu = 1,
	.beta = 1,
	.mcs_max = 4,
	.spatial_streams = 1,
	.harq_processes = 8,
	.harq_delay = ONRP_PHY_HARQ_DELAY_DEFAULT,
	.harq_soft_buf = 25344,
	.band_count = 1,
	.band = {{.group = 0, .number = 1, .carrier_min = 1657, .carrier_max = 1677,
		  .power_class = 2, .tx_power_max_dbm = 21, .rx_gain_db = 0}},
	.timing = {
		[ONRP_PHY_PROFILE_IMMEDIATE] = {.lead = {29030, 24192, 24192}, .gap = 26956},
		[ONRP_PHY_PROFILE_STANDBY_LBT] = {.lead = {116812, 111974, 111974}, .gap = 26956},
		[ONRP_PHY_PROFILE_STANDBY_NO_LBT] = {.lead = {71884, 67046, 67046}, .gap = 26956},
	},
	.harq_budget = 3456,
	.valid = true,
	.timing_valid = true,
};

static struct sim_node *node_of(const struct onrp_phy *phy)
{
	return (struct sim_node *)phy->ctx;
}

void sim_radio_reset(struct sim_node *n)
{
	n->phy = (struct onrp_phy){.ops = &sim_phy_ops, .ctx = n};
	n->inited = false;
	n->power = ONRP_PHY_POWER_OFF;
	n->profile = ONRP_PHY_PROFILE_IMMEDIATE;
	/* Distinct per node until the MAC picks its random one. */
	n->short_id = (uint16_t)(0x1001U + n->ix);
	n->caps = sim_caps_default;
	n->harq_delay = n->caps.harq_delay;
}

void sim_deliver(struct sim_node *n, const struct onrp_phy_evt *e)
{
	uint64_t rec[5] = {n->ix, e->type, e->handle, e->time,
			   (uint64_t)e->result | ((uint64_t)e->rx_err << 8)};

	if (sim_stall_hold(n, e)) {
		return; /* its thread is held up (sim_stall.c) */
	}
	sim_trace(n->w, rec, sizeof(rec));
	if (e->type == ONRP_PHY_EVT_RX || e->type == ONRP_PHY_EVT_RX_ERR) {
		uint64_t rx[5] = {e->rx.stf_time, (uint64_t)(int64_t)e->rx.rssi_2,
				  (uint64_t)(int64_t)e->rx.snr, e->rx.len,
				  e->rx.plcf.transmitter_id};

		sim_trace(n->w, rx, sizeof(rx));
		sim_trace(n->w, e->rx.data, e->rx.len);
	} else if (e->type == ONRP_PHY_EVT_RSSI) {
		sim_trace(n->w, e->rssi.subslot, e->rssi.n);
	}
	onrp_phy_deliver(&n->phy, e);
}

bool sim_carrier_ok(const struct sim_node *n, uint16_t c)
{
	for (int i = 0; i < n->caps.band_count; i++) {
		if (c >= n->caps.band[i].carrier_min && c <= n->caps.band[i].carrier_max) {
			return true;
		}
	}
	return false;
}

/* ---- Control ------------------------------------------------------------------ */

static int sim_init(struct onrp_phy *phy, const struct onrp_phy_cfg *cfg, onrp_phy_evt_cb_t cb,
		    void *user)
{
	struct sim_node *n = node_of(phy);

	if (n->inited) {
		return -EALREADY;
	}
	/* TS 103 636-4 4.2.3.1: neither part of the Network ID is zero. */
	if (cfg == NULL || cb == NULL || cfg->profile >= ONRP_PHY_PROFILE_COUNT ||
	    (cfg->network_id & 0xFFU) == 0 || (cfg->network_id >> 8) == 0 ||
	    !sim_carrier_ok(n, cfg->carrier)) {
		return -EINVAL;
	}
	phy->cb = cb;
	phy->user = user;
	n->inited = true;
	n->network_id = cfg->network_id;
	n->carrier = cfg->carrier;
	n->profile = cfg->profile;
	n->power = ONRP_PHY_POWER_ON;
	return 0;
}

static int sim_power_set(struct onrp_phy *phy, enum onrp_phy_power p)
{
	struct sim_node *n = node_of(phy);

	if (!n->inited) {
		return -EAGAIN;
	}
	if (p > ONRP_PHY_POWER_OFF) {
		return -EINVAL;
	}
	if (p != ONRP_PHY_POWER_ON) {
		sim_ops_cancel_all(n);
	}
	n->power = p;
	return 0;
}

static enum onrp_phy_power sim_power(const struct onrp_phy *phy)
{
	return node_of(phy)->power;
}

static int sim_profile_set(struct onrp_phy *phy, enum onrp_phy_profile p)
{
	struct sim_node *n = node_of(phy);

	if (!n->inited) {
		return -EAGAIN;
	}
	if (p >= ONRP_PHY_PROFILE_COUNT) {
		return -EINVAL;
	}
	for (int i = 0; i < SIM_MAX_OPS; i++) {
		if (n->ops[i].kind != SIM_OP_FREE) {
			return -EBUSY;
		}
	}
	n->profile = p;
	return 0;
}

static enum onrp_phy_profile sim_profile(const struct onrp_phy *phy)
{
	return node_of(phy)->profile;
}

static int sim_time_get(struct onrp_phy *phy, uint64_t *now)
{
	struct sim_node *n = node_of(phy);

	if (!n->inited || n->power != ONRP_PHY_POWER_ON) {
		return -EAGAIN;
	}
	if (now != NULL) {
		*now = sim_now_local(n);
	}
	return 0;
}

static uint16_t sim_short_id(const struct onrp_phy *phy)
{
	return node_of(phy)->short_id;
}

static int sim_short_id_set(struct onrp_phy *phy, uint16_t id)
{
	/* TS 103 636-4 4.2.3.3: 0x0000 reserved, 0xFFFF broadcast. */
	if (id == 0x0000U || id == ONRP_PHY_SHORT_ID_BROADCAST) {
		return -EINVAL;
	}
	node_of(phy)->short_id = id;
	return 0;
}

static uint32_t sim_network_id(const struct onrp_phy *phy)
{
	return node_of(phy)->network_id;
}

static int sim_network_id_set(struct onrp_phy *phy, uint32_t id)
{
	/* TS 103 636-4 4.2.3.1: neither part of the Network ID is zero. */
	if ((id & 0xFFU) == 0 || (id >> 8) == 0) {
		return -EINVAL;
	}
	node_of(phy)->network_id = id;
	return 0;
}

static uint16_t sim_carrier(const struct onrp_phy *phy)
{
	return node_of(phy)->carrier;
}

static int sim_carrier_set(struct onrp_phy *phy, uint16_t carrier)
{
	struct sim_node *n = node_of(phy);

	if (!sim_carrier_ok(n, carrier)) {
		return -EINVAL;
	}
	n->carrier = carrier;
	return 0;
}

static const struct onrp_phy_caps *sim_caps(const struct onrp_phy *phy)
{
	return &node_of(phy)->caps;
}

static int sim_harq_responder_set(struct onrp_phy *phy, onrp_phy_harq_responder_t fn, void *user)
{
	struct sim_node *n = node_of(phy);

	/* One thread: nothing runs concurrently with the responder. */
	n->harq_fn = fn;
	n->harq_user = user;
	return 0;
}

static int sim_harq_timing_set(struct onrp_phy *phy, uint64_t grid, uint8_t delay)
{
	struct sim_node *n = node_of(phy);

	if (delay > ONRP_PHY_HARQ_DELAY_MAX) {
		return -EINVAL;
	}
	n->harq_grid_set = true;
	n->harq_grid = grid;
	n->harq_delay = delay;
	return 0;
}

static uint8_t sim_harq_delay(const struct onrp_phy *phy)
{
	return node_of(phy)->harq_delay;
}

static uint32_t sim_dropped_events(const struct onrp_phy *phy)
{
	(void)phy;
	return 0; /* the event loop has no queue to overflow per radio */
}

const struct onrp_phy_ops sim_phy_ops = {
	.init = sim_init,
	.power_set = sim_power_set,
	.power = sim_power,
	.profile_set = sim_profile_set,
	.profile = sim_profile,
	.time_get = sim_time_get,
	.tx = sim_op_tx,
	.rx = sim_op_rx,
	.rssi = sim_op_rssi,
	.cancel = sim_op_cancel,
	.short_id = sim_short_id,
	.short_id_set = sim_short_id_set,
	.network_id = sim_network_id,
	.network_id_set = sim_network_id_set,
	.carrier = sim_carrier,
	.carrier_set = sim_carrier_set,
	.caps = sim_caps,
	.harq_responder_set = sim_harq_responder_set,
	.harq_timing_set = sim_harq_timing_set,
	.harq_delay = sim_harq_delay,
	.dropped_events = sim_dropped_events,
};
