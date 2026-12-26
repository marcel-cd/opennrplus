// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/net_config/rekey_step.c: when a key change starts and what the
 * owner does at a tick of it (K2) — with the cloud away, with followers,
 * with nodes that hang behind; the phase a pair of Key Indexes shows. */

#include "check.h"
#include "modules/net_config/rekey_step.h"

#define SWITCH_S 3600U
#define GRACE_S  600U
#define NONE     0xFFU

/* A tick of a phase that runs. */
static rekey_step_t step(rekey_phase_t phase, uint32_t ran_s, bool done)
{
	return rekey_step(phase, true, ran_s, done, SWITCH_S, GRACE_S);
}

#define S(s) ((int64_t)(s) * 1000000)

static void test_steps(void)
{
	CASE("no key change: nothing to do, whatever the time");
	CHECK(step(REKEY_NONE, 0, true) == REKEY_STAY);
	CHECK(step(REKEY_NONE, 100000, true) == REKEY_STAY);

	CASE("handing out: switch once every node holds the next pair");
	CHECK(step(REKEY_HANDING_OUT, 5, false) == REKEY_STAY);
	CHECK(step(REKEY_HANDING_OUT, 5, true) == REKEY_SWITCH);

	CASE("handing out: switch at switch_s at the latest");
	CHECK(step(REKEY_HANDING_OUT, SWITCH_S - 1U, false) == REKEY_STAY);
	CHECK(step(REKEY_HANDING_OUT, SWITCH_S, false) == REKEY_SWITCH);

	CASE("grace: the old pair goes after grace_s, not before, switched or not");
	CHECK(step(REKEY_GRACE, GRACE_S - 1U, true) == REKEY_STAY);
	CHECK(step(REKEY_GRACE, GRACE_S, false) == REKEY_DONE);

	CASE("times of zero: each phase ends at the first tick");
	CHECK(rekey_step(REKEY_HANDING_OUT, true, 0, false, 0, 0) == REKEY_SWITCH);
	CHECK(rekey_step(REKEY_GRACE, true, 0, false, 0, 0) == REKEY_DONE);

	CASE("a phase that stands still does nothing, however long it lasted");
	CHECK(rekey_step(REKEY_HANDING_OUT, false, 1000000, true, SWITCH_S, GRACE_S) == REKEY_STAY);
	CHECK(rekey_step(REKEY_GRACE, false, 1000000, true, SWITCH_S, GRACE_S) == REKEY_STAY);
}

static void test_nodes(void)
{
	CASE("handing out: a node is done with the next pair, whichever it seals with");
	CHECK(rekey_node_done(REKEY_HANDING_OUT, 2, 1, 1));
	CHECK(rekey_node_done(REKEY_HANDING_OUT, 0, NONE, 3));
	CHECK(!rekey_node_done(REKEY_HANDING_OUT, 1, 1, 1));
	CHECK(!rekey_node_done(REKEY_HANDING_OUT, NONE, 1, 1)); /* no record, or a new pair came */

	CASE("grace: a node is done when it seals with the new pair, not when it holds it");
	CHECK(rekey_node_done(REKEY_GRACE, 2, 2, 2));
	CHECK(!rekey_node_done(REKEY_GRACE, 2, 1, 2));
	CHECK(!rekey_node_done(REKEY_GRACE, 1, 1, 2));
	CHECK(!rekey_node_done(REKEY_GRACE, NONE, NONE, 2));

}

static void test_runs(void)
{
	rekey_clock_t c;

	CASE("a phase runs while the nodes can be sent updates");
	CHECK(rekey_stands(true, 0, 0, false) == REKEY_GO);
	CHECK(rekey_stands(true, 2, 0, false) == REKEY_GO);
	CHECK(rekey_stands(true, 0, 1, false) == REKEY_GO); /* a count without followers */

	CASE("without the cloud it stands still, but when no node waits for anything");
	CHECK(rekey_stands(false, 0, 0, false) == REKEY_WAIT_CLOUD);
	CHECK(rekey_stands(false, 0, 0, true) == REKEY_GO);

	CASE("without the cloud a follower's nodes are not known: it stands still");
	CHECK(rekey_stands(false, 1, 0, true) == REKEY_WAIT_CLOUD);

	CASE("a follower away: its nodes get nothing, it stands still, whatever the own ones have");
	CHECK(rekey_stands(true, 2, 1, true) == REKEY_WAIT_FOLLOWERS);
	CHECK(rekey_stands(true, 2, 1, false) == REKEY_WAIT_FOLLOWERS);

	CASE("the phase's time: from tick to tick");
	rekey_clock_start(&c);
	CHECK(rekey_clock_tick(&c, S(1000), true) == 0); /* whatever the gateway's uptime */
	CHECK(rekey_clock_tick(&c, S(1005), true) == 5);
	CHECK(rekey_clock_tick(&c, S(1010), true) == 10);

	CASE("a night without the cloud does not count");
	CHECK(rekey_clock_tick(&c, S(1015), false) == 10);
	CHECK(rekey_clock_tick(&c, S(40000), false) == 10);
	CHECK(rekey_clock_tick(&c, S(40005), true) == 10); /* the cloud came back in these 5 s */
	CHECK(rekey_clock_tick(&c, S(40010), true) == 15);

	CASE("a session that comes and goes between the ticks counts for nothing");
	rekey_clock_start(&c);
	for (int i = 0; i < 1000; i++) {
		(void)rekey_clock_tick(&c, S(5 * i), i % 2 == 0);
	}
	CHECK(rekey_clock_tick(&c, S(5000), false) == 0);

	CASE("a new phase begins at zero");
	rekey_clock_start(&c);
	CHECK(rekey_clock_tick(&c, S(50000), true) == 0);
}

static void test_waits(void)
{
	CASE("without a cloud, or with a session and no follower, it starts at once");
	CHECK(rekey_waits(true, 0, 0, false) == REKEY_GO);

	CASE("without a session it waits for the cloud, with followers or without");
	CHECK(rekey_waits(false, 0, 0, false) == REKEY_WAIT_CLOUD);
	CHECK(rekey_waits(false, 2, 1, true) == REKEY_WAIT_CLOUD);

	CASE("with followers it waits while one is away");
	CHECK(rekey_waits(true, 2, 0, false) == REKEY_GO);
	CHECK(rekey_waits(true, 2, 1, false) == REKEY_WAIT_FOLLOWERS);
	CHECK(rekey_waits(true, 0, 1, false) == REKEY_GO); /* a count without followers */

	CASE("in the grace it waits for the nodes that are switching");
	CHECK(rekey_waits(true, 0, 0, true) == REKEY_WAIT_SWITCH);
	CHECK(rekey_waits(true, 1, 1, true) == REKEY_WAIT_FOLLOWERS);

	CASE("each reason has its words");
	for (int w = REKEY_GO; w < REKEY_WAIT_SWITCH; w++) {
		CHECK(strcmp(rekey_waits_str(w), rekey_waits_str(w + 1)) != 0);
	}
}

int main(void)
{
	test_steps();
	test_nodes();
	test_runs();
	test_waits();

	CASE("the next Key Index wraps after 3 (TS 103 636-4 6.4.3.1)");
	CHECK(rekey_next(0) == 1);
	CHECK(rekey_next(2) == 3);
	CHECK(rekey_next(3) == 0);

	CASE("the phase a pair of Key Indexes shows");
	CHECK(rekey_phase_of(0, 0xFF) == REKEY_NONE);
	CHECK(rekey_phase_of(1, 2) == REKEY_HANDING_OUT);
	CHECK(rekey_phase_of(3, 0) == REKEY_HANDING_OUT);
	CHECK(rekey_phase_of(2, 1) == REKEY_GRACE);
	CHECK(rekey_phase_of(0, 3) == REKEY_GRACE);
	CHECK(rekey_phase_of(1, 1) == REKEY_NONE); /* not a second pair */
	CHECK(rekey_phase_of(1, 7) == REKEY_NONE);

	return t_result("t_rekey");
}
