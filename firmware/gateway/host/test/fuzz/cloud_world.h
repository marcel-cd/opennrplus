// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* What stands around the handlers of the cloud's messages in
 * fuzz_cloud_cmd.c (cloud_world.c): the broker's topics, the stored
 * network, the radio. */

#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "modules/mqtt/mqtt.h"
#include "modules/net_config/net_config.h"

#define W_TOPICS 8U

/* The handlers that subscribed, in that order. */
extern struct w_topic {
	const char *suffix;
	mqtt_data_handler_t handler;
	void *user;
} w_topic[W_TOPICS];
extern unsigned int w_topics;

/* The gateway as an input finds it. */
extern struct w_gateway {
	bool has_net;
	net_config_role_t role;
	unsigned int nodes;
	net_config_net_t net;
	net_config_mac_t mac;
	net_config_join_t join;
	net_config_keys_t keys;
	unsigned int sets, adopts; /* what the message changed */
} W;

/* A gateway with its own network, `nodes` nodes, this role. */
void w_start(net_config_role_t role, unsigned int nodes, bool has_net);
