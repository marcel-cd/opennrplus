// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file net_config.h
 * @brief The OpenNR+ network this gateway runs, for its radio (plan 2.4).
 *
 * Two parts, both from the cloud's retained NetworkConfig on
 * tb/<gw>/network (net_config_mqtt.c), kept in NVS, pushed to the radio
 * at every link-up, `?F` and change (doc/gateway/host-link.org):
 *   - the network: Network ID, the sink's Long RD ID, the MAC keys, the
 *     channel — the `!F` frame;
 *   - the MAC configuration keys that differ from the firmware defaults
 *     (rule C2, doc/stack/mac.org) — `!C` frames;
 *   - the join part (plan 3.4c): the network's join key and this
 *     gateway's block of Long RD IDs, for the join server
 *     (net_config_join.c, NETCFG_EVENT_JOIN when it changes).
 * The dev shell `radio-net set` writes the network part by hand (a bench
 * without cloud); the next NetworkConfig from the cloud replaces it.
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#define NET_CONFIG_KEY_LEN     16
#define NET_CONFIG_MAC_MAX     64  /* configuration keys at most: 34 fixed and airtime policy fields (plan 4.7) */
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

/* The join part (plan 3.4c), and what the join server tells each node
 * (C1, plan 5.3). Without it the join server keeps its own join key and
 * Long RD ID range (standalone, 2.6). */
#define NET_CONFIG_JOIN_KEY_LEN 32
typedef struct {
	bool     has_key;
	uint8_t  key[NET_CONFIG_JOIN_KEY_LEN]; /* P-256 private key; never logged */
	uint32_t long_first, long_last;        /* 0, 0: no block */
	uint32_t report_interval_s;            /* 0: the join server's default */
} net_config_join_t;

/* The rekey part (plan 5.5, doc/architecture.org K2): the Key Index of the
 * `!F` pair and, during a rekey, a second pair — the next one while it is
 * handed out, the previous one in the grace after the switch. */
#define NET_CONFIG_KEY_NONE 0xFFu
typedef struct {
	uint8_t seal_index;  /* of net_config_net_t's pair */
	uint8_t other_index; /* NET_CONFIG_KEY_NONE: none */
	uint8_t other_cipher[NET_CONFIG_KEY_LEN];
	uint8_t other_integrity[NET_CONFIG_KEY_LEN];
} net_config_keys_t;

esp_err_t net_config_init(void);

/* The stored network part. false (and *out zeroed) if none is stored. */
bool net_config_net_get(net_config_net_t *out);
/* Store the network part (NVS) and push `!F` now. NULL clears it (the
 * radio then gets an all-zero `!F` and keeps its MAC down). */
esp_err_t net_config_net_set(const net_config_net_t *net);

/* The stored MAC configuration. false (and *out empty) if none. */
bool net_config_mac_get(net_config_mac_t *out);
/* The stored join part. false (and *out zeroed) if none. */
bool net_config_join_get(net_config_join_t *out);
/* The stored rekey part; none stored: Key Index 0, no second pair. */
void net_config_keys_get(net_config_keys_t *out);
/* The newest pair the nodes must hold (plan 5.5): the second one while it
 * is handed out (its index the sealing one + 1 mod 4), else the sealing
 * one. false: no keys. */
bool net_config_keys_newest(uint8_t *index, uint8_t cipher[NET_CONFIG_KEY_LEN],
                            uint8_t integrity[NET_CONFIG_KEY_LEN]);

/* Store all four parts (from the cloud), push `!F`, `!K` and `!C`, and
 * publish NETCFG_EVENT_JOIN / NETCFG_EVENT_KEYS if those parts changed. */
esp_err_t net_config_set(const net_config_net_t *net, const net_config_mac_t *mac,
                         const net_config_join_t *join, const net_config_keys_t *keys);
