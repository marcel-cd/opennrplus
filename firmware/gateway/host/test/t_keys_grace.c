// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The network's key change (K2), the files as in t_keys.c: another one in
 * the grace of the last, nodes that are late with it or never answer. */

#include "keys_check.h"

static void start_in_grace(void)
{
	all_join();
	CHECK(net_config_rekey_start("a test") == ESP_OK);
	w_secs(5);
	W->node[3].deaf = true; /* it has the pair and misses the switch */
	w_secs(20);
	CHECK(now().phase == REKEY_GRACE);
	CHECK(join_server_remove(W->node[1].eui64) == ESP_OK);
	CHECK(now().waiting && now().waits_for == REKEY_WAIT_SWITCH);
	CHECK(now().phase == REKEY_GRACE && w_in(3));
	W->node[3].deaf = false;
	w_secs(60);
	CHECK(!now().waiting); /* it switched: the next change goes */
	w_secs(1000);
	check_over(2);
}

/* One out of reach while the keys were handed out, back in the grace: it
 * gets them before the next change ends the grace. */
static void late_in_grace(void)
{
	all_join();
	W->node[2].deaf = true;
	CHECK(net_config_rekey_start("a test") == ESP_OK);
	w_secs(310);
	CHECK(now().phase == REKEY_GRACE && !w_has(2, 1));
	CHECK(join_server_remove(W->node[1].eui64) == ESP_OK);
	CHECK(now().waiting && now().waits_for == REKEY_WAIT_SWITCH && w_in(3));
	W->node[2].deaf = false;
	join_server_heard(W->node[2].eui64);
	w_secs(60);
	CHECK(!now().waiting && w_in(2));
	w_secs(1000);
	check_over(2);
}

/* One that never answers holds the next change up until the grace ends,
 * not longer. */
static void start_in_grace_forced(void)
{
	all_join();
	W->node[2].deaf = true;
	CHECK(net_config_rekey_start("a test") == ESP_OK);
	w_secs(310);
	CHECK(now().phase == REKEY_GRACE && now().stands_for == REKEY_GO);
	CHECK(join_server_remove(W->node[1].eui64) == ESP_OK);
	w_secs(580);
	CHECK(now().phase == REKEY_GRACE && now().waiting && sealing() == 1);
	w_secs(20);
	CHECK(!now().waiting);
	w_secs(1000);
	CHECK(now().phase == REKEY_NONE && sealing() == 2);
	CHECK(!w_in(1) && w_in(0) && w_in(3) && W->lies == 0);
	/* Off for that long it lost the network: it joins again. */
	W->node[2].deaf = false;
	CHECK(w_join(2) == ONRP_COJP_OK && w_in(2));
}

/* A node joins again every 25 s (a retry is due every 30): the others get
 * their keys all the same. */
static void joins_all_the_time(void)
{
	all_join();
	W->node[2].deaf = true;
	CHECK(net_config_rekey_start("a test") == ESP_OK);
	for (int i = 0; i < 20; i++) {
		w_secs(25);
		CHECK(w_join(0) == ONRP_COJP_OK);
		W->node[2].deaf = i < 3;
		CHECK(i < 5 || w_has(2, 1));
	}
	check_world();
}

/* Four changes: the first Key Index comes round with another pair. */
static void index_comes_round(void)
{
	all_join();
	W->node[2].deaf = true;
	for (int i = 0; i < 4; i++) {
		CHECK(net_config_rekey_start("a test") == ESP_OK);
		w_secs(1200);
	}
	CHECK(sealing() == 0 && now().phase == REKEY_NONE);
	CHECK(W->node[2].has[0] && !w_has(2, 0)); /* it has the index, another pair */
	check_world();
}

int main(void)
{
	CASE("a change in the grace of the last: the nodes on their way come first");
	w_new();
	(void)run(start_in_grace);

	CASE("... and the ones that had nothing yet");
	w_new();
	(void)run(late_in_grace);

	CASE("a node that never answers: until the grace is over, not longer");
	w_new();
	(void)run(start_in_grace_forced);

	CASE("a node that joins again and again puts nobody's keys off");
	w_new();
	(void)run(joins_all_the_time);

	CASE("a Key Index that comes round is not the pair a node had under it");
	w_new();
	(void)run(index_comes_round);

	return t_result("t_keys_grace");
}
