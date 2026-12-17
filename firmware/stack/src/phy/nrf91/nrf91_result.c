// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The modem's result codes (enum nrf_modem_dect_phy_err): mapped onto
 * the port's enum onrp_phy_result for OP_DONE, and named for the
 * backend's own logs. ISR-safe (no locks, no logging).
 */

#include <onrp/phy.h>

#include "nrf91_priv.h"

uint8_t nrf91_result(int modem_err)
{
	switch (modem_err) {
	case NRF_MODEM_DECT_PHY_SUCCESS:
		return ONRP_PHY_OK;
	case NRF_MODEM_DECT_PHY_OK_WITH_HARQ_RESET:
		return ONRP_PHY_OK_HARQ_RESET;
	case NRF_MODEM_DECT_PHY_ERR_LBT_CHANNEL_BUSY:
		return ONRP_PHY_ERR_LBT_BUSY;
	case NRF_MODEM_DECT_PHY_ERR_OP_START_TIME_LATE:
	case NRF_MODEM_DECT_PHY_ERR_LBT_START_TIME_LATE:
	case NRF_MODEM_DECT_PHY_ERR_RF_START_TIME_LATE:
	case NRF_MODEM_DECT_PHY_ERR_OP_TIMEOUT:
	case NRF_MODEM_DECT_PHY_ERR_PARAMETER_UNAVAILABLE:
	case NRF_MODEM_DECT_PHY_ERR_PAYLOAD_UNAVAILABLE:
		return ONRP_PHY_ERR_LATE;
	case NRF_MODEM_DECT_PHY_ERR_INVALID_START_TIME:
		return ONRP_PHY_ERR_BUSY;
	case NRF_MODEM_DECT_PHY_ERR_OP_SCHEDULING_CONFLICT:
	case NRF_MODEM_DECT_PHY_ERR_HANDLE_IN_USE:
		return ONRP_PHY_ERR_CONFLICT;
	case NRF_MODEM_DECT_PHY_ERR_OP_CANCELED:
	case NRF_MODEM_DECT_PHY_ERR_COMBINED_OP_FAILED:
		return ONRP_PHY_ERR_CANCELED;
	case NRF_MODEM_DECT_PHY_ERR_NO_ONGOING_HARQ_RX:
		return ONRP_PHY_ERR_NOT_SENT;
	case NRF_MODEM_DECT_PHY_ERR_UNSUPPORTED_OP:
	case NRF_MODEM_DECT_PHY_ERR_NOT_FOUND:
	case NRF_MODEM_DECT_PHY_ERR_UNSUPPORTED_CARRIER:
	case NRF_MODEM_DECT_PHY_ERR_UNSUPPORTED_DATA_SIZE:
	case NRF_MODEM_DECT_PHY_ERR_INVALID_NETWORK_ID:
	case NRF_MODEM_DECT_PHY_ERR_INVALID_PHY_HEADER:
	case NRF_MODEM_DECT_PHY_ERR_INVALID_DURATION:
	case NRF_MODEM_DECT_PHY_ERR_INVALID_PARAMETER:
		return ONRP_PHY_ERR_INVALID;
	case NRF_MODEM_DECT_PHY_ERR_TX_POWER_OVER_MAX_LIMIT:
		return ONRP_PHY_ERR_TX_POWER;
	case NRF_MODEM_DECT_PHY_ERR_NOT_ALLOWED:
	case NRF_MODEM_DECT_PHY_ERR_RADIO_MODE_CONFLICT:
		return ONRP_PHY_ERR_NOT_ALLOWED;
	case NRF_MODEM_DECT_PHY_ERR_NO_MEMORY:
		return ONRP_PHY_ERR_NO_MEMORY;
	default:
		/* Modem error, RF state, temperature, production lock, and
		 * anything a newer modem library adds. */
		return ONRP_PHY_ERR_RADIO;
	}
}

const char *nrf91_err_str(int modem_err)
{
	switch (modem_err) {
	case 0x0000: return "ok";
	case 0x0001: return "lbt-channel-busy";
	case 0x0002: return "unsupported-op";
	case 0x0003: return "not-found";
	case 0x0004: return "no-memory";
	case 0x0005: return "not-allowed";
	case 0x0006: return "ok-with-harq-reset";
	case 0x1000: return "op-start-time-late";
	case 0x1001: return "lbt-start-time-late";
	case 0x1002: return "rf-start-time-late";
	case 0x1003: return "invalid-start-time";
	case 0x1004: return "op-scheduling-conflict";
	case 0x1005: return "op-timeout";
	case 0x1006: return "no-ongoing-harq-rx";
	case 0x1007: return "parameter-unavailable";
	case 0x1008: return "payload-unavailable";
	case 0x1009: return "op-canceled";
	case 0x100A: return "combined-op-failed";
	case 0x100B: return "radio-mode-conflict";
	case 0x100C: return "handle-in-use";
	case 0x6000: return "unsupported-carrier";
	case 0x6001: return "unsupported-data-size";
	case 0x6002: return "invalid-network-id";
	case 0x6003: return "invalid-phy-header";
	case 0x6004: return "invalid-duration";
	case 0x6005: return "invalid-parameter";
	case 0x6006: return "tx-power-over-max-limit";
	case 0x7000: return "modem-error";
	case 0x7001: return "modem-error-rf-state";
	case 0x7002: return "temp-high";
	case 0x7003: return "prod-lock";
	default:     return "?";
	}
}
