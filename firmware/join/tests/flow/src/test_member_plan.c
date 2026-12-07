// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * What a member gets next (onrp_member_plan(); plan 4.5d-3; K2 three
 * phases, C1): while the next pair is handed out only to hold it; once the
 * gateways seal with it the switch, with the pair for one that lacks it;
 * the configuration of another version; a refused one not again.
 */

#include <zephyr/ztest.h>

#include <onrp/join/member.h>

ZTEST(join_member_plan, test_three_phases)
{
	struct onrp_member_net net = {.newest = 1, .seal = 0, .cfg_version = 0};
	struct onrp_member_state st = {.hold = 0, .seal = 0, .cfg_version = 0};
	struct onrp_member_plan p;

	/* Up to date: nothing. */
	net.newest = 0;
	zassert_false(onrp_member_plan(&net, &st, &p));

	/* Distribute: the next pair to hold, no switch — its router may lack it. */
	net.newest = 1;
	zassert_true(onrp_member_plan(&net, &st, &p));
	zassert_true(p.keys && !p.seal && !p.cfg && p.key_index == 1);
	onrp_member_planned(&net, &p, &st);
	zassert_true(st.hold == 1 && st.seal == 0);
	zassert_false(onrp_member_plan(&net, &st, &p), "holds it: waits for the switch");

	/* Switch: the gateways seal with it; the member is switched. */
	net.seal = 1;
	zassert_true(onrp_member_plan(&net, &st, &p));
	zassert_true(!p.keys && p.seal && p.key_index == 1);
	onrp_member_planned(&net, &p, &st);
	zassert_true(st.hold == 1 && st.seal == 1);
	zassert_false(onrp_member_plan(&net, &st, &p));

	/* One that missed the distribution: the pair and the switch at once. */
	struct onrp_member_state late = {.hold = 0, .seal = 0};

	zassert_true(onrp_member_plan(&net, &late, &p));
	zassert_true(p.keys && p.seal && p.key_index == 1);
}

ZTEST(join_member_plan, test_configuration)
{
	struct onrp_member_net net = {.newest = 2, .seal = 2, .cfg_version = 0};
	struct onrp_member_state st = {.hold = 2, .seal = 2, .cfg_version = 0};
	struct onrp_member_plan p;

	zassert_false(onrp_member_plan(&net, &st, &p), "none from the cloud");
	net.cfg_version = 31;
	zassert_true(onrp_member_plan(&net, &st, &p));
	zassert_true(p.cfg && !p.keys && !p.seal);
	/* Taken, or refused (4.00): not sent again. */
	onrp_member_planned(&net, &p, &st);
	zassert_equal(st.cfg_version, 31);
	zassert_false(onrp_member_plan(&net, &st, &p));
	net.cfg_version = 32;
	zassert_true(onrp_member_plan(&net, &st, &p) && p.cfg);

	/* Unknown (a record from before): everything. */
	struct onrp_member_state unknown = {ONRP_MEMBER_NONE, ONRP_MEMBER_NONE, 0};

	zassert_true(onrp_member_plan(&net, &unknown, &p));
	zassert_true(p.keys && p.seal && p.cfg);
}

ZTEST_SUITE(join_member_plan, NULL, NULL, NULL, NULL, NULL);
