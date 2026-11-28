// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * PHY operations: TX, RX and RSSI scheduled in modem time, cancel, and
 * the modem clock. The outcome of each operation arrives as an event
 * (nrf91_evt.c).
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <nrf_modem_dect_phy.h>

#include <onrp/phy.h>

#include "nrf91_priv.h"

LOG_MODULE_DECLARE(onrp_phy, CONFIG_ONRP_PHY_LOG_LEVEL);

/* The modem's phy_type: 0 = PLCF type 1, 1 = type 2 (TS 103 636-4 6.2.1). */
#define MODEM_PHY_TYPE(t)         ((t) == ONRP_PHY_PLCF_TYPE_1 ? 0U : 1U)

/* Longest RSSI measurement the modem accepts, in subslots. */
#define RSSI_MAX_SUBSLOTS         297600U

/* ---- TX parameters (thread and ISR) -------------------------------------- */

int nrf91_tx_prepare(const struct onrp_phy_tx *tx, union nrf_modem_dect_phy_hdr *hdr,
		     struct nrf_modem_dect_phy_tx_params *params)
{
	const struct nrf91_phy *phy = &nrf91_phy;

	if (tx->data == NULL || tx->len == 0 || tx->mcs > 4 || tx->tx_power > 15 ||
	    tx->hdr >= ONRP_PHY_HDR_COUNT) {
		return -EINVAL;
	}

	int subslots = onrp_phy_subslots_for(tx->mcs, tx->len);

	if (subslots < 0) {
		return -EMSGSIZE;
	}

	bool t1 = tx->hdr == ONRP_PHY_HDR_T1;
	/* TS 103 636-4 6.2.1: Tables 6.2.1-1 (type 1), 6.2.1-2 (type 2,
	 * format 000), 6.2.1-2a (type 2, format 001). */
	struct onrp_phy_plcf h = {
		.type = t1 ? ONRP_PHY_PLCF_TYPE_1 : ONRP_PHY_PLCF_TYPE_2,
		.format = tx->hdr == ONRP_PHY_HDR_T2_HARQ ? ONRP_PHY_FMT_HARQ
			  : t1                            ? 0U
							  : ONRP_PHY_FMT_NO_HARQ,
		.short_network_id = phy->network_id & 0xFF, /* 4.2.3.1 */
		.tx_power = tx->tx_power,
		.transmitter_id = phy->short_id,
		.receiver_id = t1 ? ONRP_PHY_SHORT_ID_BROADCAST : tx->receiver_id,
		.mcs = tx->mcs,
		.subslots = (uint8_t)subslots,
		.nss = 0, /* one spatial stream: all the nRF91 sends */
	};

	if (tx->hdr == ONRP_PHY_HDR_T2_HARQ) {
		h.harq = tx->harq;
	}
	if (!t1) {
		h.fb = tx->fb; /* 6.2.2 */
	}

	memset(hdr, 0, sizeof(*hdr));
	if (onrp_phy_plcf_pack(&h, hdr->type_2) < 0) {
		return -EINVAL;
	}

	*params = (struct nrf_modem_dect_phy_tx_params){
		.start_time = tx->start_time,
		.handle = tx->handle,
		.network_id = phy->network_id,
		.phy_type = MODEM_PHY_TYPE(h.type),
		.lbt_rssi_threshold_max = tx->lbt_threshold_dbm,
		.carrier = tx->carrier != 0 ? tx->carrier : phy->carrier,
		.lbt_period = tx->lbt_period,
		.phy_header = hdr,
		.bs_cqi = NRF_MODEM_DECT_PHY_BS_CQI_NOT_USED,
		.data = (uint8_t *)tx->data,
		.data_size = tx->len,
	};
	return 0;
}

/* ---- API --------------------------------------------------------------------- */

int onrp_phy_time_get(uint64_t *now)
{
	if (!nrf91_phy.ready) {
		return -EAGAIN;
	}

	nrf91_ctrl_begin(NRF_MODEM_DECT_PHY_EVT_TIME);
	int err = nrf91_ctrl_end(nrf_modem_dect_phy_time_get(), "time");

	if (err == 0 && now != NULL) {
		*now = nrf91_ctrl_time();
	}
	return err;
}

int onrp_phy_tx(const struct onrp_phy_tx *tx)
{
	if (!nrf91_phy.ready) {
		return -EAGAIN;
	}
	if (tx == NULL) {
		return -EINVAL;
	}
	if (tx->start_time == 0 && nrf91_phy.mode != ONRP_PHY_MODE_LOW_LATENCY) {
		return -ENOTSUP;
	}
	if (tx->lbt_period != 0) {
		if (nrf91_phy.mode == ONRP_PHY_MODE_NON_LBT_STANDBY) {
			return -ENOTSUP;
		}
		if (tx->lbt_period < NRF_MODEM_DECT_LBT_PERIOD_MIN ||
		    tx->lbt_period > NRF_MODEM_DECT_LBT_PERIOD_MAX) {
			return -EINVAL;
		}
	}

	union nrf_modem_dect_phy_hdr hdr;
	struct nrf_modem_dect_phy_tx_params params;
	int err = nrf91_tx_prepare(tx, &hdr, &params);

	if (err) {
		return err;
	}

	err = nrf_modem_dect_phy_tx(&params);
	if (err) {
		LOG_WRN("tx request (handle 0x%08x) rejected: %d", tx->handle, err);
	}
	return err;
}

static bool rssi_interval_valid(enum onrp_phy_rssi_interval iv)
{
	return iv == ONRP_PHY_RSSI_OFF || iv == ONRP_PHY_RSSI_HALF_FRAME ||
	       iv == ONRP_PHY_RSSI_FRAME;
}

int onrp_phy_rx(const struct onrp_phy_rx *rx)
{
	const struct nrf91_phy *phy = &nrf91_phy;

	if (!phy->ready) {
		return -EAGAIN;
	}
	if (rx == NULL || rx->duration == 0 || !rssi_interval_valid(rx->rssi_interval)) {
		return -EINVAL;
	}
	if (rx->start_time == 0 && phy->mode != ONRP_PHY_MODE_LOW_LATENCY) {
		return -ENOTSUP;
	}

	struct nrf_modem_dect_phy_rx_params params = {
		.start_time = rx->start_time,
		.handle = rx->handle,
		.network_id = phy->network_id,
		.mode = (enum nrf_modem_dect_phy_rx_mode)rx->mode,
		/* Last-minute scan source (TS 103 636-4 5.1.3). */
		.rssi_interval = (enum nrf_modem_dect_phy_rssi_interval)rx->rssi_interval,
		.link_id = NRF_MODEM_DECT_PHY_LINK_UNSPECIFIED,
		.rssi_level = rx->expected_rssi_dbm,
		.carrier = rx->carrier != 0 ? rx->carrier : phy->carrier,
		.duration = rx->duration,
		.filter = {
			.short_network_id = phy->network_id & 0xFF,
			.is_short_network_id_used = 1,
			.receiver_identity = rx->receiver_filter,
		},
	};

	int err = nrf_modem_dect_phy_rx(&params);

	if (err) {
		LOG_WRN("rx request (handle 0x%08x) rejected: %d", rx->handle, err);
	}
	return err;
}

int onrp_phy_rssi(const struct onrp_phy_rssi *rssi)
{
	if (!nrf91_phy.ready) {
		return -EAGAIN;
	}
	if (rssi == NULL || rssi->subslots == 0 || rssi->subslots > RSSI_MAX_SUBSLOTS ||
	    !rssi_interval_valid(rssi->interval)) {
		return -EINVAL;
	}
	if (rssi->start_time == 0 && nrf91_phy.mode != ONRP_PHY_MODE_LOW_LATENCY) {
		return -ENOTSUP;
	}

	/* RSSI-1 for every subslot of the measured span (TS 103 636-4
	 * 5.1.2 step 2). */
	const struct nrf_modem_dect_phy_rssi_params params = {
		.start_time = rssi->start_time,
		.handle = rssi->handle,
		.carrier = rssi->carrier != 0 ? rssi->carrier : nrf91_phy.carrier,
		.duration = rssi->subslots,
		.reporting_interval = rssi->interval == ONRP_PHY_RSSI_OFF
					      ? NRF_MODEM_DECT_PHY_RSSI_INTERVAL_24_SLOTS
					      : (enum nrf_modem_dect_phy_rssi_interval)rssi->interval,
	};

	int err = nrf_modem_dect_phy_rssi(&params);

	if (err) {
		LOG_WRN("rssi request (handle 0x%08x) rejected: %d", rssi->handle, err);
	}
	return err;
}

int onrp_phy_cancel(uint32_t handle)
{
	if (!nrf91_phy.ready) {
		return -EAGAIN;
	}
	return nrf_modem_dect_phy_cancel(handle == ONRP_PHY_HANDLE_ALL
						 ? NRF_MODEM_DECT_PHY_HANDLE_CANCEL_ALL
						 : handle);
}
