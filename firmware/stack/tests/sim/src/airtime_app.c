// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The simulator tests' network app (plan 4.7, scenario.h): its airtime
 * profiles and selection, as an app writes them (<onrp/mac/airtime.h>).
 * The numbers are those the MAC tests were written with: a node with
 * Power Const gets an allocation every 250 frames (2.5 s) and listens in
 * every 4th (10 s), one in FT Mode every 10 frames, one that may route
 * (a spare) the default and always listening — so a node without a
 * parent can ask it (4.5b) — the others and every pledge the stack's
 * default (100 frames).
 */

#include <zephyr/ztest.h>

#include "scenario.h"

const struct onrp_airtime_profile test_battery = {
	.id = 1,
	.name = "battery",
	.label = "Battery nodes",
	.link = {.repetition = 250, .length = ONRP_AIRTIME_LENGTH_NETWORK, .listen_every = 4},
	.tunable = ONRP_AIRTIME_ALL,
};

const struct onrp_airtime_profile test_router = {
	.id = 2,
	.name = "router",
	.label = "Routers",
	.link = {.repetition = 10, .length = ONRP_AIRTIME_LENGTH_NETWORK, .listen_every = 1},
	.tunable = ONRP_AIRTIME_REPETITION,
};

const struct onrp_airtime_profile test_spare = {
	.id = 3,
	.name = "spare",
	.label = "Spares that may route",
	.link = {.repetition = 100, .length = ONRP_AIRTIME_LENGTH_NETWORK, .listen_every = 1,
		 .always_listen = true},
	.tunable = ONRP_AIRTIME_REPETITION,
};

const struct onrp_airtime_profile *test_airtime_select(const struct onrp_airtime_who *who)
{
	if (who->pledge) {
		return NULL;
	}
	return who->ft_mode	 ? &test_router
	       : who->power_const ? &test_battery
	       : who->can_route	 ? &test_spare
				 : NULL;
}

void test_airtime_app(void)
{
	zassert_ok(onrp_airtime_profile_register(&test_battery));
	zassert_ok(onrp_airtime_profile_register(&test_router));
	zassert_ok(onrp_airtime_profile_register(&test_spare));
	onrp_airtime_selector_set(test_airtime_select);
}
