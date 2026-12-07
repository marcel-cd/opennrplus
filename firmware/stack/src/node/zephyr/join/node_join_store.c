// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The join's store (plan 4.5n, CONFIG_ONRP_NODE_JOIN), Zephyr's settings,
 * tree "join" — the formats the node firmware wrote before the stack:
 *
 *   join/net  version 2: Network ID, Long RD ID (LE 32 each), the join
 *             key's x, y (32 each), the report interval (LE 32, plan 5.3);
 *             version 1 without it
 *   join/osc  version 1, then struct onrp_oscore (the join's context)
 *   join/old  the Key Index of the pair to drop after a switch (rule K2,
 *             plan 4.5d-3b), 1 octet: a reset in the grace drops it at once
 */

#include <errno.h>
#include <string.h>

#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/byteorder.h>

#include "node_join_priv.h"

LOG_MODULE_DECLARE(onrp_node, CONFIG_ONRP_NODE_LOG_LEVEL);

#define NET_VER    2U
#define NET_LEN_V1 (1U + 4U + 4U + 32U + 32U)
#define NET_LEN    (NET_LEN_V1 + 4U)
#define OSC_VER    1U
#define OSC_LEN    (1U + sizeof(struct onrp_oscore))

static struct join_membership mem;
static bool have_mem;
static struct onrp_oscore osc;
static bool have_osc;
static uint8_t old = JOIN_NO_INDEX;

static int load_net(size_t len, settings_read_cb read_cb, void *cb_arg)
{
	uint8_t v[NET_LEN];

	if ((len != NET_LEN && len != NET_LEN_V1) || read_cb(cb_arg, v, len) != (ssize_t)len ||
	    v[0] != (len == NET_LEN ? NET_VER : 1U)) {
		LOG_WRN("stored membership unreadable: join again");
		return -EINVAL;
	}
	mem.network_id = sys_get_le32(&v[1]);
	mem.long_rd_id = sys_get_le32(&v[5]);
	memcpy(mem.x, &v[9], 32);
	memcpy(mem.y, &v[41], 32);
	mem.report_interval_s = len == NET_LEN ? sys_get_le32(&v[NET_LEN_V1]) : 0U;
	have_mem = true;
	return 0;
}

static int load_osc(size_t len, settings_read_cb read_cb, void *cb_arg)
{
	uint8_t v[OSC_LEN];
	int err = -EINVAL;

	if (len == OSC_LEN && read_cb(cb_arg, v, len) == (ssize_t)len && v[0] == OSC_VER) {
		memcpy(&osc, &v[1], sizeof(osc));
		have_osc = true;
		err = 0;
	}
	memset(v, 0, sizeof(v));
	if (err) {
		LOG_WRN("stored join context unreadable: no key change until the next join");
	}
	return err;
}

static int on_set(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg)
{
	const char *next;

	if (settings_name_steq(name, "net", &next) && next == NULL) {
		return load_net(len, read_cb, cb_arg);
	}
	if (settings_name_steq(name, "osc", &next) && next == NULL) {
		return load_osc(len, read_cb, cb_arg);
	}
	if (settings_name_steq(name, "old", &next) && next == NULL) {
		if (len != 1U || read_cb(cb_arg, &old, 1) != 1 || old > 3U) {
			old = JOIN_NO_INDEX;
		}
		return 0;
	}
	return -ENOENT;
}

SETTINGS_STATIC_HANDLER_DEFINE(onrp_node_join, "join", NULL, on_set, NULL, NULL);

int join_store_init(void)
{
	return settings_load_subtree("join");
}

bool join_store_get(struct join_membership *out)
{
	if (have_mem) {
		*out = mem;
	}
	return have_mem;
}

int join_store_save(const struct join_membership *m)
{
	uint8_t v[NET_LEN] = {NET_VER};
	int err;

	sys_put_le32(m->network_id, &v[1]);
	sys_put_le32(m->long_rd_id, &v[5]);
	memcpy(&v[9], m->x, 32);
	memcpy(&v[41], m->y, 32);
	sys_put_le32(m->report_interval_s, &v[NET_LEN_V1]);
	err = settings_save_one("join/net", v, sizeof(v));
	if (err == 0) {
		mem = *m;
		have_mem = true;
	}
	return err;
}

int join_store_clear(void)
{
	int err = settings_delete("join/net");

	have_mem = false;
	memset(&mem, 0, sizeof(mem));
	return err;
}

bool join_osc_get(struct onrp_oscore *out)
{
	if (have_osc) {
		*out = osc;
	}
	return have_osc;
}

int join_osc_save(const struct onrp_oscore *o)
{
	uint8_t v[OSC_LEN] = {OSC_VER};
	int err;

	memcpy(&v[1], o, sizeof(*o));
	err = settings_save_one("join/osc", v, sizeof(v));
	memset(v, 0, sizeof(v));
	if (err == 0) {
		osc = *o;
		have_osc = true;
	}
	return err;
}

int join_osc_clear(void)
{
	int err = settings_delete("join/osc");

	onrp_oscore_wipe(&osc);
	have_osc = false;
	return err;
}

uint8_t join_old_get(void)
{
	return old;
}

int join_old_save(uint8_t index)
{
	int err = index == JOIN_NO_INDEX ? settings_delete("join/old")
					 : settings_save_one("join/old", &index, 1);

	if (err == 0) {
		old = index;
	}
	return err;
}
