// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* join_osc — see join_store.h. Record: version 1, then the context as
 * this firmware lays it out (struct onrp_oscore; only this node reads
 * it back). The keys in it never reach the log. */

#include <errno.h>
#include <string.h>

#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>

#include <onrp/join/oscore.h>

#include "join_store.h"

LOG_MODULE_DECLARE(join, CONFIG_APP_LOG_LEVEL);

#define OSC_VER 1U
#define OSC_LEN (1U + sizeof(struct onrp_oscore))

static struct onrp_oscore osc;
static bool have;

int join_osc_load(size_t len, settings_read_cb read_cb, void *cb_arg)
{
	uint8_t v[OSC_LEN];
	int err = -EINVAL;

	if (len == OSC_LEN && read_cb(cb_arg, v, len) == (ssize_t)len && v[0] == OSC_VER) {
		memcpy(&osc, &v[1], sizeof(osc));
		have = true;
		err = 0;
	}
	memset(v, 0, sizeof(v));
	if (err) {
		LOG_WRN("stored join context unreadable: no rekey until the next join");
	}
	return err;
}

bool join_osc_get(struct onrp_oscore *out)
{
	if (have) {
		*out = osc;
	}
	return have;
}

int join_osc_save(const struct onrp_oscore *o)
{
	uint8_t v[OSC_LEN];

	v[0] = OSC_VER;
	memcpy(&v[1], o, sizeof(*o));

	int err = settings_save_one("join/osc", v, sizeof(v));

	memset(v, 0, sizeof(v));
	if (err == 0) {
		osc = *o;
		have = true;
	}
	return err;
}

int join_osc_clear(void)
{
	int err = settings_delete("join/osc");

	onrp_oscore_wipe(&osc);
	have = false;
	return err;
}
