// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* modules/join_server/join_removed_list.c with random input: the list of
 * removed nodes as the flash gives it back, then removals, a cloud's
 * roster and sessions in any order. The input: the stored list's length
 * (1) and its octets, then per step what happens (1), which node (1) and
 * how much later (1, in 10 s). */

#include <stdlib.h>
#include <string.h>

#include "fuzz_common.h"
#include "modules/join_server/join_removed_list.h"

static join_removed_list_t l, back;

/* No node twice, none behind the count, the count within the list. */
static void sound(const join_removed_list_t *list)
{
	static const join_removed_node_t none;

	FUZZ_CHECK(list->count <= JOIN_REMOVED_MAX);
	for (unsigned int i = 0; i < JOIN_REMOVED_MAX; i++) {
		if (i >= list->count) {
			FUZZ_CHECK(memcmp(&list->n[i], &none, sizeof(none)) == 0);
			continue;
		}
		for (unsigned int k = 0; k < i; k++) {
			FUZZ_CHECK(memcmp(list->n[i].eui64, list->n[k].eui64, 8) != 0);
		}
	}
}

/* Stored and read back: the same nodes with the same Long RD IDs. */
static void round_trip(void)
{
	uint8_t blob[JOIN_REMOVED_BLOB_MAX + 1U];
	size_t n;

	blob[JOIN_REMOVED_BLOB_MAX] = 0xA5;
	n = join_removed_list_store(&l, blob);
	FUZZ_CHECK(n == 2U + l.count * JOIN_REMOVED_NODE_LEN && blob[JOIN_REMOVED_BLOB_MAX] == 0xA5);
	FUZZ_CHECK(join_removed_list_load(&back, blob, n) && back.count == l.count);
	for (unsigned int i = 0; i < l.count; i++) {
		FUZZ_CHECK(memcmp(back.n[i].eui64, l.n[i].eui64, 8) == 0 &&
			   back.n[i].long_rd_id == l.n[i].long_rd_id);
	}
	/* One octet less or more is no list. */
	FUZZ_CHECK(!join_removed_list_load(&back, blob, n - 1U) && back.count == 0U);
}

int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size)
{
	struct fuzz_in in = {data, size};
	size_t blob_len = fuzz_u8(&in) * 4U;
	uint8_t *blob;
	uint32_t now = 1000;

	blob_len = blob_len < in.left ? blob_len : in.left;
	blob = fuzz_copy(in.p, blob_len);
	in.p += blob_len;
	in.left -= blob_len;
	memset(&l, 0xA5, sizeof(l));
	if (!join_removed_list_load(&l, blob, blob_len)) {
		FUZZ_CHECK(l.count == 0U); /* not such a list: an empty one */
	}
	free(blob);
	sound(&l);
	round_trip();
	while (in.left > 0U) {
		uint8_t what = fuzz_u8(&in) % 6U;
		uint8_t eui64[8] = {0x02, 0, 0, 0, 0, 0, 0, fuzz_u8(&in) % 80U};
		join_removed_node_t *n = join_removed_list_find(&l, eui64);
		unsigned int count = l.count;

		now += fuzz_u8(&in) * 10U;
		if (what == 0U) {
			bool added = join_removed_list_add(&l, eui64, 0x100U + eui64[7]);

			/* Full: it takes no further node, and loses none. */
			FUZZ_CHECK(added == (n != NULL || count < JOIN_REMOVED_MAX));
			FUZZ_CHECK(l.count == count + (added && n == NULL ? 1U : 0U));
		} else if (what == 1U) {
			FUZZ_CHECK(join_removed_list_drop(&l, eui64) == (n != NULL));
			FUZZ_CHECK(join_removed_list_find(&l, eui64) == NULL);
		} else if (what == 2U) {
			join_removed_list_session(&l);
		} else if (n != NULL) {
			bool told = n->told;
			join_removed_due_t due = join_removed_list_due(n, what == 3U, now);

			/* Never out of the list before the cloud was told. */
			FUZZ_CHECK(told || due == JOIN_REMOVED_TELL);
			if (due == JOIN_REMOVED_TELL) {
				join_removed_list_told(n, now);
			} else if (due == JOIN_REMOVED_GO) {
				FUZZ_CHECK(what != 3U); /* not while the roster lists it */
				(void)join_removed_list_drop(&l, eui64);
			}
		}
		sound(&l);
	}
	round_trip();
	return 0;
}
