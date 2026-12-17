// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * nrf91 PHY backend on Nordic's DECT NR+ PHY firmware: shared state,
 * init, identities and carrier. Overview of the nrf91_*.c files in
 * nrf91_priv.h.
 */

#include <zephyr/drivers/hwinfo.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/crc.h>

#include <nrf_modem_dect_phy.h>

#include <onrp/phy.h>

#include "nrf91_priv.h"

LOG_MODULE_REGISTER(onrp_phy, CONFIG_ONRP_PHY_LOG_LEVEL);

BUILD_ASSERT(ONRP_PHY_TICKS_PER_MS == NRF_MODEM_DECT_MODEM_TIME_TICK_RATE_KHZ,
	     "modem tick rate changed");
BUILD_ASSERT(ONRP_PHY_SYMBOL_TICKS == NRF_MODEM_DECT_SYMBOL_DURATION);
BUILD_ASSERT(ONRP_PHY_LBT_PERIOD_MIN == NRF_MODEM_DECT_LBT_PERIOD_MIN);
BUILD_ASSERT(ONRP_PHY_LBT_PERIOD_MAX == NRF_MODEM_DECT_LBT_PERIOD_MAX);
BUILD_ASSERT(ONRP_PHY_SUBSLOT_TICKS ==
	     ONRP_PHY_SYMBOLS_PER_SUBSLOT * NRF_MODEM_DECT_SYMBOL_DURATION);
BUILD_ASSERT((int)ONRP_PHY_PROFILE_COUNT == (int)NRF_MODEM_DECT_PHY_RADIO_MODE_COUNT,
	     "one power profile per modem radio mode");
BUILD_ASSERT((int)ONRP_PHY_RX_CONTINUOUS == (int)NRF_MODEM_DECT_PHY_RX_MODE_CONTINUOUS);
BUILD_ASSERT((int)ONRP_PHY_RX_SEMICONTINUOUS == (int)NRF_MODEM_DECT_PHY_RX_MODE_SEMICONTINUOUS);
BUILD_ASSERT((int)ONRP_PHY_RX_SINGLE_SHOT == (int)NRF_MODEM_DECT_PHY_RX_MODE_SINGLE_SHOT);
BUILD_ASSERT((int)ONRP_PHY_RSSI_OFF == (int)NRF_MODEM_DECT_PHY_RSSI_INTERVAL_OFF);
BUILD_ASSERT((int)ONRP_PHY_RSSI_HALF_FRAME == (int)NRF_MODEM_DECT_PHY_RSSI_INTERVAL_12_SLOTS);
BUILD_ASSERT((int)ONRP_PHY_RSSI_FRAME == (int)NRF_MODEM_DECT_PHY_RSSI_INTERVAL_24_SLOTS);
BUILD_ASSERT(ONRP_PHY_RSSI_NOT_MEASURED == NRF_MODEM_DECT_PHY_RSSI_NOT_MEASURED);
BUILD_ASSERT(sizeof(((union nrf_modem_dect_phy_hdr *)0)->type_2) == ONRP_PHY_PLCF_MAX_LEN);

struct nrf91_phy nrf91_phy = {.power = ONRP_PHY_POWER_OFF};

/* Band group 1 = sub-GHz band 4 (carriers 525..551), 0 = the ~1.9 GHz
 * bands (TS 103 636-2 5.4.2). */
static uint8_t band_group_of(uint16_t carrier)
{
	return (carrier >= 525 && carrier <= 551) ? 1 : 0;
}

/* Stable per chip so lab logs stay readable. The MAC picks its random
 * Short RD ID (TS 103 636-4 4.2.3.3) and sets it with
 * onrp_phy_short_id_set(). */
static uint16_t short_id_from_hw(void)
{
	uint8_t id[16];
	ssize_t n = hwinfo_get_device_id(id, sizeof(id));
	uint16_t s = n > 0 ? crc16_ccitt(0xFFFF, id, n) : 0x0001;

	if (s == 0x0000 || s == ONRP_PHY_SHORT_ID_BROADCAST) {
		s = 0x0001;
	}
	return s;
}

static bool network_id_valid(uint32_t id)
{
	/* TS 103 636-4 4.2.3.1: 24 MSB identify the network, 8 LSB are the
	 * Short Network ID; Nordic rejects zero in either part. */
	return (id & 0xFFU) != 0 && (id >> 8) != 0;
}

int nrf91_op_init(struct onrp_phy *inst, const struct onrp_phy_cfg *cfg, onrp_phy_evt_cb_t cb,
		  void *user)
{
	struct nrf91_phy *phy = &nrf91_phy;
	int err;

	if (phy->inited) {
		return -EALREADY;
	}
	if (inst != &nrf91_inst || cfg == NULL || cb == NULL ||
	    cfg->profile >= ONRP_PHY_PROFILE_COUNT || !network_id_valid(cfg->network_id)) {
		return -EINVAL;
	}

	inst->cb = cb;
	inst->user = user;
	phy->inited = true;
	phy->network_id = cfg->network_id;
	phy->carrier = cfg->carrier;
	phy->band_group = band_group_of(cfg->carrier);
	phy->profile = cfg->profile;
	phy->short_id = short_id_from_hw();

	nrf91_evt_thread_start();

	err = nrf91_power_to(ONRP_PHY_POWER_ON);
	if (err) {
		return err;
	}

	LOG_INF("DECT PHY up: short id 0x%04x, network 0x%08x, carrier %u, %s, HARQ D %u",
		phy->short_id, phy->network_id, phy->carrier, onrp_phy_profile_str(phy->profile),
		nrf91_op_harq_delay(inst));
	return 0;
}

uint16_t nrf91_op_short_id(const struct onrp_phy *inst)
{
	ARG_UNUSED(inst);
	return nrf91_phy.short_id;
}

int nrf91_op_short_id_set(struct onrp_phy *inst, uint16_t id)
{
	ARG_UNUSED(inst);
	/* TS 103 636-4 4.2.3.3: 0x0000 reserved, 0xFFFF broadcast. */
	if (id == 0x0000 || id == ONRP_PHY_SHORT_ID_BROADCAST) {
		return -EINVAL;
	}
	nrf91_phy.short_id = id;
	return 0;
}

uint32_t nrf91_op_network_id(const struct onrp_phy *inst)
{
	ARG_UNUSED(inst);
	return nrf91_phy.network_id;
}

int nrf91_op_network_id_set(struct onrp_phy *inst, uint32_t id)
{
	ARG_UNUSED(inst);
	if (!network_id_valid(id)) {
		return -EINVAL;
	}
	/* One word: the HARQ responder (modem ISR) reads it atomically. */
	nrf91_phy.network_id = id;
	return 0;
}

uint16_t nrf91_op_carrier(const struct onrp_phy *inst)
{
	ARG_UNUSED(inst);
	return nrf91_phy.carrier;
}

int nrf91_op_carrier_set(struct onrp_phy *inst, uint16_t carrier)
{
	ARG_UNUSED(inst);
	if (band_group_of(carrier) != nrf91_phy.band_group) {
		return -EINVAL;
	}
	nrf91_phy.carrier = carrier;
	return 0;
}

enum onrp_phy_profile nrf91_op_profile(const struct onrp_phy *inst)
{
	ARG_UNUSED(inst);
	return nrf91_phy.profile;
}
