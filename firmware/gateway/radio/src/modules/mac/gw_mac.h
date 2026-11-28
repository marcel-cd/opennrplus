// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_mac — the gateway radio as the network's FT and sink (OpenNR+ MAC
 * core, doc/stack/mac.md; 4.2d: channel selection and beacons; 4.2e:
 * association, allocations, MAC security mode 1). Network ID, own Long
 * RD ID (= the sink's), channel and the MAC keys come from the host's
 * `!F` (doc/gateway/host-link.md). The FT runs only with a complete
 * configuration (link_net_cfg_get()); a changed `!F` restarts it (new
 * keys alone are taken over at once), an incomplete one stops it.
 * Publishes APP_EVENT_MAC_UP / _DOWN; children joining / leaving go to
 * the host as `E` frames, their number into the heartbeat.
 */

#ifndef GW_MAC_H_
#define GW_MAC_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/mac/core.h>
#include <onrp/phy.h>

/* Set up the instance on `phy` (before onrp_phy_init()). */
int gw_mac_init(struct onrp_phy *phy);

/* The PHY event callback (the backend's event thread). */
void gw_mac_on_phy_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt, void *user);

bool gw_mac_running(void);
int gw_mac_status(struct onrp_mac_status *st);

/* The FT's i-th child (0, 1, …); -ENOENT past the last. */
int gw_mac_child_get(unsigned int i, struct onrp_mac_child_info *c);
/* Release a child (5.8.6): -ENOENT unknown, -EAGAIN MAC down. */
int gw_mac_release(uint32_t long_id);
/* An SDU to a child (4.2f): in the answer to its next uplink or its
 * next listen occurrence. The handle or a negative errno
 * (onrp_mac_data_send(): -EAGAIN no such child / MAC down, -EMSGSIZE
 * longer than *max, the largest SDU at this MCS). */
int gw_mac_send(uint32_t long_id, const uint8_t *data, size_t len, size_t *max);

/* The MAC configuration (C2) on top of `!F`; gw_mac_cfg_apply()
 * validates it and applies it to the running FT at once. */
struct onrp_mac_cfg *gw_mac_cfg(void);
int gw_mac_cfg_apply(const char **why);

#endif /* GW_MAC_H_ */
