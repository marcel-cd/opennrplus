// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The join server's updates to its members (doc/
 * architecture.org K2, C1): every joined node gets what it lacks — the
 * newest MAC pair to hold, the switch once the gateways seal with it (the
 * network's settings go by the configuration data instead, from parent to
 * child, rule C1: the radio's gw_mac.c); onrp_member_plan() decides from the
 * network's state (net_config) and the node's record (join_osc.c). A
 * Parameter Update over the OSCORE context of its join, as a `D` frame on
 * the CoJP endpoint (it is a member: MAC-secured), again every
 * rekey.retry_s until it answers. Its answer — 2.04, or 4.00 for a
 * configuration it refuses, which it then does not get again — updates
 * the record; a new pair is reported (JoinNode CHANGE_KEYS: the cloud
 * switches when every node holds it), any other answer as CHANGE_RECORD:
 * the cloud keeps the node's record for the gateway that serves it next.
 * One update out: join_update_send.c; who left the fewest unanswered gets
 * the next one, then who was heard here last. An update that stays
 * unanswered is told to join_need.c: the record may have moved on at
 * another gateway, and a node that answers none gives up its place among
 * the ones in flight until it is heard again. An answer makes room for the
 * next node at once: a full gateway's nodes all get a new pair well within
 * rekey.switch_s.
 *
 * A gateway of a cloud sends no update while it has no broker session
 * (join_server_may_send()); the scan runs again with each session — the
 * first after a start too, so a member that lacked something before the
 * reset gets it. The end of a join: join_joined.c. All on the join task.
 * Keys never logged.
 *
 * A key change may start over while its pair is handed out: another pair
 * comes under the same Key Index, and the records have lost that index
 * before it is stored (join_server_pair_changes()). The updates out then
 * carry the pair from before: they are dropped, and an answer to one of
 * them that comes late counts for nothing. The node takes the new pair
 * over the one it has under the index; an update with the old one that is
 * still on its way cannot undo that, its number lies below the node's
 * replay window (the numbers rise by 256, join_ssn.h).
 */

#include <errno.h>
#include <stdatomic.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"

#include <onrp/join/member.h>

#include "cloud/identity.h"
#include "join_priv.h"
#include "join_report.h"
#include "join_ssn.h"
#include "modules/mqtt/mqtt.h"
#include "modules/net_config/net_config.h"

static const char *TAG = "join_update";

#define IN_FLIGHT 4U    /* updates out at a time */
#define SLACK_MS  1000  /* a scan due at the retry time frees the flights of the last */

typedef struct {
	bool used;
	uint8_t eui64[8];
	uint32_t long_rd_id;
	struct onrp_member_plan plan;
	struct onrp_member_net net;
	int64_t sent_ms;
	unsigned int pairs; /* net_config_pairs() when the pair was read */
	struct onrp_oscore_bind bind;
} flight_t;

typedef struct {
	join_registry_entry_t e;
	struct onrp_member_plan p;
	uint8_t tries; /* updates it left unanswered in a row */
} next_t;

/* The network as the members must have it, with the newest pair. */
typedef struct {
	struct onrp_member_net net;
	uint8_t c[16], i[16];
	unsigned int pairs;
	bool behind; /* one still lacks something */
	next_t next[IN_FLIGHT]; /* the ones to send to, n of them */
	unsigned int n;
} scan_t;

static flight_t s_fl[IN_FLIGHT];
static int64_t s_due_ms; /* the next scan, 0: none */
static atomic_bool s_asked; /* a scan asked for by another task */

static int64_t now_ms(void)
{
	return esp_timer_get_time() / 1000;
}

static uint32_t retry_ms(void)
{
	struct onrp_mac_cfg c;

	net_config_cfg(&c);
	return (uint32_t)c.rekey.retry_s * 1000U;
}

/* The network's state; false: no keys. No configuration: it goes by the
 * configuration data, never in a member's update. */
static bool network(scan_t *sc)
{
	sc->net.cfg_version = 0;
	return net_config_keys_newest(&sc->net.newest, sc->c, sc->i, &sc->net.seal, &sc->pairs);
}

static flight_t *flight_of(const uint8_t eui64[8])
{
	for (unsigned int i = 0; i < IN_FLIGHT; i++) {
		if (s_fl[i].used && memcmp(s_fl[i].eui64, eui64, 8) == 0) {
			return &s_fl[i];
		}
	}
	return NULL;
}

static flight_t *flight_free(void)
{
	for (unsigned int i = 0; i < IN_FLIGHT; i++) {
		if (!s_fl[i].used) {
			return &s_fl[i];
		}
	}
	return NULL;
}

/* The updates out with a pair that was replaced since. */
static void drop_replaced(void)
{
	unsigned int pairs = net_config_pairs();

	for (unsigned int i = 0; i < IN_FLIGHT; i++) {
		if (s_fl[i].used && s_fl[i].pairs != pairs) {
			memset(&s_fl[i], 0, sizeof(s_fl[i]));
		}
	}
}

void join_update_kick(void)
{
	s_due_ms = now_ms();
}

void join_update_kick_later(void)
{
	int64_t at = now_ms() + retry_ms();

	/* One due before stays: nodes that join one after the other would put
	 * it off for ever, and with it everybody's keys. */
	s_due_ms = s_due_ms != 0 && s_due_ms < at ? s_due_ms : at;
}

void join_update_request(void)
{
	/* A flag, not an item: the queue may be full, and the task looks
	 * at it whenever it comes round. */
	atomic_store(&s_asked, true);
	join_server_post(JOIN_ITEM_WAKE);
}

void join_update_drop(const uint8_t eui64[8])
{
	flight_t *f = flight_of(eui64);

	if (f != NULL) {
		memset(f, 0, sizeof(*f));
	}
}

void join_update_clear(void)
{
	memset(s_fl, 0, sizeof(s_fl)); /* they hold the members' keys */
	s_due_ms = 0;
}

uint32_t join_update_wait_ms(void)
{
	int64_t d = s_due_ms - now_ms();

	return s_due_ms == 0 ? 0U : d > 0 ? (uint32_t)d : 1U;
}

/* No sequence number is used that the cloud cannot be told (join_ssn.h;
 * RFC 8613 7.2.1): a gateway of a cloud sends no update without a broker
 * session. Its certificate is looked up only then (the flash). */
bool join_server_may_send(void)
{
	return mqtt_is_connected() || join_ssn_may_use(identity_is_enrolled(), false);
}

/* One node's update out, its flight noted for the answer. */
static void send_one(const join_registry_entry_t *e, const scan_t *sc,
		     const struct onrp_member_plan *p)
{
	flight_t *f = flight_free();

	if (f == NULL || !join_update_send(e, p, sc->c, sc->i, NULL, 0, &f->bind)) {
		return;
	}
	*f = (flight_t){.used = true, .long_rd_id = e->long_rd_id, .plan = *p, .net = sc->net,
			.sent_ms = now_ms(), .pairs = sc->pairs, .bind = f->bind};
	memcpy(f->eui64, e->eui64, 8);
}

/* Who left the fewest updates unanswered comes first, so nobody that
 * never answers keeps the others waiting; among those, the one heard here
 * last: a member that another gateway serves now, or that is off, must
 * not hold a place one of ours needs. */
static bool sooner(const join_registry_entry_t *e, uint8_t tries, const next_t *than)
{
	return tries != than->tries ? tries < than->tries : e->heard_s > than->e.heard_s;
}

static void offer(scan_t *sc, const join_registry_entry_t *e, const struct onrp_member_plan *p,
		  uint8_t tries)
{
	unsigned int at = sc->n;

	while (at > 0U && sooner(e, tries, &sc->next[at - 1U])) {
		at--;
	}
	if (at == IN_FLIGHT) {
		return;
	}
	sc->n += sc->n < IN_FLIGHT ? 1U : 0U;
	memmove(&sc->next[at + 1U], &sc->next[at], (sc->n - 1U - at) * sizeof(sc->next[0]));
	sc->next[at] = (next_t){.e = *e, .p = *p, .tries = tries};
}

static bool visit(const join_registry_entry_t *e, void *user)
{
	scan_t *sc = user;
	struct onrp_member_state st;
	struct onrp_member_plan p;
	uint8_t tries;

	if (!join_osc_state(e->long_rd_id, &st)) {
		join_need_lacks(e->eui64); /* no record of its join: the cloud may have it */
		return true;
	}
	if (!onrp_member_plan(&sc->net, &st, &p)) {
		return true; /* up to date */
	}
	if (flight_of(e->eui64) != NULL) {
		sc->behind = true; /* its update is out */
	} else if (!join_need_waits(e->eui64, &tries)) {
		sc->behind = true;
		offer(sc, e, &p, tries);
	} /* else it answered none: not again until it is heard (join_ask.h) */
	return true;
}

void join_update_tick(void)
{
	static scan_t sc;
	int64_t now = now_ms();

	if (atomic_exchange(&s_asked, false)) {
		s_due_ms = now;
	}
	if (s_due_ms == 0 || now < s_due_ms) {
		return;
	}
	if (!join_server_may_send()) {
		s_due_ms = 0; /* the broker's session asks for the scan again (join_events.c) */
		return;
	}
	drop_replaced();
	for (unsigned int i = 0; i < IN_FLIGHT; i++) {
		if (s_fl[i].used && now - s_fl[i].sent_ms + SLACK_MS >= (int64_t)retry_ms()) {
			s_fl[i].used = false; /* no answer: again in this scan */
			join_need_unanswered(s_fl[i].eui64, s_fl[i].long_rd_id);
		}
	}
	memset(&sc, 0, sizeof(sc));
	if (network(&sc)) {
		join_registry_iter(visit, &sc);
	}
	for (unsigned int i = 0; i < sc.n; i++) {
		send_one(&sc.next[i].e, &sc, &sc.next[i].p);
	}

	bool behind = sc.behind;

	memset(&sc, 0, sizeof(sc));
	s_due_ms = behind ? now + retry_ms() : 0;
}

bool join_update_on_uplink(const uint8_t eui64[8], const uint8_t *data, size_t len)
{
	static struct onrp_oscore o;
	join_registry_entry_t e;
	struct onrp_member_state st;
	flight_t *f;
	char s[17];
	int err = -ENOENT;

	/* In one go: a pair replaced from here on clears the record after. */
	join_osc_lock();
	drop_replaced();
	f = flight_of(eui64);
	if (f != NULL && join_osc_take(f->long_rd_id, &o, &st) == ESP_OK) {
		err = onrp_member_update_answer(&o, &f->bind, data, len);
		if (err == 0 || err == -EACCES) {
			onrp_member_planned(&f->net, &f->plan, &st);
			(void)join_osc_put(f->long_rd_id, &o, &st);
		}
	}
	join_osc_unlock();
	onrp_oscore_wipe(&o);
	if (err != 0 && err != -EACCES) {
		return false;
	}
	join_eui64_str(eui64, s);
	ESP_LOGI(TAG, "%s: holds Key Index %u, seals with %u, settings v%u%s", s,
		 (unsigned)st.hold, (unsigned)st.seal, (unsigned)st.cfg_version,
		 err == -EACCES ? " refused (4.00): not sent again" : "");
	f->used = false;
	if (s_due_ms != 0) {
		join_update_kick(); /* others wait: the next one in its place at once */
	}
	join_need_done(eui64); /* its record works */
	if (join_registry_find(eui64, &e)) {
		/* With its record as it is now. */
		join_report_node(f->plan.keys ? JOIN_REPORT_KEYS : JOIN_REPORT_RECORD, &e);
	}
	return true;
}
