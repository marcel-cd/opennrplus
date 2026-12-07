// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The events' outbox (plan 01 4.5f, rule Q1; doc/node/sensor-app.org): an
 * event that must not be lost — a button press, motion — is kept in a ring
 * in flash and sent with QoS 1 until the backend's OnrpEventAck with its
 * numbers came: across a router that died, a gateway outage, a restart of
 * the node. The application's, not the stack's: QoS 1 ends at the gateway's
 * radio, the confirmation here comes from the backend.
 *
 * Every function in the sensor app's thread (no lock of its own).
 */

#ifndef OUTBOX_H_
#define OUTBOX_H_

#include <stdbool.h>
#include <stdint.h>

/* Load the ring (the events of before the restart go out again). */
void outbox_init(void);
/* A new event of `kind` (onrp.mesh.OnrpNodeEvent.Kind), now. A full ring
 * drops its oldest, counted. */
void outbox_put(uint8_t kind);
/* Send what is due — at most two at a time — and arm the timer for the
 * next (sensor_app_outbox_tick() then). Nothing while not a member. */
void outbox_run(void);
/* The node's sent hook: the gateway's radio confirmed that message, or
 * not within the QoS 1 lifetime. */
void outbox_sent(int handle, bool delivered);
/* The backend's OnrpEventAck: that event is done. */
void outbox_ack(uint32_t epoch, uint32_t seq);
/* Associated (again): what waited goes now. */
void outbox_link_up(void);
/* Events kept, and those a full ring dropped since it was made. */
void outbox_counts(uint32_t *pending, uint32_t *lost);

/* ---- outbox_store.c: the ring in flash (settings tree "ob") ---------------- */

struct outbox_rec {
	uint32_t seq;      /* 1.. within the ring's epoch */
	uint32_t uptime_s; /* the node's uptime at the event */
	uint16_t boot;     /* ... and the boot it was in (its age is known in that one) */
	uint8_t kind;
};

struct outbox_meta {
	uint32_t epoch;    /* drawn when the ring was made: names it to the backend */
	uint32_t next_seq;
	uint32_t lost;
	uint16_t boot;     /* counts the node's starts */
};

/* Fill *m and recs[0..n) (used[i] false: empty); false: no ring yet. */
bool outbox_store_load(struct outbox_meta *m, struct outbox_rec *recs, bool *used,
		       unsigned int n);
int outbox_store_meta(const struct outbox_meta *m);
int outbox_store_put(unsigned int slot, const struct outbox_rec *r);
int outbox_store_del(unsigned int slot);

/* sensor_app.c: the outbox's timer fired (any context): outbox_run() in the
 * app's thread. */
void sensor_app_outbox_tick(void);

#endif /* OUTBOX_H_ */
