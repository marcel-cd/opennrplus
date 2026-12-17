// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/join_server/join_ssn.c: the numbers a gateway's updates to a
 * member go under — its own, whoever else holds the member's record. */

#include "check.h"
#include "modules/join_server/join_ssn.h"

#define N(counter, block) (((uint64_t)(counter) << 8) | (block))

int main(void)
{
	uint64_t s, a, b;

	CASE("the block number of a gateway's Long RD ID block");
	CHECK(join_ssn_block(0x0100) == 1);
	CHECK(join_ssn_block(0xEF00) == 239);
	CHECK(join_ssn_block(0) == 0);        /* no block: without a cloud */
	CHECK(join_ssn_block(0x0080) == 0);   /* the gateways' own IDs */
	CHECK(join_ssn_block(0xF000) == 0);   /* beyond the last block */
	CHECK(join_ssn_block(0x0101) == 0);   /* not the start of a block */
	CHECK(join_ssn_block(0x10100) == 0);

	CASE("a record made at a join: counter 0, then one more per update");
	s = 0; /* the context's number after the join */
	CHECK(join_ssn_now(s, 1) == N(0, 1));
	s = join_ssn_after(join_ssn_now(s, 1));
	CHECK(s == N(1, 1));
	CHECK(join_ssn_now(s, 1) == N(1, 1));
	s = join_ssn_after(join_ssn_now(s, 1));
	CHECK(s == N(2, 1));

	CASE("without a cloud the block is 0 and the numbers still rise");
	CHECK(join_ssn_now(0, 0) == 0);
	CHECK(join_ssn_after(0) == N(1, 0));

	CASE("two gateways never send under the same number");
	a = 0;
	b = 0;
	for (int i = 0; i < 300; i++) {
		uint64_t na = join_ssn_now(a, 7), nb = join_ssn_now(b, 8);

		CHECK(na != nb);
		CHECK((na & 0xFF) == 7 && (nb & 0xFF) == 8);
		CHECK(join_ssn_after(na) > na);
		a = join_ssn_after(na);
		if (i % 3 == 0) {
			b = join_ssn_after(nb); /* at another pace */
		}
	}
	CHECK(a == N(300, 7) && b == N(100, 8));

	CASE("a block that changed: the counter goes on, never back");
	s = N(41, 5); /* stored under block 5, not used yet */
	CHECK(join_ssn_now(s, 9) == N(41, 9));
	CHECK(join_ssn_after(N(41, 9)) == N(42, 9));

	CASE("a record stored with a plain number comes above every number used");
	CHECK(join_ssn_from_plain(0, 1) == N(1, 1));     /* none used */
	CHECK(join_ssn_from_plain(1, 1) == N(2, 1));     /* 0 used */
	CHECK(join_ssn_from_plain(255, 3) > 254);
	CHECK(join_ssn_from_plain(70000, 3) == N(70001, 3));
	CHECK(join_ssn_from_plain(70000, 3) > 69999);
	CHECK(join_ssn_from_plain(5, 0) == N(6, 0));     /* without a cloud */

	CASE("a record from the cloud starts 16 counters on, in this gateway's block");
	CHECK(join_ssn_imported(N(0, 1), 0, 2) == N(16, 2));
	CHECK(join_ssn_imported(N(40, 1), 0, 2) == N(56, 2));
	CHECK(join_ssn_imported(N(40, 239), 0, 1) > N(55, 239)); /* above 15 more of the other's */

	CASE("its own record for the same member: never below its own numbers");
	CHECK(join_ssn_imported(N(40, 1), N(90, 2), 2) == N(106, 2));
	CHECK(join_ssn_imported(N(90, 1), N(40, 2), 2) == N(106, 2));
	s = N(12, 2); /* asked again and given the same record: on, not back */
	CHECK(join_ssn_imported(N(3, 2), s, 2) == N(28, 2));
	CHECK(join_ssn_imported(N(3, 2), N(28, 2), 2) == N(44, 2));

	CASE("the counter's 32 bits fill the Partial IV's 40; beyond, nothing is sent");
	CHECK(join_ssn_now(N(0xFFFFFFFFu, 0), 239) == 0xFFFFFFFFEFull);
	CHECK(join_ssn_after(N(0xFFFFFFFFu, 239)) >= (1ULL << 40)); /* the library refuses it */
	CHECK(join_ssn_imported(N(0xFFFFFFF0u, 1), 0, 1) >= (1ULL << 40));

	CASE("the cloud is told the record every 8 counters, so it is never 16 behind");
	{
		int told = 0, since = 0, most = 0;

		s = join_ssn_imported(N(3, 1), 0, 2);
		for (int i = 0; i < 64; i++) {
			s = join_ssn_after(join_ssn_now(s, 2));
			since++;
			if (join_ssn_tell(s)) {
				told++;
				most = since > most ? since : most;
				since = 0;
			}
		}
		CHECK(told == 8);
		CHECK(most <= (int)JOIN_SSN_TELL_EVERY);
		CHECK(JOIN_SSN_TELL_EVERY < JOIN_SSN_AHEAD);
	}

	CASE("a gateway of a cloud uses no number while it cannot tell the cloud");
	CHECK(join_ssn_may_use(true, true));
	CHECK(!join_ssn_may_use(true, false));
	CHECK(join_ssn_may_use(false, false)); /* without a cloud: no record is handed on */
	CHECK(join_ssn_may_use(false, true));

	CASE("so the record the cloud has stays within the margin of a gateway that takes over");
	{
		uint64_t told = N(0, 2); /* what the cloud has */
		bool connected = true;

		s = N(0, 2);
		for (int i = 0; i < 100; i++) {
			connected = i % 10 < 6; /* the broker comes and goes */
			if (!join_ssn_may_use(true, connected)) {
				continue; /* the update waits */
			}
			s = join_ssn_after(join_ssn_now(s, 2));
			if (connected && join_ssn_tell(s)) {
				told = s; /* the report reaches the cloud */
			}
			/* Another gateway that takes over now starts above every number used. */
			CHECK(join_ssn_imported(told, 0, 2) > s - 256);
		}
	}

	return t_result("t_ssn");
}
