// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file net_config_join.c
 * @brief The join part of the NetworkConfig (plan 3.4c), in NVS
 *        (CFG_JOIN_NET): the network's join key and this gateway's block
 *        of Long RD IDs. The key is never logged.
 */

#include <string.h>

#include "config/config.h"
#include "net_config.h"
#include "net_config_priv.h"

/* has_key(1) key(32) long_first(4 LE) long_last(4 LE) */
#define JOIN_BLOB_LEN (1 + NET_CONFIG_JOIN_KEY_LEN + 4 + 4)

static void pack(const net_config_join_t *j, uint8_t *b)
{
	b[0] = j->has_key ? 1U : 0U;
	memcpy(&b[1], j->key, NET_CONFIG_JOIN_KEY_LEN);
	for (int i = 0; i < 4; i++) {
		b[33 + i] = (uint8_t)(j->long_first >> (8 * i));
		b[37 + i] = (uint8_t)(j->long_last >> (8 * i));
	}
}

bool net_config_join_get(net_config_join_t *out)
{
	uint8_t b[JOIN_BLOB_LEN];
	size_t len = 0;

	memset(out, 0, sizeof(*out));
	if (config_get_blob(CFG_JOIN_NET, b, sizeof(b), &len) != ESP_OK || len != sizeof(b)) {
		return false;
	}
	out->has_key = b[0] != 0U;
	memcpy(out->key, &b[1], NET_CONFIG_JOIN_KEY_LEN);
	out->long_first = b[33] | b[34] << 8 | b[35] << 16 | (uint32_t)b[36] << 24;
	out->long_last = b[37] | b[38] << 8 | b[39] << 16 | (uint32_t)b[40] << 24;
	memset(b, 0, sizeof(b));
	return true;
}

esp_err_t net_config_join_store(const net_config_join_t *join, bool *changed)
{
	uint8_t now[JOIN_BLOB_LEN], was[JOIN_BLOB_LEN];
	size_t len = 0;
	esp_err_t err;

	pack(join, now);
	*changed = config_get_blob(CFG_JOIN_NET, was, sizeof(was), &len) != ESP_OK ||
		   len != sizeof(was) || memcmp(was, now, sizeof(now)) != 0;
	err = *changed ? config_set_blob(CFG_JOIN_NET, now, sizeof(now)) : ESP_OK;
	memset(now, 0, sizeof(now));
	memset(was, 0, sizeof(was));
	return err;
}
