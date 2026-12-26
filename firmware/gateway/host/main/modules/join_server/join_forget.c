// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * What the join server lets go of, on the join task (doc/architecture.org
 * J3: the network lives in its gateway, a cloud only shows it).
 *
 * The gateway's cloud is forgotten (CLOUD_EVENT_FORGOTTEN): what was that
 * cloud's goes —
 *   - the Remote window, the operator's (J2);
 *   - which nodes the cloud's roster listed (device_roster.c dropped the
 *     roster and its decisions, and took its nodes out of the radio's
 *     fleet table: the registry's go back in), and what was asked of it.
 * The network's nodes, their records and the log stay, and the list of the
 * nodes removed here (join_removed.c): the next cloud may be the same one
 * again, whose roster still has them.
 *
 * The network went (NETCFG_EVENT_LEFT, net_config_leave(): a follower left
 * with its cloud, or a new board took this one's place with the network,
 * rule G1): what the join server holds of it goes too —
 *   - joining closed, both windows (the radio gets `!J` 0);
 *   - the pledges in the middle of a join;
 *   - the nodes: their records with their public keys and Long RD IDs, the
 *     records of their joins (also the ones that came from the cloud),
 *     the updates under way to them, and their entries in the radio's
 *     fleet table;
 *   - the log's entries: they name that network's nodes.
 * The gateway's own join key stays (join_key.c); the network's join key,
 * the Network ID and the MAC keys are net_config's, which makes a network
 * of the gateway's own in their place.
 */

#include "esp_log.h"

#include "join_log.h"
#include "join_priv.h"
#include "join_registry.h"
#include "join_server.h"
#include "modules/slip_fleet/slip_fleet.h"

static const char *TAG = "join_server";

void join_forget_cloud(void)
{
	join_window_close(JOIN_HOW_REMOTE);
	join_roster_clear();
	join_need_clear();
	(void)slip_fleet_dump_roster(); /* the registry's nodes back into the radio's table */
	ESP_LOGW(TAG, "the cloud is forgotten: its Remote window and roster go, %u node(s) stay",
		 join_registry_count());
}

/* The radio names a node by its fleet entry: out with it. */
static bool drop_at_radio(const join_registry_entry_t *e, void *user)
{
	(void)user;
	(void)slip_fleet_send_remove(e->eui64);
	return true;
}

void join_forget_network(void)
{
	unsigned int nodes = join_registry_count();

	join_server_close();
	join_server_drop_sessions();
	join_registry_iter(drop_at_radio, NULL);
	join_registry_clear();
	join_osc_clear();
	join_update_clear();
	join_need_clear();
	join_roster_clear();
	join_removed_clear();
	join_log_clear(); /* last: closing a window wrote to it */
	ESP_LOGW(TAG, "its network is gone: joining closed, %u node(s) and their keys erased",
		 nodes);
}
