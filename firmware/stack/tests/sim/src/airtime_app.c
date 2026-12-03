// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The simulator tests' network app (plan 4.7, scenario.h): its airtime
 * policies and selection, as an app writes them (<onrp/mac/airtime.h>).
 * The numbers are those the MAC tests were written with: a node with
 * Power Const gets an allocation every 250 frames (2.5 s) and listens in
 * every 4th (10 s), one in FT Mode every 10 frames, the others and every
 * pledge the stack's default (100 frames).
 */

#include <zephyr/ztest.h>

#include "scenario.h"

const struct onrp_airtime_policy test_battery = {
	.name = "battery",
	.label = "Battery nodes",
	.link = {.repetition = 250, .length = ONRP_AIRTIME_LENGTH_NETWORK, .listen_every = 4},
	.tunable = ONRP_AIRTIME_ALL,
};

const struct onrp_airtime_policy test_router = {
	.name = "router",
	.label = "Routers",
	.link = {.repetition = 10, .length = ONRP_AIRTIME_LENGTH_NETWORK, .listen_every = 1},
	.tunable = ONRP_AIRTIME_REPETITION,
};

const struct onrp_airtime_policy *test_airtime_select(const struct onrp_airtime_who *who)
{
	if (who->pledge) {
		return NULL;
	}
	return who->ft_mode ? &test_router : who->power_const ? &test_battery : NULL;
}

void test_airtime_app(void)
{
	zassert_ok(onrp_airtime_policy_register(&test_battery));
	zassert_ok(onrp_airtime_policy_register(&test_router));
	onrp_airtime_selector_set(test_airtime_select);
}
