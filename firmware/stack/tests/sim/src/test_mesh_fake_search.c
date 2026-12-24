// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A stranger's FT (fake_ft.h) beside a node without a parent
 * (doc/stack/mesh.org section 6): gateway - R1 - N; N hears R1 and the
 * fakes, not the gateway. A fake's route cost 0 makes it N's first
 * choice; it never answers with a valid seal.
 *  - N starts beside a fake with one ID; with a new one each time it was
 *    asked; beside three fakes with a new ID each half second, more than
 *    N's table of FTs holds: N finds R1.
 *  - N had R1, which restarts: N finds it again, also among those three.
 */

#include <stdio.h>

#include <zephyr/ztest.h>

#include "fake_ft.h"
#include "mesh_net.h"
#include "scenario.h"

enum { GW, R1, N };
enum ids { ONE, PER_TRY, FLOOD };

static struct onrp_sim w;
static struct onrp_mac *fake[FAKES];
static uint32_t asked;

static struct mesh *setup(uint64_t seed, enum ids ids)
{
	struct mesh *m;

	world_init(&w, seed, 0);
	m = mesh_init(&w);
	m->router_idle_s = 65535;
	(void)mesh_gw(m, 0, 0, TEST_CHANNEL(0));
	(void)mesh_router(m, 30, 0, TEST_CHANNEL(0), TEST_CHANNEL(3));
	(void)mesh_leaf(m, 60, 0, 0);
	onrp_sim_link_loss_set(&w, m->node[GW].ix, m->node[N].ix, ONRP_SIM_LOSS_BLOCKED);
	for (int i = 0; i < FAKES; i++) {
		fake[i] = i == 0 || ids == FLOOD
				  ? fake_ft(m, i, 62, 2 * i, TEST_CHANNEL(5 + 2 * i), N)
				  : NULL;
	}
	asked = 0;
	return m;
}

static void fakes_start(void)
{
	for (int i = 0; i < FAKES && fake[i] != NULL; i++) {
		zassert_ok(onrp_mac_start(fake[i]));
	}
}

/* Run until N has R1 again; the seconds it took. */
static uint32_t until_r1(struct mesh *m, enum ids ids, uint32_t max_s)
{
	uint32_t ms = 0;

	for (; ms < max_s * 1000U && mesh_parent(m, N) != R1; ms += 500U) {
		mesh_run(m, 500, 500);
		for (int i = 0; i < FAKES && fake[i] != NULL; i++) {
			/* A second after the request: its answer window is over. */
			if (ids == FLOOD ||
			    (ids == PER_TRY && ms % 1000U == 0U && fake_ft_asked(fake[i]) >= asked + 16U)) {
				asked = fake_ft_asked(fake[i]);
				fake_ft_new_id(fake[i]);
			}
		}
	}
	return ms / 1000U;
}

static void starts(enum ids ids, const char *what, uint32_t max_s)
{
	uint32_t worst = 0, sum = 0, n = 0;

	for (uint64_t seed = 311; seed < 319; seed++, n++) {
		struct mesh *m = setup(seed, ids);
		uint32_t s;

		m->node[N].late = true;
		mesh_start(m);
		fakes_start();
		mesh_run(m, 60000, 5000);
		mesh_start_node(m, N);
		s = until_r1(m, ids, 3600U);
		worst = MAX(worst, s);
		sum += s;
		mesh_check(m);
	}
	printf("mesh fake, N starts beside %s: with R1 after %u s, at most %u s\n", what, sum / n,
	       worst);
	zassert_true(worst <= max_s, "%u s", worst);
}

static void loses(enum ids ids, const char *what, uint32_t max_s)
{
	uint32_t worst = 0, sum = 0, n = 0;

	for (uint64_t seed = 321; seed < 329; seed++, n++) {
		struct mesh *m = setup(seed, ids);
		uint32_t s;

		mesh_start(m);
		for (int t = 0; t < 300 && mesh_parent(m, N) != R1; t++) {
			mesh_run(m, 1000, 1000);
		}
		zassert_equal(mesh_parent(m, N), R1);
		mesh_run(m, 10000, 1000);
		fakes_start();
		mesh_run(m, 10000, 1000);
		mesh_stop_node(m, R1);
		for (int t = 0; t < 30 && m->node[N].assoc; t++) {
			mesh_run(m, 1000, 1000);
		}
		zassert_false(m->node[N].assoc, "N lost R1");
		mesh_start_node(m, R1);
		s = until_r1(m, ids, 3600U);
		worst = MAX(worst, s);
		sum += s;
		mesh_check(m);
	}
	printf("mesh fake, N's parent restarts beside %s: with R1 after %u s, at most %u s\n", what,
	       sum / n, worst);
	zassert_true(worst <= max_s, "%u s", worst);
}

ZTEST(mesh_fake_search, test_starts_one_id)
{
	starts(ONE, "one fake", 60);
}

ZTEST(mesh_fake_search, test_starts_new_ids)
{
	starts(PER_TRY, "one that takes a new ID per try", 60);
}

ZTEST(mesh_fake_search, test_starts_flood)
{
	starts(FLOOD, "three with a new ID each half second", 1200);
}

ZTEST(mesh_fake_search, test_loses_one_id)
{
	loses(ONE, "one fake", 60);
}

ZTEST(mesh_fake_search, test_loses_new_ids)
{
	loses(PER_TRY, "one that takes a new ID per try", 60);
}

ZTEST(mesh_fake_search, test_loses_flood)
{
	loses(FLOOD, "three with a new ID each half second", 60);
}

ZTEST_SUITE(mesh_fake_search, NULL, NULL, NULL, NULL, NULL);
