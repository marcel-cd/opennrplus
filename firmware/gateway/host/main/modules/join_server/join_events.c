// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The bus events the join server follows (tybus thread):
 *   - the radio booted (`?F`): it has forgotten an open window, `!J`
 *     again with the time left (plan 4.9);
 *   - the NetworkConfig's join part changed (plan 3.4c): the join task
 *     takes the network's key (JOIN_ITEM_NETWORK); the Long RD ID block
 *     applies at the next draw by itself;
 *   - a roster arrived (plan 3.4d1): the join task drops the nodes the
 *     cloud released or blocked (JOIN_ITEM_ROSTER);
 *   - the gateway's button was held (join_button.c): the setup page is
 *     meant, not a node — the Local window its press opened closes;
 *   - the gateway's cloud is forgotten: the join task clears what the
 *     join server holds of that cloud's network (join_forget.c);
 *   - the broker's session is there: the update scan runs — the updates
 *     that waited for it go on, and after a start a member that lacked
 *     something before the reset gets it (join_update.c, plan 2.9).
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

/* New keys or settings: the members get them (plan 5.5, 4.5d-3). */
static void on_update(const TyBusEvent *e)
{
	(void)e;
	join_server_post(JOIN_ITEM_UPDATE);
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
	join_server_forget();
}

static void on_broker(const TyBusEvent *e)
{
	(void)e;
	join_update_request();
}

static const TyBusStateTableRow kTable[] = {
	{ NULL, SLIP_EVENT_FLEET_REQUESTED, NULL, on_radio_boot, NULL, NULL, false },
	{ NULL, NETCFG_EVENT_JOIN, NULL, on_join_config, NULL, NULL, false },
	{ NULL, ROSTER_EVENT_CHANGED, NULL, on_roster, NULL, NULL, false },
	{ NULL, NETCFG_EVENT_KEYS, NULL, on_update, NULL, NULL, false },
	{ NULL, NETCFG_EVENT_MAC, NULL, on_update, NULL, NULL, false },
	{ NULL, BUTTON_EVENT_HELD, NULL, on_button_held, NULL, NULL, false },
	{ NULL, CLOUD_EVENT_FORGOTTEN, NULL, on_forgotten, NULL, NULL, false },
	{ NULL, BROKER_EVENT_CONNECTED, NULL, on_broker, NULL, NULL, false },
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER("join_server", kTable, TB_TABLE_ROW_COUNT(kTable),
					     NULL);

void join_events_init(void)
{
	tyBusSubscribe(&s_sub);
}
