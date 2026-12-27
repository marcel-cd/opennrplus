// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* What the gateway takes of its cloud's NetworkConfig, by its role
 * (doc/architecture.org J3; proto/cloud-downlink_001.proto). Internals of
 * net_config, on the esp-mqtt task; mac: the message's MacConfig as it
 * came. Not an API. */

#pragma once

#include <stdbool.h>

#include "cloud-downlink_001.pb.h"
#include "net_config.h"

/* net_config_take.c: the network's fields into the parts; false (said)
 * if they are no usable network: a Network ID with neither its 24 MSB nor
 * its 8 LSB zero (TS 103 636-4 4.2.3.1), a Long RD ID of the sink that is
 * not reserved (4.2.3.2), both keys set, a block within the nodes' IDs,
 * Key Indexes 0..3. */
bool net_config_take_network(const onrp_cloud_NetworkConfig *nc, net_config_net_t *net,
			     net_config_join_t *join, net_config_keys_t *keys);

/* FOLLOWER: every field, the role FOLLOWER. A gateway with nodes in its
 * registry refuses one that names another network than the one it runs,
 * its own or one it follows (said in the log, nothing stored): its nodes
 * hold the keys of the network it runs, and the registry would admit
 * them to the other one without a window. One for the network it runs is
 * taken with nodes too: the owner's new keys come this way. */
void net_config_take_follower(const onrp_cloud_NetworkConfig *nc, net_config_mac_t *mac);

/* RESTORE: the network as the gateway's own, then the settings as an
 * owner's. Refused by a gateway with nodes; one that has this network
 * already takes it as OWNER. */
void net_config_take_restore(const onrp_cloud_NetworkConfig *nc, net_config_mac_t *mac);

/* OWNER (net_config_owner.c): the settings — channel, MAC configuration
 * (its version counted here), report interval — and the requests; the
 * network's fields are ignored. A follower that gets it runs the network
 * as its own from then on. */
void net_config_take_owner(const onrp_cloud_NetworkConfig *nc, net_config_mac_t *mac);
