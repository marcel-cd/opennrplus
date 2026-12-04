// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * identity_store — see identity_store.h. One settings handler for the
 * tree "id"; the record is read into a static buffer during
 * settings_load_subtree() and wiped once it is copied out.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>

#include "identity_store.h"

LOG_MODULE_DECLARE(identity, CONFIG_APP_LOG_LEVEL);

#define REC_V1_PSK 1U /* EUI-64, PSK_JRC, serial: before the rework */
#define REC_V2     2U /* EUI-64, private key, serial */
#define OFF_EUI    1U
#define OFF_KEY    (OFF_EUI + IDENTITY_EUI64_LEN)
#define OFF_SERIAL (OFF_KEY + IDENTITY_KEY_LEN)
#define REC_LEN    (OFF_SERIAL + IDENTITY_SERIAL_MAX + 1U)

static uint8_t buf[REC_LEN];
static bool loaded;

static int on_set(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg)
{
	const char *next;

	if (!settings_name_steq(name, "rec", &next) || next != NULL) {
		return -ENOENT;
	}
	if (len != REC_LEN || read_cb(cb_arg, buf, REC_LEN) != (ssize_t)REC_LEN ||
	    (buf[0] != REC_V1_PSK && buf[0] != REC_V2)) {
		memset(buf, 0, sizeof(buf));
		LOG_ERR("stored identity unreadable (%u octets)", (unsigned int)len);
		return -EINVAL;
	}
	loaded = true;
	return 0;
}

SETTINGS_STATIC_HANDLER_DEFINE(identity, "id", NULL, on_set, NULL, NULL);

int identity_store_load(struct identity_rec *rec)
{
	int err = settings_subsys_init();

	if (err == 0) {
		err = settings_load_subtree("id");
	}
	if (err) {
		LOG_ERR("settings storage failed (%d)", err);
		return err;
	}
	if (!loaded) {
		return -ENOENT;
	}
	memset(rec, 0, sizeof(*rec));
	memcpy(rec->eui64, &buf[OFF_EUI], IDENTITY_EUI64_LEN);
	memcpy(rec->serial, &buf[OFF_SERIAL], IDENTITY_SERIAL_MAX);
	rec->has_key = buf[0] == REC_V2; /* a version 1 PSK is dropped */
	if (rec->has_key) {
		memcpy(rec->sk, &buf[OFF_KEY], IDENTITY_KEY_LEN);
	}
	memset(buf, 0, sizeof(buf));
	loaded = false;
	return 0;
}

int identity_store_save(const struct identity_rec *rec)
{
	uint8_t v[REC_LEN] = {REC_V2};

	memcpy(&v[OFF_EUI], rec->eui64, IDENTITY_EUI64_LEN);
	memcpy(&v[OFF_KEY], rec->sk, IDENTITY_KEY_LEN);
	strncpy((char *)&v[OFF_SERIAL], rec->serial, IDENTITY_SERIAL_MAX);

	int err = settings_save_one("id/rec", v, sizeof(v));

	memset(v, 0, sizeof(v));
	return err;
}

int identity_store_erase(void)
{
	/* NVS marks the entry deleted; the octets stay in the sector until
	 * NVS recycles it (plain flash, doc/node/identity.org). */
	return settings_delete("id/rec");
}
