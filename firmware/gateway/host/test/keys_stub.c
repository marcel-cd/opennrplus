// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* What the firmware's files call in t_keys.c and t_kept_out.c, with the
 * world (keys_world.h) behind it: the radio with the nodes, the cloud;
 * the store, the clock and the bus: keys_store.c. OSCORE is left out: an
 * update is its text under its number, and a node takes no number a
 * second time or below (RFC 8613 7.4; firmware/join/tests has the real
 * one). */

#include "keys_stub.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

#include "bus/events.h"
#include "bus/tybus.h"
#include "cloud/identity.h"
#include "config/config.h"
#include "esp_random.h"
#include "keys_world.h"
#include "modules/device_roster/device_roster.h"
#include "modules/join_server/join_log.h"
#include "modules/join_server/join_priv.h"
#include "modules/join_server/join_report.h"
#include "modules/join_server/join_server.h"
#include "modules/mqtt/mqtt.h"
#include "modules/net_config/net_config_priv.h"
#include "modules/slip_bridge/slip_bridge.h"
#include "modules/slip_fleet/slip_fleet.h"
#include "time_sync/time_sync.h"

/* ---- The gateway ------------------------------------------------------- */

static bool s_up;

void stub_up(void)
{
	s_up = true;
}

bool join_server_is_up(void)
{
	return s_up;
}

void join_server_post(uint8_t kind)
{
	if (kind == JOIN_ITEM_ROSTER) {
		join_roster_sync();
	}
}

void join_server_forget_cloud(void)
{
	join_forget_cloud();
}

void join_server_forget_network(void)
{
	join_forget_network();
}

void join_server_close(void)
{
	W->window = false;
}

void esp_fill_random(void *buf, size_t len)
{
	for (size_t i = 0; i < len; i++) {
		W->random = W->random * 1103515245U + 12345U;
		((uint8_t *)buf)[i] = (uint8_t)(W->random >> 16);
	}
}

bool identity_is_enrolled(void)
{
	return W->enrolled;
}

bool mqtt_is_connected(void)
{
	return W->enrolled && W->session;
}

void w_session(bool up)
{
	W->session = up;
	if (up) {
		tyBusPublish(BROKER_EVENT_CONNECTED, NULL, 0);
		stub_bus();
	}
}

void w_disconnect(void)
{
	W->enrolled = false;
	W->session = false;
	W->n_listed = 0;
	tyBusPublish(CLOUD_EVENT_FORGOTTEN, NULL, 0);
	stub_bus();
}

void net_config_cfg(struct onrp_mac_cfg *c)
{
	memset(c, 0, sizeof(*c));
	c->rekey.retry_s = 30;
	c->rekey.switch_s = 300;
	c->rekey.grace_s = 600;
	c->join.retry_after_s = 30;
}

/* A network of its own, or the owner's (a follower). */
esp_err_t net_config_make(const char *why)
{
	net_config_net_t n = {.network_id = 0x5C3A91E7, .sink_long_rd_id = 1};
	net_config_keys_t k = {.other_index = NET_CONFIG_KEY_NONE};
	static const net_config_mac_t mac;
	net_config_join_t j = {.long_first = 0x0200, .long_last = 0x02FF};

	esp_fill_random(n.key_cipher, 16);
	esp_fill_random(n.key_integrity, 16);
	(void)net_config_role_set(W->follower ? NET_CONFIG_FOLLOWER : NET_CONFIG_OWNER);
	return net_config_set(&n, &mac, &j, &k);
}

/* ---- The radio and the nodes ------------------------------------------- */

esp_err_t slip_bridge_send_keys(uint8_t seal_index, const uint8_t *seal_cipher,
				const uint8_t *seal_integrity, uint8_t other_index,
				const uint8_t *other_cipher, const uint8_t *other_integrity)
{
	W->radio_seal = seal_index;
	W->radio_other = other_index;
	memcpy(W->radio_pair[0], seal_cipher, 16);
	memcpy(&W->radio_pair[0][16], seal_integrity, 16);
	memcpy(W->radio_pair[1], other_cipher, 16);
	memcpy(&W->radio_pair[1][16], other_integrity, 16);
	return ESP_OK;
}

typedef struct {
	uint64_t ssn;
	struct onrp_cojp_update u;
} frame_t;

int onrp_member_update_request(struct onrp_oscore *o, const struct onrp_cojp_update *u,
			       uint16_t mid, uint8_t *out, size_t cap, size_t *len,
			       struct onrp_oscore_bind *bind)
{
	frame_t f = {.ssn = o->ssn, .u = *u};

	*len = offsetof(frame_t, u.mac_cfg);
	memcpy(out, &f, *len);
	memset(bind, 0, sizeof(*bind));
	memcpy(bind->kid, &f.ssn, sizeof(bind->kid));
	return 0;
}

int onrp_member_update_answer(struct onrp_oscore *o, const struct onrp_oscore_bind *bind,
			      const uint8_t *in, size_t len)
{
	return len == 8U && memcmp(bind->kid, in, sizeof(bind->kid)) == 0 ? 0 : -EBADMSG;
}

/* The radio seals to a node with the pair the node seals with, while it
 * has that pair (K2, the grace); after that the node hears nothing. */
bool w_hears(const w_node_t *d)
{
	return !d->deaf && d->seals < 4U &&
	       ((d->seals == W->radio_seal &&
		 memcmp(d->pair[d->seals], W->radio_pair[0], 32) == 0) ||
		(d->seals == W->radio_other &&
		 memcmp(d->pair[d->seals], W->radio_pair[1], 32) == 0));
}

/* 'D', the node, the CVG endpoint, the update: the node has it at once. */
esp_err_t slip_bridge_send(const uint8_t *data, size_t len)
{
	frame_t f;

	memcpy(&f, &data[11], offsetof(frame_t, u.mac_cfg));
	for (int n = 0; n < W->nodes; n++) {
		w_node_t *d = &W->node[n];

		if (memcmp(d->eui64, &data[1], 8) != 0 || !w_hears(d) || f.ssn <= d->ssn) {
			continue;
		}
		d->ssn = f.ssn;
		d->updates++;
		if (f.u.has_keys) {
			d->has[f.u.key_index] = true;
			memcpy(d->pair[f.u.key_index], f.u.mac_cipher_key, 16);
			memcpy(&d->pair[f.u.key_index][16], f.u.mac_integrity_key, 16);
		}
		d->seals = f.u.seal ? f.u.key_index : d->seals;
		if (d->answers < W_LATE) {
			d->answer[d->answers++] = f.ssn;
		}
	}
	return ESP_OK;
}

/* ---- The cloud --------------------------------------------------------- */

static struct {
	uint8_t change;
	join_registry_entry_t e;
} s_report[32];
static int s_n_report;

bool join_report_node(join_report_change_t change, const join_registry_entry_t *e)
{
	if (!mqtt_is_connected() || s_n_report >= 32) {
		return false;
	}
	W->told_removed += change == JOIN_REPORT_REMOVED ? 1 : 0;
	s_report[s_n_report].change = (uint8_t)change;
	s_report[s_n_report++].e = *e;
	return true;
}

void join_report_need(const uint8_t eui64[8], uint32_t long_rd_id)
{
	W->asked++;
}

static int listed_at(const uint8_t eui64[8])
{
	for (int i = 0; i < W->n_listed; i++) {
		if (memcmp(W->listed[i].eui64, eui64, 8) == 0) {
			return i;
		}
	}
	return -1;
}

static void list(const uint8_t eui64[8], int state, uint32_t id, const uint8_t *pub)
{
	int i = listed_at(eui64);

	if (state < 0) {
		if (i >= 0) {
			W->listed[i] = W->listed[--W->n_listed];
		}
	} else {
		i = i >= 0 ? i : W->n_listed++;
		memcpy(W->listed[i].eui64, eui64, 8);
		W->listed[i].id = id;
		W->listed[i].state = (uint8_t)state;
		memcpy(W->listed[i].fp, pub, 16);
	}
	if (mqtt_is_connected()) {
		tyBusPublish(ROSTER_EVENT_CHANGED, NULL, 0);
	}
}

void w_list(int n, int state)
{
	list(W->node[n].eui64, state, W->node[n].id, W->node[n].pub);
	stub_bus();
}

void stub_cloud(void)
{
	if (W->cloud_slow || !mqtt_is_connected()) {
		s_n_report = mqtt_is_connected() ? s_n_report : 0;
		return;
	}
	for (int i = 0; i < s_n_report; i++) {
		const join_registry_entry_t *e = &s_report[i].e;

		if (s_report[i].change == JOIN_REPORT_REMOVED) {
			list(e->eui64, -1, 0, NULL);
		} else if (s_report[i].change == JOIN_REPORT_ADMITTED) {
			list(e->eui64, DEVICE_ROSTER_JOINED, e->long_rd_id, e->fp);
		}
	}
	s_n_report = 0;
}

bool device_roster_joined(const uint8_t eui64[8])
{
	int i = listed_at(eui64);

	return i >= 0 && W->listed[i].state == DEVICE_ROSTER_JOINED;
}

bool device_roster_decision(const uint8_t eui64[8], device_roster_decision_t *out)
{
	int i = listed_at(eui64);

	if (i < 0 || W->listed[i].state == DEVICE_ROSTER_JOINED) {
		return false;
	}
	*out = (device_roster_decision_t){.state = W->listed[i].state, .has_fp = true};
	memcpy(out->fp, W->listed[i].fp, sizeof(out->fp));
	return true;
}

void device_roster_iter(device_roster_visit_fn visit, void *user)
{
	for (int i = 0; i < W->n_listed; i++) {
		if (W->listed[i].state == DEVICE_ROSTER_JOINED &&
		    !visit(W->listed[i].eui64, 64, W->listed[i].id, user)) {
			return;
		}
	}
}

/* ---- What does nothing here -------------------------------------------- */

bool join_window_take(void)
{
	bool was = W->window;

	W->window = false;
	return was;
}

uint32_t join_window_left_how(join_how_t how)
{
	return how == JOIN_HOW_LOCAL && W->window ? 60U : 0U;
}

void join_log_add(join_log_event_t ev, const uint8_t eui64[8], int detail)
{
	W->refused += ev == JOIN_LOG_REFUSED ? 1 : 0;
	W->why = ev == JOIN_LOG_REFUSED ? detail : W->why;
}

int onrp_edhoc_fingerprint(const uint8_t x[32], const uint8_t y[32], uint8_t fp[16])
{
	memcpy(fp, x, 16);
	return 0;
}

void onrp_oscore_wipe(struct onrp_oscore *o)
{
	memset(o, 0, sizeof(*o));
}

bool join_window_is_open(void) { return W->window; }
uint32_t join_window_left_s(void) { return W->window ? 60U : 0U; }
void join_window_close(join_how_t how) { W->window = how == JOIN_HOW_LOCAL ? false : W->window; }
const char *join_log_why_str(int why) { return ""; }
void join_log_clear(void) {}
void join_changes_init(void) {}
void join_changes_bump(void) {}
void join_server_drop_sessions(void) {}
void join_report_pending(const uint8_t eui64[8], const uint8_t x[32], const uint8_t y[32],
			 uint16_t hw_model) {}
bool time_sync_is_synced(void) { return false; }
esp_err_t slip_bridge_send_join(uint32_t seconds) { return ESP_OK; }
esp_err_t slip_bridge_send_mac_config(const uint8_t *pb, size_t len) { return ESP_OK; }
esp_err_t slip_bridge_send_net_config(uint32_t id, uint32_t sink, const uint8_t *c,
				      const uint8_t *i, uint16_t channel) { return ESP_OK; }
esp_err_t slip_fleet_send_remove(const uint8_t eui64[8]) { return ESP_OK; }
esp_err_t slip_fleet_send_hw_model(const uint8_t eui64[8], uint8_t hw, uint32_t id) { return ESP_OK; }
esp_err_t slip_fleet_dump_roster(void) { return ESP_OK; }
esp_err_t net_config_cfg_init(void) { return ESP_OK; }
void net_config_cfg_push(void) {}
void net_config_cfg_changed(void) {}
void net_config_mqtt_init(void) {}
void net_config_state_init(void) {}
void net_config_state_changed(void) {}
