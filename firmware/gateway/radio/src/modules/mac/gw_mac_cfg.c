// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_mac_cfg — the cloud's MAC configuration (`!C`, rule C2, plan 2.4)
 * onto the MAC: the firmware defaults, the keys set (by name,
 * onrp_mac_cfg_key_set()), then checked as a whole
 * (onrp_mac_cfg_validate()) and applied at runtime if the FT runs
 * (onrp_mac_config_set(): new beacon periods from the next Cluster
 * Beacon on), else at its next start. A set that fails leaves the
 * configuration the radio runs. Not taken from `!C`: radio.channel (the
 * channel comes with `!F`), version; what a running network cannot change
 * (MCS, door, security mode, a policy's length: the settings file, plan
 * 4.10) is no key and is skipped as unknown. A `mac set` on the
 * shell holds until the next `!C`.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <onrp/mac/config.h>
#include <tybus/tybus.h>

#include "events.h"
#include "gw_mac.h"
#include "link.h"

LOG_MODULE_DECLARE(gw_mac, CONFIG_APP_LOG_LEVEL);

static bool not_ours(const char *key)
{
	return strcmp(key, "radio.channel") == 0 || strcmp(key, "version") == 0;
}

static void on_mac_cfg(const TyBusEvent *e)
{
	static struct link_mac_kv kv[LINK_MAC_CFG_MAX]; /* tybus thread only */
	struct onrp_mac_cfg *cfg = gw_mac_cfg();
	struct onrp_mac_cfg old = *cfg;
	const char *why = NULL;
	uint32_t version;
	int n = link_mac_cfg_get(kv, ARRAY_SIZE(kv), &version);

	ARG_UNUSED(e);
	if (n < 0) {
		return;
	}
	onrp_mac_cfg_defaults(cfg);
	cfg->radio.channel = old.radio.channel; /* `!F`'s */
	for (int i = 0; i < n; i++) {
		if (not_ours(kv[i].key)) {
			LOG_WRN("MAC configuration v%u: %s is not set this way — skipped",
				version, kv[i].key);
			continue;
		}

		int err = onrp_mac_cfg_key_set(cfg, kv[i].key, kv[i].value);

		if (err == -ENOENT) {
			/* A newer cloud than this firmware: the rest still counts. */
			LOG_WRN("MAC configuration v%u: unknown key %s — skipped", version,
				kv[i].key);
		} else if (err) {
			*cfg = old;
			LOG_ERR("MAC configuration v%u refused: %s = %d out of range — kept the "
				"running one", version, kv[i].key, kv[i].value);
			return;
		}
	}

	int err = gw_mac_cfg_apply(&why);

	if (err) {
		*cfg = old;
		LOG_ERR("MAC configuration v%u refused: %s — kept the running one", version,
			why ? why : "invalid");
		return;
	}
	LOG_INF("MAC configuration v%u: %d key(s) set, %s", version, n,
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
