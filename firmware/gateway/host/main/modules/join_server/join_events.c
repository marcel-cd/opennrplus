// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The bus events the join server follows (tybus thread):
 *   - the radio booted (`?F`): it has forgotten an open window, `!J`
 *     again with the time left;
 *   - the NetworkConfig's join part changed: the join task
 *     takes the network's key (JOIN_ITEM_NETWORK); the Long RD ID block
 *     applies at the next draw by itself;
 *   - a roster arrived: the join task drops the nodes the
 *     cloud released or blocked (JOIN_ITEM_ROSTER);
 *   - the gateway's button was held (join_button.c): the setup page is
 *     meant, not a node — the Local window its press opened closes;
 *   - the gateway's cloud is forgotten: the join task clears what the
 *     join server holds of that cloud (join_forget.c); the network the
 *     gateway followed went with it: that network's nodes too;
 *   - the broker's session is there: the update scan runs — the updates
 *     that waited for it go on, and after a start a member that lacked
 *     something before the reset gets it (join_update.c). A gateway
 *     without a cloud has no session: there the scan runs at the start.
 */

#include "bus/events.h"
#include "bus/tybus.h"
#include "join_priv.h"
#include "modules/slip_bridge/slip_bridge.h"

static void on_radio_boot(const TyBusEvent *e)
{
	uint32_t left = join_window_left_s();

	(void)e;
	if (left > 0U) {
		(void)slip_bridge_send_join(left);
	}
}

static void on_join_config(const TyBusEvent *e)
{
	(void)e;
	join_server_post(JOIN_ITEM_NETWORK);
}

/* New keys: the members get them (settings go by the
 * configuration data). */
static void on_update(const TyBusEvent *e)
{
	(void)e;
	join_update_request();
}

static void on_roster(const TyBusEvent *e)
{
	(void)e;
	join_server_post(JOIN_ITEM_ROSTER);
}

static void on_button_held(const TyBusEvent *e)
{
	(void)e;
	join_window_close(JOIN_HOW_LOCAL);
}

static void on_forgotten(const TyBusEvent *e)
{
	(void)e;
	join_server_forget_cloud();
}

static void on_left(const TyBusEvent *e)
{
	(void)e;
	join_server_forget_network();
}

static void on_broker(const TyBusEvent *e)
{
	(void)e;
	join_removed_connected();
	join_update_request();
}

static const TyBusStateTableRow kTable[] = {
	{ NULL, SLIP_EVENT_FLEET_REQUESTED, NULL, on_radio_boot, NULL, NULL, false },
	{ NULL, NETCFG_EVENT_JOIN, NULL, on_join_config, NULL, NULL, false },
	{ NULL, ROSTER_EVENT_CHANGED, NULL, on_roster, NULL, NULL, false },
	{ NULL, NETCFG_EVENT_KEYS, NULL, on_update, NULL, NULL, false },
	{ NULL, BUTTON_EVENT_HELD, NULL, on_button_held, NULL, NULL, false },
	{ NULL, CLOUD_EVENT_FORGOTTEN, NULL, on_forgotten, NULL, NULL, false },
	{ NULL, NETCFG_EVENT_LEFT, NULL, on_left, NULL, NULL, false },
	{ NULL, BROKER_EVENT_CONNECTED, NULL, on_broker, NULL, NULL, false },
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER("join_server", kTable, TB_TABLE_ROW_COUNT(kTable),
					     NULL);

void join_events_init(void)
{
	tyBusSubscribe(&s_sub);
	join_update_request();
}
