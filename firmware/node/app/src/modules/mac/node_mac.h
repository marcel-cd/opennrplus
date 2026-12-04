// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * node_mac — the OpenNR+ MAC core on the node (doc/stack/mac.org, bench
 * tests 4.2d / 4.2e): one instance on the board's radio, run as PT
 * (search, frame sync, association) or, for tests without a gateway, as
 * FT (scan, beacons, children).
 * Started and stopped from the shell (`mac …`, node_mac_shell.c) or at
 * boot with stored keys (node_mac_store.h); logs every indication. Data
 * goes through DLC + CVG (node_data.h, 4.3a).
 * Shares the radio with the ping-pong tool: only one of them runs at a
 * time (`pp stop` / `mac stop`).
 */

#ifndef NODE_MAC_H_
#define NODE_MAC_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/mac/core.h>
#include <onrp/mac/sec.h>
#include <onrp/phy.h>

/* Set up the instance on `phy` (before onrp_phy_init()). */
int node_mac_init(struct onrp_phy *phy);

/* PHY event callback share (runs in the backend's event thread). */
void node_mac_on_phy_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt, void *user);

/* Start in a role with node_mac_cfg(): -EBUSY ping-pong runs, -EAGAIN
 * radio not on, -EALREADY running. */
int node_mac_start(enum onrp_mac_role role);
/* Start the PT as a pledge (4.3b): without keys, over a join link
 * without MAC security that carries the CoJP endpoint only, as a mains
 * node (the Join Response comes sooner), only to an FT that announces
 * joining (4.9). s: the networks it searches (5.2c; NULL: the PHY's
 * Network ID only). The same errors. */
int node_mac_start_pledge(const struct onrp_mac_pledge_search *s);
/* The MAC runs as a pledge. */
bool node_mac_pledge(void);
int node_mac_stop(void);
bool node_mac_running(void);
int node_mac_status(struct onrp_mac_status *st);

/* Power Const in the Association Request (6.4.2.4; the gateway's airtime
 * policy sees it, plan 4.7): the `mac power` setting, else the board's
 * default (CONFIG_ONRP_NODE_BATTERY). */
bool node_mac_battery(void);

/* The configuration (C2) for the next start; node_mac_cfg_apply()
 * validates it and applies it to a running instance at once. */
struct onrp_mac_cfg *node_mac_cfg(void);
int node_mac_cfg_apply(const char **why);

/* Our Long RD ID: from the device ID until the JRC assigns one. */
uint32_t node_mac_long_id(void);
/* The join server's Long RD ID for us (5.2), 0: the temporary one again.
 * Before a start: -EBUSY while running. */
int node_mac_long_id_set(uint32_t id);
/* The PHY's Network ID (4.2.3.1): the joined network's. Before a start. */
int node_mac_network_id_set(uint32_t id);
/* The PHY's Network ID now (a pledge searching every network takes the
 * chosen one's). */
uint32_t node_mac_network_id(void);

/* MAC security mode 1 keys (S1): up to two pairs by Key Index (TS 103
 * 636-4 6.4.3.1; K2, plan 5.5), the one the node seals with and a second
 * one it opens with too. Taken at once and at every start. Held here in
 * RAM; node_mac_store.h keeps them across a reset. */
struct node_mac_key {
	uint8_t index;
	uint8_t cipher[16];
	uint8_t integrity[16];
};

struct node_mac_keyset {
	uint8_t n;    /* pairs, 0..2 */
	uint8_t seal; /* the one it seals with */
	struct node_mac_key k[2];
};

/* One pair under Key Index 0 (`mac keys`, bench). */
int node_mac_keys_set(const uint8_t cipher[16], const uint8_t integrity[16]);
/* One pair under its Key Index (the Join Response). */
int node_mac_keys_set_index(uint8_t index, const uint8_t cipher[16], const uint8_t integrity[16]);
/* A second pair (a Parameter Update): the node seals with it from now
 * on — the gateway opens with it already — and keeps the old one. */
int node_mac_keys_next(uint8_t index, const uint8_t cipher[16], const uint8_t integrity[16]);
/* All of them, for the store; -EINVAL: not a valid set. */
void node_mac_keys_get(struct node_mac_keyset *out);
int node_mac_keys_put(const struct node_mac_keyset *in);
/* The Key Index it seals with; -ENOENT: no keys. */
int node_mac_keys_index(void);
/* Forget them; a running instance keeps its copy until `mac stop`. */
void node_mac_keys_clear(void);
bool node_mac_have_keys(void);
/* Their key check values (onrp_sec_key_check_value()) as hex,
 * "cccccc/iiiiii" (cipher / integrity): what to compare with the
 * gateway, never the keys. false: no keys. */
#define NODE_MAC_KCV_STR_LEN (4U * ONRP_SEC_KCV_LEN + 2U)
bool node_mac_keys_kcv(char out[NODE_MAC_KCV_STR_LEN]);

/* The instance with the shell's lock held, for the data service
 * (node_data.c); NULL (and nothing to unlock) while the MAC is not
 * running. Not from an indication (the lock is held there already). */
struct onrp_mac *node_mac_lock(void);
void node_mac_unlock(void);

/* PT: associate once synced (default) or release and stay out (5.8.6). */
int node_mac_assoc_set(bool on);
/* FT: its i-th child; -ENOENT past the last, -EINVAL not an FT. */
int node_mac_child_get(unsigned int i, struct onrp_mac_child_info *c);

#endif /* NODE_MAC_H_ */
