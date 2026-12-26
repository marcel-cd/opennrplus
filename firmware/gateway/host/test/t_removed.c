// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/join_server/join_removed_list.c: the nodes removed at the
 * gateway that its cloud does not know of yet — in the flash and back,
 * a list that is full, a blob that is none, and when the cloud is told
 * and a node goes. What the join server does with them: t_kept_out.c. */

#include <string.h>

#include "check.h"
#include "modules/join_server/join_removed_list.h"

static join_removed_list_t l;
static uint8_t blob[JOIN_REMOVED_BLOB_MAX + 1U];

static const uint8_t *eui(int i)
{
	static uint8_t e[8];

	memset(e, 0, sizeof(e));
	e[0] = 0x12;
	e[7] = (uint8_t)i;
	return e;
}

static void test_store(void)
{
	size_t len;

	CASE("into the flash and back: every node with its Long RD ID");
	CHECK(join_removed_list_add(&l, eui(1), 0x0102));
	CHECK(join_removed_list_add(&l, eui(2), 0xAABBCCDD));
	len = join_removed_list_store(&l, blob);
	CHECK(len == 2U + 2U * JOIN_REMOVED_NODE_LEN);
	memset(&l, 0xEE, sizeof(l));
	CHECK(join_removed_list_load(&l, blob, len));
	CHECK(l.count == 2 && join_removed_list_find(&l, eui(1))->long_rd_id == 0x0102);
	CHECK(join_removed_list_find(&l, eui(2))->long_rd_id == 0xAABBCCDD);
	CHECK(!join_removed_list_find(&l, eui(2))->told); /* after a restart: told anew */
	CHECK(join_removed_list_find(&l, eui(3)) == NULL);

	CASE("a blob that is no such list: none, whatever it says");
	CHECK(!join_removed_list_load(&l, blob, 0) && l.count == 0);
	CHECK(!join_removed_list_load(&l, blob, 1));
	CHECK(!join_removed_list_load(&l, blob, len - 1U));
	CHECK(!join_removed_list_load(&l, blob, len + 1U));
	blob[1] = JOIN_REMOVED_MAX + 1U;
	CHECK(!join_removed_list_load(&l, blob, 2U + blob[1] * (size_t)JOIN_REMOVED_NODE_LEN));
	blob[1] = 0xFF;
	CHECK(!join_removed_list_load(&l, blob, len) && l.count == 0);
	blob[1] = 2;
	blob[0] = 2;
	CHECK(!join_removed_list_load(&l, blob, len)); /* a later version */
	blob[0] = 1;
	CHECK(join_removed_list_load(&l, blob, len) && l.count == 2);

	CASE("a node twice in it: once");
	memcpy(&blob[2U + JOIN_REMOVED_NODE_LEN], &blob[2], JOIN_REMOVED_NODE_LEN);
	CHECK(join_removed_list_load(&l, blob, len) && l.count == 1);
}

static void test_full(void)
{
	memset(&l, 0, sizeof(l));
	CASE("full: no further one, and none of the others goes for it");
	for (unsigned int i = 0; i < JOIN_REMOVED_MAX; i++) {
		CHECK(join_removed_list_add(&l, eui((int)i), 0x0200 + i));
	}
	CHECK(!join_removed_list_add(&l, eui(200), 1));
	CHECK(l.count == JOIN_REMOVED_MAX && join_removed_list_find(&l, eui(200)) == NULL);
	CHECK(join_removed_list_store(&l, blob) == JOIN_REMOVED_BLOB_MAX);
	CHECK(join_removed_list_load(&l, blob, JOIN_REMOVED_BLOB_MAX));
	for (unsigned int i = 0; i < JOIN_REMOVED_MAX; i++) {
		CHECK(join_removed_list_find(&l, eui((int)i)) != NULL);
	}

	CASE("one that is in it comes again also when it is full");
	CHECK(join_removed_list_add(&l, eui(7), 0x0999));
	CHECK(join_removed_list_find(&l, eui(7))->long_rd_id == 0x0999);

	CASE("one out makes room for one; the others stay");
	CHECK(join_removed_list_drop(&l, eui(0)));
	CHECK(!join_removed_list_drop(&l, eui(0)));
	CHECK(join_removed_list_find(&l, eui(63)) != NULL);
	CHECK(join_removed_list_add(&l, eui(200), 1) && l.count == JOIN_REMOVED_MAX);
}

static void test_due(void)
{
	join_removed_node_t *n;

	memset(&l, 0, sizeof(l));
	(void)join_removed_list_add(&l, eui(1), 0x0102);
	n = join_removed_list_find(&l, eui(1));

	CASE("the cloud is told first, whatever its roster says");
	CHECK(join_removed_list_due(n, true, 5) == JOIN_REMOVED_TELL);
	CHECK(join_removed_list_due(n, false, 5) == JOIN_REMOVED_TELL);

	CASE("told and still listed: the roster will follow; long after: told again");
	join_removed_list_told(n, 10);
	CHECK(join_removed_list_due(n, true, 10) == JOIN_REMOVED_WAIT);
	CHECK(join_removed_list_due(n, true, 309) == JOIN_REMOVED_WAIT);
	CHECK(join_removed_list_due(n, true, 310) == JOIN_REMOVED_TELL);

	CASE("listed when it was told or later, then no more: the cloud took it");
	join_removed_list_told(n, 310);
	CHECK(join_removed_list_due(n, false, 311) == JOIN_REMOVED_GO);
	join_removed_list_session(&l);
	CHECK(join_removed_list_due(n, true, 320) == JOIN_REMOVED_TELL);
	join_removed_list_told(n, 320);
	CHECK(join_removed_list_due(n, false, 321) == JOIN_REMOVED_GO);

	CASE("a new session with the cloud: told anew, the roster from before counts for nothing");
	join_removed_list_session(&l);
	CHECK(join_removed_list_due(n, false, 400) == JOIN_REMOVED_TELL);

	CASE("never listed since it was told: the roster may be older than that, for a while");
	join_removed_list_told(n, 400);
	CHECK(join_removed_list_due(n, false, 401) == JOIN_REMOVED_WAIT);
	CHECK(join_removed_list_due(n, false, 429) == JOIN_REMOVED_WAIT);
	CHECK(join_removed_list_due(n, false, 430) == JOIN_REMOVED_GO);

	CASE("removed once more: told anew");
	(void)join_removed_list_add(&l, eui(1), 0x0103);
	CHECK(l.count == 1 && join_removed_list_due(n, false, 1000) == JOIN_REMOVED_TELL);
}

int main(void)
{
	test_store();
	test_full();
	test_due();
	return t_result("t_removed");
}
