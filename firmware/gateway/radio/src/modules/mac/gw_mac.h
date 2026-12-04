// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_mac — the gateway radio as the network's FT and sink (OpenNR+ MAC
 * core, doc/stack/mac.org; 4.2d: channel selection and beacons; 4.2e:
 * association, allocations, MAC security mode 1). Network ID, own Long
 * RD ID (= the sink's), channel and the MAC keys come from the host's
 * `!F` (doc/gateway/host-link.org). The FT runs only with a complete
 * configuration (link_net_cfg_get()); a changed `!F` restarts it (new
 * keys alone are taken over at once), an incomplete one stops it.
 * Publishes APP_EVENT_MAC_UP / _DOWN; children joining / leaving go to
 * the host as `E` frames, their number into the heartbeat; their data
 * through DLC + CVG to and from the host (gw_data.h).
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
/* The instance with the shell's lock held, for the data service
 * (gw_data.c); NULL (and nothing to unlock) while the MAC is down. Not
 * from an indication (the lock is held there already). */
struct onrp_mac *gw_mac_lock(void);
void gw_mac_unlock(void);

/* The MAC configuration (C2) on top of `!F`; gw_mac_cfg_apply()
 * validates it and applies it to the running FT at once. */
struct onrp_mac_cfg *gw_mac_cfg(void);
int gw_mac_cfg_apply(const char **why);
/* Take the host's `!C` (gw_mac_cfg.c). */
void gw_mac_cfg_init(void);

/* Joining (plan 4.9, gw_mac_join.c): the host's `!J` window, kept here
 * across a restart of the FT and applied to it at each start; the FT
 * closes it by itself when the time is up. */
void gw_mac_join_init(void);
void gw_mac_join_apply(void);

/* The MAC keys (plan 5.5, gw_mac_keys.c): from the host's `!K` once one
 * came (two pairs by Key Index), else the `!F` pair under Key Index 0.
 * gw_mac_keys_give() at each start (the lock held); a new `!K` goes to
 * the running FT at once. */
struct link_net_cfg;
void gw_mac_keys_init(void);
/* The airtime policies and this product's selection (gw_airtime.c, plan
 * 4.7). */
void gw_airtime_init(void);
/* Diagnostics for the host's `?D` (gw_diag.c, plan 6.2). */
void gw_diag_init(void);

/* What the radio was built with (plan 4.10b, gw_settings.c): the `!S`
 * parts after every `!V` (init registers them) and when called. */
void gw_settings_init(void);
void gw_settings_announce(void);
int gw_mac_keys_give(struct onrp_mac *m, const struct link_net_cfg *c);

#endif /* GW_MAC_H_ */
