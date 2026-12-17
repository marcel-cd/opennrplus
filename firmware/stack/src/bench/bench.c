// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The radio's test tools on a node — see bench.h. */

#include <onrp/node.h>
#include <onrp/phy/nrf91.h>

#include "../node/zephyr/node_zephyr_priv.h"
#include "bench.h"
#include "bench_evt.h"
#include "pingpong.h"
#include "radio_gap.h"

TB_EVENT_NAME(BENCH, PHY_UP);
TB_EVENT_NAME(BENCH, PHY_DOWN);

void onrp_bench_init(struct onrp_phy *radio)
{
	pingpong_init(radio);
}

void onrp_bench_up(void)
{
	tyBusPublish(BENCH_EVENT_PHY_UP, NULL, 0);
}

void onrp_bench_radio_evt(struct onrp_phy *phy, const struct onrp_phy_evt *evt)
{
	pingpong_on_phy_evt(phy, evt, NULL);
	radio_gap_on_phy_evt(evt); /* `radio gap`, the bench test of the frame-map guard */
}

bool onrp_bench_radio_free(void)
{
	return pingpong_role() == PINGPONG_IDLE &&
	       onrp_phy_power(onrp_phy_nrf91()) == ONRP_PHY_POWER_ON;
}

bool bench_node_running(void)
{
	struct onrp_node_status st;

	return node_zephyr_node() != NULL && onrp_node_status(node_zephyr_node(), &st) == 0 &&
	       st.running;
}
