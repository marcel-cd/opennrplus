// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * node_mac — the OpenNR+ MAC core on the node (doc/stack/mac.md, 4.2d
 * bench test): one instance on the board's radio, run as PT (search,
 * frame sync) or, for tests without a gateway, as FT (scan, beacons).
 * Started and stopped from the shell (`mac …`, node_mac_shell.c); logs
 * every indication. Shares the radio with the ping-pong tool: only one
 * of them runs at a time (`pp stop` / `mac stop`).
 */

#ifndef NODE_MAC_H_
#define NODE_MAC_H_

#include <stdbool.h>
#include <stdint.h>

#include <onrp/mac/core.h>
#include <onrp/phy.h>

/* Set up the instance on `phy` (before onrp_phy_init()). */
int node_mac_init(struct onrp_phy *phy);

/* PHY event callback share (runs in the backend's event thread). */
void node_mac_on_phy_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt, void *user);

/* Start in a role with node_mac_cfg(): -EBUSY ping-pong runs, -EAGAIN
 * radio not on, -EALREADY running. */
int node_mac_start(enum onrp_mac_role role);
int node_mac_stop(void);
bool node_mac_running(void);
int node_mac_status(struct onrp_mac_status *st);

/* The configuration (C2) for the next start; node_mac_cfg_apply()
 * validates it and applies it to a running instance at once. */
struct onrp_mac_cfg *node_mac_cfg(void);
int node_mac_cfg_apply(const char **why);

/* Our Long RD ID: from the device ID until the JRC assigns one. */
uint32_t node_mac_long_id(void);

#endif /* NODE_MAC_H_ */
