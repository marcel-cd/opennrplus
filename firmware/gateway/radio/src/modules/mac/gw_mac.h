// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_mac — the gateway radio as the network's sink: a node (<onrp/node.h>)
 * in the sink role, its FT the OpenNR+ MAC core
 * (doc/stack/mac.org). Network ID, own Long
 * RD ID (= the sink's), channel and the MAC keys come from the host's
 * `!F`, every changeable MAC setting from its `!C`
 * (doc/gateway/host-link.org; rule C2: the host is their master, the
 * radio has none of its own). The FT runs only with both — a usable `!F`
 * (link_net_cfg_get()) and a valid complete `!C` (gw_mac_cfg_get()); a
 * changed `!F` restarts it (new keys alone are taken over at once), an
 * unusable one stops it; a new `!C` applies while it runs.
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
#include <onrp/node.h>

/* Set the node up and bring the radio up (onrp_node_init(), blocking). */
int gw_mac_init(void);
/* The node, for the data service's calls (gw_data.c). */
/* The configuration data's number (TS 103 636-5 C.3.2) from the host's
 * count of the update's changes (gw_update.c, 0: none) and the settings'
 * version: the same content has the same number after a restart, a change
 * of either another one. 1 to 255. */
uint8_t gw_mac_cdd_number(uint8_t host_seq);
struct onrp_node *gw_mac_node(void);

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

/* The MAC configuration (rule C2, gw_mac_cfg.c): the host's last valid
 * `!C`, whole — a field it lacked at this build's value.
 * gw_mac_cfg_get(): a copy of it (out NULL: only whether there is one);
 * false: none. gw_mac_cfg_missing(): why there is none, for people —
 * NULL when there is one; *refused (if not NULL): why the last `!C`
 * failed, NULL if none failed since. gw_mac_cfg_absent(): how many
 * fields the one it has lacked (0: none, or no configuration), the key
 * of the first into *first (if not NULL). Any thread. */
void gw_mac_cfg_init(void);
bool gw_mac_cfg_get(struct onrp_mac_cfg *out);
const char *gw_mac_cfg_missing(const char **refused);
unsigned int gw_mac_cfg_absent(const char **first);
/* One key of it by name, for people (the shell, the diagnostics): get;
 * set — checked, applied at once, held until the next `!C`. -ENODATA:
 * no configuration; else as onrp_mac_cfg_key_get() / _set(). */
int gw_mac_cfg_key_get(const char *key, int32_t *value);
int gw_mac_cfg_key_set(const char *key, int32_t value, const char **why);
/* For a start (gw_mac.c, tybus thread): the configuration to the node,
 * on `!F`'s channel. -ENODATA: none. */
int gw_mac_cfg_give(struct onrp_node *n, uint16_t channel, const char **why);
/* gw_mac.c, for gw_mac_cfg.c. gw_mac_cfg_apply(): c checked and, once
 * the radio is up, handed to the node — a running FT takes it at once;
 * before, it is only checked and the start takes it.
 * gw_mac_follow() (tybus thread): the configuration came or went — the
 * FT starts if it waited for it, stops if there is none any more. */
int gw_mac_cfg_apply(const struct onrp_mac_cfg *c, const char **why);
void gw_mac_follow(void);

/* Joining (gw_mac_join.c): the host's `!J` window, kept here
 * across a restart of the FT and applied to it at each start; the FT
 * closes it by itself when the time is up. */
void gw_mac_join_init(void);
void gw_mac_join_apply(void);

/* The MAC keys (gw_mac_keys.c): from the host's `!K` once one
 * came (two pairs by Key Index), else the `!F` pair under Key Index 0.
 * gw_mac_keys_give() at each start (the lock held); a new `!K` goes to
 * the running FT at once. */
struct link_net_cfg;
void gw_mac_keys_init(void);
/* Diagnostics for the host's `?D` (gw_diag.c). */
void gw_diag_init(void);

/* What the radio was built with and what it runs
 * (gw_settings.c): the `!S` parts after every `!V` (init registers them)
 * and when called. */
void gw_settings_init(void);
void gw_settings_announce(void);
int gw_mac_keys_give(struct onrp_node *n, const struct link_net_cfg *c);
/* No network any more: every MAC key forgotten, here and in the node. */
void gw_mac_keys_forget(struct onrp_node *n);

#endif /* GW_MAC_H_ */
