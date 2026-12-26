// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* Internals of net_config, shared by its files. Not an API. */

#pragma once

#include "net_config.h"

/* Subscribe to tb/<gw>/network once enrolled (net_config_mqtt.c). */
void net_config_mqtt_init(void);

/* Every change of the network, whole (recursive): the cloud's
 * NetworkConfig (the esp-mqtt task), a key change's tick (the bus task),
 * the page, the shell, the join task's removals. Reads take none, but
 * net_config_keys_all(). Inside, the join server's registry and records
 * may be read and written; the join task holds neither while it waits
 * for this lock. */
void net_config_lock(void);
void net_config_unlock(void);

/* net_config_cfg.c: its lock; `!C` — the network's configuration, every
 * field, to the radio; the stored changes were replaced or erased (ones
 * that are not valid are said again). */
esp_err_t net_config_cfg_init(void);
void net_config_cfg_push(void);
void net_config_cfg_changed(void);

/* Store the join part; *changed if it differs from the stored one
 * (net_config_join.c). */
esp_err_t net_config_join_store(const net_config_join_t *join, bool *changed);
/* net_config_keys.c: store the rekey part; `!K` for the network part n. */
esp_err_t net_config_keys_store(const net_config_keys_t *k, bool *changed);
/* Before the network part n and the rekey part k are stored: every Key
 * Index they bring another pair under than the stored ones is taken out
 * of the nodes' records first (join_server_pair_changes()), so that no
 * node counts as holding a pair it never got — also when the power goes
 * in between. Not ESP_OK: store nothing. */
esp_err_t net_config_keys_forget_replaced(const net_config_net_t *n, const net_config_keys_t *k);
/* The sealing pair is the second pair too: the switch to the next pair
 * broke off between its two writes (net_config_rekey.c, repair()). */
bool net_config_keys_twice(const net_config_net_t *n, const net_config_keys_t *k);
void net_config_keys_push(const net_config_net_t *n);
/* net_config.c: a key change's step — the network part (its sealing pair)
 * and the rekey part stored, `!F` and `!K` to the radio,
 * NETCFG_EVENT_KEYS. */
esp_err_t net_config_keys_change(const net_config_net_t *net, const net_config_keys_t *k);
/* net_config.c: the network's parts out of NVS (a follower that left
 * with its cloud); the radio gets the all-zero `!F` until the next. */
void net_config_erase(void);

/* net_config_role.c: the role in NVS; CLOUD_EVENT_FORGOTTEN by role. */
esp_err_t net_config_role_set(net_config_role_t role);
void net_config_role_init(void);

/* net_config_make.c: a network of its own, new (the first start, a
 * follower that left with its cloud): stored, to the radio, role OWNER. */
esp_err_t net_config_make(const char *why);

/* net_config_rekey.c: the owner's key changes (K2). */
esp_err_t net_config_rekey_init(void);
/* The cloud's NetworkConfig.rekey_requests (owner): above the count taken
 * a key change starts; the first after a cloud came is the count. */
void net_config_rekey_requests(uint32_t asked);
/* The cloud's NetworkConfig.followers and followers_away (owner): a start
 * waits while one is away; one that waited goes when nothing holds it. */
void net_config_rekey_followers(uint32_t followers, uint32_t away);
/* The count taken and the followers are that cloud's: forgotten with it.
 * A start that waited for the cloud goes now. */
void net_config_rekey_cloud_gone(void);
/* The phase from the stored keys (a network taken over, a follower that
 * runs it as its own now): none, or the one the second pair shows, its
 * time from now. */
void net_config_rekey_from_keys(const char *why);
/* The network went (net_config_leave()): no phase, no start that waits,
 * no count of requests or followers. */
void net_config_rekey_clear(void);

/* net_config_state.c: NetworkState to the cloud (owner). */
void net_config_state_init(void);

/* net_config_settings.c: the MacConfig's own version (field 1), 0 if it
 * has none. */
uint32_t net_config_mac_version(const net_config_mac_t *m);
/* The owner counts the settings' version (J3, C2): mac (the cloud's, as
 * it came) against the stored one without the version field — the same:
 * *mac = *stored, 0; else mac's version is the stored one + 1, written
 * into its octets, 1. -1: it does not decode or does not fit. */
int net_config_settings_count(const net_config_mac_t *stored, net_config_mac_t *mac);
