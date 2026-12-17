// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   pub_hold.c
 * @brief  The list of kept messages (pub_hold.h): records one after the
 *         other in a ring, each behind its length (4 octets, as stored).
 */
#include "pub_hold.h"

#include <string.h>

#define LEN_OCTETS sizeof(uint32_t)

/* n octets at ring position pos, to or from the block. */
static void ring(struct pub_hold *h, size_t pos, void *buf, size_t n, bool write)
{
	size_t at = pos % h->cap, first = n < h->cap - at ? n : h->cap - at;

	if (write) {
		memcpy(&h->mem[at], buf, first);
		memcpy(h->mem, (uint8_t *)buf + first, n - first);
	} else {
		memcpy(buf, &h->mem[at], first);
		memcpy((uint8_t *)buf + first, h->mem, n - first);
	}
}

void pub_hold_init(struct pub_hold *h, uint8_t *mem, size_t cap)
{
	*h = (struct pub_hold){.mem = mem, .cap = mem != NULL ? cap : 0};
}

size_t pub_hold_next(const struct pub_hold *h)
{
	uint32_t len = 0;

	if (h->count != 0) {
		ring((struct pub_hold *)h, h->head, &len, LEN_OCTETS, false);
	}
	return len;
}

static void drop_oldest(struct pub_hold *h)
{
	size_t all = LEN_OCTETS + pub_hold_next(h);

	h->head = (h->head + all) % h->cap;
	h->used -= all;
	h->count--;
}

bool pub_hold_put(struct pub_hold *h, const void *rec, size_t len)
{
	uint32_t l = (uint32_t)len;

	if (len == 0 || h->cap < LEN_OCTETS || len > h->cap - LEN_OCTETS) {
		return false;
	}
	while (h->used + LEN_OCTETS + len > h->cap) {
		drop_oldest(h);
		h->dropped++;
	}
	ring(h, h->head + h->used, &l, LEN_OCTETS, true);
	ring(h, h->head + h->used + LEN_OCTETS, (void *)rec, len, true);
	h->used += LEN_OCTETS + len;
	h->count++;
	return true;
}

size_t pub_hold_take(struct pub_hold *h, void *out, size_t cap)
{
	size_t len = pub_hold_next(h);

	if (len == 0 || len > cap) {
		return 0;
	}
	ring(h, h->head + LEN_OCTETS, out, len, false);
	drop_oldest(h);
	return len;
}
