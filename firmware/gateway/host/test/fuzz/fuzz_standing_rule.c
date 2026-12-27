// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* cloud/standing_rule.c with random input: a broker that takes the
 * gateway and drops it, in any order and at any pace. The input: per
 * step what happens (1) and how much later (2, in tenths of a second). */

#include "fuzz_common.h"
#include "standing_rule.h"

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct fuzz_in in = {data, size};
	standing_rule_t r = {0};
	int64_t now = 1000000, asked_at = 0;
	unsigned int in_a_row = 0;
	bool asked = false;

	while (in.left > 0U) {
		uint8_t what = fuzz_u8(&in);

		now += (int64_t)fuzz_u16(&in) * 100000;
		if ((what & 3U) == 0U) {
			standing_rule_ok(&r);
			in_a_row = 0;
			FUZZ_CHECK(r.failures == 0U);
			continue;
		}
		in_a_row++;
		if (standing_rule_failed(&r, now)) {
			/* The cloud is asked: after three failures in a row,
			 * and not again within five minutes — whatever the
			 * broker does in between. */
			FUZZ_CHECK(in_a_row >= STANDING_FAILURES);
			FUZZ_CHECK(!asked || now - asked_at >= STANDING_ASK_AGAIN_US);
			asked = true;
			asked_at = now;
		} else {
			FUZZ_CHECK(in_a_row < STANDING_FAILURES ||
				   (asked && now - asked_at < STANDING_ASK_AGAIN_US));
		}
		FUZZ_CHECK(r.failures == in_a_row);
	}
	return 0;
}
