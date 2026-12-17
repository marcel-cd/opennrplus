// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * modules/mqtt/pub_hold.c: the messages the host keeps while it cannot
 * reach the broker. In order; across the end of its memory; the oldest go
 * for a newer one; one that can never fit is refused.
 */

#include <string.h>

#include "check.h"
#include "modules/mqtt/pub_hold.h"

static uint8_t mem[64];
static struct pub_hold h;

static void fill(uint8_t *b, size_t n, uint8_t v)
{
	memset(b, v, n);
}

static bool is(const uint8_t *b, size_t n, uint8_t v)
{
	for (size_t i = 0; i < n; i++) {
		if (b[i] != v) {
			return false;
		}
	}
	return true;
}

int main(void)
{
	uint8_t in[80], out[80];

	CASE("in order");
	pub_hold_init(&h, mem, sizeof(mem));
	CHECK(pub_hold_next(&h) == 0 && pub_hold_take(&h, out, sizeof(out)) == 0);
	fill(in, 10, 1);
	CHECK(pub_hold_put(&h, in, 10));
	fill(in, 20, 2);
	CHECK(pub_hold_put(&h, in, 20));
	CHECK(h.count == 2 && pub_hold_next(&h) == 10);
	CHECK(pub_hold_take(&h, out, sizeof(out)) == 10 && is(out, 10, 1));
	CHECK(pub_hold_take(&h, out, sizeof(out)) == 20 && is(out, 20, 2));
	CHECK(h.count == 0 && h.used == 0 && h.dropped == 0);

	CASE("across the end of its memory");
	for (uint8_t i = 3; i < 40; i++) { /* 23 octets each: the ring turns */
		fill(in, 19, i);
		CHECK(pub_hold_put(&h, in, 19));
		CHECK(pub_hold_take(&h, out, sizeof(out)) == 19 && is(out, 19, i));
	}
	CHECK(h.count == 0 && h.dropped == 0);

	CASE("the oldest go for a newer one");
	for (uint8_t i = 1; i <= 5; i++) { /* 5 x 20 octets into 64: two fit */
		fill(in, 16, i);
		CHECK(pub_hold_put(&h, in, 16));
	}
	CHECK(h.count == 3 && h.dropped == 2);
	CHECK(pub_hold_take(&h, out, sizeof(out)) == 16 && is(out, 16, 3));
	CHECK(pub_hold_take(&h, out, sizeof(out)) == 16 && is(out, 16, 4));
	CHECK(pub_hold_take(&h, out, sizeof(out)) == 16 && is(out, 16, 5));

	CASE("a record that fills it, one too long, an empty one");
	fill(in, 60, 9);
	CHECK(pub_hold_put(&h, in, 60));
	CHECK(pub_hold_take(&h, out, 59) == 0 && h.count == 1); /* out too small: it stays */
	CHECK(pub_hold_take(&h, out, sizeof(out)) == 60 && is(out, 60, 9));
	CHECK(!pub_hold_put(&h, in, 61) && !pub_hold_put(&h, in, 0) && h.count == 0);

	CASE("no memory: keeps nothing");
	pub_hold_init(&h, NULL, 100);
	CHECK(!pub_hold_put(&h, in, 4) && pub_hold_next(&h) == 0);
	return t_result("t_hold");
}
