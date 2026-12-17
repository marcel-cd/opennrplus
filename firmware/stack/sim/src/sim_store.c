// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* The update file's store of a simulated device (<onrp/sim/store.h>):
 * RAM behaving as NOR flash, reads at once or later. */

#include <errno.h>
#include <string.h>

#include <onrp/sim/store.h>

#include "sim_priv.h"

/* A read's latency ran out (the world's event). */
static void ended(struct onrp_sim *w, struct sim_node *n, uint32_t ix, uint32_t gen)
{
	(void)n;
	if (ix < w->n_store && w->store[ix]->gen == gen) {
		(void)onrp_sim_store_finish(w->store[ix]);
	}
}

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
		if (s->w != NULL) {
			uint64_t ns = (uint64_t)s->lat_us * 1000U + (uint64_t)len * s->per_octet_ns;

			sim_sched(s->w, s->w->now + ns * ONRP_PHY_TICKS_PER_MS / 1000000U, ended, NULL,
				  s->ix, ++s->gen);
		}
		return -EINPROGRESS;
	}
	return (int)len;
}

/* What the buffer has programmed since: its room now. */
static uint32_t drained(struct onrp_sim_store *s)
{
	uint64_t now = s->w != NULL ? s->w->now : 0U;
	uint64_t done = (now - s->wr_at) * s->wr_rate / (ONRP_PHY_TICKS_PER_MS * 1000U);

	if (done != 0U) {
		s->wr_pending = done >= s->wr_pending ? 0U : s->wr_pending - (uint32_t)done;
		s->wr_at = now;
	}
	return s->wr_buf - s->wr_pending;
}

static uint32_t st_room(void *ctx)
{
	struct onrp_sim_store *s = ctx;

	return s->wr_buf != 0U ? drained(s) : UINT32_MAX;
}

static int st_write(void *ctx, uint32_t off, const uint8_t *data, size_t len)
{
	struct onrp_sim_store *s = ctx;

	if (off > s->cap || len > s->cap - off) {
		return -EINVAL;
	}
	if (s->wr_buf != 0U && drained(s) < len) {
		s->busy++;
		return -EBUSY;
	}
	s->wr_pending += s->wr_buf != 0U ? (uint32_t)len : 0U;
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

int onrp_sim_store_latency(struct onrp_sim *w, struct onrp_sim_store *s, uint32_t lat_us,
			   uint32_t per_octet_ns)
{
	if (w->n_store >= ONRP_SIM_MAX_STORES) {
		return -ENOSPC;
	}
	s->w = w;
	s->ix = w->n_store;
	s->lat_us = lat_us;
	s->per_octet_ns = per_octet_ns;
	s->async = true;
	w->store[w->n_store++] = s;
	return 0;
}

void onrp_sim_store_write_rate(struct onrp_sim *w, struct onrp_sim_store *s, uint32_t buf,
			       uint32_t rate)
{
	s->w = w;
	s->wr_buf = buf;
	s->wr_rate = rate;
	s->wr_at = w->now;
	s->ops.room = st_room;
}
