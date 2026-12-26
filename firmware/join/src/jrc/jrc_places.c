// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The join server's places (jrc.h): the pledges that got message_2 and
 * have proved nothing yet, and the proven nodes that were told
 * "pending". Who gets one, who gives way, when one is over.
 */

#include <string.h>

#include "jrc_priv.h"

/* C_R: one octet, a CBOR negative integer (0x20..0x37), so it never
 * equals a pledge's C_I (0x00..0x17, pledge.c): RFC 9528 A.1 wants
 * C_I != C_R, as they become the OSCORE Sender IDs. A run is found by the
 * pledge's name and its C_R, so two of the same name differ in it. */
#define C_R_FIRST 0x20U
#define C_R_COUNT 24U
_Static_assert(ONRP_JRC_PER_PEER + ONRP_JRC_SESSIONS < C_R_COUNT, "a C_R for a name on its path");

/* A table of places as its `at`s, each step octets from the one before. */
struct table {
	uint8_t *first;
	size_t step, n;
	uint32_t life_ms;
};

static struct table waiting(struct onrp_jrc *j)
{
	return (struct table){(uint8_t *)&j->w[0].at, sizeof(j->w[0]), j->cfg->n_waiting,
			      j->cfg->unproven_ms};
}

static struct table sessions(struct onrp_jrc *j)
{
	return (struct table){(uint8_t *)&j->s[0].at, sizeof(j->s[0]), ONRP_JRC_SESSIONS,
			      j->cfg->session_ms};
}

static struct onrp_jrc_place *place(const struct table *t, size_t i)
{
	return (struct onrp_jrc_place *)(void *)&t->first[i * t->step];
}

static uint32_t age(const struct onrp_jrc_place *p, uint32_t now_ms)
{
	return now_ms - p->ms;
}

/* Its time is the one it was given when it was taken: a longer one in the
 * settings since does not bring a run back. */
static bool live(const struct onrp_jrc_place *p, uint32_t now_ms)
{
	return p->used && age(p, now_ms) < p->life_ms;
}

/* The live places of a path; with peer, only that pledge's. */
static size_t held(const struct table *t, uint64_t via, const uint64_t *peer, uint32_t now_ms)
{
	size_t n = 0;

	for (size_t i = 0; i < t->n; i++) {
		const struct onrp_jrc_place *p = place(t, i);

		n += live(p, now_ms) && p->via == via &&
				     (peer == NULL || p->peer == *peer)
			     ? 1U
			     : 0U;
	}
	return n;
}

/* A free place, else the oldest one of the path that has the most. */
static size_t free_or_oldest(const struct table *t, uint32_t now_ms)
{
	size_t at = 0, most = 0;

	for (size_t i = 0; i < t->n; i++) {
		const struct onrp_jrc_place *p = place(t, i);

		if (!live(p, now_ms)) {
			return i;
		}
		size_t n = held(t, p->via, NULL, now_ms);

		if (n > most || (n == most && age(p, now_ms) > age(place(t, at), now_ms))) {
			most = n;
			at = i;
		}
	}
	return at;
}

/* The pledge's own newest place: a node that starts over needs its last
 * run only, and a stranger under its name must not end its first. */
static size_t own_newest(const struct table *t, const struct jrc_from *f)
{
	size_t at = t->n;

	for (size_t i = 0; i < t->n; i++) {
		const struct onrp_jrc_place *p = place(t, i);

		if (live(p, f->now_ms) && p->via == f->via && p->peer == f->peer &&
		    (at == t->n || (int32_t)(p->nth - place(t, at)->nth) > 0)) {
			at = i; /* taken later, also in the same millisecond */
		}
	}
	return at;
}

/* The place a message_1 of this pledge gets: its own newest if it has
 * two on this path, else a free one; t->n: none, nobody gives way. */
static size_t place_for(const struct table *t, const struct jrc_from *f)
{
	if (held(t, f->via, &f->peer, f->now_ms) >= ONRP_JRC_PER_PEER) {
		return own_newest(t, f);
	}
	for (size_t i = 0; i < t->n; i++) {
		if (!live(place(t, i), f->now_ms)) {
			return i;
		}
	}
	return t->n;
}

bool jrc_wait_room(struct onrp_jrc *j, const struct jrc_from *f)
{
	const struct table t = waiting(j);

	return place_for(&t, f) < t.n;
}

struct onrp_jrc_waiting *jrc_wait_take(struct onrp_jrc *j, const struct jrc_from *f)
{
	const struct table t = waiting(j);
	size_t at = place_for(&t, f);
	struct onrp_jrc_waiting *w = at < t.n ? &j->w[at] : NULL;

	if (w != NULL) {
		jrc_wait_free(w);
		w->at = (struct onrp_jrc_place){.used = true, .ms = f->now_ms,
						.life_ms = t.life_ms, .nth = j->taken++,
						.via = f->via, .peer = f->peer};
	}
	return w;
}

static bool same_node(const struct onrp_jrc_node *a, const struct onrp_jrc_node *b)
{
	return memcmp(a->eui64, b->eui64, sizeof(a->eui64)) == 0 &&
	       memcmp(a->x, b->x, sizeof(a->x)) == 0 && memcmp(a->y, b->y, sizeof(a->y)) == 0;
}

struct onrp_jrc_session *jrc_session_take(struct onrp_jrc *j, const struct jrc_from *f,
					  const struct onrp_jrc_node *node)
{
	const struct table t = sessions(j);

	jrc_session_done(j, node);

	struct onrp_jrc_session *s = &j->s[free_or_oldest(&t, f->now_ms)];

	jrc_session_free(s);
	s->at = (struct onrp_jrc_place){.used = true, .ms = f->now_ms, .life_ms = t.life_ms,
					.nth = j->taken++, .via = f->via, .peer = f->peer};
	return s;
}

struct onrp_jrc_waiting *jrc_wait_find(struct onrp_jrc *j, const struct jrc_from *f, uint8_t c_r)
{
	struct onrp_jrc_waiting *other = NULL; /* over another path */

	for (size_t i = 0; i < j->cfg->n_waiting; i++) {
		struct onrp_jrc_waiting *w = &j->w[i];

		if (live(&w->at, f->now_ms) && w->at.peer == f->peer &&
		    w->edhoc.c_own[0] == c_r) {
			if (w->at.via == f->via) {
				return w;
			}
			other = w;
		}
	}
	return other;
}

struct onrp_jrc_session *jrc_session_find(struct onrp_jrc *j, const struct jrc_from *f, uint8_t c_r)
{
	for (size_t i = 0; i < ONRP_JRC_SESSIONS; i++) {
		struct onrp_jrc_session *s = &j->s[i];

		if (live(&s->at, f->now_ms) && s->at.peer == f->peer &&
		    s->osc.recipient_id[0] == c_r) {
			return s;
		}
	}
	return NULL;
}

/* In use under the pledge's name: over any path, or over its own only. */
static bool cid_taken(const struct onrp_jrc *j, const struct jrc_from *f, uint8_t c_r,
		      bool any_path)
{
	for (size_t i = 0; i < j->cfg->n_waiting; i++) {
		const struct onrp_jrc_waiting *w = &j->w[i];

		if (w->at.used && w->at.peer == f->peer && (any_path || w->at.via == f->via) &&
		    w->edhoc.c_own[0] == c_r) {
			return true;
		}
	}
	for (size_t i = 0; i < ONRP_JRC_SESSIONS; i++) {
		if (j->s[i].at.used && j->s[i].at.peer == f->peer &&
		    j->s[i].osc.recipient_id[0] == c_r) {
			return true;
		}
	}
	return false;
}

uint8_t jrc_new_cid(struct onrp_jrc *j, const struct jrc_from *f)
{
	uint8_t c_r = C_R_FIRST;

	/* Somebody may use one name over more paths than there are values:
	 * then one that is free on this path, and there always is one. */
	for (unsigned int i = 0; i < 2U * C_R_COUNT; i++) {
		c_r = (uint8_t)(C_R_FIRST + j->next_cid);
		j->next_cid = (uint8_t)((j->next_cid + 1U) % C_R_COUNT); /* each value in turn */
		if (!cid_taken(j, f, c_r, i < C_R_COUNT)) {
			break;
		}
	}
	return c_r;
}

void jrc_wait_free(struct onrp_jrc_waiting *w)
{
	memset(w, 0, sizeof(*w)); /* the run's keys */
}

void jrc_session_free(struct onrp_jrc_session *s)
{
	onrp_oscore_wipe(&s->osc);
	memset(s, 0, sizeof(*s));
}

void jrc_wait_done(struct onrp_jrc *j, const struct jrc_from *f)
{
	for (size_t i = 0; i < j->cfg->n_waiting; i++) {
		if (j->w[i].at.used && j->w[i].at.via == f->via && j->w[i].at.peer == f->peer) {
			jrc_wait_free(&j->w[i]);
		}
	}
}

void jrc_session_done(struct onrp_jrc *j, const struct onrp_jrc_node *node)
{
	for (size_t i = 0; i < ONRP_JRC_SESSIONS; i++) {
		if (j->s[i].at.used && same_node(&j->s[i].node, node)) {
			jrc_session_free(&j->s[i]);
		}
	}
}

uint32_t onrp_jrc_sweep(struct onrp_jrc *j, uint32_t now_ms)
{
	const struct table both[] = {waiting(j), sessions(j)};
	uint32_t next = 0;

	for (size_t k = 0; k < 2U; k++) {
		for (size_t i = 0; i < both[k].n; i++) {
			struct onrp_jrc_place *p = place(&both[k], i);

			if (!p->used) {
				continue;
			}
			if (!live(p, now_ms)) {
				if (k == 0U) {
					jrc_wait_free(&j->w[i]);
				} else {
					jrc_session_free(&j->s[i]);
				}
			} else if (next == 0U || p->life_ms - age(p, now_ms) < next) {
				next = p->life_ms - age(p, now_ms);
			}
		}
	}
	return next;
}

void onrp_jrc_drop(struct onrp_jrc *j, uint64_t peer)
{
	jrc_wait_done(j, &(struct jrc_from){.via = 0, .peer = peer});
}

unsigned int onrp_jrc_active(const struct onrp_jrc *j, uint32_t now_ms)
{
	unsigned int n = 0;

	for (size_t i = 0; i < j->cfg->n_waiting; i++) {
		n += live(&j->w[i].at, now_ms) ? 1U : 0U;
	}
	for (size_t i = 0; i < ONRP_JRC_SESSIONS; i++) {
		n += live(&j->s[i].at, now_ms) ? 1U : 0U;
	}
	return n;
}

void onrp_jrc_wipe(struct onrp_jrc *j)
{
	for (size_t i = 0; i < j->cfg->n_waiting; i++) {
		jrc_wait_free(&j->w[i]);
	}
	for (size_t i = 0; i < ONRP_JRC_SESSIONS; i++) {
		jrc_session_free(&j->s[i]);
	}
	onrp_edhoc_wipe(&j->run);
}
