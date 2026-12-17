// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A board's own answers on the bench, over the app's configuration
 * (CONFIG_ONRP_NODE_SHELL): one firmware on every board of a desk, and
 * each board told by hand what it is there. Kept in Zephyr's settings
 * ("bench/power", "bench/route", "bench/ignore"); a board never told
 * anything is as its app configured it.
 *
 *   mac power [battery|mains|default]  a low-power device or not (its
 *                          parent's airtime profile follows);
 *                          at once
 *   mac route [on|off|default]         the node may route (needs
 *                          CONFIG_ONRP_NODE_ROUTING), from the next restart
 *   mac ignore [<Long RD ID hex>|gateways|off]  a parent this node never
 *                          takes, or no gateway: boards on one desk all
 *                          hear each other; from its next choice of a
 *                          parent (a restart: at once)
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/byteorder.h>

#include "node_shell_priv.h"

LOG_MODULE_DECLARE(onrp_node, CONFIG_ONRP_NODE_LOG_LEVEL);

/* power, route: 0 the app's, 1 on (battery), 2 off (mains). */
enum { AS_APP, ON, OFF };

static uint8_t power, route;
static uint32_t ignore;
static bool app_power; /* the app's own answer, for `default` */

static int on_set(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg)
{
	uint8_t b[4] = {0};

	if (len > sizeof(b) || read_cb(cb_arg, b, len) != (ssize_t)len) {
		return -EINVAL;
	}
	if (strcmp(name, "power") == 0 && len == 1U && b[0] <= OFF) {
		power = b[0];
	} else if (strcmp(name, "route") == 0 && len == 1U && b[0] <= OFF) {
		route = b[0];
	} else if (strcmp(name, "ignore") == 0 && len == 4U) {
		ignore = sys_get_le32(b);
	} else {
		return -ENOENT;
	}
	return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(onrp_bench, "bench", NULL, on_set, NULL, NULL);

void node_bench_cfg(struct onrp_node_cfg *c)
{
	if (settings_subsys_init() != 0 || settings_load_subtree("bench") != 0) {
		return;
	}
	app_power = c->power_constrained;
	if (c->role != ONRP_NODE_ROLE_NODE) {
		return;
	}
	c->power_constrained = power == AS_APP ? c->power_constrained : power == ON;
	if (IS_ENABLED(CONFIG_ONRP_NODE_ROUTING)) {
		c->may_route = route == AS_APP ? c->may_route : route == ON;
	}
}

void node_bench_init(struct onrp_node *n)
{
	if (ignore != 0U) {
		if (ignore == ONRP_NODE_IGNORE_GATEWAYS) {
			LOG_WRN("bench: gateways ignored ('mac ignore off')");
		} else {
			LOG_WRN("bench: parent 0x%08x ignored ('mac ignore off')", ignore);
		}
		(void)onrp_node_ignore_parent(n, ignore);
	}
}

/* argv[1] among names: its index, or -1. */
static int choice(const char *arg, const char *const names[3])
{
	for (int i = 0; i < 3; i++) {
		if (strcmp(arg, names[i]) == 0) {
			return i;
		}
	}
	return -1;
}

int node_sh_cmd_power(const struct shell *sh, size_t argc, char **argv)
{
	static const char *const names[] = {"default", "battery", "mains"};
	struct onrp_node *n = node_zephyr_node();

	if (argc == 2) {
		int p = choice(argv[1], names);
		uint8_t v = (uint8_t)p;
		int err = p < 0 ? -EINVAL : settings_save_one("bench/power", &v, 1);

		if (err) {
			shell_error(sh, p < 0 ? "mac power battery|mains|default" : "not stored (%d)",
				    err);
			return err;
		}
		power = v;
		(void)onrp_node_power_constrained_set(n, power == AS_APP ? app_power : power == ON);
	}
	shell_print(sh, "power: %s (%s)", n->cfg.power_constrained ? "battery" : "mains",
		    names[power]);
	return 0;
}

int node_sh_cmd_route(const struct shell *sh, size_t argc, char **argv)
{
	static const char *const names[] = {"default", "on", "off"};

	if (argc == 2) {
		int r = choice(argv[1], names);
		uint8_t v = (uint8_t)r;
		int err = r < 0 ? -EINVAL
			  : !IS_ENABLED(CONFIG_ONRP_NODE_ROUTING) ? -ENOTSUP
			  : settings_save_one("bench/route", &v, 1);

		if (err) {
			shell_error(sh, r < 0 ? "mac route on|off|default"
					: err == -ENOTSUP ? "a build without CONFIG_ONRP_NODE_ROUTING"
							  : "not stored (%d)", err);
			return err;
		}
		route = v;
		shell_print(sh, "routing %s from the next restart", names[route]);
		return 0;
	}
	shell_print(sh, "routing %s (stored: %s)", node_zephyr_node()->cfg.may_route ? "on" : "off",
		    names[route]);
	return 0;
}

int node_sh_cmd_ignore(const struct shell *sh, size_t argc, char **argv)
{
	if (argc == 2) {
		char *end = NULL;
		unsigned long id = strcmp(argv[1], "off") == 0 ? 0UL
				   : strcmp(argv[1], "gateways") == 0
					   ? (unsigned long)ONRP_NODE_IGNORE_GATEWAYS
					   : strtoul(argv[1], &end, 16);
		uint8_t b[4];
		int err;

		if (id > UINT32_MAX || (end != NULL && *end != '\0')) {
			shell_error(sh, "mac ignore <Long RD ID, hex>|gateways|off");
			return -EINVAL;
		}
		sys_put_le32((uint32_t)id, b);
		err = id != 0UL ? settings_save_one("bench/ignore", b, sizeof(b))
				: settings_delete("bench/ignore");
		if (err) {
			shell_error(sh, "not stored (%d)", err);
			return err;
		}
		ignore = (uint32_t)id;
		(void)onrp_node_ignore_parent(node_zephyr_node(), ignore);
	}
	if (ignore == 0U) {
		shell_print(sh, "no parent ignored");
	} else if (ignore == ONRP_NODE_IGNORE_GATEWAYS) {
		shell_print(sh, "gateways ignored: its next parent is a router (a desk test; "
			    "a restart chooses now)");
	} else {
		shell_print(sh, "0x%08x ignored: never its next parent (a desk test; "
			    "a restart chooses now)", ignore);
	}
	return 0;
}
