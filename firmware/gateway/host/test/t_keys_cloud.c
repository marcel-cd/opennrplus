// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The network's key change (K2) at a gateway with a cloud, the files as in
 * t_keys.c: the cloud away before it starts, while the keys are handed
 * out and in the grace, over a restart; a follower away; a cloud that
 * never comes back. */

#include "keys_check.h"

#define DAY 86400

static void waits_for_cloud(void)
{
	all_join();
	w_session(false);
	CHECK(net_config_rekey_start("a test") == ESP_ERR_NOT_FINISHED);
	CHECK(join_server_remove(W->node[1].eui64) == ESP_OK);
	w_secs(DAY);
	CHECK(now().phase == REKEY_NONE && sealing() == 0);
	CHECK(now().waiting && now().waits_for == REKEY_WAIT_CLOUD && now().stands_for == REKEY_GO);
	check_world();
}

static void cloud_back(void)
{
	CHECK(now().waiting); /* it waited over the restart */
	w_secs(600);
	CHECK(now().phase == REKEY_NONE);
	w_session(true);
	CHECK(now().phase == REKEY_HANDING_OUT);
	w_secs(1000);
	check_over(1);
}

static void goes_in_hand_out(void)
{
	all_join();
	CHECK(join_server_remove(W->node[1].eui64) == ESP_OK);
	W->node[2].deaf = true;
	w_secs(100);
	w_session(false);
	W->node[2].deaf = false;
	w_secs(DAY);
	CHECK(now().phase == REKEY_HANDING_OUT && now().stands_for == REKEY_WAIT_CLOUD && sealing() == 0);
	check_world(); /* node 2 has no new pair: no switch without it */
}

static void back_in_hand_out(void)
{
	w_secs(1000);
	CHECK(now().phase == REKEY_HANDING_OUT && now().stands_for == REKEY_WAIT_CLOUD);
	w_session(true);
	w_secs(20);
	CHECK(w_has(2, 1)); /* at once, not with the switch */
	w_secs(1000);
	check_over(1);
}

static void goes_in_grace(void)
{
	all_join();
	CHECK(join_server_remove(W->node[1].eui64) == ESP_OK);
	w_secs(5);
	W->node[3].deaf = true;
	w_secs(100);
	CHECK(now().phase == REKEY_GRACE);
	w_session(false);
	W->node[3].deaf = false;
	w_secs(DAY);
	CHECK(now().phase == REKEY_GRACE && now().stands_for == REKEY_WAIT_CLOUD && W->node[3].seals == 0);
	check_world();
}

static void back_in_grace(void)
{
	w_secs(1000);
	CHECK(now().phase == REKEY_GRACE);
	w_session(true);
	w_secs(1000);
	check_over(1);
}

/* Every node has switched: nobody waits for the cloud. */
static void grace_all_done(void)
{
	all_join();
	CHECK(join_server_remove(W->node[1].eui64) == ESP_OK);
	w_secs(100);
	w_session(false);
	CHECK(now().phase == REKEY_GRACE && now().stands_for == REKEY_GO);
	w_secs(1000);
	check_over(1);
}

static void disconnected(void)
{
	waits_for_cloud();
	w_disconnect();
	CHECK(now().phase == REKEY_HANDING_OUT);
	w_secs(1000);
	check_over(1);
}

static void a_follower_away(void)
{
	all_join();
	net_config_rekey_followers(2, 1);
	CHECK(join_server_remove(W->node[1].eui64) == ESP_OK);
	w_secs(DAY);
	CHECK(now().phase == REKEY_NONE && now().waits_for == REKEY_WAIT_FOLLOWERS);
	net_config_rekey_followers(2, 0);
	CHECK(now().phase == REKEY_HANDING_OUT);
	w_secs(1000);
	check_over(1);
}

/* A follower's line is down for a day while its nodes change over: with
 * the owner's old pair gone they could not be reached any more. */
static void a_follower_goes(void)
{
	all_join();
	net_config_rekey_followers(1, 0);
	W->node[2].deaf = true;
	CHECK(net_config_rekey_start("a test") == ESP_OK);
	w_secs(20);
	net_config_rekey_followers(1, 1);
	W->node[2].deaf = false;
	w_secs(DAY);
	CHECK(now().phase == REKEY_HANDING_OUT && now().stands_for == REKEY_WAIT_FOLLOWERS);
	CHECK(w_has(2, 1) && sealing() == 0);
	net_config_rekey_followers(1, 0);
	w_secs(20);
	CHECK(now().phase == REKEY_GRACE && now().stands_for == REKEY_GO);
	net_config_rekey_followers(1, 1);
	w_secs(DAY);
	CHECK(now().phase == REKEY_GRACE && !one_pair());
	net_config_rekey_followers(0, 0); /* taken out of the cloud: nothing to wait for */
	w_secs(1000);
	CHECK(now().phase == REKEY_NONE && sealing() == 1 && one_pair());
	check_world();
}

/* The own nodes have changed over, the follower's may not have: the next
 * change waits for the whole grace. */
static void follower_in_grace(void)
{
	all_join();
	net_config_rekey_followers(1, 0);
	CHECK(net_config_rekey_start("a test") == ESP_OK);
	w_secs(30);
	CHECK(now().phase == REKEY_GRACE && w_in(0) && w_in(1) && w_in(2) && w_in(3));
	CHECK(join_server_remove(W->node[1].eui64) == ESP_OK);
	w_secs(500);
	CHECK(now().phase == REKEY_GRACE && now().waits_for == REKEY_WAIT_SWITCH);
	w_secs(1500);
	check_over(2);
}

/* Node 1 is at another gateway; it was handed the pair from before the
 * change started over, and that is what its record tells. */
static void record_in_hand_out(void)
{
	all_join();
	CHECK(join_registry_remove(W->node[1].eui64) == ESP_OK);
	W->node[2].deaf = true;
	CHECK(net_config_rekey_start("a test") == ESP_OK);
	W->node[1].has[1] = true;
	memset(W->node[1].pair[1], 0x77, 32);
	w_record(1, 1);
	w_secs(40);
	CHECK(w_has(1, 1));
	W->node[2].deaf = false;
	w_secs(1500);
	CHECK(now().phase == REKEY_NONE && sealing() == 1 && w_in(1));
	check_world();
}

int main(void)
{
	CASE("the cloud away: no change starts, over a restart; it goes when the cloud is back");
	with_cloud();
	(void)run(waits_for_cloud);
	(void)run(cloud_back);

	CASE("the cloud goes while keys are handed out: no switch, over a day and a restart");
	with_cloud();
	(void)run(goes_in_hand_out);
	(void)run(back_in_hand_out);

	CASE("the cloud goes in the grace: the old pair stays for the one not reached");
	with_cloud();
	(void)run(goes_in_grace);
	(void)run(back_in_grace);

	CASE("the cloud goes in the grace with every node switched: the old pair goes in time");
	with_cloud();
	(void)run(grace_all_done);

	CASE("a cloud that never comes back: disconnected from it, the change goes");
	with_cloud();
	(void)run(disconnected);

	CASE("a follower away: the owner's change waits for it");
	with_cloud();
	(void)run(a_follower_away);

	CASE("a follower goes away in the middle: the change stands still, a day long");
	with_cloud();
	(void)run(a_follower_goes);

	CASE("a second change soon after the first: the follower's nodes change over before it");
	with_cloud();
	(void)run(follower_in_grace);

	CASE("a join record from another gateway that names the pair handed out before");
	with_cloud();
	(void)run(record_in_hand_out);

	return t_result("t_keys_cloud");
}
