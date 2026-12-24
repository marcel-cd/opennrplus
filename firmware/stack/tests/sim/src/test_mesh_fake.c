// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A stranger's FT (fake_ft.h) beside a router that has its parent
 * (doc/stack/mesh.org section 7), in the chain of mesh_chain.h: R2 hears
 * the fake too, whose route cost 0 makes it the cheapest parent there is.
 *  - For 2 h, with one ID, and with a new one for every look of R2's: R2
 *    asks the fake now and then, beside its association, and stays with
 *    R1; the leaf notices nothing, every report arrives.
 *  - A real better parent (the gateway in R2's range) is taken all the
 *    same: after the fake was tried, beside one with a new ID for every
 *    look, beside three on three channels.
 */

#include <stdio.h>

#include <zephyr/ztest.h>

#include "fake_ft.h"
#include "mesh_chain.h"
#include "scenario.h"

#define HOURS_2 7200U

static struct onrp_sim w;
static struct mesh_chain c;
static struct onrp_mac *fake[FAKES];
static uint32_t looks, ids;

/* The chain with one leaf, `fakes` beside R2, not started. */
static const struct onrp_mac *setup(uint64_t seed, int fakes)
{
	mesh_chain_init(&c, &w, seed, 0, 1);
	for (int i = 0; i < fakes; i++) {
		fake[i] = fake_ft(c.m, i, 62, 2 * i, TEST_CHANNEL(5 + 2 * i), c.r2);
	}
	mesh_chain_up(&c);
	looks = c.m->node[c.r2].dev.pt->stats.looks;
	ids = 1;
	return c.m->node[c.r2].dev.pt;
}

static void fakes_start(int fakes)
{
	for (int i = 0; i < fakes; i++) {
		zassert_ok(onrp_mac_start(fake[i]));
	}
}

/* After a look of R2's: another ID for the next one; one that R2 measures
 * or asks stays. */
static void new_id(const struct onrp_mac *pt)
{
	const struct onrp_mac_pt_look *lk = &pt->pt->look;

	if (pt->stats.looks != looks && lk->end == 0 && !lk->open && lk->tgt.long_id == 0) {
		looks = pt->stats.looks;
		fake_ft_new_id(fake[0]);
		ids++;
	}
}

static void two_hours(uint64_t seed, bool new_ids)
{
	const struct onrp_mac *pt = setup(seed, 1);
	struct mesh_node *r2 = &c.m->node[c.r2], *leaf = &c.m->node[c.leaf[0]];
	uint32_t alone = 0, leaf_alone = 0, got = r2->got, leaf_got = leaf->got;

	r2->max_gap = 0;
	leaf->max_gap = 0;
	if (new_ids) {
		/* As deeper in the tree, where it is cheaper by more than
		 * move_gain: measured at the first look that hears it. */
		mesh_chain_gain(&c, 1);
	}
	fakes_start(1);
	for (uint32_t s = 0; s < HOURS_2; s++) {
		mesh_run(c.m, 1000, 1000);
		alone += mesh_parent(c.m, c.r2) != c.r1;
		leaf_alone += mesh_parent(c.m, c.leaf[0]) != c.r2;
		if (new_ids) {
			new_id(pt);
		}
	}
	got = r2->got - got;
	leaf_got = leaf->got - leaf_got;
	printf("mesh fake, %u ID(s), 2 h: R2 without R1 %u s, the leaf without R2 %u s; %u tries, "
	       "%u requests to the fake; reports of R2 %u of %u, of the leaf %u of %u (longest gaps "
	       "%u, %u s)\n",
	       ids, alone, leaf_alone, pt->stats.moves_failed, fake_ft_asked(fake[0]), got, HOURS_2,
	       leaf_got, HOURS_2, (unsigned int)(r2->max_gap / MS(1000)),
	       (unsigned int)(leaf->max_gap / MS(1000)));
	zassert_equal(alone, 0, "R2 keeps its parent");
	zassert_equal(leaf_alone, 0, "the leaf keeps its link");
	zassert_equal(pt->stats.moves, 0);
	/* Few: each failure doubles the time to the next, and after one a new
	 * ID is not asked for its low cost alone. */
	zassert_between_inclusive(pt->stats.moves_failed, 1, new_ids ? 1 : 5);
	/* A few are still on their way at the end. */
	zassert_true(got + 10U >= HOURS_2);
	zassert_true(leaf_got + 10U >= HOURS_2);
	mesh_check(c.m);
}

ZTEST(mesh_fake, test_one_id)
{
	two_hours(301, false);
	two_hours(302, false);
}

ZTEST(mesh_fake, test_a_new_id_every_look)
{
	two_hours(303, true);
	two_hours(304, true);
}

/* The gateway comes in R2's range; without a fake it is taken after 11 to
 * 20 min (mesh.move_after_s, then the next look that hears it). */
static void real_one(const char *what, int fakes, bool new_ids, uint32_t max_s)
{
	const struct onrp_mac *pt = c.m->node[c.r2].dev.pt;
	uint32_t s = 0;

	mesh_chain_reach(&c);
	for (; s < 2U * HOURS_2 && mesh_parent(c.m, c.r2) != c.gw; s++) {
		mesh_run(c.m, 1000, 1000);
		if (new_ids) {
			new_id(pt);
		}
	}
	printf("mesh fake, %d beside R2%s: with the gateway %u s after it came in range, %u tries "
	       "failed; the leaf's link lost %u\n",
	       fakes, what, s, pt->stats.moves_failed, mesh_chain_lost(&c));
	zassert_equal(mesh_parent(c.m, c.r2), c.gw, "the real one taken");
	zassert_true(s <= max_s);
	zassert_equal(pt->stats.moves, 1);
	mesh_run(c.m, 60000, 5000);
	zassert_equal(mesh_parent(c.m, c.leaf[0]), c.r2);
	zassert_equal(mesh_chain_lost(&c), 0, "the leaf noticed nothing");
	mesh_check(c.m);
}

ZTEST(mesh_fake, test_a_real_better_parent_later)
{
	const struct onrp_mac *pt = setup(305, 1);

	fakes_start(1);
	for (uint32_t t = 0; t < 1800U && pt->stats.moves_failed == 0U; t += 10U) {
		mesh_run(c.m, 10000, 5000);
	}
	zassert_true(pt->stats.moves_failed > 0U, "the fake tried first");
	mesh_run(c.m, 60000, 5000);
	real_one(" that it asked before", 1, false, 1800);
}

ZTEST(mesh_fake, test_a_real_better_parent_new_ids)
{
	for (uint64_t seed = 411; seed < 414; seed++) {
		(void)setup(seed, 1);
		fakes_start(1);
		real_one(" with a new ID for every look", 1, true, 1800);
	}
}

ZTEST(mesh_fake, test_a_real_better_parent_three_fakes)
{
	for (uint64_t seed = 411; seed < 414; seed++) {
		(void)setup(seed, 3);
		fakes_start(3);
		real_one("", 3, false, 3600);
	}
}

ZTEST_SUITE(mesh_fake, NULL, NULL, NULL, NULL, NULL);
