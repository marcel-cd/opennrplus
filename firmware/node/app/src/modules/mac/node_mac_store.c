// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * node_mac_store — see node_mac_store.h. One settings handler for the
 * tree "mac"; the keys go straight to node_mac (RAM), this file only
 * remembers whether they came from or went to flash. The keys are never
 * logged: the key check values stand for them (node_mac_keys_kcv()).
 *
 * `mac keys clear` deletes the entry; NVS marks it deleted, the old
 * octets stay in the sector until NVS recycles it (plain flash, bench).
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>

#include <onrp/mac/core.h>

#include "node_mac.h"
#include "node_mac_store.h"

LOG_MODULE_DECLARE(node_mac, CONFIG_APP_LOG_LEVEL);

#define KEY_LEN 16U

static bool stored;        /* the keys in RAM are the ones in flash */
static bool auto_on = true; /* mac/auto absent: on */

static int load_keys(size_t len, settings_read_cb read_cb, void *cb_arg)
{
	uint8_t v[2 * KEY_LEN];
	int err = -EINVAL;

	if (len == sizeof(v) && read_cb(cb_arg, v, sizeof(v)) == (ssize_t)sizeof(v)) {
		err = node_mac_keys_set(&v[0], &v[KEY_LEN]);
	}
	memset(v, 0, sizeof(v));
	stored = err == 0;
	if (err) {
		LOG_WRN("stored MAC keys unreadable (%d): 'mac keys' again", err);
	}
	return err;
}

static int on_set(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg)
{
	const char *next;

	if (settings_name_steq(name, "keys", &next) && next == NULL) {
		return load_keys(len, read_cb, cb_arg);
	}
	if (settings_name_steq(name, "auto", &next) && next == NULL) {
		uint8_t v;

		if (len != sizeof(v) || read_cb(cb_arg, &v, sizeof(v)) != (ssize_t)sizeof(v)) {
			return -EINVAL;
		}
		auto_on = v != 0U;
		return 0;
	}
	return -ENOENT;
}

SETTINGS_STATIC_HANDLER_DEFINE(node_mac, "mac", NULL, on_set, NULL, NULL);

int node_mac_store_init(void)
{
	int err = settings_subsys_init();

	if (err == 0) {
		err = settings_load_subtree("mac");
	}
	if (err) {
		LOG_ERR("settings storage failed (%d): MAC keys in RAM only", err);
	}
	return err;
}

int node_mac_store_keys_save(const uint8_t cipher[16], const uint8_t integrity[16])
{
	uint8_t v[2 * KEY_LEN];

	memcpy(&v[0], cipher, KEY_LEN);
	memcpy(&v[KEY_LEN], integrity, KEY_LEN);

	int err = settings_save_one("mac/keys", v, sizeof(v));

	memset(v, 0, sizeof(v));
	stored = err == 0;
	return err;
}

int node_mac_store_keys_clear(void)
{
	int err = settings_delete("mac/keys");

	if (err == 0) {
		stored = false;
	}
	return err;
}

bool node_mac_store_have_keys(void)
{
	return stored && node_mac_have_keys();
}

int node_mac_store_auto_set(bool on)
{
	uint8_t v = on ? 1U : 0U;
	int err = settings_save_one("mac/auto", &v, sizeof(v));

	if (err == 0) {
		auto_on = on;
	}
	return err;
}

bool node_mac_store_auto(void)
{
	return auto_on;
}

void node_mac_store_autostart(void)
{
	char kcv[NODE_MAC_KCV_STR_LEN];

	if (!node_mac_store_have_keys() || !node_mac_keys_kcv(kcv)) {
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
