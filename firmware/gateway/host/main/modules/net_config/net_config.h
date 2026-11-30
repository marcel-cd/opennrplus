// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file net_config.h
 * @brief The OpenNR+ network this gateway runs, for its radio (plan 2.4).
 *
 * Two parts, both from the cloud's retained NetworkConfig on
 * tb/<gw>/network (net_config_mqtt.c), kept in NVS, pushed to the radio
 * at every link-up, `?F` and change (doc/gateway/host-link.md):
 *   - the network: Network ID, the sink's Long RD ID, the MAC keys, the
 *     channel — the `!F` frame;
 *   - the MAC configuration keys that differ from the firmware defaults
 *     (rule C2, doc/stack/mac.md) — `!C` frames.
 * The dev shell `radio-net set` writes the network part by hand (a bench
 * without cloud); the next NetworkConfig from the cloud replaces it.
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#define NET_CONFIG_KEY_LEN     16
#define NET_CONFIG_MAC_MAX     32  /* configuration keys at most */
#define NET_CONFIG_MAC_KEY_MAX 40  /* characters of a key's name */

/* The network part: `!F`. */
typedef struct {
	uint32_t network_id;
	uint32_t sink_long_rd_id;
	uint8_t  key_cipher[NET_CONFIG_KEY_LEN];
	uint8_t  key_integrity[NET_CONFIG_KEY_LEN];
	uint16_t channel;    /* 0 = the radio scans */
} net_config_net_t;

/* One MAC configuration key by name ("beacon.cluster_period_ms"). */
typedef struct {
	char    key[NET_CONFIG_MAC_KEY_MAX + 1];
	int32_t value;
} net_config_kv_t;

/* The MAC configuration part: `!C`. */
typedef struct {
	uint32_t        version;  /* the cloud's configuration version, 0 = none */
	uint8_t         count;
	net_config_kv_t kv[NET_CONFIG_MAC_MAX];
} net_config_mac_t;

esp_err_t net_config_init(void);

/* The stored network part. false (and *out zeroed) if none is stored. */
bool net_config_net_get(net_config_net_t *out);
/* Store the network part (NVS) and push `!F` now. NULL clears it (the
 * radio then gets an all-zero `!F` and keeps its MAC down). */
esp_err_t net_config_net_set(const net_config_net_t *net);

/* The stored MAC configuration. false (and *out empty) if none. */
bool net_config_mac_get(net_config_mac_t *out);
/* Store both parts at once (from the cloud) and push `!F` and `!C`. */
esp_err_t net_config_set(const net_config_net_t *net, const net_config_mac_t *mac);
