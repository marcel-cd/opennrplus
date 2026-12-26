// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* What t_store.c and t_store_back.c share: a start of the gateway with
 * its store (modules/join_server/join_store*.c) and what must be in it. */

#pragma once

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "flash_sim.h"
#include "nvs_flash.h"
#include "stored_050.h"
#include "nvs.h"

#include "modules/gw_image/gw_image.h"
#include "modules/join_server/join_registry.h"
#include "modules/join_server/join_store.h"

static bool s_trial;

bool gw_image_on_trial(void)
{
	return s_trial;
}

/* ---- What a start of the gateway does with the store ------------------- */

struct want {
	unsigned int nodes; /* these */
	uint32_t gen;       /* their records' content (stored_050.h) */
	unsigned int more;  /* and up to this many of another content, no others */
	uint32_t more_gen;
	bool trial;         /* starts on trial; passed: the trial ends in this run */
	bool passed;
	bool old_gone;      /* nothing of them left in "nvs" */
	bool cloud;         /* the settings are no longer the ones of stored_050() */
};

#define MUST(cond) \
	do { \
		if (!(cond)) { \
			printf("    not so: %s (line %d)\n", #cond, __LINE__); \
			return 1; \
		} \
	} while (0)

static inline int nodes_there(const struct want *of)
{
	unsigned int all = of->more > of->nodes ? of->more : of->nodes;
	uint8_t b[128], w[128];
	uint32_t next = 0;
	char key[8];

	for (unsigned int i = 0; i < JOIN_REGISTRY_MAX; i++) {
		uint32_t gen = i < of->nodes ? of->gen : of->more_gen;
		size_t len = sizeof(b), n = stored_registry(i, gen, key, w);
		esp_err_t err = join_store_get(JOIN_STORE_REGISTRY, key, b, &len);

		MUST(i < all ? err == ESP_OK && len == n && memcmp(b, w, n) == 0
			     : err == ESP_ERR_NVS_NOT_FOUND);
		len = sizeof(b);
		n = stored_record(i, gen, key, w);
		err = join_store_get(JOIN_STORE_RECORDS, key, b, &len);
		MUST(i < all ? err == ESP_OK && len == n && memcmp(b, w, n) == 0
			     : err == ESP_ERR_NVS_NOT_FOUND);
	}
	MUST((join_store_get_u32(JOIN_STORE_REGISTRY, "next", &next) == ESP_OK) == (all > 0));
	MUST(all == 0 || next == all + 1U);
	return 0;
}

static inline int start(void *arg)
{
	const struct want *w = arg;

	s_trial = w->trial;
	MUST(nvs_flash_init() == ESP_OK);
	MUST(join_store_init() == ESP_OK);
	MUST((join_store_wait_ms() > 0U) == w->trial);
	if (w->passed) {
		MUST(w->more > 0U || nodes_there(w) == 0);
		MUST(!join_store_tick()); /* not over yet */
		MUST(stored_left() == w->nodes);
		s_trial = false;
		MUST(join_store_tick());
		MUST(!join_store_tick());
		MUST(join_store_wait_ms() == 0U);
	}
	MUST(nodes_there(w) == 0);
	MUST(!w->old_gone || stored_left() == 0U);
	MUST(w->cloud || stored_settings_there());
	return 0;
}

/* The gateway with 0.5.0 and `nodes`, its other settings too. */
static inline int with_050(void *arg)
{
	const struct want *w = arg;

	return stored_050(w->nodes, w->gen);
}

/* 0.5.0 starts again and finds these. */
static inline int old_050_reads(void *arg)
{
	const struct want *w = arg;

	MUST(nvs_flash_init() == ESP_OK);
	MUST(stored_nodes_are(w->nodes, w->gen));
	return 0;
}

static inline void fresh(uint8_t fill)
{
	memset(sim_flash, 0xFF, SIM_SIZE);
	memset(&sim_flash[0x12000], fill, 0xe000);
	sim_table_nodes = false;
	sim_table_other = false;
}

/* Node `node` as 0.5.0 stores it in its slot `slot`, under this Long RD ID,
 * with another content than the one it had (gen 2). */
static inline void as_050(unsigned int slot, unsigned int node, uint32_t id, char key[8], uint8_t n[80],
		   char rkey[8], uint8_t r[90])
{
	(void)stored_registry(node, 2, key, n);
	memcpy(&n[73], &id, 4);
	(void)snprintf(key, 8, "n%03u", slot);
	(void)stored_record(node, 2, rkey, r);
	(void)snprintf(rkey, 8, "o%04x", (unsigned int)id);
}

/* The flash as back_with() left it. */
static inline uint8_t *store_before(void)
{
	static uint8_t before[SIM_SIZE];

	return before;
}

/* 40 nodes in their partition, 0.5.0 back and `did` there. */
static inline void back_with(int (*did)(void *), void *arg)
{
	static struct want w = {.nodes = 40, .gen = 1, .old_gone = true}, none = {.nodes = 0};

	fresh(0xFF);
	CHECK(sim_start(with_050, &w, 0) == 0);
	CHECK(sim_start(start, &w, 0) == 0);
	CHECK(sim_start(old_050_reads, &none, 0) == 0);
	CHECK(sim_start(did, arg, 0) == 0);
	memcpy(store_before(), sim_flash, SIM_SIZE);
}

/* The power goes at every write once; the next start has it all. */
static inline void at_any_write(int (*then)(void *), void *arg)
{
	int r = SIM_CUT;

	for (unsigned int at = 1; r == SIM_CUT && !t_case_failed; at++) {
		memcpy(sim_flash, store_before(), SIM_SIZE);
		r = sim_start(then, arg, at);
		CHECK(sim_start(then, arg, 0) == 0);
	}
	memcpy(sim_flash, store_before(), SIM_SIZE);
}
