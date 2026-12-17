// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/gw_settings/gw_settings_mac.c: the MAC settings' starting
 * values in the gateway's settings report (Settings.mac_initial). The
 * host makes them now — its own values, the radio's airtime profiles
 * from `!A` — and the cloud must get what a radio built with the same
 * settings file reported itself: the stack's onrp_mac_cfg_to_pb() of the
 * starting configuration with the radio's profiles registered. */

#include <stdlib.h>
#include <string.h>

#include "check.h"

#include <onrp/mac/airtime.h>

#include "modules/gw_settings/gw_settings_priv.h"
#include "modules/net_config/net_config.h"
#include "modules/slip_bridge/slip_bridge.h"

/* The radio's profiles (as the stack's cfg_airtime_std.c has them) ... */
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
	.link = {.repetition = 0,
		 .length = ONRP_AIRTIME_LENGTH_NETWORK,
		 .listen_every = 1,
		 .always_listen = true},
	.tunable = 0,
};

static unsigned reported; /* profiles in the radio's `!A`; 0: none came yet */

/* ... and as its `!A` names them to the host (radio/src/modules/link/
 * airtime.c): each registered profile's link and tunable bits. */
unsigned slip_bridge_airtime(slip_airtime_profile_t out[SLIP_AIRTIME_MAX], uint32_t *gen)
{
	const struct onrp_airtime_profile *p;
	unsigned n = 0;

	(void)gen;
	memset(out, 0, sizeof(slip_airtime_profile_t) * SLIP_AIRTIME_MAX);
	for (unsigned i = 0; i < reported && (p = onrp_airtime_profile_at(i)) != NULL; i++, n++) {
		out[n].id = p->id;
		out[n].tunable = p->tunable;
		out[n].repetition = p->link.repetition;
		out[n].length = p->link.length;
		out[n].listen_every = p->link.listen_every;
		out[n].always_listen = p->link.always_listen;
	}
	return n;
}

void net_config_cfg_initial(struct onrp_mac_cfg *c)
{
	onrp_mac_cfg_defaults(c);
}

static uint8_t a[ONRP_MAC_CFG_PB_MAX], b[ONRP_MAC_CFG_PB_MAX];

int main(void)
{
	static onrp_cfg_MacConfig radio;
	struct onrp_mac_cfg start;
	onrp_cfg_MacConfig *host;
	int na, nb;

	(void)onrp_airtime_profile_register(&battery);
	(void)onrp_airtime_profile_register(&router);
	(void)onrp_airtime_profile_register(&listening);
	onrp_mac_cfg_defaults(&start);
	onrp_mac_cfg_to_pb(&start, &radio); /* what the radio reported itself */
	nb = onrp_mac_cfg_pb_encode(&radio, b, sizeof(b));

	CASE("the host's starting values with the radio's profiles: octet for octet the radio's");
	reported = SLIP_AIRTIME_MAX;
	host = gw_settings_mac_initial();
	CHECK(host != NULL);
	if (host == NULL) {
		return t_result("t_initial");
	}
	na = onrp_mac_cfg_pb_encode(host, a, sizeof(a));
	CHECK(host->airtime_count == 6 && radio.airtime_count == 6);
	CHECK(na > 0 && na == nb && memcmp(a, b, (size_t)na) == 0);
	free(host);

	CASE("before the radio's `!A`: every setting, no airtime entry");
	reported = 0;
	host = gw_settings_mac_initial();
	CHECK(host != NULL && host->airtime_count == 0 && onrp_mac_cfg_pb_complete(host));
	free(host);

	return t_result("t_initial");
}
