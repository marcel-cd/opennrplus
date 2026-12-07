// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * mac_cfg.c — `!C` from the host: the network's MAC configuration (rule
 * C2, plan 2.4, 4.5d-3a; doc/gateway/host-link.org), numbered, never by
 * name:
 *
 *   '!' 'C' MacConfig (proto/mac-config_001.proto, encoded)
 *
 * Every field, as the host worked it out (its starting values with the
 * cloud's changes on top), under the cloud's version; one frame (a valid
 * one is at most ONRP_MAC_CFG_PB_MAX octets). Without a MacConfig: the
 * host has none. Kept as it came and handed on (LINK_EVENT_MAC_CFG); the
 * MAC side decodes, checks and applies it (mac/gw_mac_cfg.c).
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <tybus/tybus.h>

#include <onrp/mac/config_pb.h>

#include "events.h"
#include "link_priv.h"

LOG_MODULE_DECLARE(link, CONFIG_LINK_LOG_LEVEL);

#define HDR_LEN 2U

BUILD_ASSERT(HDR_LEN + ONRP_MAC_CFG_PB_MAX <= FRAME_MAX, "`!C` fits a link frame");

/* The last one; under the mutex. */
static K_MUTEX_DEFINE(lock);
static uint8_t last[ONRP_MAC_CFG_PB_MAX];
static int last_len = -1;

void link_mac_cfg_on_frame(const uint8_t *f, size_t len)
{
	if (len < HDR_LEN || len - HDR_LEN > sizeof(last)) {
		LOG_WRN("!C with %u octets — ignored", (unsigned int)len);
		return;
	}
	k_mutex_lock(&lock, K_FOREVER);
	memcpy(last, &f[HDR_LEN], len - HDR_LEN);
	last_len = (int)(len - HDR_LEN);
	k_mutex_unlock(&lock);
	tyBusPublish(LINK_EVENT_MAC_CFG, NULL, 0);
}

int link_mac_cfg_get(uint8_t *out, size_t cap)
{
	int n;

	k_mutex_lock(&lock, K_FOREVER);
	n = last_len;
	if (out == NULL) {
		/* its length only */
	} else if (n > (int)cap) {
		n = -1;
	} else if (n > 0) {
		memcpy(out, last, (size_t)n);
	}
	k_mutex_unlock(&lock);
	return n;
}
