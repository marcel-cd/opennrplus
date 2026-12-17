// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The stack's airtime profiles for a network (<onrp/mac/airtime.h>;
 * doc/architecture.org "Airtime rules"): every parent — the gateway's
 * radio and each router — decides by them which link a child gets, so a
 * node has the same link wherever it associates (the Association Response
 * carries it; a node only follows). The network configuration sets their
 * fields by each one's id (onrp.cfg.Airtime, rule C2).
 *
 *   router     a node in FT Mode: every 10 frames (0.1 s), its link
 *              carries its children's traffic
 *   listening  a node that may route (a spare: its parent can make it a
 *              router at once, rule E1): an allocation every
 *              100 frames (1 s) for its uplink, always listening — DL at
 *              once, and it hears a node that asks for a router
 *   battery    a node with Power Const: an allocation every 250 frames
 *              (2.5 s), listened to in every 4th (10 s)
 *   default    the others and every pledge (1 s)
 *
 * All with the network's part length (the settings file).
 * Plain C, no MAC.
 */

#include <stddef.h>

#include <onrp/mac/airtime.h>

#include "airtime_priv.h"

static const struct onrp_airtime_profile battery = {
	.id = 1,
	.name = "battery",
	.label = "Battery nodes",
	.link = {.repetition = 250, .length = ONRP_AIRTIME_LENGTH_NETWORK, .listen_every = 4},
	.tunable = ONRP_AIRTIME_REPETITION | ONRP_AIRTIME_LISTEN_EVERY,
};

static const struct onrp_airtime_profile router = {
	.id = 2,
	.name = "router",
	.label = "Routers",
	.link = {.repetition = 10, .length = ONRP_AIRTIME_LENGTH_NETWORK, .listen_every = 1},
	.tunable = ONRP_AIRTIME_REPETITION,
};

static const struct onrp_airtime_profile listening = {
	.id = 3,
	.name = "listening",
	.label = "Always listening",
	.link = {.repetition = 100,
		 .length = ONRP_AIRTIME_LENGTH_NETWORK,
		 .listen_every = 1,
		 .always_listen = true},
	.tunable = ONRP_AIRTIME_REPETITION,
};

static const struct onrp_airtime_profile *select_profile(const struct onrp_airtime_who *who)
{
	if (who->pledge) {
		return NULL;
	}
	if (who->ft_mode) {
		return &router;
	}
	if (who->can_route) {
		return &listening;
	}
	return who->power_const ? &battery : NULL;
}

void onrp_airtime_standard(void)
{
	onrp_airtime_selector_t sel = mac_airtime_selector();

	if (sel != NULL && sel != select_profile) {
		return; /* the app's own selection */
	}
	(void)onrp_airtime_profile_register(&battery);
	(void)onrp_airtime_profile_register(&router);
	(void)onrp_airtime_profile_register(&listening);
	onrp_airtime_selector_set(select_profile);
}
