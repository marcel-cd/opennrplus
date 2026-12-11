// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * node_mac_store — see node_mac_store.h. One settings handler for the
 * tree "app": the app's own decisions about the MAC. The keys are the
 * node's (CONFIG_ONRP_NODE_STORE, tree "mac").
 */

#include <errno.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/byteorder.h>

#include "node_mac.h"
#include "node_mac_store.h"

LOG_MODULE_DECLARE(node_mac, CONFIG_APP_LOG_LEVEL);

static bool auto_on = true;                    /* app/auto absent: on */
static uint8_t power = NODE_MAC_POWER_DEFAULT; /* app/power absent */
static bool route;                             /* app/route absent: off */
static uint32_t ignore;                        /* app/ignore absent: none */

static int read_u8(size_t len, settings_read_cb read_cb, void *cb_arg, uint8_t *v)
{
	return len == 1U && read_cb(cb_arg, v, 1) == 1 ? 0 : -EINVAL;
}

static int on_set(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg)
{
	const char *next;
	uint8_t v;

	if (settings_name_steq(name, "auto", &next) && next == NULL) {
		if (read_u8(len, read_cb, cb_arg, &v) != 0) {
			return -EINVAL;
		}
		auto_on = v != 0U;
		return 0;
	}
	if (settings_name_steq(name, "power", &next) && next == NULL) {
		if (read_u8(len, read_cb, cb_arg, &v) != 0 || v > NODE_MAC_POWER_MAINS) {
			return -EINVAL;
		}
		power = v;
		return 0;
	}
	if (settings_name_steq(name, "route", &next) && next == NULL) {
		if (read_u8(len, read_cb, cb_arg, &v) != 0) {
			return -EINVAL;
		}
		route = v != 0U;
		return 0;
	}
	if (settings_name_steq(name, "ignore", &next) && next == NULL) {
		uint8_t b[4];

		if (len != sizeof(b) || read_cb(cb_arg, b, sizeof(b)) != (ssize_t)sizeof(b)) {
			return -EINVAL;
		}
		ignore = sys_get_le32(b);
		return 0;
	}
	return -ENOENT;
}

SETTINGS_STATIC_HANDLER_DEFINE(node_app, "app", NULL, on_set, NULL, NULL);

int node_mac_store_init(void)
{
	int err = settings_subsys_init();

	if (err == 0) {
		err = settings_load_subtree("app");
	}
	if (err) {
		LOG_ERR("settings failed (%d): autostart, power and routing from the build", err);
	}
	return err;
}

int node_mac_store_route_set(bool on)
{
	uint8_t v = on ? 1U : 0U;
	int err = settings_save_one("app/route", &v, sizeof(v));

	if (err == 0) {
		route = on;
	}
	return err;
}

bool node_mac_store_route(void)
{
	return route;
}

int node_mac_store_ignore_set(uint32_t long_id)
{
	uint8_t b[4];
	int err;

	sys_put_le32(long_id, b);
	err = long_id != 0U ? settings_save_one("app/ignore", b, sizeof(b))
			    : settings_delete("app/ignore");
	if (err == 0) {
		ignore = long_id;
		err = onrp_node_ignore_parent(node_mac_node(), long_id);
	}
	return err;
}

uint32_t node_mac_store_ignore(void)
{
	return ignore;
}

int node_mac_store_auto_set(bool on)
{
	uint8_t v = on ? 1U : 0U;
	int err = settings_save_one("app/auto", &v, sizeof(v));

	if (err == 0) {
		auto_on = on;
	}
	return err;
}

bool node_mac_store_auto(void)
{
	return auto_on;
}

int node_mac_store_power_set(uint8_t p)
{
	int err = p > NODE_MAC_POWER_MAINS ? -EINVAL : settings_save_one("app/power", &p, 1);

	if (err == 0) {
		power = p;
		err = onrp_node_power_constrained_set(node_mac_node(), node_mac_battery());
	}
	return err;
}

uint8_t node_mac_store_power(void)
{
	return power;
}

void node_mac_store_autostart(void)
{
	char kcv[NODE_MAC_KCV_STR_LEN];

	if (!node_mac_keys_kcv(kcv)) {
		return;
	}
	if (!auto_on) {
		LOG_INF("stored keys (KCV %s), autostart off: 'mac pt start'", kcv);
		return;
	}
	LOG_INF("autostart: PT with stored keys (KCV %s)", kcv);
	/* As `mac pt start`; node_mac_start() logs a failure. */
	(void)node_mac_start(ONRP_MAC_ROLE_PT);
}
