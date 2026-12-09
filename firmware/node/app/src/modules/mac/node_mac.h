// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * node_mac — the board's node (<onrp/node.h>, plan 4.5n): a member (PT:
 * search, frame sync, association) or, for tests without a gateway, the
 * sink (FT: scan, beacons, children). The stack brings the radio up and
 * runs the MAC, its data service and its keys; this module is the app's
 * side — its hooks, the LED's link events, the bench switches.
 * Started and stopped from the shell (`mac …`, node_mac_shell.c) or at
 * boot with stored keys (node_mac_store.h); logs every indication. Data:
 * node_data.h. Shares the radio with the ping-pong tool and `radio gap`:
 * only one of them runs at a time (`pp stop` / `mac stop`).
 */

#ifndef NODE_MAC_H_
#define NODE_MAC_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/mac/core.h>
#include <onrp/mac/sec.h>
#include <onrp/node.h>
#include <onrp/phy.h>

/* Set the node up and bring the radio up (blocking); `tap` gets every
 * radio event too (the measurement tools, in the radio's thread). */
int node_mac_init(onrp_phy_evt_cb_t tap);
/* The node, for the data module. */
struct onrp_node *node_mac_node(void);

/* Start in a role with node_mac_cfg(): -ECANCELED ping-pong runs or the
 * radio is not on, -EALREADY running. */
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
/* A router's FT, its cell (plan 4.5g), and its i-th child (0, 1, …;
 * -ENOENT past the last); -ENODEV: it runs none. */
int node_mac_cell_status(struct onrp_mac_status *st);
int node_mac_cell_child(unsigned int i, struct onrp_mac_child_info *c);

/* Power Const in the Association Request (6.4.2.4; the gateway's airtime
 * profile sees it, plan 4.7): the `mac power` setting, else the board's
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
 * one it opens with too. The node holds them and keeps them across a
 * reset (CONFIG_ONRP_NODE_STORE). */

/* One pair under Key Index 0 alone (`mac keys`, bench). */
int node_mac_keys_set(const uint8_t cipher[16], const uint8_t integrity[16]);
/* One pair under its Key Index alone (the Join Response). */
int node_mac_keys_set_index(uint8_t index, const uint8_t cipher[16], const uint8_t integrity[16]);
/* A second pair (a Parameter Update): the node seals with it from now
 * on — the gateway opens with it already — and keeps the old one. */
int node_mac_keys_next(uint8_t index, const uint8_t cipher[16], const uint8_t integrity[16]);
/* The Key Index it seals with; -ENOENT: no keys. */
int node_mac_keys_index(void);
/* Forget them, in flash too; -EBUSY while the MAC runs (`mac stop`). */
int node_mac_keys_clear(void);
bool node_mac_have_keys(void);
/* Their key check values (onrp_sec_key_check_value()) as hex,
 * "cccccc/iiiiii" (cipher / integrity): what to compare with the
 * gateway, never the keys. false: no keys. */
#define NODE_MAC_KCV_STR_LEN (4U * ONRP_SEC_KCV_LEN + 2U)
bool node_mac_keys_kcv(char out[NODE_MAC_KCV_STR_LEN]);

/* The running instance with the node's lock held (the shell's views);
 * NULL (and nothing to unlock) while the MAC is not running. Not from a
 * hook that holds it already. */
struct onrp_mac *node_mac_lock(void);
void node_mac_unlock(void);

/* A member of a network (joined: CONFIG_ONRP_NODE_JOIN), and the report
 * interval its Join Response gave (0: none). */
bool node_mac_member(void);
/* A member's link to its parent is up now (not a pledge's): what the LED
 * checks while it blinks, so a lost link event does not keep it blinking. */
bool node_mac_linked(void);
uint32_t node_mac_report_interval_s(void);

/* PT: associate once synced (default) or release and stay out (5.8.6);
 * the switch, given to the PT at each start (node_mac_ids.c). */
int node_mac_assoc_set(bool on);
bool node_mac_assoc_on(void);
/* FT: its i-th child; -ENOENT past the last, -EINVAL not an FT. */
int node_mac_child_get(unsigned int i, struct onrp_mac_child_info *c);

#endif /* NODE_MAC_H_ */
