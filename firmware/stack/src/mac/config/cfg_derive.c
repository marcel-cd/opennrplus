// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC network configuration (C2): from the keys to what the MAC runs on
 * and signals over the air — frame counts, field codes.
 */

#include <errno.h>
#include <string.h>

#include <onrp/mac/codes.h>
#include <onrp/mac/config.h>
#include <onrp/phy.h>

int onrp_mac_cfg_derive(const struct onrp_mac_cfg *c, struct onrp_mac_params *p,
			const char **why)
{
	int err = onrp_mac_cfg_validate(c, why);

	if (err) {
		return err;
	}
	memset(p, 0, sizeof(*p));
	/* A frame is 10 ms (μ = 1, TS 103 636-3 4.3); every coded beacon
	 * period is a whole number of frames. */
	p->cluster_period_frames = c->beacon.cluster_period_ms / 10U;
	p->network_period_frames = c->beacon.network_period_ms / 10U;
	p->cb_period_code = (uint8_t)onrp_mac_cb_period_code(c->beacon.cluster_period_ms);
	p->nb_period_code = (uint8_t)onrp_mac_nb_period_code(c->beacon.network_period_ms);
	p->count_to_trigger_code =
		(uint8_t)onrp_mac_code_find(ONRP_MAC_CODE_COUNT_TO_TRIGGER, c->beacon.count_to_trigger);
	p->rel_quality_code =
		(uint8_t)onrp_mac_code_find(ONRP_MAC_CODE_QUALITY_DB, c->beacon.rel_quality_db);
	p->min_quality_code =
		(uint8_t)onrp_mac_code_find(ONRP_MAC_CODE_QUALITY_DB, c->beacon.min_quality_db);
	/* PLCF TX power: the highest code at or below the configured dBm
	 * (Table 6.2.1-3a). */
	p->tx_power_code = onrp_phy_tx_power_code(c->radio.tx_power_dbm);
	/* 0 = scan (FT) / search (PT); else it overrides both. */
	p->carrier = c->radio.channel;
	p->reject_timer_code =
		(uint8_t)onrp_mac_code_find(ONRP_MAC_CODE_REJECT_TIMER_S, c->assoc.reject_time_s);
	p->ul_period_code =
		(uint8_t)onrp_mac_code_find(ONRP_MAC_CODE_UL_PERIOD_S, c->keepalive.ul_period_s);
	p->sr_validity_code = (uint8_t)onrp_mac_code_find(ONRP_MAC_CODE_SR_VALIDITY_S,
							   (int32_t)c->mesh.sr_validity_s);
	return 0;
}
