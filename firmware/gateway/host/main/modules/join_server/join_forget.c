// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The gateway's cloud is forgotten (CLOUD_EVENT_FORGOTTEN): what the
 * join server holds of that cloud's network goes, on the join task —
 *   - joining closed, both windows (the radio gets `!J` 0);
 *   - the pledges in the middle of a join;
 *   - the nodes it admitted: their records with their public keys and
 *     Long RD IDs, the records of their joins (also the ones that came
 *     from the cloud, plan 2.9), the updates under way to them, what was
 *     asked of the cloud about them, and their entries in the radio's
 *     fleet table;
 *   - which of them the cloud's roster listed;
 *   - the log's entries: they name that network's nodes.
 * The gateway's own join key stays (join_key.c): it is not a cloud's.
 * The network's join key, the Network ID and the MAC keys are
 * net_config's, which clears them on the same event; a join that still
 * comes is refused for want of a network.
 */

#include "esp_log.h"

#include "join_log.h"
#include "join_priv.h"
#include "join_registry.h"
#include "join_server.h"
#include "modules/slip_fleet/slip_fleet.h"

static const char *TAG = "join_server";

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
	join_log_clear(); /* last: closing a window wrote to it */
	ESP_LOGW(TAG, "the cloud is forgotten: joining closed, %u node(s) and their keys erased",
	         nodes);
}
