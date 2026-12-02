// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* join_store — see join_store.h. Record: version 1, Network ID, Long RD
 * ID (little endian), x, y. */

#include <errno.h>
#include <string.h>

#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>
#include <zephyr/sys/byteorder.h>

#include "join_store.h"

LOG_MODULE_DECLARE(join, CONFIG_APP_LOG_LEVEL);

/* v2 (plan 5.3): the report interval appended; a v1 record reads with
 * none. */
#define REC_VER    2U
#define REC_LEN_V1 (1U + 4U + 4U + 32U + 32U)
#define REC_LEN    (REC_LEN_V1 + 4U)

static struct join_membership mem;
static bool have;

static int on_set(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg)
{
	uint8_t v[REC_LEN];
	const char *next;

	if (settings_name_steq(name, "osc", &next) && next == NULL) {
		return join_osc_load(len, read_cb, cb_arg);
	}
	if (!settings_name_steq(name, "net", &next) || next != NULL) {
		return -ENOENT;
	}
	if ((len != REC_LEN && len != REC_LEN_V1) || read_cb(cb_arg, v, len) != (ssize_t)len ||
	    v[0] != (len == REC_LEN ? REC_VER : 1U)) {
		LOG_WRN("stored membership unreadable: 'join start' again");
		return -EINVAL;
	}
	mem.network_id = sys_get_le32(&v[1]);
	mem.long_rd_id = sys_get_le32(&v[5]);
	memcpy(mem.x, &v[9], 32);
	memcpy(mem.y, &v[41], 32);
	mem.report_interval_s = len == REC_LEN ? sys_get_le32(&v[REC_LEN_V1]) : 0U;
	have = true;
	return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(join, "join", NULL, on_set, NULL, NULL);

int join_store_init(void)
{
	return settings_load_subtree("join");
}

bool join_store_get(struct join_membership *out)
{
	if (have) {
		*out = mem;
	}
	return have;
}

int join_store_save(const struct join_membership *m)
{
	uint8_t v[REC_LEN];
	int err;

	v[0] = REC_VER;
	sys_put_le32(m->network_id, &v[1]);
	sys_put_le32(m->long_rd_id, &v[5]);
	memcpy(&v[9], m->x, 32);
	memcpy(&v[41], m->y, 32);
	sys_put_le32(m->report_interval_s, &v[REC_LEN_V1]);
	err = settings_save_one("join/net", v, sizeof(v));
	if (err == 0) {
		mem = *m;
		have = true;
	}
	return err;
}

int join_store_clear(void)
{
	int err = settings_delete("join/net");

	if (err == 0) {
		have = false;
		memset(&mem, 0, sizeof(mem));
	}
	return err;
}
