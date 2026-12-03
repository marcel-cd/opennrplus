// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node's own values for its diagnostics (node_diag_priv.h): the
 * MAC's configuration and keys, versions, reset cause; uptime and
 * battery (in sync, they move).
 * The modem firmware is asked once (AT+CGMR), the reset cause read once
 * at the first round (what started this run).
 */

#include <string.h>

#include <zephyr/drivers/hwinfo.h>
#include <zephyr/kernel.h>

#include <nrf_modem_at.h>

#include <onrp/mac/config.h>

#include "node_diag_priv.h"
#include "node_mac.h"
#include "node_mac_store.h"
#include "sensor_app.h"

#ifndef ONRP_NODE_FW_VERSION
#define ONRP_NODE_FW_VERSION "unknown"
#endif

void node_diag_mac_extra(onrp_diag_MacState *o)
{
	const struct onrp_mac_cfg *c = node_mac_cfg();
	int ki = node_mac_keys_index();

	o->key_index = ki >= 0 ? (uint32_t)ki : 0U;
	o->pledge = node_mac_pledge();
	o->power_const = node_mac_battery() && !o->pledge;
	o->mcs = c->radio.mcs;
	o->tx_power_dbm = c->radio.tx_power_dbm;
}

static void modem_fw(char *out, size_t cap)
{
	static char mfw[48];
	static bool asked;

	if (!asked) {
		char resp[64];

		asked = true;
		if (nrf_modem_at_cmd(resp, sizeof(resp), "AT+CGMR") == 0) {
			size_t n = strcspn(resp, "\r\n");

			n = MIN(n, sizeof(mfw) - 1);
			memcpy(mfw, resp, n);
			mfw[n] = '\0';
		}
	}
	strncpy(out, mfw, cap - 1);
}

void node_diag_system(onrp_diag_System *o, onrp_diag_Sync *y)
{
	static uint32_t cause;
	static bool cause_read;
	uint32_t mv = 0;
	bool charging = false;

	if (!cause_read) {
		cause_read = true;
		(void)hwinfo_get_reset_cause(&cause);
	}
	y->uptime_s = (uint32_t)(k_uptime_get() / 1000);
	strncpy(o->firmware, ONRP_NODE_FW_VERSION, sizeof(o->firmware) - 1);
	modem_fw(o->modem_firmware, sizeof(o->modem_firmware));
	o->reset_cause = cause;
	if (sensor_app_battery(&mv, &charging)) {
		y->battery_mv = mv;
		y->charging = charging;
	}
	o->power = node_mac_store_power();
}
