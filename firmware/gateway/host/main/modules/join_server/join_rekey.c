// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The join server's part of a rekey (plan 5.5, doc/architecture.org K2):
 * every joined node must hold the newest MAC pair (the next one while
 * the cloud hands it out, else the sealing one). One that does not gets
 * a Parameter Update over the OSCORE context of its join (member.h), as
 * a `D` frame on the CoJP endpoint (it is a member: MAC-secured), again
 * every rekey.retry_s until it answers. Its answer: the Key Index it
 * holds now, stored and reported (JoinNode CHANGE_KEYS). All on the join
 * task. Keys never logged.
 */

#include <string.h>

#include "esp_log.h"
#include "esp_timer.h"

#include <onrp/cvg/ep.h>
#include <onrp/join/member.h>

#include "join_priv.h"
#include "join_report.h"
#include "modules/net_config/net_config.h"
#include "modules/slip_bridge/slip_bridge.h"

static const char *TAG = "join_rekey";

#define IN_FLIGHT 4U /* updates out at a time */
#define SLACK_MS  1000 /* a scan due at the retry time frees the flights of the last */
#define D_HDR     (1U + 8U + 2U)

typedef struct {
	bool used;
	uint8_t eui64[8];
	uint32_t long_rd_id;
	uint8_t index;
	int64_t sent_ms;
	struct onrp_oscore_bind bind;
} flight_t;

static flight_t s_fl[IN_FLIGHT];
static int64_t s_due_ms; /* the next scan, 0: none */
static uint16_t s_mid;

static int64_t now_ms(void)
{
	return esp_timer_get_time() / 1000;
}

static uint32_t retry_ms(void)
{
	struct onrp_mac_cfg c;

	join_cfg(&c);
	return (uint32_t)c.rekey.retry_s * 1000U;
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

void join_rekey_on_joined(void *user, const struct onrp_jrc_node *node,
			  const struct onrp_oscore *osc)
{
	join_registry_entry_t e;
	net_config_keys_t k;

	(void)user;
	if (!join_registry_find(node->eui64, &e)) {
		return;
	}
	net_config_keys_get(&k);
	if (join_osc_put(e.long_rd_id, osc, k.seal_index) != ESP_OK) {
		ESP_LOGW(TAG, "the join's context not stored: no rekey for this node");
	}
	join_report_node(JOIN_REPORT_KEYS, &e);
	memset(&k, 0, sizeof(k));
	s_due_ms = now_ms() + retry_ms(); /* after its secured association */
}

void join_rekey_kick(void)
{
	s_due_ms = now_ms();
}

uint32_t join_rekey_wait_ms(void)
{
	int64_t d = s_due_ms - now_ms();

	return s_due_ms == 0 ? 0U : d > 0 ? (uint32_t)d : 1U;
}

/* One node's update: the context's next sequence number stored first. */
static void send_one(const join_registry_entry_t *e, uint8_t index, const uint8_t *c,
		     const uint8_t *i)
{
	static uint8_t buf[D_HDR + ONRP_COJP_MSG_MAX];
	static struct onrp_oscore o;
	struct onrp_cojp_update u = {.key_index = index};
	flight_t *f = flight_free();
	uint8_t held;
	size_t n = 0;
	char s[17];

	if (f == NULL || join_osc_take(e->long_rd_id, &o, &held) != ESP_OK) {
		return;
	}
	memcpy(u.mac_cipher_key, c, 16);
	memcpy(u.mac_integrity_key, i, 16);

	int err = onrp_member_update_request(&o, &u, s_mid++, &buf[D_HDR], ONRP_COJP_MSG_MAX, &n,
					     &f->bind);

	memset(&u, 0, sizeof(u));
	if (err == 0) {
		err = join_osc_put(e->long_rd_id, &o, held) == ESP_OK ? 0 : -1;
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
	f->used = true;
	f->long_rd_id = e->long_rd_id;
	f->index = index;
	f->sent_ms = now_ms();
	memcpy(f->eui64, e->eui64, 8);
	join_eui64_str(e->eui64, s);
	ESP_LOGI(TAG, "%s: the MAC keys under Key Index %u to it (%u B, it holds %u)", s,
		 (unsigned int)index, (unsigned int)n, (unsigned int)held);
}

typedef struct {
	uint8_t index;
	uint8_t c[16], i[16];
	bool behind; /* one still lacks it */
} scan_t;

static bool visit(const join_registry_entry_t *e, void *user)
{
	scan_t *sc = user;
	uint8_t held = join_osc_index(e->long_rd_id);

	if (held == JOIN_OSC_NO_INDEX || held == sc->index) {
		return true; /* no context of its join, or up to date */
	}
	sc->behind = true;
	if (flight_of(e->eui64) == NULL) {
		send_one(e, sc->index, sc->c, sc->i);
	}
	return true;
}

void join_rekey_tick(void)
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
	if (net_config_keys_newest(&sc.index, sc.c, sc.i)) {
		join_registry_iter(visit, &sc);
	}

	bool behind = sc.behind;

	memset(&sc, 0, sizeof(sc));
	s_due_ms = behind ? now + retry_ms() : 0;
}

bool join_rekey_on_uplink(const uint8_t eui64[8], const uint8_t *data, size_t len)
{
	static struct onrp_oscore o;
	join_registry_entry_t e;
	flight_t *f = flight_of(eui64);
	uint8_t held;
	char s[17];

	if (f == NULL || join_osc_take(f->long_rd_id, &o, &held) != ESP_OK) {
		return false;
	}
	if (onrp_member_update_answer(&o, &f->bind, data, len) != 0) {
		onrp_oscore_wipe(&o);
		return false;
	}
	(void)join_osc_put(f->long_rd_id, &o, f->index);
	onrp_oscore_wipe(&o);
	join_eui64_str(eui64, s);
	ESP_LOGI(TAG, "%s: holds the MAC keys under Key Index %u", s, (unsigned int)f->index);
	f->used = false;
	if (join_registry_find(eui64, &e)) {
		join_report_node(JOIN_REPORT_KEYS, &e);
	}
	return true;
}
