// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* Internals of net_config, shared by its files. Not an API. */

#pragma once

/* Subscribe to tb/<gw>/network once enrolled (net_config_mqtt.c). */
void net_config_mqtt_init(void);
