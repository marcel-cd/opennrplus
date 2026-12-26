// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/join_server/join_store*.c as in t_store.c: firmware 0.5.0 is put
 * back after the nodes have moved, runs for a while, and the new one
 * comes again. The nodes it left are still there, the ones that joined
 * 0.5.0 come to them. */

#include "store_check.h"

#include "nvs.h"

/* What 0.5.0 leaves when it only drew a Long RD ID. */
static int only_next(void *arg)
{
	nvs_handle_t h;

	MUST(nvs_flash_init() == ESP_OK);
	MUST(nvs_open("join", NVS_READWRITE, &h) == ESP_OK);
	MUST(nvs_set_u32(h, "next", 0x0101) == ESP_OK && nvs_commit(h) == ESP_OK);
	nvs_close(h);
	return 0;
}

/* It let one node in that the others do not know, under the Long RD ID of
 * node 4, and one of them, node 7, under another one. */
#define NEW_LAST 200U
#define NEW_ID   5U
#define MOVED_ID 300U

static int two_joined(void *arg)
{
	static const struct {
		unsigned int node;
		uint32_t id;
	} of[] = {{NEW_LAST, NEW_ID}, {7, MOVED_ID}};
	nvs_handle_t h, o;

	MUST(nvs_flash_init() == ESP_OK);
	MUST(nvs_open("join", NVS_READWRITE, &h) == ESP_OK);
	MUST(nvs_open("joinosc", NVS_READWRITE, &o) == ESP_OK);
	for (unsigned int i = 0; i < 2U; i++) {
		char key[8], rkey[8];
		uint8_t n[80], r[90];

		as_050(i, of[i].node, of[i].id, key, n, rkey, r);
		MUST(nvs_set_blob(h, key, n, sizeof(n)) == ESP_OK);
		MUST(nvs_set_blob(o, rkey, r, sizeof(r)) == ESP_OK);
	}
	MUST(nvs_set_u32(h, "next", 0x0102) == ESP_OK);
	MUST(nvs_commit(h) == ESP_OK && nvs_commit(o) == ESP_OK);
	nvs_close(h);
	nvs_close(o);
	return 0;
}

/* Both are there with what 0.5.0 had of them; of the 40 before only node 4
 * is gone, whose Long RD ID the new one has. */
static int two_and_the_others(void *arg)
{
	unsigned int nodes = 0, seen = 0;

	s_trial = false;
	MUST(nvs_flash_init() == ESP_OK);
	MUST(join_store_init() == ESP_OK);
	for (unsigned int i = 0; i < JOIN_REGISTRY_MAX; i++) {
		char key[8], rkey[8], k2[8];
		uint8_t b[128], w[80], r[90];
		size_t len = sizeof(b);
		uint32_t id;
		unsigned int node;

		join_store_node_key(i, key);
		if (join_store_get(JOIN_STORE_REGISTRY, key, b, &len) != ESP_OK) {
			continue;
		}
		nodes++;
		node = b[8];
		memcpy(&id, &b[73], 4);
		if (node == NEW_LAST || node == 7U) {
			MUST(id == (node == 7U ? MOVED_ID : NEW_ID));
			as_050(i, node, id, k2, w, rkey, r);
			seen++;
		} else {
			MUST(node != 4U && id == node + 1U);
			(void)stored_registry(node, 1, k2, w);
			(void)stored_record(node, 1, rkey, r);
		}
		MUST(memcmp(b, w, sizeof(w)) == 0);
		len = sizeof(b);
		MUST(join_store_get(JOIN_STORE_RECORDS, rkey, b, &len) == ESP_OK);
		MUST(len == sizeof(r) && memcmp(b, r, sizeof(r)) == 0);
	}
	MUST(nodes == 40U && seen == 2U);
	char key[8];
	uint8_t b[128];
	size_t len = sizeof(b);

	join_store_record_key(8, key); /* node 7's record under its old Long RD ID */
	MUST(join_store_get(JOIN_STORE_RECORDS, key, b, &len) == ESP_ERR_NVS_NOT_FOUND);
	MUST(stored_left() == 0U && stored_settings_there());
	return 0;
}

/* The newer image again, on trial: nobody joined 0.5.0, so the nodes are
 * in their place and nothing waits for the trial's end. */
static int on_trial_all_there(void *arg)
{
	s_trial = true;
	MUST(nvs_flash_init() == ESP_OK);
	MUST(join_store_init() == ESP_OK);
	MUST(join_store_wait_ms() == 0U);
	return nodes_there(arg);
}

/* A node joined 0.5.0 without a record of its join getting stored. */
static int one_without_record(void *arg)
{
	nvs_handle_t h;
	char key[8], rkey[8];
	uint8_t n[80], r[90];

	MUST(nvs_flash_init() == ESP_OK);
	MUST(nvs_open("join", NVS_READWRITE, &h) == ESP_OK);
	as_050(0, 7, 8, key, n, rkey, r);
	MUST(nvs_set_blob(h, key, n, sizeof(n)) == ESP_OK && nvs_commit(h) == ESP_OK);
	nvs_close(h);
	return 0;
}

/* It is there as 0.5.0 had it, the record of its earlier join gone; the
 * other 39 as they were. */
static int that_one_and_the_others(void *arg)
{
	unsigned int nodes = 0;
	char key[8], rkey[8];
	uint8_t b[128], w[80], r[90];
	size_t len;

	s_trial = false;
	MUST(nvs_flash_init() == ESP_OK);
	MUST(join_store_init() == ESP_OK);
	for (unsigned int i = 0; i < JOIN_REGISTRY_MAX; i++) {
		join_store_node_key(i, key);
		len = sizeof(b);
		if (join_store_get(JOIN_STORE_REGISTRY, key, b, &len) != ESP_OK) {
			continue;
		}
		unsigned int node = b[8];

		nodes++;
		if (node == 7U) {
			as_050(i, 7, 8, key, w, rkey, r);
		} else {
			(void)stored_registry(node, 1, key, w);
		}
		MUST(memcmp(b, w, sizeof(w)) == 0);
		join_store_record_key(node + 1U, rkey);
		len = sizeof(b);
		MUST((join_store_get(JOIN_STORE_RECORDS, rkey, b, &len) == ESP_OK) == (node != 7U));
	}
	MUST(nodes == 40U && stored_left() == 0U);
	return 0;
}

/* The nodes' partition cannot be opened, and no node joined 0.5.0. */
static int damaged_still(void *arg)
{
	uint8_t b[8];
	size_t len = sizeof(b);

	MUST(nvs_flash_init() == ESP_OK);
	MUST(join_store_init() == ESP_OK);
	MUST(join_store_get(JOIN_STORE_REGISTRY, "n000", b, &len) == ESP_ERR_INVALID_STATE);
	return 0;
}

/* All 128 places taken in "nodes". */
static int fill_128(void *arg)
{
	uint8_t b[128];
	char key[8];

	s_trial = false;
	MUST(nvs_flash_init() == ESP_OK);
	MUST(join_store_init() == ESP_OK);
	for (unsigned int i = 0; i < JOIN_REGISTRY_MAX; i++) {
		size_t n = stored_registry(i, 1, key, b);

		MUST(join_store_set(JOIN_STORE_REGISTRY, key, b, n) == ESP_OK);
		n = stored_record(i, 1, key, b);
		MUST(join_store_set(JOIN_STORE_RECORDS, key, b, n) == ESP_OK);
	}
	return 0;
}

/* 0.5.0 took a new node in its first slot, and then node 7 anew under
 * node 8's Long RD ID: that one frees two places. */
static int new_then_two_for_one(void *arg)
{
	static const struct {
		unsigned int node;
		uint32_t id;
	} of[] = {{NEW_LAST, MOVED_ID}, {7, 9}};
	nvs_handle_t h, o;

	MUST(nvs_flash_init() == ESP_OK);
	MUST(nvs_open("join", NVS_READWRITE, &h) == ESP_OK);
	MUST(nvs_open("joinosc", NVS_READWRITE, &o) == ESP_OK);
	for (unsigned int i = 0; i < 2U; i++) {
		char key[8], rkey[8];
		uint8_t n[80], r[90];

		as_050(i, of[i].node, of[i].id, key, n, rkey, r);
		MUST(nvs_set_blob(h, key, n, sizeof(n)) == ESP_OK);
		MUST(nvs_set_blob(o, rkey, r, sizeof(r)) == ESP_OK);
	}
	MUST(nvs_commit(h) == ESP_OK && nvs_commit(o) == ESP_OK);
	nvs_close(h);
	nvs_close(o);
	return 0;
}

/* Both are in: 128 less nodes 7 and 8 as they were, plus the two. */
static int full_and_both(void *arg)
{
	unsigned int nodes = 0, seen = 0;

	s_trial = false;
	MUST(nvs_flash_init() == ESP_OK);
	MUST(join_store_init() == ESP_OK);
	for (unsigned int i = 0; i < JOIN_REGISTRY_MAX; i++) {
		char key[8];
		uint8_t b[128];
		size_t len = sizeof(b);
		uint32_t id;

		join_store_node_key(i, key);
		if (join_store_get(JOIN_STORE_REGISTRY, key, b, &len) != ESP_OK) {
			continue;
		}
		nodes++;
		memcpy(&id, &b[73], 4);
		seen += (b[8] == NEW_LAST && id == MOVED_ID) || (b[8] == 7U && id == 9U) ? 1U : 0U;
		MUST(b[8] != 8U);
	}
	MUST(nodes == JOIN_REGISTRY_MAX && seen == 2U);
	return 0;
}

int main(void)
{
	static struct want w = {.nodes = 40, .gen = 1, .old_gone = true};
	static struct want came = {.nodes = 12, .gen = 2};
	static struct want both = {.nodes = 12, .gen = 2, .more = 40, .more_gen = 1,
				   .old_gone = true};
	static struct want trial = {.nodes = 12, .gen = 2, .more = 40, .more_gen = 1, .trial = true,
				    .passed = true, .old_gone = true};

	sim_init();
	CASE("nobody joined it: the 40 nodes are there");
	back_with(only_next, NULL);
	CHECK(sim_start(start, &w, 0) == 0);
	CHECK(sim_start(start, &w, 0) == 0);
	CASE("and with a power loss at any moment");
	at_any_write(start, &w);

	CASE("nor does the newer image wait for its trial's end then");
	CHECK(sim_start(on_trial_all_there, &w, 0) == 0);
	CHECK(sim_start(start, &w, 0) == 0);
	memcpy(sim_flash, store_before(), SIM_SIZE);

	CASE("nor is a damaged partition with the only copy erased for it");
	sim_damage_nodes();
	memcpy(store_before(), sim_flash, SIM_SIZE);
	CHECK(sim_start(damaged_still, NULL, 0) == 0);
	CHECK(memcmp(&store_before()[0x12000], &sim_flash[0x12000], 0xe000) == 0);

	CASE("12 of them joined it anew: those joins count, the other 28 are there");
	back_with(with_050, &came);
	CHECK(sim_start(start, &both, 0) == 0);
	CHECK(sim_start(start, &both, 0) == 0);
	CASE("and with a power loss at any moment");
	at_any_write(start, &both);
	CASE("and with the new image on trial first");
	CHECK(sim_start(start, &trial, 0) == 0);
	CHECK(sim_start(start, &both, 0) == 0);

	CASE("a new node has another one's Long RD ID, one of the 40 has a new one");
	back_with(two_joined, NULL);
	CHECK(sim_start(two_and_the_others, NULL, 0) == 0);
	CHECK(sim_start(two_and_the_others, NULL, 0) == 0);
	CASE("and with a power loss at any moment");
	at_any_write(two_and_the_others, NULL);

	CASE("one of them joined it and its record was not stored: it is there, without one");
	back_with(one_without_record, NULL);
	CHECK(sim_start(that_one_and_the_others, NULL, 0) == 0);
	CHECK(sim_start(that_one_and_the_others, NULL, 0) == 0);

	CASE("a full registry: the one that frees two places comes last, and both still get in");
	back_with(only_next, NULL);
	CHECK(sim_start(fill_128, NULL, 0) == 0);
	CHECK(sim_start(new_then_two_for_one, NULL, 0) == 0);
	CHECK(sim_start(full_and_both, NULL, 0) == 0);
	CHECK(sim_start(full_and_both, NULL, 0) == 0);
	return t_result("t_store_back");
}
