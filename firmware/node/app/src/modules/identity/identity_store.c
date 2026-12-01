// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * identity_store — see identity_store.h. One settings handler for the
 * tree "id"; the record is read into a static buffer during
 * settings_load_subtree() and wiped after it is copied out.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/logging/log.h>
#include <zephyr/settings/settings.h>

#include "identity_store.h"

LOG_MODULE_DECLARE(identity, CONFIG_APP_LOG_LEVEL);

#define REC_VERSION 1U
#define REC_LEN     (1U + IDENTITY_EUI64_LEN + IDENTITY_PSK_LEN + IDENTITY_SERIAL_MAX + 1U)

static uint8_t buf[REC_LEN];
static bool loaded;

static int on_set(const char *name, size_t len, settings_read_cb read_cb, void *cb_arg)
{
	const char *next;

	if (!settings_name_steq(name, "rec", &next) || next != NULL) {
		return -ENOENT;
	}
	if (len != REC_LEN || read_cb(cb_arg, buf, REC_LEN) != (ssize_t)REC_LEN ||
	    buf[0] != REC_VERSION) {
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
	memcpy(rec->eui64, &buf[1], IDENTITY_EUI64_LEN);
	memcpy(rec->psk, &buf[1 + IDENTITY_EUI64_LEN], IDENTITY_PSK_LEN);
	memcpy(rec->serial, &buf[1 + IDENTITY_EUI64_LEN + IDENTITY_PSK_LEN],
	       IDENTITY_SERIAL_MAX + 1U);
	rec->serial[IDENTITY_SERIAL_MAX] = '\0';
	memset(buf, 0, sizeof(buf));
	loaded = false;
	return 0;
}

int identity_store_save(const struct identity_rec *rec)
{
	uint8_t v[REC_LEN] = {REC_VERSION};

	memcpy(&v[1], rec->eui64, IDENTITY_EUI64_LEN);
	memcpy(&v[1 + IDENTITY_EUI64_LEN], rec->psk, IDENTITY_PSK_LEN);
	strncpy((char *)&v[1 + IDENTITY_EUI64_LEN + IDENTITY_PSK_LEN], rec->serial,
		IDENTITY_SERIAL_MAX);

	int err = settings_save_one("id/rec", v, sizeof(v));

	memset(v, 0, sizeof(v));
	return err;
}

int identity_store_erase(void)
{
	/* NVS marks the entry deleted; the octets stay in the sector until
	 * NVS recycles it (plain flash, doc/node/identity.md). */
	return settings_delete("id/rec");
}
