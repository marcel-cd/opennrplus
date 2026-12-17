// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* cloud/standing_rule.c: when the broker's failures in a row make the
 * gateway ask its cloud where it stands. */

#include "check.h"
#include "standing_rule.h"

#define S 1000000LL

int main(void)
{
	standing_rule_t r = {0};
	const int64_t first = 16 * S; /* when the third failure came */
	int64_t t;

	CASE("two failures are no reason to ask, the third is");
	CHECK(!standing_rule_failed(&r, 1 * S));
	CHECK(!standing_rule_failed(&r, 6 * S));
	CHECK(standing_rule_failed(&r, first));

	CASE("while it goes on: not again within five minutes");
	CHECK(!standing_rule_failed(&r, first + 20 * S));
	CHECK(!standing_rule_failed(&r, first + STANDING_ASK_AGAIN_US - 1));

	CASE("after five minutes again, once");
	CHECK(standing_rule_failed(&r, first + STANDING_ASK_AGAIN_US));
	CHECK(!standing_rule_failed(&r, first + STANDING_ASK_AGAIN_US + S));
	CHECK(standing_rule_failed(&r, first + 2 * STANDING_ASK_AGAIN_US));

	CASE("a session in between: the count starts again");
	t = first + 3 * STANDING_ASK_AGAIN_US;
	standing_rule_ok(&r);
	CHECK(r.failures == 0);
	CHECK(!standing_rule_failed(&r, t));
	standing_rule_ok(&r);
	CHECK(!standing_rule_failed(&r, t + S));
	CHECK(!standing_rule_failed(&r, t + 2 * S));
	CHECK(standing_rule_failed(&r, t + 3 * S)); /* three in a row */

	CASE("a broker that takes the gateway and drops it does not make it ask more often");
	standing_rule_ok(&r);
	CHECK(!standing_rule_failed(&r, t + 4 * S));
	CHECK(!standing_rule_failed(&r, t + 5 * S));
	CHECK(!standing_rule_failed(&r, t + 6 * S)); /* the third, but asked 3 s ago */
	CHECK(standing_rule_failed(&r, t + 3 * S + STANDING_ASK_AGAIN_US));

	CASE("the first time it asks at the third failure, whatever the clock says");
	r = (standing_rule_t){0};
	CHECK(!standing_rule_failed(&r, 0));
	CHECK(!standing_rule_failed(&r, 0));
	CHECK(standing_rule_failed(&r, 0));

	return t_result("t_rule");
}
