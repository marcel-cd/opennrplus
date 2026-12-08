// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The join server's updates to its members (plan 5.5, 4.5d-3; doc/
 * architecture.org K2, C1): every joined node gets what it lacks — the
 * newest MAC pair to hold, the switch once the gateways seal with it, the
 * network's MAC configuration; onrp_member_plan() decides from the
 * network's state (net_config) and the node's record (join_osc.c). A
 * Parameter Update over the OSCORE context of its join, as a `D` frame on
 * the CoJP endpoint (it is a member: MAC-secured), again every
 * rekey.retry_s until it answers. Its answer — 2.04, or 4.00 for a
 * configuration it refuses, which it then does not get again — updates
 * the record; a new pair is reported (JoinNode CHANGE_KEYS: the cloud
 * switches when every node holds it), any other answer as CHANGE_RECORD:
 * the cloud keeps the node's record for the gateway that serves it next
 * (plan 2.9). One update out: join_update_send.c. An update that stays
 * unanswered is told to join_need.c: the record may have moved on at
 * another gateway, and a node that answers none gives up its place among
 * the ones in flight until it is heard again.
 *
 * A gateway of a cloud sends no update while it has no broker session
 * (may_send()); the scan runs again with each session — the first after
 * a start too, so a member that lacked something before the reset gets
 * it. The end of a join: join_joined.c. All on the join task. Keys never
 * logged.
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
	struct onrp_oscore_bind bind;
} flight_t;

/* The network as the members must have it, with the newest pair. */
typedef struct {
	struct onrp_member_net net;
	uint8_t c[16], i[16];
	bool behind; /* one still lacks something */
} scan_t;

static flight_t s_fl[IN_FLIGHT];
static int64_t s_due_ms; /* the next scan, 0: none */
static atomic_bool s_asked; /* a scan asked for by another task */
static net_config_mac_t s_mac; /* the join task's */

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

/* The network's state; false: no keys. Its configuration only when an
 * update carries it (the cloud refuses larger ones; ONRP_COJP_MAC_CFG_MAX). */
static bool network(scan_t *sc)
{
	net_config_keys_t k;

	if (!net_config_keys_newest(&sc->net.newest, sc->c, sc->i)) {
		return false;
	}
	net_config_keys_get(&k);
	sc->net.seal = k.seal_index;
	memset(&k, 0, sizeof(k));
	sc->net.cfg_version = 0;
	if (net_config_mac_get(&s_mac) && s_mac.version != 0U) {
		if (s_mac.len <= ONRP_COJP_MAC_CFG_MAX) {
			sc->net.cfg_version = s_mac.version;
		} else {
			ESP_LOGW(TAG, "MAC configuration v%u: %u octets, more than an update carries "
				 "(%u): not to the nodes", (unsigned)s_mac.version,
				 (unsigned)s_mac.len, (unsigned)ONRP_COJP_MAC_CFG_MAX);
		}
	}
	return true;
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

void join_update_kick(void)
{
	s_due_ms = now_ms();
}

void join_update_kick_later(void)
{
	s_due_ms = now_ms() + retry_ms();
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
	memset(&s_mac, 0, sizeof(s_mac));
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
static bool may_send(void)
{
	return mqtt_is_connected() || join_ssn_may_use(identity_is_enrolled(), false);
}

/* One node's update out, its flight noted for the answer. */
static void send_one(const join_registry_entry_t *e, const scan_t *sc,
		     const struct onrp_member_plan *p)
{
	flight_t *f = flight_free();

	if (f == NULL || !join_update_send(e, p, sc->c, sc->i, s_mac.pb, s_mac.len, &f->bind)) {
		return;
	}
	*f = (flight_t){.used = true, .long_rd_id = e->long_rd_id, .plan = *p, .net = sc->net,
			.sent_ms = now_ms(), .bind = f->bind};
	memcpy(f->eui64, e->eui64, 8);
}

static bool visit(const join_registry_entry_t *e, void *user)
{
	scan_t *sc = user;
	struct onrp_member_state st;
	struct onrp_member_plan p;

	if (!join_osc_state(e->long_rd_id, &st)) {
		join_need_lacks(e->eui64); /* no record of its join: the cloud may have it */
		return true;
	}
	if (!onrp_member_plan(&sc->net, &st, &p)) {
		return true; /* up to date */
	}
	if (flight_of(e->eui64) != NULL) {
		sc->behind = true; /* its update is out */
	} else if (!join_need_waits(e->eui64)) {
		sc->behind = true;
		send_one(e, sc, &p);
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
	if (!may_send()) {
		s_due_ms = 0; /* the broker's session asks for the scan again (join_events.c) */
		return;
	}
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

	bool behind = sc.behind;

	memset(&sc, 0, sizeof(sc));
	s_due_ms = behind ? now + retry_ms() : 0;
}

bool join_update_on_uplink(const uint8_t eui64[8], const uint8_t *data, size_t len)
{
	static struct onrp_oscore o;
	join_registry_entry_t e;
	struct onrp_member_state st;
	flight_t *f = flight_of(eui64);
	char s[17];
	int err;

	if (f == NULL || join_osc_take(f->long_rd_id, &o, &st) != ESP_OK) {
		return false;
	}
	err = onrp_member_update_answer(&o, &f->bind, data, len);
	if (err != 0 && err != -EACCES) {
		onrp_oscore_wipe(&o);
		return false;
	}
	onrp_member_planned(&f->net, &f->plan, &st);
	(void)join_osc_put(f->long_rd_id, &o, &st);
	onrp_oscore_wipe(&o);
	join_eui64_str(eui64, s);
	ESP_LOGI(TAG, "%s: holds Key Index %u, seals with %u, settings v%u%s", s,
		 (unsigned)st.hold, (unsigned)st.seal, (unsigned)st.cfg_version,
		 err == -EACCES ? " refused (4.00): not sent again" : "");
	f->used = false;
	join_need_done(eui64); /* its record works */
	if (join_registry_find(eui64, &e)) {
		/* With its record as it is now (plan 2.9). */
		join_report_node(f->plan.keys ? JOIN_REPORT_KEYS : JOIN_REPORT_RECORD, &e);
	}
	return true;
}
