// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* join_ssn — see join_ssn.h. */

#include "join_ssn.h"

#define BLOCK_BITS 8U
#define BLOCK_MASK 0xFFULL

static uint64_t counter_of(uint64_t ssn)
{
	return ssn >> BLOCK_BITS;
}

static uint64_t number(uint64_t counter, uint8_t block)
{
	return (counter << BLOCK_BITS) | block;
}

uint8_t join_ssn_block(uint32_t long_first)
{
	uint32_t b = long_first >> BLOCK_BITS;

	return (long_first & BLOCK_MASK) == 0U && b >= 1U && b <= JOIN_SSN_BLOCK_MAX ? (uint8_t)b
										      : 0U;
}

uint64_t join_ssn_now(uint64_t stored, uint8_t block)
{
	return number(counter_of(stored), block);
}

uint64_t join_ssn_after(uint64_t used)
{
	return number(counter_of(used) + 1U, (uint8_t)(used & BLOCK_MASK));
}

uint64_t join_ssn_from_plain(uint64_t plain, uint8_t block)
{
	/* 0 .. plain - 1 were used: every one of them is below (plain + 1) << 8. */
	return number(plain + 1U, block);
}

uint64_t join_ssn_imported(uint64_t imported, uint64_t own, uint8_t block)
{
	uint64_t c = counter_of(imported) > counter_of(own) ? counter_of(imported)
							     : counter_of(own);

	return number(c + JOIN_SSN_AHEAD, block);
}

bool join_ssn_tell(uint64_t stored)
{
	return counter_of(stored) % JOIN_SSN_TELL_EVERY == 0U;
}

bool join_ssn_may_use(bool has_cloud, bool connected)
{
	return !has_cloud || connected;
}
