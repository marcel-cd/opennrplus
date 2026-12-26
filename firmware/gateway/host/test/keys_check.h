// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* What t_keys.c, t_keys_grace.c and t_keys_cloud.c share: a scene in the
 * world of keys_world.h, and what is so when a key change is over. */

#pragma once

#include "check.h"
#include "keys_world.h"

#include "modules/join_server/join_priv.h"
#include "modules/join_server/join_server.h"
#include "modules/net_config/net_config_priv.h"
#include "modules/net_config/rekey_step.h"

static inline bool run(void (*scene)(void))
{
	return w_run(scene, &t_failed);
}

static inline net_config_rekey_t now(void)
{
	net_config_rekey_t r;

	net_config_rekey_get(&r);
	return r;
}

/* One pair, at the gateway and at its radio: the old one is gone. */
static inline bool one_pair(void)
{
	net_config_keys_t k;

	net_config_keys_get(&k);
	return k.other_index == NET_CONFIG_KEY_NONE && W->radio_other == NET_CONFIG_KEY_NONE &&
	       W->radio_seal == k.seal_index;
}

static inline uint8_t sealing(void)
{
	net_config_keys_t k;

	net_config_keys_get(&k);
	return k.seal_index;
}

static inline void all_join(void)
{
	for (int n = 0; n < W->nodes; n++) {
		W->window = true;
		CHECK(w_join(n) == ONRP_COJP_OK);
	}
	w_secs(60);
	CHECK(now().phase == REKEY_NONE && sealing() == 0);
}

/* Nothing said that is not so, nobody lost. */
static inline void check_world(void)
{
	CHECK(W->lies == 0);
	CHECK(W->lost == 0);
}

/* The change is over, under this Key Index; node 1, removed, is out. */
static inline void check_over(uint8_t index)
{
	CHECK(now().phase == REKEY_NONE && !now().waiting);
	CHECK(sealing() == index && one_pair());
	CHECK(w_in(0) && w_in(2) && w_in(3));
	CHECK(!w_in(1));
	check_world();
}

/* A new world whose gateway has a cloud and a connection to it. */
static inline void with_cloud(void)
{
	w_new();
	W->enrolled = true;
	W->session = true;
}
