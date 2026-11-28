// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * What the modem reports about itself: capabilities, bands and latency
 * info. Asked for while the PHY is deactivated (nrf91_power.c), copied
 * from the answer events in the modem ISR, read through
 * onrp_phy_caps() / onrp_phy_latency().
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

#include <nrf_modem_dect_phy.h>

#include <onrp/phy.h>

#include "nrf91_priv.h"

LOG_MODULE_DECLARE(onrp_phy, CONFIG_ONRP_PHY_LOG_LEVEL);

static struct onrp_phy_latency latency;
static struct onrp_phy_caps caps;

/* ---- Answer events (ISR context) ------------------------------------------ */

void nrf91_latency_copy(const struct nrf_modem_dect_phy_latency_info *li)
{
	struct onrp_phy_latency *l = &latency;

	for (int m = 0; m < ONRP_PHY_MODE_COUNT; m++) {
		l->mode[m].op_transition = li->radio_mode[m].scheduled_operation_transition;
		l->mode[m].op_startup = li->radio_mode[m].scheduled_operation_startup;
		for (int n = 0; n < ONRP_PHY_MODE_COUNT; n++) {
			l->mode[m].mode_transition[n] = li->radio_mode[m].radio_mode_transition[n];
		}
	}
	l->rx_idle_to_active = li->operation.receive.idle_to_active;
	l->rx_active_to_idle = li->operation.receive.active_to_idle_rx;
	l->rx_rssi_active_to_idle = li->operation.receive.active_to_idle_rx_rssi;
	l->rssi_active_to_idle = li->operation.receive.active_to_idle_rssi;
	l->tx_idle_to_active = li->operation.transmit.idle_to_active;
	l->tx_active_to_idle = li->operation.transmit.active_to_idle;
	l->activation = li->stack.activation;
	l->deactivation = li->stack.deactivation;
	l->valid = true;
}

void nrf91_caps_copy(const struct nrf_modem_dect_phy_capability *c)
{
	struct onrp_phy_caps *k = &caps;

	k->dect_version = c->dect_version;
	k->variant_count = MIN(c->variant_count, ONRP_PHY_CAPS_VARIANTS);
	for (int i = 0; i < k->variant_count; i++) {
		k->variant[i].rx_spatial_streams = c->variant[i].rx_spatial_streams;
		k->variant[i].rx_tx_diversity = c->variant[i].rx_tx_diversity;
		k->variant[i].mcs_max = c->variant[i].mcs_max;
		k->variant[i].harq_soft_buf_size = c->variant[i].harq_soft_buf_size;
		k->variant[i].harq_process_count_max = c->variant[i].harq_process_count_max;
		k->variant[i].harq_feedback_delay = c->variant[i].harq_feedback_delay;
		k->variant[i].mu = c->variant[i].mu;
		k->variant[i].beta = c->variant[i].beta;
	}
	k->valid = true;
}

void nrf91_bands_copy(const struct nrf_modem_dect_phy_band_get_event *b)
{
	struct onrp_phy_caps *k = &caps;

	k->supported_bands = b->supported_bands;
	k->band_count = b->band != NULL ? MIN(b->band_count, ONRP_PHY_CAPS_BANDS) : 0;
	for (int i = 0; i < k->band_count; i++) {
		k->band[i].group = b->band[i].band_group_index;
		k->band[i].number = b->band[i].band_number;
		k->band[i].rx_gain_db = b->band[i].rx_gain;
		k->band[i].power_class = b->band[i].power_class;
		k->band[i].min_carrier = b->band[i].min_carrier;
		k->band[i].max_carrier = b->band[i].max_carrier;
	}
	k->bands_valid = true;
}

/* ---- Requests (thread, PHY deactivated) ------------------------------------ */

static void caps_log(void)
{
	const struct onrp_phy_caps *c = &caps;

	if (!c->valid) {
		LOG_WRN("no capability info from the modem");
	}
	for (int i = 0; i < c->variant_count; i++) {
		LOG_INF("caps: DECT v%u, mu %u beta %u: RX MCS <= %u, %u stream(s), TX div %u",
			c->dect_version, c->variant[i].mu, c->variant[i].beta, c->variant[i].mcs_max,
			c->variant[i].rx_spatial_streams, c->variant[i].rx_tx_diversity);
		LOG_INF("caps: HARQ %u processes, soft buffer %u B, feedback delay %u subslots",
			c->variant[i].harq_process_count_max, c->variant[i].harq_soft_buf_size,
			c->variant[i].harq_feedback_delay);
	}
	for (int i = 0; i < c->band_count; i++) {
		LOG_INF("band %u (group %u): carriers %u..%u, power class %u, RX gain %d dB",
			c->band[i].number, c->band[i].group, c->band[i].min_carrier,
			c->band[i].max_carrier, c->band[i].power_class, c->band[i].rx_gain_db);
	}
}

/* Bands are only served while deactivated. Not fatal: callers fall back
 * to defaults. */
void nrf91_caps_read(void)
{
	memset(&caps, 0, sizeof(caps));
	nrf91_ctrl_begin(NRF_MODEM_DECT_PHY_EVT_CAPABILITY);
	(void)nrf91_ctrl_end(nrf_modem_dect_phy_capability_get(), "capability");
	nrf91_ctrl_begin(NRF_MODEM_DECT_PHY_EVT_BANDS);
	(void)nrf91_ctrl_end(nrf_modem_dect_phy_band_get(), "bands");
	caps_log();
}

/* Only served while deactivated. Not fatal: callers fall back to their
 * own margins. */
void nrf91_latency_read(void)
{
	nrf91_ctrl_begin(NRF_MODEM_DECT_PHY_EVT_LATENCY);
	(void)nrf91_ctrl_end(nrf_modem_dect_phy_latency_get(), "latency");
}

/* ---- API --------------------------------------------------------------------- */

const struct onrp_phy_latency *onrp_phy_latency(void)
{
	return &latency;
}

const struct onrp_phy_caps *onrp_phy_caps(void)
{
	return &caps;
}
