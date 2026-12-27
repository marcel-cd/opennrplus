// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The network's key change (K2) with the firmware's files as they run in
 * the gateway: net_config's phases, keys and store, the join server's
 * records and updates. A change that starts over while its keys are
 * handed out, answers that come late, the power gone before any write; in
 * the grace: t_keys_grace.c, with the cloud away: t_keys_cloud.c. After
 * every write and at every tick keys_world.c looks for a record that names
 * a pair its node does not have (W->lies) and for a node that lost the
 * network (W->lost). */

#include "keys_check.h"

/* ---- One change, and one that starts over ------------------------------ */

static void one_change(void)
{
	all_join();
	CHECK(net_config_rekey_start("a test") == ESP_OK);
	CHECK(now().phase == REKEY_HANDING_OUT);
	w_secs(40);
	CHECK(now().phase == REKEY_GRACE && sealing() == 1);
	CHECK(strcmp(now().reason, "a test") == 0); /* the switch keeps it */
	w_secs(700);
	CHECK(now().phase == REKEY_NONE);
	for (int n = 0; n < W_NODES; n++) {
		CHECK(w_in(n) && W->node[n].seals == 1);
	}
	check_world();
}

/* Every answer makes room for the next node: no round of rekey.retry_s for
 * every four of them. */
static void many_nodes(void)
{
	all_join();
	CHECK(net_config_rekey_start("a test") == ESP_OK);
	w_secs(5 * (W_MOST / 4) + 10);
	for (int n = 0; n < W_MOST; n++) {
		CHECK(w_has(n, 1));
	}
	check_world();
}

/* Node 1 is removed while a first change hands its pair out: it has it. */
static void remove_in_hand_out(void)
{
	W->node[2].deaf = true;
	W->node[3].mute = true; /* it takes the pair, its answer is on its way */
	CHECK(net_config_rekey_start("a test") == ESP_OK);
	w_secs(10);
	CHECK(w_has(0, 1) && w_has(1, 1) && w_has(3, 1) && !w_has(2, 1));
	CHECK(join_server_remove(W->node[1].eui64) == ESP_OK);
}

static void starts_over(void)
{
	uint8_t holds, seals;

	all_join();
	remove_in_hand_out();
	CHECK(now().phase == REKEY_HANDING_OUT && sealing() == 0);
	CHECK(!w_has(0, 1) && !w_has(1, 1) && !w_has(3, 1)); /* another pair under the index */
	for (int n = 0; n < W_NODES; n++) {
		if (n != 1) {
			CHECK(join_server_node_keys(W->node[n].id, &holds, &seals));
			CHECK(holds != 1 && seals == 0);
		}
	}
	w_late(3); /* "I have it": the pair from before */
	CHECK(join_server_node_keys(W->node[3].id, &holds, &seals) && holds != 1);
	w_secs(100);
	CHECK(now().phase == REKEY_HANDING_OUT); /* nobody has heard node 2 and node 3 */
	CHECK(w_has(0, 1) && w_has(3, 1) && !w_has(1, 1));
	W->node[2].deaf = false;
	W->node[3].mute = false;
	w_secs(1000);
	check_over(1);
}

/* The removals follow one another faster than the nodes answer. */
static void over_and_over(void)
{
	all_join();
	for (int i = 0; i < 20; i++) {
		CHECK(net_config_rekey_start("again") == ESP_OK);
		if (i % 3 == 0) {
			w_secs(5);
		}
	}
	CHECK(join_server_remove(W->node[1].eui64) == ESP_OK);
	w_secs(1000);
	check_over(1);
}

static void join_in_hand_out(void)
{
	all_join();
	remove_in_hand_out();
	W->window = true;
	CHECK(w_join(1) == ONRP_COJP_OK);
	CHECK(net_config_rekey_start("once more") == ESP_OK);
	W->node[2].deaf = false;
	W->node[3].mute = false;
	w_secs(1000);
	CHECK(now().phase == REKEY_NONE && sealing() == 1);
	for (int n = 0; n < W_NODES; n++) {
		CHECK(w_in(n));
	}
	check_world();
}

/* ---- The power, the flash ---------------------------------------------- */

/* As remove_in_hand_out(), whatever comes of each step. */
static void removal(void)
{
	W->node[2].deaf = true;
	W->node[3].mute = true;
	(void)net_config_rekey_start("a test");
	w_secs(10);
	(void)join_server_remove(W->node[1].eui64);
	W->node[2].deaf = false;
	W->node[3].mute = false;
	w_secs(1000);
}

static void after(void)
{
	join_registry_entry_t e;

	W->node[2].deaf = false;
	W->node[3].mute = false;
	w_secs(1200);
	if (join_registry_find(W->node[1].eui64, &e)) { /* the power was faster: once more */
		CHECK(join_server_remove(W->node[1].eui64) == ESP_OK);
	}
	w_secs(1200);
	CHECK(now().phase == REKEY_NONE && !now().waiting && one_pair());
	CHECK(w_in(0) && w_in(2) && w_in(3) && !w_in(1));
	check_world();
}

static void test_power(void)
{
	static world_t joined, gone;
	int cuts = 0;

	CASE("the power gone before any write of a removal during a key change");
	w_new();
	(void)run(all_join);
	joined = *W;
	for (int i = 1; i < 500; i++) {
		*W = joined;
		W->cut = W->writes + i;
		if (!run(removal)) {
			break;
		}
		cuts++;
		gone = *W;
		for (int k = 0; k < 5; k++) { /* and again after the start */
			*W = gone;
			W->cut = k > 0 ? W->writes + k : 0;
			(void)run(after);
			(void)run(after);
		}
	}
	CHECK(cuts > 20);

	CASE("a write that fails, any of them: no node counts for more than it has");
	for (int i = 1; i <= cuts; i++) {
		*W = joined;
		W->fail = W->writes + i;
		(void)run(removal);
		(void)run(after);
	}
}

/* ---- A follower -------------------------------------------------------- */

/* The owner's sealing pair is another one, under the same Key Index. */
static void owner_replaces(void)
{
	net_config_net_t n;
	net_config_keys_t k;
	static net_config_mac_t mac;
	net_config_join_t j;

	CHECK(net_config_net_get(&n) && net_config_join_get(&j));
	(void)net_config_mac_get(&mac);
	net_config_keys_get(&k);
	memset(n.key_cipher, 0x71, 16);
	CHECK(net_config_set(&n, &mac, &j, &k) == ESP_OK);
}

static void replaced_in_a_join(void)
{
	uint8_t holds, seals;

	w_in_join = owner_replaces;
	W->window = true;
	CHECK(w_join(0) == ONRP_COJP_OK);
	CHECK(join_server_node_keys(W->node[0].id, &holds, &seals));
	CHECK(holds == NET_CONFIG_KEY_NONE && seals == NET_CONFIG_KEY_NONE);
	CHECK(W->lies == 0);
}

static void owner_starts_over(void)
{
	net_config_net_t n;
	net_config_keys_t k;
	static net_config_mac_t mac;
	net_config_join_t j;

	all_join();
	for (int i = 0; i < 2; i++) { /* the owner hands out a pair, then another */
		CHECK(net_config_net_get(&n) && net_config_join_get(&j));
		(void)net_config_mac_get(&mac);
		net_config_keys_get(&k);
		k.other_index = 1;
		memset(k.other_cipher, 0x51 + i, 16);
		memset(k.other_integrity, 0x61 + i, 16);
		CHECK(net_config_set(&n, &mac, &j, &k) == ESP_OK);
		CHECK(!w_has(0, 1));
		w_secs(40);
		CHECK(w_has(0, 1) && w_has(3, 1));
	}
	CHECK(now().phase == REKEY_NONE); /* the owner's to move on */
	check_world();
}

/* A backup or a cloud names a node under a Long RD ID that a node here
 * has: not taken, or the two would share one join record. */
static void one_id_twice(void)
{
	const uint8_t other[8] = {0x02, 0xEE, 0, 0, 0, 0, 0, 0x01}, key[32] = {1};
	join_registry_entry_t here, e;
	uint8_t holds, seals;

	all_join();
	CHECK(join_registry_find(W->node[0].eui64, &here));
	CHECK(join_registry_add(other, key, key, 1, JOIN_HOW_CLOUD, here.long_rd_id, &e) != ESP_OK);
	CHECK(!join_registry_find(other, &e) && join_registry_count() == (unsigned int)W->nodes);
	CHECK(join_registry_add(other, key, key, 1, JOIN_HOW_CLOUD, 0x0EEE, &e) == ESP_OK);
	CHECK(join_registry_remove(other) == ESP_OK);
	CHECK(join_server_node_keys(here.long_rd_id, &holds, &seals)); /* its record is there */
}

int main(void)
{
	CASE("one key change: handed out, switched, the old pair gone");
	w_new();
	(void)run(one_change);

	CASE("many nodes: handed out one after the other, without a pause");
	w_new();
	W->nodes = W_MOST;
	(void)run(many_nodes);

	CASE("a node removed while keys are handed out: a new pair, for every node again");
	w_new();
	(void)run(starts_over);

	CASE("twenty changes one after the other, each before the last was done");
	w_new();
	(void)run(over_and_over);

	CASE("a node that joins in the middle of it");
	w_new();
	(void)run(join_in_hand_out);

	CASE("a node under a Long RD ID that another one here has: not taken");
	w_new();
	(void)run(one_id_twice);

	test_power();

	CASE("a follower: the owner's change starts over");
	with_cloud();
	W->follower = true;
	(void)run(owner_starts_over);

	CASE("a follower: the owner's keys are others while a node joins");
	with_cloud();
	W->follower = true;
	(void)run(replaced_in_a_join);

	return t_result("t_keys");
}
