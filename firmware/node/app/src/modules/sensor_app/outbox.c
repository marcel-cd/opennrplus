// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The events' outbox (outbox.h; plan 01 4.5f, rule Q1).
 *
 *  - An event gets the ring's next number and is written to flash before
 *    it is sent; a full ring drops its oldest (counted, reported with the
 *    sensor report).
 *  - Sent as an OnrpNodeEvent with QoS 1, at most IN_FLIGHT at a time:
 *    the stack repeats it until the gateway's radio confirmed it.
 *  - Done only when the backend's OnrpEventAck came. None ACK_WAIT_S
 *    after the radio's confirmation — the gateway was offline, its host
 *    restarted — or QoS 1 gave up: again after a pause that doubles from
 *    RETRY_S up to RETRY_MAX_S. An association: what waits goes at once.
 *  - A repeat carries the same numbers; the backend takes each once.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>

#include <pb_encode.h>

#include <onrp/cvg/ep.h>
#include <onrp/join/crypto.h>
#include <onrp/node.h>

#include "mesh-messages_001.pb.h"
#include "node_data.h"
#include "node_mac.h"
#include "outbox.h"

LOG_MODULE_REGISTER(outbox, CONFIG_APP_LOG_LEVEL);

#define SLOTS       ((unsigned int)CONFIG_ONRP_NODE_OUTBOX_SIZE)
#define IN_FLIGHT   2U
#define ACK_WAIT_S  30U   /* the backend's confirmation after the radio's */
#define RETRY_S     60U   /* the first pause before an event goes again */
#define RETRY_MAX_S 3600U
#define BUSY_S      5U    /* no buffer, no link just now */

struct slot {
	bool used;
	struct outbox_rec rec;
	int handle;       /* in flight: the node's handle; 0 not */
	int64_t due_ms;   /* waiting: sent (again) then */
	uint8_t tries;
};

static struct slot ring[SLOTS];
static struct outbox_meta meta;

static void on_timer(struct k_timer *t)
{
	ARG_UNUSED(t);
	sensor_app_outbox_tick();
}

K_TIMER_DEFINE(outbox_timer, on_timer, NULL);

static struct slot *oldest(void)
{
	struct slot *o = NULL;

	for (unsigned int i = 0; i < SLOTS; i++) {
		if (ring[i].used && (o == NULL || ring[i].rec.seq < o->rec.seq)) {
			o = &ring[i];
		}
	}
	return o;
}

static void drop(struct slot *s)
{
	(void)outbox_store_del((unsigned int)(s - ring));
	*s = (struct slot){0};
}

void outbox_init(void)
{
	static struct outbox_rec recs[SLOTS];
	static bool used[SLOTS];
	unsigned int n = 0;

	if (!outbox_store_load(&meta, recs, used, SLOTS)) {
		uint8_t r[4];

		/* A new ring: its name drawn (never 0: "no outbox"). */
		if (onrp_join_random(r, sizeof(r)) != 0) {
			sys_put_le32(k_cycle_get_32(), r);
		}
		meta = (struct outbox_meta){.epoch = sys_get_le32(r) | 1U, .next_seq = 1};
	}
	meta.boot++;
	(void)outbox_store_meta(&meta);
	for (unsigned int i = 0; i < SLOTS; i++) {
		ring[i] = (struct slot){.used = used[i], .rec = recs[i]};
		n += used[i] ? 1U : 0U;
	}
	LOG_INF("events' outbox: %u kept from before, %u dropped so far (ring %08x, %u places)", n,
		(unsigned int)meta.lost, (unsigned int)meta.epoch, SLOTS);
}

void outbox_put(uint8_t kind)
{
	struct slot *s = NULL;

	for (unsigned int i = 0; i < SLOTS && s == NULL; i++) {
		s = ring[i].used ? NULL : &ring[i];
	}
	if (s == NULL) {
		s = oldest();
		LOG_WRN("events' outbox full: event %u dropped", (unsigned int)s->rec.seq);
		drop(s);
		meta.lost++;
	}
	*s = (struct slot){
		.used = true,
		.rec = {.seq = meta.next_seq++, .uptime_s = (uint32_t)(k_uptime_get() / 1000),
			.boot = meta.boot, .kind = kind},
	};
	/* The event first: a reset between the two writes repeats a number
	 * the backend then takes for a repeat — never a lost event. */
	if (outbox_store_put((unsigned int)(s - ring), &s->rec) != 0 ||
	    outbox_store_meta(&meta) != 0) {
		LOG_WRN("event %u: not written to flash", (unsigned int)s->rec.seq);
	}
	outbox_run();
}

static int send(const struct slot *s)
{
	static onrp_mesh_Envelope env;
	uint8_t buf[onrp_mesh_OnrpNodeEvent_size + 8];
	pb_ostream_t out = pb_ostream_from_buffer(buf, sizeof(buf));
	onrp_mesh_OnrpNodeEvent *e = &env.payload.onrp_node_event;
	uint32_t now_s = (uint32_t)(k_uptime_get() / 1000);

	memset(&env, 0, sizeof(env));
	env.which_payload = onrp_mesh_Envelope_onrp_node_event_tag;
	e->kind = (onrp_mesh_OnrpNodeEvent_Kind)s->rec.kind;
	e->uptime_s = s->rec.uptime_s;
	e->outbox_epoch = meta.epoch;
	e->seq = s->rec.seq;
	/* Its age, while the clock it was stamped with still runs. */
	e->has_age_s = s->rec.boot == meta.boot;
	e->age_s = now_s - s->rec.uptime_s;
	if (!pb_encode(&out, onrp_mesh_Envelope_fields, &env)) {
		return -ENOBUFS;
	}
	return node_data_send(ONRP_CVG_EP_ENVELOPE, ONRP_NODE_QOS_1, buf, out.bytes_written);
}

void outbox_run(void)
{
	int64_t now = k_uptime_get(), next = INT64_MAX;
	unsigned int flying = 0;

	for (unsigned int i = 0; i < SLOTS; i++) {
		flying += ring[i].used && ring[i].handle != 0 ? 1U : 0U;
	}
	/* In the order they happened. */
	for (;;) {
		struct slot *s = NULL;

		for (unsigned int i = 0; i < SLOTS; i++) {
			struct slot *x = &ring[i];

			if (x->used && x->handle == 0 && x->due_ms <= now &&
			    (s == NULL || x->rec.seq < s->rec.seq)) {
				s = x;
			}
		}
		if (s == NULL || flying >= IN_FLIGHT || !node_mac_member()) {
			break;
		}

		int h = send(s);

		if (h > 0) {
			s->handle = h;
			flying++;
			LOG_INF("event %u (kind %u) sent, QoS 1%s", (unsigned int)s->rec.seq,
				s->rec.kind, s->tries != 0 ? ", again" : "");
		} else {
			s->due_ms = now + BUSY_S * 1000; /* no buffer, no link: soon */
			break;
		}
	}
	for (unsigned int i = 0; i < SLOTS; i++) {
		if (ring[i].used && ring[i].handle == 0 && ring[i].due_ms < next) {
			next = ring[i].due_ms;
		}
	}
	if (next == INT64_MAX) {
		k_timer_stop(&outbox_timer);
	} else {
		k_timer_start(&outbox_timer, K_MSEC(next > now ? next - now : 1), K_NO_WAIT);
	}
}

void outbox_sent(int handle, bool delivered)
{
	for (unsigned int i = 0; i < SLOTS; i++) {
		struct slot *s = &ring[i];
		uint32_t pause;

		if (!s->used || s->handle != handle || handle == 0) {
			continue;
		}
		/* With the radio: the backend's turn. Not there: later. Either
		 * way it stays until the backend said so. */
		pause = MIN((delivered ? ACK_WAIT_S : RETRY_S) << MIN(s->tries, 6U), RETRY_MAX_S);
		s->handle = 0;
		s->tries += s->tries < UINT8_MAX ? 1U : 0U;
		s->due_ms = k_uptime_get() + (int64_t)pause * 1000;
		if (!delivered) {
			LOG_WRN("event %u: not confirmed by the gateway, again in %u s",
				(unsigned int)s->rec.seq, (unsigned int)pause);
		}
		break;
	}
	outbox_run();
}

void outbox_ack(uint32_t epoch, uint32_t seq)
{
	if (epoch != meta.epoch) {
		return; /* another ring's (before a wipe) */
	}
	for (unsigned int i = 0; i < SLOTS; i++) {
		if (ring[i].used && ring[i].rec.seq == seq) {
			LOG_INF("event %u: confirmed by the backend", (unsigned int)seq);
			drop(&ring[i]);
			break;
		}
	}
	outbox_run();
}

void outbox_link_up(void)
{
	for (unsigned int i = 0; i < SLOTS; i++) {
		if (ring[i].used && ring[i].handle == 0) {
			ring[i].due_ms = 0;
		}
	}
	outbox_run();
}

void outbox_counts(uint32_t *pending, uint32_t *lost)
{
	*pending = 0;
	for (unsigned int i = 0; i < SLOTS; i++) {
		*pending += ring[i].used ? 1U : 0U;
	}
	*lost = meta.lost;
}
