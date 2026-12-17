// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/net_config/net_id.c: the Network ID a gateway makes for its
 * network keeps TS 103 636-4 4.2.3.1. */

#include "check.h"
#include "modules/net_config/net_id.h"

static const uint32_t *s_seq;
static unsigned int s_at, s_len;

static uint32_t from_seq(void)
{
	uint32_t v = s_seq[s_at < s_len ? s_at : s_len - 1U];

	s_at++;
	return v;
}

static uint32_t draw(const uint32_t *seq, unsigned int len)
{
	s_seq = seq;
	s_len = len;
	s_at = 0;
	return net_id_draw(from_seq);
}

int main(void)
{
	CASE("neither the 8 LSB nor the 24 MSB may be zero");
	CHECK(net_id_ok(0x12345678));
	CHECK(net_id_ok(0x00000101));
	CHECK(net_id_ok(0xFFFFFFFF));
	CHECK(!net_id_ok(0x00000000));
	CHECK(!net_id_ok(0x12345600)); /* 8 LSB zero */
	CHECK(!net_id_ok(0x000000AB)); /* 24 MSB zero */

	CASE("a draw that keeps the rule is taken as it is");
	static const uint32_t good[] = {0xCAFE0042};
	CHECK(draw(good, 1) == 0xCAFE0042);
	CHECK(s_at == 1);

	CASE("draws that break it are drawn again");
	static const uint32_t some_bad[] = {0x00000000, 0xABCDEF00, 0x0000007F, 0x01020304};
	CHECK(draw(some_bad, 4) == 0x01020304);
	CHECK(s_at == 4);

	CASE("a source that never gives a good one still ends with one that keeps it");
	static const uint32_t zero[] = {0};
	uint32_t id = draw(zero, 1);
	CHECK(net_id_ok(id));
	CHECK(s_at == 16);

	return t_result("t_netid");
}
