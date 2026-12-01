// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The bus events the join server follows (tybus thread):
 *   - the radio booted (`?F`): it has forgotten an open window, `!J`
 *     again with the time left (plan 4.9);
 *   - the NetworkConfig's join part changed (plan 3.4c): the join task
 *     takes the network's key (JOIN_ITEM_NETWORK); the Long RD ID block
 *     applies at the next draw by itself.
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

static const TyBusStateTableRow kTable[] = {
	{ NULL, SLIP_EVENT_FLEET_REQUESTED, NULL, on_radio_boot, NULL, NULL, false },
	{ NULL, NETCFG_EVENT_JOIN, NULL, on_join_config, NULL, NULL, false },
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER("join_server", kTable, TB_TABLE_ROW_COUNT(kTable),
					     NULL);

void join_events_init(void)
{
	tyBusSubscribe(&s_sub);
}
