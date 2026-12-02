// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file net_config_join.c
 * @brief The join part of the NetworkConfig (plan 3.4c), in NVS
 *        (CFG_JOIN_NET): the network's join key, this gateway's block
 *        of Long RD IDs and the nodes' report interval (plan 5.3). The key
 *        is never logged.
 */

#include <string.h>

#include "config/config.h"
#include "net_config.h"
#include "net_config_priv.h"

/* has_key(1) key(32) long_first(4 LE) long_last(4 LE)
 * report_interval_s(4 LE); a blob from before 5.3 has no interval. */
#define JOIN_BLOB_LEN_V1 (1 + NET_CONFIG_JOIN_KEY_LEN + 4 + 4)
#define JOIN_BLOB_LEN    (JOIN_BLOB_LEN_V1 + 4)

static uint32_t le32(const uint8_t *b)
{
	return b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24;
}

static void pack(const net_config_join_t *j, uint8_t *b)
{
	b[0] = j->has_key ? 1U : 0U;
	memcpy(&b[1], j->key, NET_CONFIG_JOIN_KEY_LEN);
	for (int i = 0; i < 4; i++) {
		b[33 + i] = (uint8_t)(j->long_first >> (8 * i));
		b[37 + i] = (uint8_t)(j->long_last >> (8 * i));
		b[41 + i] = (uint8_t)(j->report_interval_s >> (8 * i));
	}
}

bool net_config_join_get(net_config_join_t *out)
{
	uint8_t b[JOIN_BLOB_LEN];
	size_t len = 0;

	memset(out, 0, sizeof(*out));
	if (config_get_blob(CFG_JOIN_NET, b, sizeof(b), &len) != ESP_OK ||
	    (len != JOIN_BLOB_LEN && len != JOIN_BLOB_LEN_V1)) {
		return false;
	}
	out->has_key = b[0] != 0U;
	memcpy(out->key, &b[1], NET_CONFIG_JOIN_KEY_LEN);
	out->long_first = le32(&b[33]);
	out->long_last = le32(&b[37]);
	out->report_interval_s = len == JOIN_BLOB_LEN ? le32(&b[41]) : 0U;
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
