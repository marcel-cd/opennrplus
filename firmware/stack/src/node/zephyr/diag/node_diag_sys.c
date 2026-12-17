// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node's own values for its diagnostics (node_own_priv.h): the key in
 * use, the join, the settings' TX power; versions, reset cause, uptime.
 * The modem firmware is asked once (AT+CGMR), the reset cause read once
 * at the first round (what started this run). No battery: the stack knows
 * none (an app reports its own, in its own messages).
 */

#include <errno.h>
#include <string.h>

#include <zephyr/drivers/hwinfo.h>
#include <zephyr/kernel.h>

#include <nrf_modem_at.h>

#include <onrp/node_adv.h>
#include <onrp/node_net.h>

#include "node_own_priv.h"

#ifndef ONRP_NODE_BUILD
#define ONRP_NODE_BUILD "unknown"
#endif

/* System.power (proto/diagnostics_001.proto): the node's power setting. */
#define POWER_BATTERY 1U
#define POWER_MAINS   2U

int node_diag_pt_status(struct onrp_mac_status *st)
{
	struct onrp_node *n = node_own_node();
	int err;

	onrp_node_lock(n);
	err = onrp_node_pt(n) != NULL ? onrp_mac_status_get(onrp_node_pt(n), st) : -ENODEV;
	onrp_node_unlock(n);
	return err;
}

int node_diag_cell(struct onrp_mac_status *st, unsigned int i, struct onrp_mac_child_info *c)
{
	struct onrp_node *n = node_own_node();
	struct onrp_mac *m;
	int err = -ENODEV;

	onrp_node_lock(n);
	m = onrp_node_pt(n) != NULL ? onrp_node_ft(n) : NULL;
	if (m != NULL && m->running) {
		err = st != NULL ? onrp_mac_status_get(m, st) : onrp_mac_child_get(m, i, c);
	}
	onrp_node_unlock(n);
	return err;
}

void node_diag_mac_extra(onrp_diag_MacState *o)
{
	struct onrp_node *n = node_own_node();
	struct onrp_node_key_info k;
	struct onrp_node_status st;

	o->key_index = 0;
	for (unsigned int i = 0; onrp_node_keys_info(n, i, &k) == 0; i++) {
		if (k.seals) {
			o->key_index = k.key_index;
		}
	}
	o->pledge = onrp_node_status(n, &st) == 0 && st.running && st.joining;
	onrp_node_lock(n);
	o->power_const = n->cfg.power_constrained && !o->pledge;
	o->tx_power_dbm = n->settings.radio.tx_power_dbm;
	onrp_node_unlock(n);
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

	if (!cause_read) {
		cause_read = true;
		(void)hwinfo_get_reset_cause(&cause);
	}
	y->uptime_s = (uint32_t)(k_uptime_get() / 1000);
	strncpy(o->firmware, ONRP_NODE_BUILD, sizeof(o->firmware) - 1);
	modem_fw(o->modem_firmware, sizeof(o->modem_firmware));
	o->reset_cause = cause;
	o->power = node_own_node()->cfg.power_constrained ? POWER_BATTERY : POWER_MAINS;
}
