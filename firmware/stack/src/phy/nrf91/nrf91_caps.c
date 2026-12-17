// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * What the modem reports about itself: capabilities, bands and latency
 * info. Asked for while the PHY is deactivated (nrf91_power.c), copied
 * from the answer events in the modem ISR (the modem's own terms, kept
 * here), then turned into the port's capabilities in the standard's
 * terms (struct onrp_phy_caps, read through onrp_phy_caps()).
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

#include <nrf_modem_dect_phy.h>

#include <onrp/phy.h>

#include "nrf91_priv.h"

LOG_MODULE_DECLARE(onrp_phy, CONFIG_ONRP_PHY_LOG_LEVEL);

/* Maximum output power per RD power class, TS 103 636-2 Table 6.2.1-1
 * (class IV is 10 dBm, out of order in the table), index 0 = class I.
 * The modem reports the class counted from 1 (1 = class I): the nRF9151
 * says "2" for band 1 and sends at 21 dBm without TX_POWER_OVER_MAX_LIMIT
 * (bench, 2026-11-28), so 2 = class II = 21 dBm. */
static const int8_t class_max_dbm[8] = { 23, 21, 19, 10, 16, 13, 7, 0 };
/* Unknown class: the highest code of TS 103 636-4 Table 6.2.1-3a. */
#define NRF91_TX_POWER_MAX_DBM    23

static int8_t power_class_dbm(uint8_t power_class)
{
	return power_class >= 1U && power_class <= 8U ? class_max_dbm[power_class - 1U]
						       : NRF91_TX_POWER_MAX_DBM;
}
/* What the HARQ responder may take in the modem ISR (impl.: "a few tens
 * of µs", onrp/phy/harq.h; the modem states no figure). */
#define NRF91_HARQ_BUDGET_TICKS   ONRP_PHY_US_TO_TICKS(50)

#define NRF91_CAPS_VARIANTS       2
#define NRF91_MODES               NRF_MODEM_DECT_PHY_RADIO_MODE_COUNT

/* The modem's latency info, in modem ticks. */
static struct {
	struct {
		uint32_t op_transition; /* minimum gap between two operations */
		uint32_t op_startup;    /* extra lead (wake-up from sleep) */
	} mode[NRF91_MODES];
	uint32_t rx_idle_to_active;
	uint32_t tx_idle_to_active;
	bool valid;
} latency;

/* The modem's capability and band answers. */
struct nrf91_raw_caps {
	uint8_t dect_version;
	uint8_t variant_count; /* entries in variant[] */
	struct {
		uint8_t rx_spatial_streams;
		uint8_t rx_tx_diversity;
		uint8_t mcs_max;
		uint8_t harq_process_count_max;
		uint8_t harq_feedback_delay;
		uint8_t mu;
		uint8_t beta;
		uint32_t harq_soft_buf_size;
	} variant[NRF91_CAPS_VARIANTS];
	uint8_t band_count;
	struct onrp_phy_band band[ONRP_PHY_CAPS_BANDS];
	bool valid;
};

static struct nrf91_raw_caps raw;

/* The port's view (onrp/phy/caps.h). */
static struct onrp_phy_caps caps;

/* ---- Answer events (ISR context) ------------------------------------------ */

void nrf91_latency_copy(const struct nrf_modem_dect_phy_latency_info *li)
{
	for (int m = 0; m < NRF91_MODES; m++) {
		latency.mode[m].op_transition = li->radio_mode[m].scheduled_operation_transition;
		latency.mode[m].op_startup = li->radio_mode[m].scheduled_operation_startup;
	}
	latency.rx_idle_to_active = li->operation.receive.idle_to_active;
	latency.tx_idle_to_active = li->operation.transmit.idle_to_active;
	latency.valid = true;
}

void nrf91_caps_copy(const struct nrf_modem_dect_phy_capability *c)
{
	struct nrf91_raw_caps *k = &raw;

	k->dect_version = c->dect_version;
	k->variant_count = MIN(c->variant_count, NRF91_CAPS_VARIANTS);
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
	struct nrf91_raw_caps *k = &raw;

	k->band_count = b->band != NULL ? MIN(b->band_count, ONRP_PHY_CAPS_BANDS) : 0;
	for (int i = 0; i < k->band_count; i++) {
		k->band[i] = (struct onrp_phy_band){
			.group = b->band[i].band_group_index,
			.number = b->band[i].band_number,
			.carrier_min = b->band[i].min_carrier,
			.carrier_max = b->band[i].max_carrier,
			.power_class = b->band[i].power_class,
			.tx_power_max_dbm = power_class_dbm(b->band[i].power_class),
			.rx_gain_db = b->band[i].rx_gain,
		};
	}
}

/* ---- The port's capabilities ---------------------------------------------- */

/* Scheduling limits per power profile: the profile's operation
 * start-up plus the RX / TX path's idle -> active time as the lead
 * (RSSI uses the RX path), the operation transition as the gap. */
static void timing_build(struct onrp_phy_caps *k)
{
	k->timing_valid = latency.valid;
	for (int p = 0; p < ONRP_PHY_PROFILE_COUNT; p++) {
		struct onrp_phy_timing *t = &k->timing[p];
		int m = (int)nrf91_radio_mode((enum onrp_phy_profile)p);

		if (!latency.valid || m >= NRF91_MODES) {
			*t = (struct onrp_phy_timing){0};
			continue;
		}
		t->lead[ONRP_PHY_OP_TX] = latency.mode[m].op_startup + latency.tx_idle_to_active;
		t->lead[ONRP_PHY_OP_RX] = latency.mode[m].op_startup + latency.rx_idle_to_active;
		t->lead[ONRP_PHY_OP_RSSI] = t->lead[ONRP_PHY_OP_RX];
		t->gap = latency.mode[m].op_transition;
	}
}

static void caps_build(void)
{
	struct onrp_phy_caps *k = &caps;

	memset(k, 0, sizeof(*k));
	k->valid = raw.valid && raw.variant_count > 0;
	k->release = raw.dect_version;
	k->harq_delay = ONRP_PHY_HARQ_DELAY_DEFAULT;
	if (k->valid) {
		/* Variant 0: the numerology the stack runs (μ = 1). */
		k->mu = raw.variant[0].mu;
		k->beta = raw.variant[0].beta;
		k->mcs_max = raw.variant[0].mcs_max;
		k->spatial_streams = raw.variant[0].rx_spatial_streams;
		k->harq_processes = raw.variant[0].harq_process_count_max;
		k->harq_soft_buf = raw.variant[0].harq_soft_buf_size;
		if (raw.variant[0].harq_feedback_delay <= ONRP_PHY_HARQ_DELAY_MAX) {
			k->harq_delay = raw.variant[0].harq_feedback_delay;
		}
	}
	k->band_count = raw.band_count;
	memcpy(k->band, raw.band, sizeof(k->band));
	k->harq_budget = NRF91_HARQ_BUDGET_TICKS;
	timing_build(k);
}

/* ---- Requests (thread, PHY deactivated) ------------------------------------ */

static void caps_log(void)
{
	const struct nrf91_raw_caps *c = &raw;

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
		LOG_INF("band %u (group %u): carriers %u..%u, power class %u (raw) -> max %d dBm, "
			"RX gain %d dB", c->band[i].number, c->band[i].group, c->band[i].carrier_min,
			c->band[i].carrier_max, c->band[i].power_class, c->band[i].tx_power_max_dbm,
			c->band[i].rx_gain_db);
	}
}

/* Bands are only served while deactivated. Not fatal: callers fall back
 * to defaults. */
void nrf91_caps_read(void)
{
	memset(&raw, 0, sizeof(raw));
	nrf91_ctrl_begin(NRF_MODEM_DECT_PHY_EVT_CAPABILITY);
	(void)nrf91_ctrl_end(nrf_modem_dect_phy_capability_get(), "capability");
	nrf91_ctrl_begin(NRF_MODEM_DECT_PHY_EVT_BANDS);
	(void)nrf91_ctrl_end(nrf_modem_dect_phy_band_get(), "bands");
	caps_log();
	caps_build();
}

/* Only served while deactivated. Not fatal: callers fall back to their
 * own margins. */
void nrf91_latency_read(void)
{
	nrf91_ctrl_begin(NRF_MODEM_DECT_PHY_EVT_LATENCY);
	(void)nrf91_ctrl_end(nrf_modem_dect_phy_latency_get(), "latency");
	caps_build();
}

/* ---- Operation ------------------------------------------------------------- */

const struct onrp_phy_caps *nrf91_op_caps(const struct onrp_phy *inst)
{
	ARG_UNUSED(inst);
	return &caps;
}
