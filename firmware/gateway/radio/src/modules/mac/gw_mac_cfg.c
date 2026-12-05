// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_mac_cfg — the cloud's MAC configuration (`!C`, rule C2, plan 2.4,
 * 4.5d-3a) onto the MAC: the encoded MacConfig decoded, its fields onto
 * the firmware defaults (onrp_mac_cfg_from_pb(); an airtime entry for a
 * policy this firmware lacks skipped), checked as a whole
 * (onrp_mac_cfg_validate()) and applied at runtime if the FT runs
 * (onrp_mac_config_set(): new beacon periods from the next Cluster
 * Beacon on), else at its next start. A configuration that fails leaves
 * the one the radio runs. radio.channel is not taken from it: the
 * channel comes with `!F`. What a running network cannot change (MCS,
 * door, security mode, a policy's length: the settings file, plan 4.10)
 * has no field. A `mac set` on the shell holds until the next `!C`.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <onrp/mac/config.h>
#include <onrp/mac/config_pb.h>
#include <tybus/tybus.h>

#include "events.h"
#include "gw_mac.h"
#include "link.h"

LOG_MODULE_DECLARE(gw_mac, CONFIG_APP_LOG_LEVEL);

static void on_mac_cfg(const TyBusEvent *e)
{
	/* tybus thread only */
	static uint8_t buf[ONRP_MAC_CFG_PB_MAX];
	static onrp_cfg_MacConfig m;
	static struct onrp_mac_cfg old;
	struct onrp_mac_cfg *cfg = gw_mac_cfg();
	const char *why = NULL;
	int n = link_mac_cfg_get(buf, sizeof(buf));
	int skipped;

	ARG_UNUSED(e);
	if (n < 0) {
		return;
	}
	if (onrp_mac_cfg_pb_decode(buf, (size_t)n, &m) != 0) {
		LOG_ERR("MAC configuration does not decode (%d octets) — kept the running one", n);
		return;
	}
	old = *cfg;
	onrp_mac_cfg_defaults(cfg);
	m.radio.has_channel = false; /* `!F`'s */
	skipped = onrp_mac_cfg_from_pb(cfg, &m);
	cfg->radio.channel = old.radio.channel;
	if (skipped < 0) {
		*cfg = old;
		LOG_ERR("MAC configuration v%u refused: a value out of its range (%d) — kept the "
			"running one", m.version, skipped);
		return;
	}
	if (skipped > 0) {
		/* Another firmware's policies: the rest still counts. */
		LOG_WRN("MAC configuration v%u: %d airtime setting(s) for policies this firmware "
			"lacks — skipped", m.version, skipped);
	}

	int err = gw_mac_cfg_apply(&why);

	if (err) {
		*cfg = old;
		LOG_ERR("MAC configuration v%u refused: %s — kept the running one", m.version,
			why ? why : "invalid");
		return;
	}
	LOG_INF("MAC configuration v%u (%d octets): %s", m.version, n,
		gw_mac_running() ? "applied" : "for the next start");
	gw_settings_announce(); /* its running values to the cloud (4.10b) */
}

static const TyBusStateTableRow table[] = {
	{NULL, LINK_EVENT_MAC_CFG, NULL, on_mac_cfg, NULL, NULL, false},
};

static TyBusSubscriber sub = TB_SUBSCRIBER("gw_mac_cfg", table, TB_ROW_COUNT(table), NULL);

void gw_mac_cfg_init(void)
{
	tyBusSubscribe(&sub);
}
