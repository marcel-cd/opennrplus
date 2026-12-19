// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * modules/mesh_relay/peer_hold.c: messages between nodes under different
 * gateways the host holds while the cloud is out of reach (rule D2). In
 * order, with how long each was held; one past its time goes to `gone`
 * and the next is taken; when full the oldest go. peer_frame.c: the
 * radio's `N` / `T` and `W` frames read and made, and how long each may
 * still be held.
 */

#include <string.h>

#include "check.h"
#include "modules/mesh_relay/peer_frame.h"
#include "modules/mesh_relay/peer_hold.h"

static uint8_t mem[200];
static struct peer_hold p;
static unsigned int n_gone;
static uint8_t last_gone;

static void gone(const uint8_t *f, size_t len, void *user)
{
	(void)user;
	n_gone++;
	last_gone = len > 0 ? f[1] : 0U;
}

static size_t frame(uint8_t *f, uint8_t id, size_t len)
{
	memset(f, id, len);
	f[0] = 'N';
	f[1] = id;
	return len;
}

int main(void)
{
	uint8_t f[64], out[64 + PEER_HOLD_REC_HDR];
	uint32_t held = 0;

	CASE("in order, each with how long it was held");
	peer_hold_init(&p, mem, sizeof(mem));
	CHECK(peer_hold_take(&p, 0, out, sizeof(out), &held, gone, NULL) == 0);
	CHECK(peer_hold_put(&p, 1000, 300000, f, frame(f, 1, 20)));
	CHECK(peer_hold_put(&p, 3000, 300000, f, frame(f, 2, 30)));
	CHECK(peer_hold_count(&p) == 2);
	CHECK(peer_hold_take(&p, 5000, out, sizeof(out), &held, gone, NULL) == 20);
	CHECK(out[0] == 'N' && out[1] == 1 && out[19] == 1 && held == 4000);
	CHECK(peer_hold_take(&p, 5000, out, sizeof(out), &held, gone, NULL) == 30);
	CHECK(out[1] == 2 && held == 2000);
	CHECK(peer_hold_take(&p, 5000, out, sizeof(out), &held, gone, NULL) == 0);

	CASE("one past its time goes to gone, the next is taken");
	n_gone = 0;
	CHECK(peer_hold_put(&p, 0, 1000, f, frame(f, 3, 10)));
	CHECK(peer_hold_put(&p, 0, 9000, f, frame(f, 4, 10)));
	CHECK(peer_hold_take(&p, 1000, out, sizeof(out), &held, gone, NULL) == 10);
	CHECK(out[1] == 4 && held == 1000);
	CHECK(n_gone == 1 && last_gone == 3 && p.expired == 1);

	CASE("all past their time: none, each told");
	n_gone = 0;
	CHECK(peer_hold_put(&p, 0, 10, f, frame(f, 5, 10)));
	CHECK(peer_hold_put(&p, 0, 10, f, frame(f, 6, 10)));
	CHECK(peer_hold_take(&p, 50, out, sizeof(out), &held, NULL, NULL) == 0);
	CHECK(peer_hold_count(&p) == 0 && p.expired == 3);

	CASE("full: the oldest go");
	for (uint8_t i = 10; i < 20; i++) {
		CHECK(peer_hold_put(&p, i, 300000, f, frame(f, i, 40)));
	}
	CHECK(peer_hold_count(&p) < 10 && p.h.dropped > 0);
	CHECK(peer_hold_take(&p, 100, out, sizeof(out), &held, gone, NULL) == 40);
	CHECK(out[1] > 10);
	CHECK(!peer_hold_put(&p, 0, 1, f, 0));

	CASE("frames: a message made and read again, its time left");
	{
		const struct peer_frame m = {.from = 0x201, .to = 0x311, .ep = 0x1C74, .qos = 1,
					     .num = 0x1234, .hops = 3, .age_ms = 1000,
					     .life_ms = 300000};
		struct peer_frame r;
		uint8_t t[PEER_MSG_HDR + 4] = {0};

		peer_frame_put_msg(t, 'N', &m);
		memcpy(&t[PEER_MSG_HDR], "abcd", 4);
		CHECK(peer_frame_msg(t, sizeof(t), &r));
		CHECK(r.from == 0x201 && r.to == 0x311 && r.ep == 0x1C74 && r.qos == 1);
		CHECK(r.num == 0x1234 && r.hops == 3 && r.age_ms == 1000 && r.life_ms == 300000);
		CHECK(r.len == 4 && memcmp(r.data, "abcd", 4) == 0);
		CHECK(t[9] == 0x74 && t[10] == 0x1C); /* little-endian */
		CHECK(peer_frame_left(t, sizeof(t), 9000) == 290000);
		CHECK(peer_frame_left(t, sizeof(t), 299000) == 0);
		CHECK(!peer_frame_msg(t, PEER_MSG_HDR - 1, &r) && !peer_frame_word(t, sizeof(t), &r));
		t[0] = 'T';
		CHECK(peer_frame_msg(t, sizeof(t), &r));
		peer_frame_put_msg(t, 'N', &(struct peer_frame){.age_ms = PEER_AGE_UNKNOWN,
								  .life_ms = 5000});
		CHECK(peer_frame_left(t, sizeof(t), 1000) == 4000);
	}

	CASE("frames: a word made and read again");
	{
		uint8_t w[PEER_WORD_LEN];
		struct peer_frame r;

		peer_frame_put_word(w, 0x201, 7, true, 300000);
		CHECK(peer_frame_word(w, sizeof(w), &r));
		CHECK(r.to == 0x201 && r.num == 7 && r.qos == 1 && r.life_ms == 300000);
		CHECK(peer_frame_left(w, sizeof(w), 100000) == 200000);
		peer_frame_put_word(w, 0x201, 7, false, 300000);
		CHECK(peer_frame_word(w, sizeof(w), &r) && r.qos == 0);
		CHECK(!peer_frame_msg(w, sizeof(w), &r));
	}
	return t_result("t_peer_hold");
}
