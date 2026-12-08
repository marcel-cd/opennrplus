// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* The update file's store of a simulated device (<onrp/sim/store.h>):
 * RAM behaving as NOR flash, reads at once or later. */

#include <errno.h>
#include <string.h>

#include <onrp/sim/store.h>

static uint32_t st_capacity(void *ctx)
{
	const struct onrp_sim_store *s = ctx;

	return s->cap;
}

static int st_read(void *ctx, uint32_t off, uint8_t *buf, size_t len)
{
	struct onrp_sim_store *s = ctx;

	if (off > s->cap || len > s->cap - off || s->pending) {
		return -EINVAL;
	}
	memcpy(buf, &s->mem[off], len);
	s->reads++;
	if (s->async) {
		s->pending = true; /* the data is there; its end comes later */
		s->result = (int)len;
		return -EINPROGRESS;
	}
	return (int)len;
}

static int st_write(void *ctx, uint32_t off, const uint8_t *data, size_t len)
{
	struct onrp_sim_store *s = ctx;

	if (off > s->cap || len > s->cap - off) {
		return -EINVAL;
	}
	for (size_t i = 0; i < len; i++) {
		if (s->mem[off + i] != 0xFFU) {
			s->overwrites++;
			break;
		}
	}
	memcpy(&s->mem[off], data, len);
	s->writes++;
	return 0;
}

static int st_erase(void *ctx, uint32_t len)
{
	struct onrp_sim_store *s = ctx;

	if (len > s->cap) {
		return -ENOSPC;
	}
	memset(s->mem, 0xFF, s->cap);
	s->erases++;
	return 0;
}

void onrp_sim_store_init(struct onrp_sim_store *s, uint8_t *mem, uint32_t cap)
{
	memset(s, 0, sizeof(*s));
	s->mem = mem;
	s->cap = cap;
	memset(mem, 0xFF, cap);
	s->ops = (struct onrp_ota_store){.capacity = st_capacity, .read = st_read, .write = st_write,
					 .erase = st_erase, .ctx = s};
}

const struct onrp_ota_store *onrp_sim_store_ops(struct onrp_sim_store *s)
{
	return &s->ops;
}

bool onrp_sim_store_finish(struct onrp_sim_store *s)
{
	if (!s->pending) {
		return false;
	}
	s->pending = false;
	if (s->done != NULL) {
		s->done(s->user, s->result);
	}
	return true;
}
