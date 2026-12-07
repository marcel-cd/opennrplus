// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file net_config.h
 * @brief The OpenNR+ network this gateway runs, for its radio (plan 2.4).
 *
 * Its parts, from the cloud's retained NetworkConfig on
 * tb/<gw>/network (net_config_mqtt.c), kept in NVS, pushed to the radio
 * at every link-up, `?F` and change (doc/gateway/host-link.org):
 *   - the network: Network ID, the sink's Long RD ID, the MAC keys, the
 *     channel — the `!F` frame;
 *   - the MAC configuration (rule C2, doc/stack/mac.org): stored, the
 *     cloud's onrp.cfg.MacConfig as it came — the fields the operator
 *     set. The host is the master of what the network runs: its starting
 *     values with those changes on top (net_config_cfg(), the one place
 *     that works it out), sent whole to the radio — `!C`;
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

#include <onrp/mac/config_pb.h>

#define NET_CONFIG_KEY_LEN     16

/* The network part: `!F`. */
typedef struct {
	uint32_t network_id;
	uint32_t sink_long_rd_id;
	uint8_t  key_cipher[NET_CONFIG_KEY_LEN];
	uint8_t  key_integrity[NET_CONFIG_KEY_LEN];
	uint16_t channel;    /* 0 = the radio scans */
} net_config_net_t;

/* The MAC configuration part as stored (plan 4.5d-3a): what the cloud
 * changed — an encoded onrp.cfg.MacConfig, numbered, never by name; its
 * version its own field (up only when the MAC settings change: what the
 * nodes are sent by). */
typedef struct {
	uint32_t version; /* the MacConfig's, 0: none from the cloud */
	uint16_t len;     /* 0: none set, the starting values */
	uint8_t  pb[ONRP_MAC_CFG_PB_MAX];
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

/* The stored MAC configuration: the cloud's changes, as the nodes are
 * sent them. false (and *out empty) if none. */
bool net_config_mac_get(net_config_mac_t *out);
/* The network's MAC configuration (rule C2, net_config_cfg.c): the host's
 * starting values — its settings file's — with the cloud's stored changes
 * on top, validated; changes that are not valid: the starting values
 * (said once). The one place it is worked out: the join server takes it
 * from here, the radio gets it whole (`!C`). */
void net_config_cfg(struct onrp_mac_cfg *c);
/* The starting values alone: "initial" in the gateway's settings report,
 * and the channel when the cloud names none. */
void net_config_cfg_initial(struct onrp_mac_cfg *c);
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
 * publish NETCFG_EVENT_JOIN / NETCFG_EVENT_KEYS / NETCFG_EVENT_MAC if
 * those parts changed. */
esp_err_t net_config_set(const net_config_net_t *net, const net_config_mac_t *mac,
                         const net_config_join_t *join, const net_config_keys_t *keys);
