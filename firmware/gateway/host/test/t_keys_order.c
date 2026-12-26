// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The network's key change (K2) at a gateway whose registry holds many
 * nodes that live behind another one, or that never answer, the files as
 * in t_keys.c: 4 updates are out at a time (join_update.c), and neither
 * kind must keep the others waiting. */

#include "keys_check.h"

#define AWAY 20 /* nodes 0 .. AWAY-1, first in the registry */
#define HERE 12 /* W_MOST in all */

static void joined_and_moved(void)
{
	all_join();
	for (int n = 0; n < AWAY; n++) {
		W->node[n].deaf = true;
	}
}

/* Time goes on, and every node that is here sends something once a minute. */
static void minutes(int m)
{
	for (; m > 0; m--) {
		for (int n = AWAY; n < W->nodes; n++) {
			join_server_heard(W->node[n].eui64);
			w_secs(5);
		}
		w_secs(60 - 5 * HERE > 0 ? 60 - 5 * HERE : 0);
	}
}

static int have(uint8_t index)
{
	int all = 0;

	for (int n = AWAY; n < W->nodes; n++) {
		all += w_has(n, index) ? 1 : 0;
	}
	return all;
}

/* After a start nobody has been heard yet. */
static void the_change(void)
{
	CHECK(net_config_rekey_start("a test") == ESP_OK);
	minutes(2);
	CHECK(have(1) == HERE);
	CHECK(now().phase == REKEY_HANDING_OUT); /* it waits for the others, its time long */
	minutes(5);
	CHECK(now().phase == REKEY_GRACE);
	for (int n = AWAY; n < W->nodes; n++) {
		CHECK(w_in(n) && W->node[n].seals == 1);
	}
	check_world();
}

#define NEVER 8 /* nodes 0 .. 7: heard all the time, and never answer */
#define QUIET 4 /* the next ones: they answer, and were not heard since the start */

static void some_never_answer(void)
{
	all_join();
	for (int n = 0; n < NEVER; n++) {
		W->node[n].mute = true;
	}
}

/* Twice as many of them as updates are out at a time: in turns they would
 * hold every place for good. */
static void the_quiet_ones_too(void)
{
	CHECK(net_config_rekey_start("a test") == ESP_OK);
	for (int s = 0; s < 180; s += 5) {
		for (int n = 0; n < NEVER; n++) {
			join_server_heard(W->node[n].eui64);
		}
		w_secs(5);
	}
	for (int n = NEVER; n < W->nodes; n++) {
		CHECK(w_has(n, 1));
	}
	CHECK(W->lies == 0);
}

int main(void)
{
	CASE("20 nodes behind another gateway: the 12 here have the new pair after two minutes");
	w_new();
	W->nodes = AWAY + HERE;
	(void)run(joined_and_moved);
	(void)run(the_change);

	CASE("8 nodes that are heard and never answer: the 4 quiet ones have the pair in 3 minutes");
	w_new();
	W->nodes = NEVER + QUIET;
	(void)run(some_never_answer);
	(void)run(the_quiet_ones_too);
	return t_result("t_keys_order");
}
