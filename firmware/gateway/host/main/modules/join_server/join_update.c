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
 * switches when every node holds it). All on the join task. Keys never
 * logged.
 */

#include <errno.h>
#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"

#include <onrp/cvg/ep.h>
#include <onrp/join/member.h>

#include "join_priv.h"
#include "join_report.h"
#include "modules/net_config/net_config.h"
#include "modules/slip_bridge/slip_bridge.h"

static const char *TAG = "join_update";

#define IN_FLIGHT 4U    /* updates out at a time */
#define SLACK_MS  1000  /* a scan due at the retry time frees the flights of the last */
#define D_HDR     (1U + 8U + 2U)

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
static uint16_t s_mid;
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

void join_update_on_joined(void *user, const struct onrp_jrc_node *node,
			   const struct onrp_oscore *osc)
{
	join_registry_entry_t e;
	net_config_keys_t k;
	struct onrp_member_state st;

	(void)user;
	if (!join_registry_find(node->eui64, &e)) {
		return;
	}
	/* The Join Response's pair (join_admit.c), no configuration yet. */
	net_config_keys_get(&k);
	st = (struct onrp_member_state){k.seal_index, k.seal_index, 0U};
	memset(&k, 0, sizeof(k));
	if (join_osc_put(e.long_rd_id, osc, &st) != ESP_OK) {
		ESP_LOGW(TAG, "the join's context not stored: no updates for this node");
	}
	join_report_node(JOIN_REPORT_KEYS, &e);
	s_due_ms = now_ms() + retry_ms(); /* after its secured association */
}

void join_update_kick(void)
{
	s_due_ms = now_ms();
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

/* One node's update: the context's next sequence number stored first. */
static void send_one(const join_registry_entry_t *e, const scan_t *sc,
		     const struct onrp_member_plan *p)
{
	static uint8_t buf[D_HDR + ONRP_COJP_MSG_MAX];
	static struct onrp_oscore o;
	static struct onrp_cojp_update u;
	struct onrp_member_state st;
	flight_t *f = flight_free();
	size_t n = 0;
	char s[17];
	int err;

	if (f == NULL || join_osc_take(e->long_rd_id, &o, &st) != ESP_OK) {
		return;
	}
	memset(&u, 0, sizeof(u));
	u.key_index = p->key_index;
	u.seal = p->seal;
	u.has_keys = p->keys;
	if (p->keys) {
		memcpy(u.mac_cipher_key, sc->c, 16);
		memcpy(u.mac_integrity_key, sc->i, 16);
	}
	if (p->cfg) {
		u.mac_cfg_len = s_mac.len;
		memcpy(u.mac_cfg, s_mac.pb, s_mac.len);
	}
	err = onrp_member_update_request(&o, &u, s_mid++, &buf[D_HDR], ONRP_COJP_MSG_MAX, &n,
					 &f->bind);
	memset(&u, 0, sizeof(u));
	if (err == 0) {
		err = join_osc_put(e->long_rd_id, &o, &st) == ESP_OK ? 0 : -1;
	}
	onrp_oscore_wipe(&o);
	if (err != 0) {
		return;
	}
	buf[0] = 'D';
	memcpy(&buf[1], e->eui64, 8);
	buf[9] = (uint8_t)(ONRP_CVG_EP_COJP & 0xFFU);
	buf[10] = (uint8_t)(ONRP_CVG_EP_COJP >> 8);
	(void)slip_bridge_send(buf, D_HDR + n);
	memset(buf, 0, sizeof(buf));
	*f = (flight_t){.used = true, .long_rd_id = e->long_rd_id, .plan = *p, .net = sc->net,
			.sent_ms = now_ms(), .bind = f->bind};
	memcpy(f->eui64, e->eui64, 8);
	join_eui64_str(e->eui64, s);
	ESP_LOGI(TAG, "%s: %sKey Index %u, settings %s (%u B; it holds %u, seals %u)", s,
		 p->keys && p->seal ? "the pair and the switch to "
		 : p->keys	    ? "the pair under "
		 : p->seal	    ? "the switch to "
				    : "",
		 (unsigned)p->key_index, p->cfg ? "sent" : "as they are", (unsigned)n,
		 (unsigned)st.hold, (unsigned)st.seal);
}

static bool visit(const join_registry_entry_t *e, void *user)
{
	scan_t *sc = user;
	struct onrp_member_state st;
	struct onrp_member_plan p;

	if (!join_osc_state(e->long_rd_id, &st) || !onrp_member_plan(&sc->net, &st, &p)) {
		return true; /* no context of its join, or up to date */
	}
	sc->behind = true;
	if (flight_of(e->eui64) == NULL) {
		send_one(e, sc, &p);
	}
	return true;
}

void join_update_tick(void)
{
	static scan_t sc;
	int64_t now = now_ms();

	if (s_due_ms == 0 || now < s_due_ms) {
		return;
	}
	for (unsigned int i = 0; i < IN_FLIGHT; i++) {
		if (s_fl[i].used && now - s_fl[i].sent_ms + SLACK_MS >= (int64_t)retry_ms()) {
			s_fl[i].used = false; /* no answer: again in this scan */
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
	if (f->plan.keys && join_registry_find(eui64, &e)) {
		join_report_node(JOIN_REPORT_KEYS, &e);
	}
	return true;
}
