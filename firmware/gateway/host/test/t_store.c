// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/join_server/join_store*.c on ESP-IDF's own NVS and a flash in
 * memory (flash_sim.h): the nodes of firmware 0.5.0 move out of "nvs"
 * into a partition of their own, whatever the flash held there, whenever
 * the power goes; a new image on trial leaves them alone; and 128 nodes
 * fit, next to a cloud's certificates and roster in "nvs". 0.5.0 put back
 * for a while: t_store_back.c. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "store_check.h"

/* The image after this one, on trial: the nodes are in their place. */
static int start_on_later_trial(void *arg)
{
	const struct want *w = arg;

	s_trial = true;
	MUST(nvs_flash_init() == ESP_OK);
	MUST(join_store_init() == ESP_OK);
	MUST(join_store_wait_ms() == 0U);
	return nodes_there(w);
}

/* ---- The cases --------------------------------------------------------- */

static void the_move(void)
{
	static struct want w = {.nodes = 40, .gen = 1, .old_gone = true};
	static struct want none = {.nodes = 0, .old_gone = true};

	CASE("a new gateway: an empty store, in its own partition");
	fresh(0xFF);
	CHECK(sim_start(with_050, &none, 0) == 0);
	CHECK(sim_start(start, &none, 0) == 0);
	CHECK(sim_start(start, &none, 0) == 0);

	CASE("the nodes of 0.5.0 move, and stay after a restart; the table without the line");
	fresh(0xFF);
	CHECK(sim_start(with_050, &w, 0) == 0);
	CHECK(sim_start(start, &w, 0) == 0);
	CHECK(sim_start(start, &w, 0) == 0);

	CASE("the table with the line: the same");
	fresh(0xFF);
	sim_table_nodes = true;
	CHECK(sim_start(with_050, &w, 0) == 0);
	CHECK(sim_start(start, &w, 0) == 0);
	sim_table_nodes = false; /* the same place either way */
	CHECK(sim_start(start, &w, 0) == 0);

	CASE("the place holds anything: zeros, noise, pages of a future NVS");
	fresh(0x00);
	CHECK(sim_start(with_050, &w, 0) == 0);
	CHECK(sim_start(start, &w, 0) == 0);
	fresh(0xFF);
	srand(1);
	for (uint32_t i = 0; i < 0xe000; i++) {
		sim_flash[0x12000 + i] = (uint8_t)rand();
	}
	CHECK(sim_start(with_050, &w, 0) == 0);
	CHECK(sim_start(start, &w, 0) == 0);
	fresh(0xFF);
	sim_damage_nodes();
	CHECK(sim_start(with_050, &w, 0) == 0);
	CHECK(sim_start(start, &w, 0) == 0);

	CASE("another partition lies there: the nodes stay where they are");
	fresh(0xFF);
	sim_table_other = true;
	static struct want stays = {.nodes = 40, .gen = 1};
	CHECK(sim_start(with_050, &stays, 0) == 0);
	CHECK(sim_start(start, &stays, 0) == 0);
	CHECK(sim_flash[0x12000] == 0xFF);
}

static void the_trial(void)
{
	static struct want w = {.nodes = 40, .gen = 1, .trial = true};
	static struct want passed = {.nodes = 40, .gen = 1, .trial = true, .passed = true,
				     .old_gone = true};
	static struct want later = {.nodes = 40, .gen = 1, .old_gone = true};
	static uint8_t before[0x6000];

	CASE("an image on trial changes nothing the old one needs");
	fresh(0xFF);
	CHECK(sim_start(with_050, &w, 0) == 0);
	memcpy(before, &sim_flash[0x9000], sizeof(before));
	CHECK(sim_start(start, &w, 0) == 0);
	CHECK(sim_start(old_050_reads, &w, 0) == 0); /* it went back */

	CASE("its trial over: they move while it runs");
	CHECK(sim_start(start, &passed, 0) == 0);
	CHECK(sim_start(start, &later, 0) == 0);

	CASE("the next image's trial: they are in their place already");
	CHECK(sim_start(start_on_later_trial, &later, 0) == 0);
	CHECK(sim_start(start, &later, 0) == 0);
}

/* Every write and erase of the move interrupted once, `nodes` of them. */
static void power(unsigned int nodes, unsigned int step)
{
	static uint8_t before[SIM_SIZE];
	struct want w = {.nodes = nodes, .gen = 1, .old_gone = true};
	unsigned int cuts = 0;
	int r = SIM_CUT;

	fresh(0x5A);
	CHECK(sim_start(with_050, &w, 0) == 0);
	memcpy(before, sim_flash, SIM_SIZE);
	for (unsigned int at = 1; r == SIM_CUT; at += step) {
		memcpy(sim_flash, before, SIM_SIZE);
		r = sim_start(start, &w, at);
		CHECK(r == SIM_CUT || r == 0);
		/* and again in the middle of what the next start does */
		if (r == SIM_CUT && sim_start(start, &w, 1U + at * 7U % 97U) != 0) {
			cuts++;
		}
		CHECK(sim_start(start, &w, 0) == 0);
		if (t_case_failed) {
			printf("    power off at %u\n", at);
			return;
		}
	}
	CHECK(cuts > 0U);
}

/* arg: 1 the network is forgotten, 2 a backup is restored. */
static int damaged(void *arg)
{
	static const struct want none = {.nodes = 0};
	uint8_t b[8];
	size_t len = sizeof(b);

	MUST(nvs_flash_init() == ESP_OK);
	MUST(join_store_init() == ESP_OK);
	MUST(join_store_get(JOIN_STORE_REGISTRY, "n000", b, &len) == ESP_ERR_INVALID_STATE);
	MUST(join_store_set(JOIN_STORE_REGISTRY, "n000", b, 1) == ESP_ERR_INVALID_STATE);
	if (arg != NULL) {
		if (*(int *)arg == 1) {
			join_store_clear(JOIN_STORE_REGISTRY);
			join_store_clear(JOIN_STORE_RECORDS);
		} else {
			MUST(join_store_mend() == ESP_OK);
		}
		MUST(nodes_there(&none) == 0);
		MUST(join_store_set(JOIN_STORE_REGISTRY, "n000", b, 1) == ESP_OK);
	}
	return 0;
}

static int mended(void *arg)
{
	MUST(nvs_flash_init() == ESP_OK);
	MUST(join_store_init() == ESP_OK);
	MUST(join_store_mend() == ESP_OK);
	return nodes_there(arg);
}

static void damage(void)
{
	static struct want w = {.nodes = 40, .gen = 1, .old_gone = true};
	static uint8_t before[0xe000];
	int forgotten = 1, restored = 2;

	CASE("the nodes' partition cannot be opened any more: left as it is, nothing stored");
	fresh(0xFF);
	CHECK(sim_start(with_050, &w, 0) == 0);
	CHECK(sim_start(start, &w, 0) == 0);
	sim_damage_nodes();
	memcpy(before, &sim_flash[0x12000], sizeof(before));
	CHECK(sim_start(damaged, NULL, 0) == 0);
	CHECK(sim_start(damaged, NULL, 0) == 0);
	CHECK(memcmp(before, &sim_flash[0x12000], sizeof(before)) == 0);
	CASE("until its network is forgotten");
	CHECK(sim_start(damaged, &forgotten, 0) == 0);
	CASE("or a backup is restored");
	memcpy(&sim_flash[0x12000], before, sizeof(before));
	CHECK(sim_start(damaged, &restored, 0) == 0);
	CASE("which leaves a sound store alone");
	fresh(0xFF);
	CHECK(sim_start(with_050, &w, 0) == 0);
	CHECK(sim_start(start, &w, 0) == 0);
	CHECK(sim_start(mended, &w, 0) == 0);
}

/* NVS always keeps one of its pages (126 entries) free. */
static void entries(const char *part, const nvs_stats_t *s)
{
#ifdef TEST_LOG
	printf("      \"%s\": %u of %u entries used\n", part, (unsigned int)s->used_entries,
	       (unsigned int)(s->total_entries - 126U));
#endif
}

/* All nodes, each record written again and again as the updates do. */
static int full(void *arg)
{
	static const struct want all = {.nodes = JOIN_REGISTRY_MAX, .gen = 20};
	nvs_stats_t s;
	uint8_t b[128];
	char key[8];

	MUST(nvs_flash_init() == ESP_OK);
	MUST(join_store_init() == ESP_OK);
	for (uint32_t gen = 1; gen <= 20U; gen++) {
		for (unsigned int i = 0; i < JOIN_REGISTRY_MAX; i++) {
			size_t n = stored_registry(i, gen, key, b);

			if (gen % 10U == 1U || gen == 20U) {
				MUST(join_store_set(JOIN_STORE_REGISTRY, key, b, n) == ESP_OK);
			}
			n = stored_record(i, gen, key, b);
			MUST(join_store_set(JOIN_STORE_RECORDS, key, b, n) == ESP_OK);
			MUST(join_store_set_u32(JOIN_STORE_REGISTRY, "next", i + 2U) == ESP_OK);
		}
	}
	MUST(nodes_there(&all) == 0);
	MUST(nvs_get_stats("nodes", &s) == ESP_OK);
	entries("nodes", &s);
	/* A cloud's certificates and a roster of as many nodes in "nvs". */
	MUST(stored_cloud(JOIN_REGISTRY_MAX));
	MUST(nvs_get_stats("nvs", &s) == ESP_OK);
	entries("nvs", &s);
	return 0;
}

int main(void)
{
	static struct want none = {.nodes = 0};
	static struct want all = {.nodes = JOIN_REGISTRY_MAX, .gen = 20, .old_gone = true,
				  .cloud = true};

	sim_init();
	the_move();
	the_trial();
	CASE("a power loss at every write of the move, and at one of the next start");
	power(6, 1);
	CASE("the same with a full \"nvs\"");
	power(STORED_050_FULL, 13);
	damage();
	CASE("128 nodes fit, their records written over and over");
	fresh(0xFF);
	CHECK(sim_start(with_050, &none, 0) == 0);
	CHECK(sim_start(full, NULL, 0) == 0);
	CHECK(sim_start(start, &all, 0) == 0);
	return t_result("t_store");
}
