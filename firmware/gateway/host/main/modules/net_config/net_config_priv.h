// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* Internals of net_config, shared by its files. Not an API. */

#pragma once

/* Subscribe to tb/<gw>/network once enrolled (net_config_mqtt.c). */
void net_config_mqtt_init(void);

/* Store the join part; *changed if it differs from the stored one
 * (net_config_join.c). */
esp_err_t net_config_join_store(const net_config_join_t *join, bool *changed);
/* net_config_keys.c: store the rekey part; `!K` for the network part n. */
esp_err_t net_config_keys_store(const net_config_keys_t *k, bool *changed);
void net_config_keys_push(const net_config_net_t *n);
