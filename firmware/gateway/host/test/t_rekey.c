// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/net_config/rekey_step.c: what the owner does at a tick of a key
 * change (K2), and the phase a pair of Key Indexes shows. */

#include "check.h"
#include "modules/net_config/rekey_step.h"

#define SWITCH_S 3600U
#define GRACE_S  600U

int main(void)
{
	CASE("no key change: nothing to do, whatever the time");
	CHECK(rekey_step(REKEY_NONE, 0, true, SWITCH_S, GRACE_S) == REKEY_STAY);
	CHECK(rekey_step(REKEY_NONE, 100000, true, SWITCH_S, GRACE_S) == REKEY_STAY);

	CASE("handing out: switch once every node holds the next pair");
	CHECK(rekey_step(REKEY_HANDING_OUT, 5, false, SWITCH_S, GRACE_S) == REKEY_STAY);
	CHECK(rekey_step(REKEY_HANDING_OUT, 5, true, SWITCH_S, GRACE_S) == REKEY_SWITCH);

	CASE("handing out: switch at switch_s at the latest");
	CHECK(rekey_step(REKEY_HANDING_OUT, SWITCH_S - 1U, false, SWITCH_S, GRACE_S) == REKEY_STAY);
	CHECK(rekey_step(REKEY_HANDING_OUT, SWITCH_S, false, SWITCH_S, GRACE_S) == REKEY_SWITCH);

	CASE("grace: the old pair goes after grace_s, not before, holding or not");
	CHECK(rekey_step(REKEY_GRACE, GRACE_S - 1U, true, SWITCH_S, GRACE_S) == REKEY_STAY);
	CHECK(rekey_step(REKEY_GRACE, GRACE_S, false, SWITCH_S, GRACE_S) == REKEY_DONE);

	CASE("times of zero: each phase ends at the first tick");
	CHECK(rekey_step(REKEY_HANDING_OUT, 0, false, 0, 0) == REKEY_SWITCH);
	CHECK(rekey_step(REKEY_GRACE, 0, false, 0, 0) == REKEY_DONE);

	CASE("without followers a key change starts at once, with a cloud or without");
	CHECK(rekey_may_start(0, 0, false));
	CHECK(rekey_may_start(0, 0, true));

	CASE("with followers it waits while one is away or the owner has no session");
	CHECK(rekey_may_start(2, 0, true));
	CHECK(!rekey_may_start(2, 1, true));
	CHECK(!rekey_may_start(2, 0, false));
	CHECK(!rekey_may_start(1, 1, false));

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
