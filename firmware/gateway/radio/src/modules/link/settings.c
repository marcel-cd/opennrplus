// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * settings.c — `!S` what the radio was built with, to the host (plan
 * 4.10b, doc/gateway/host-link.org): parts of an encoded
 * onrp.settings.Settings (proto/settings_001.proto), numbered; the host
 * concatenates them (protobuf merges the parts) and adds its own. After
 * every `!V` and after a configuration was applied (its running values).
 *
 *   '!' 'S' index(1) total(1) part
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>

#include "link_priv.h"

static link_settings_cb_t settings_cb;

void link_settings_set(link_settings_cb_t cb)
{
	settings_cb = cb;
}

void link_settings_announce(void)
{
	if (settings_cb != NULL) {
		settings_cb();
	}
}

int link_settings_send(uint8_t index, uint8_t total, const uint8_t *part, size_t len)
{
	static uint8_t out[FRAME_MAX];
	static K_MUTEX_DEFINE(lock);
	int err;

	if (len > LINK_SETTINGS_PART_MAX || index >= total) {
		return -EMSGSIZE;
	}
	k_mutex_lock(&lock, K_FOREVER);
	out[0] = TAG_CTRL_REPLY;
	out[1] = 'S';
	out[2] = index;
	out[3] = total;
	memcpy(&out[4], part, len);
	err = link_send(out, len + 4U);
	k_mutex_unlock(&lock);
	return err;
}
