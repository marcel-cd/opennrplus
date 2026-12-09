// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The network app's airtime profiles (plan 4.7, <onrp/mac/airtime.h>;
 * doc/architecture.org "Airtime rules"): the gateway decides which link
 * each of its children gets, a node only follows (the Association
 * Response carries the link). The network configuration sets their
 * fields by each one's id (onrp.cfg.Airtime, `!C`; plan 4.5d-3a); the host
 * shows them in the cloud (`!A`, link/airtime.c).
 *
 *   router     a node in FT Mode: every 10 frames (0.1 s), its link
 *              carries its children's traffic
 *   listening  a node that may route (a spare: its parent can make it a
 *              router at once, rule E1; plan 4.5g), or a Thingy:91 X
 *              without Power Const: an allocation every 100 frames (1 s)
 *              for its uplink, always listening — DL at once. Not random
 *              access only: a router that restarted came back as one, its
 *              reports and the update's requests on top overloaded the
 *              door, its parent forgot it, and its children stayed
 *              without a router (7.1c bench)
 *   battery    a node with Power Const: an allocation every 250 frames
 *              (2.5 s), listened to in every 4th (10 s)
 *   default    the others and every pledge (the stack's: 1 s)
 *
 * All with the network's part length (the settings file, plan 4.10).
 *
 * The hardware model of a joined node comes from the fleet table (the
 * host's `F` frames); a pledge has none yet.
 */

#include <onrp/mac/airtime.h>

#include "gw_mac.h"
#include "link.h"

/* cloud/packages/shared/src/entities/hw-models.ts */
#define HW_THINGY91X 64U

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

struct find {
	uint32_t long_id;
	uint8_t hw_model;
};

static bool visit(const uint8_t eui64[LINK_EUI64_LEN], uint8_t hw_model, uint32_t long_rd_id,
		  void *user)
{
	struct find *f = user;

	(void)eui64;
	if (long_rd_id == f->long_id) {
		f->hw_model = hw_model;
		return false;
	}
	return true;
}

static const struct onrp_airtime_profile *select_profile(const struct onrp_airtime_who *who)
{
	struct find f = {.long_id = who->long_id};

	if (who->pledge) {
		return NULL;
	}
	if (who->ft_mode) {
		return &router;
	}
	if (who->can_route) {
		return &listening;
	}
	if (who->power_const) {
		return &battery;
	}
	link_fleet_foreach(visit, &f);
	return f.hw_model == HW_THINGY91X ? &listening : NULL;
}

void gw_airtime_init(void)
{
	(void)onrp_airtime_profile_register(&battery);
	(void)onrp_airtime_profile_register(&router);
	(void)onrp_airtime_profile_register(&listening);
	onrp_airtime_selector_set(select_profile);
}
