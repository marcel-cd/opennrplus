// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/join_server/join_store*.c as in t_store_back.c: the nodes are in
 * "nodes", firmware 0.5.0 was put back and let nodes join, and the newer
 * image is there again. While it serves the nodes from "nvs" (on trial, or
 * "nodes" cannot be opened), nothing is lost and nothing comes back. */

#include "store_check.h"

/* 0.5.0 lets one new node join (node 200, Long RD ID 0x100). */
static int one_joined(void *arg)
{
	nvs_handle_t h, o;
	char key[8], rkey[8];
	uint8_t n[80], r[90];

	MUST(nvs_flash_init() == ESP_OK);
	MUST(nvs_open("join", NVS_READWRITE, &h) == ESP_OK);
	MUST(nvs_open("joinosc", NVS_READWRITE, &o) == ESP_OK);
	as_050(0, 200, 0x100, key, n, rkey, r);
	MUST(nvs_set_blob(h, key, n, sizeof(n)) == ESP_OK);
	MUST(nvs_set_blob(o, rkey, r, sizeof(r)) == ESP_OK);
	MUST(nvs_commit(h) == ESP_OK && nvs_commit(o) == ESP_OK);
	nvs_close(h);
	nvs_close(o);
	return 0;
}

static unsigned int count(void)
{
	unsigned int n = 0;

	for (unsigned int i = 0; i < JOIN_REGISTRY_MAX; i++) {
		char key[8];
		uint8_t b[128];
		size_t len = sizeof(b);

		join_store_node_key(i, key);
		n += join_store_get(JOIN_STORE_REGISTRY, key, b, &len) == ESP_OK ? 1U : 0U;
	}
	return n;
}

/* Which content the store has of a node: 1 before 0.5.0, 2 from 0.5.0, 0 none. */
static unsigned int gen_of(unsigned int node)
{
	for (unsigned int i = 0; i < JOIN_REGISTRY_MAX; i++) {
		char key[8], k2[8];
		uint8_t b[128], w[80];
		size_t len = sizeof(b);

		join_store_node_key(i, key);
		if (join_store_get(JOIN_STORE_REGISTRY, key, b, &len) != ESP_OK || b[8] != node) {
			continue;
		}
		(void)stored_registry(node, 1, k2, w);
		return memcmp(b, w, sizeof(w)) == 0 ? 1U : 2U;
	}
	return 0;
}

/* arg: on trial. The one node of 0.5.0 is served, from "nvs". */
static int serves_the_one(void *arg)
{
	s_trial = arg != NULL;
	MUST(nvs_flash_init() == ESP_OK);
	MUST(join_store_init() == ESP_OK);
	MUST(count() == 1U && gen_of(200) == 2U);
	return 0;
}

static int forgotten_on_trial(void *arg)
{
	s_trial = true;
	MUST(nvs_flash_init() == ESP_OK);
	MUST(join_store_init() == ESP_OK);
	MUST(join_store_wait_ms() > 0U && count() == 1U);
	MUST(join_store_mend() == ESP_ERR_NOT_FINISHED); /* no backup into it now */
	join_store_clear(JOIN_STORE_REGISTRY);
	join_store_clear(JOIN_STORE_RECORDS);
	MUST(count() == 0U);
	s_trial = false;
	MUST(join_store_tick());
	MUST(count() == 0U);
	MUST(join_store_mend() == ESP_OK);
	return 0;
}

static int none(void *arg)
{
	s_trial = false;
	MUST(nvs_flash_init() == ESP_OK);
	MUST(join_store_init() == ESP_OK);
	return count() == 0U ? 0 : 1;
}

/* Node 3 joined 0.5.0 anew and is removed, as join_registry_remove() does. */
static int removed_on_trial(void *arg)
{
	char key[8];
	uint8_t b[128];

	s_trial = true;
	MUST(nvs_flash_init() == ESP_OK);
	MUST(join_store_init() == ESP_OK);
	MUST(join_store_wait_ms() > 0U && gen_of(3) == 2U);
	(void)stored_registry(3, 2, key, b);
	MUST(join_store_erase(JOIN_STORE_REGISTRY, key) == ESP_OK);
	(void)stored_record(3, 2, key, b);
	MUST(join_store_erase(JOIN_STORE_RECORDS, key) == ESP_OK);
	MUST(gen_of(3) == 0U);
	s_trial = false;
	MUST(join_store_tick());
	MUST(gen_of(3) == 0U && count() == 39U);
	MUST(gen_of(2) == 2U && gen_of(20) == 1U);
	(void)stored_record(3, 1, key, b); /* the record of its join before 0.5.0 */
	size_t len = sizeof(b);

	MUST(join_store_get(JOIN_STORE_RECORDS, key, b, &len) == ESP_ERR_NVS_NOT_FOUND);
	return 0;
}

/* 0.5.0 could not open "nvs" and erased it, the mark that the nodes have
 * moved with it; then 5 nodes joined it. */
static int nvs_erased_5_joined(void *arg)
{
	memset(&sim_flash[0x9000], 0xFF, 0x6000);
	return stored_050(5, 2);
}

static int on_trial_untouched(void *arg)
{
	s_trial = true;
	MUST(nvs_flash_init() == ESP_OK);
	MUST(join_store_init() == ESP_OK);
	MUST(join_store_wait_ms() > 0U && count() == 5U);
	MUST(stored_left() == 5U);
	return 0;
}

int main(void)
{
	static struct want came = {.nodes = 12, .gen = 2};
	static struct want five = {.nodes = 5, .gen = 2};
	static struct want five_and_35 = {.nodes = 5, .gen = 2, .more = 40, .more_gen = 1,
					  .old_gone = true};
	int yes = 1;

	sim_init();
	CASE("\"nodes\" cannot be opened and a node joined 0.5.0: left as it is, that node served");
	back_with(one_joined, NULL);
	sim_damage_nodes();
	memcpy(store_before(), sim_flash, SIM_SIZE);
	CHECK(sim_start(serves_the_one, NULL, 0) == 0);
	CHECK(memcmp(&store_before()[0x12000], &sim_flash[0x12000], 0xe000) == 0);
	CHECK(sim_start(serves_the_one, &yes, 0) == 0);
	CHECK(memcmp(&store_before()[0x12000], &sim_flash[0x12000], 0xe000) == 0);

	CASE("the network is forgotten while the image is on trial: no node comes back after it");
	back_with(one_joined, NULL);
	CHECK(sim_start(forgotten_on_trial, NULL, 0) == 0);
	CHECK(sim_start(none, NULL, 0) == 0);

	CASE("a node is removed while the image is on trial: it stays out after it");
	back_with(with_050, &came);
	CHECK(sim_start(removed_on_trial, NULL, 0) == 0);

	CASE("0.5.0 erased \"nvs\" and 5 nodes joined it: an image on trial leaves them to it");
	back_with(nvs_erased_5_joined, NULL);
	CHECK(sim_start(old_050_reads, &five, 0) == 0);
	CHECK(sim_start(on_trial_untouched, NULL, 0) == 0);
	CHECK(sim_start(old_050_reads, &five, 0) == 0); /* it went back */
	CASE("and they come to the other 35 when the trial is over");
	CHECK(sim_start(start, &five_and_35, 0) == 0);
	CHECK(sim_start(start, &five_and_35, 0) == 0);
	return t_result("t_store_both");
}
