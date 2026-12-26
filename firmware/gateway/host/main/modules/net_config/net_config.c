// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file net_config.c
 * @brief See net_config.h: the NVS copy and the push to the radio.
 *
 * Triggers: SLIP_EVENT_LINK_ALIVE (first answer of the radio after host
 * boot), SLIP_EVENT_FLEET_REQUESTED (`?F`: the radio rebooted), and
 * every set. Each time `!F`, `!K` and `!C` — the radio starts its MAC
 * only with both a network and the whole MAC configuration (rule C2:
 * net_config_cfg.c works it out, the radio has none of its own), so `!C`
 * goes out also when the cloud changed nothing or there is no cloud: the
 * host's starting values then. The radio applies them idempotently.
 *
 * No network stored at the start: the gateway makes its own (J3,
 * net_config_make.c). What a forgotten cloud takes along goes by the
 * role (net_config_role.c).
 */

#include "net_config.h"
#include "net_config_priv.h"

#include <stddef.h>
#include <string.h>

#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "nvs.h"

#include "bus/events.h"
#include "bus/tybus.h"
#include "config/config.h"
#include "modules/slip_bridge/slip_bridge.h"

static const char *TAG = "net_config";

static SemaphoreHandle_t s_mu; /* net_config_lock() */
static StaticSemaphore_t s_mu_mem;

/* NVS layout of CFG_RADIO_NET: the `!F` body without the tag (42 B). */
#define NET_BLOB_LEN (4 + 4 + NET_CONFIG_KEY_LEN + NET_CONFIG_KEY_LEN + 2)

void net_config_lock(void)
{
	if (s_mu != NULL) {
		(void)xSemaphoreTakeRecursive(s_mu, portMAX_DELAY);
	}
}

void net_config_unlock(void)
{
	if (s_mu != NULL) {
		(void)xSemaphoreGiveRecursive(s_mu);
	}
}

static void unpack(const uint8_t *b, net_config_net_t *n)
{
	n->network_id = b[0] | b[1] << 8 | b[2] << 16 | (uint32_t)b[3] << 24;
	n->sink_long_rd_id = b[4] | b[5] << 8 | b[6] << 16 | (uint32_t)b[7] << 24;
	memcpy(n->key_cipher, &b[8], NET_CONFIG_KEY_LEN);
	memcpy(n->key_integrity, &b[24], NET_CONFIG_KEY_LEN);
	n->channel = (uint16_t)(b[40] | b[41] << 8);
}

static void pack(const net_config_net_t *n, uint8_t *b)
{
	for (int i = 0; i < 4; i++) {
		b[i] = (uint8_t)(n->network_id >> (8 * i));
		b[4 + i] = (uint8_t)(n->sink_long_rd_id >> (8 * i));
	}
	memcpy(&b[8], n->key_cipher, NET_CONFIG_KEY_LEN);
	memcpy(&b[24], n->key_integrity, NET_CONFIG_KEY_LEN);
	b[40] = (uint8_t)(n->channel & 0xFFu);
	b[41] = (uint8_t)(n->channel >> 8);
}

bool net_config_net_get(net_config_net_t *out)
{
	uint8_t blob[NET_BLOB_LEN];
	size_t len = 0;

	memset(out, 0, sizeof(*out));
	if (config_get_blob(CFG_RADIO_NET, blob, sizeof(blob), &len) != ESP_OK ||
	    len != NET_BLOB_LEN) {
		return false;
	}
	unpack(blob, out);
	return true;
}

/* CFG_RADIO_MAC holds the message only, not the whole buffer (NVS). */
static size_t mac_blob_len(const net_config_mac_t *m)
{
	return offsetof(net_config_mac_t, pb) + m->len;
}

bool net_config_mac_get(net_config_mac_t *out)
{
	size_t len = 0;

	memset(out, 0, sizeof(*out));
	if (config_get_blob(CFG_RADIO_MAC, out, sizeof(*out), &len) != ESP_OK ||
	    out->len > sizeof(out->pb) || len != mac_blob_len(out)) {
		memset(out, 0, sizeof(*out));
		return false;
	}
	return true;
}

static void push_net(void)
{
	net_config_net_t n;
	bool stored = net_config_net_get(&n);

	/* Never log the keys. */
	ESP_LOGI(TAG, "network to the radio: %s id=0x%08x sink=0x%08x channel=%u",
	         stored ? "stored" : "none (all zero, MAC stays down)",
	         (unsigned)n.network_id, (unsigned)n.sink_long_rd_id,
	         (unsigned)n.channel);
	(void)slip_bridge_send_net_config(n.network_id, n.sink_long_rd_id,
	                                  n.key_cipher, n.key_integrity,
	                                  n.channel);
	if (stored) {
		net_config_keys_push(&n); /* `!K` right after */
	}
	memset(&n, 0, sizeof(n));
}

static void push_all(void)
{
	push_net();
	net_config_cfg_push(); /* `!C`: the whole MAC configuration (C2) */
}

esp_err_t net_config_net_set(const net_config_net_t *net)
{
	esp_err_t err;

	net_config_lock();
	if (net == NULL) {
		err = config_erase(CFG_RADIO_NET);
		if (err == ESP_ERR_NVS_NOT_FOUND) {
			err = ESP_OK;
		}
	} else {
		uint8_t blob[NET_BLOB_LEN];
		pack(net, blob);
		err = config_set_blob(CFG_RADIO_NET, blob, sizeof(blob));
		memset(blob, 0, sizeof(blob));
	}
	if (err == ESP_OK) {
		push_all(); /* a radio that has no `!C` yet would not start */
	}
	net_config_unlock();
	net_config_state_changed();
	return err;
}

/* The network part and the rekey part into NVS, under the lock. The
 * nodes' records first (net_config_keys_forget_replaced()). Then the
 * rekey part before the sealing pair: at the switch the old pair is in
 * both when the power goes between the two, and nothing is lost
 * (net_config_rekey.c, repair()); the other way round it would be gone. */
static esp_err_t store_keys(const net_config_net_t *net, const net_config_keys_t *k,
			    bool *changed)
{
	uint8_t blob[NET_BLOB_LEN];
	esp_err_t err = net_config_keys_forget_replaced(net, k);

	err = err == ESP_OK ? net_config_keys_store(k, changed) : err;
	if (err == ESP_OK) {
		pack(net, blob);
		err = config_set_blob(CFG_RADIO_NET, blob, sizeof(blob));
		memset(blob, 0, sizeof(blob));
	}
	return err;
}

esp_err_t net_config_set(const net_config_net_t *net, const net_config_mac_t *mac,
                         const net_config_join_t *join, const net_config_keys_t *keys)
{
	static net_config_mac_t was_mac; /* under the lock */
	net_config_net_t was;
	bool join_changed = false, keys_changed = false, mac_changed, changed = false;
	esp_err_t err;

	net_config_lock();
	bool had = net_config_net_get(&was);

	keys_changed = !had || memcmp(was.key_cipher, net->key_cipher, NET_CONFIG_KEY_LEN) != 0 ||
	               memcmp(was.key_integrity, net->key_integrity, NET_CONFIG_KEY_LEN) != 0;
	memset(&was, 0, sizeof(was));
	mac_changed = !net_config_mac_get(&was_mac) || was_mac.version != mac->version ||
		      was_mac.len != mac->len || memcmp(was_mac.pb, mac->pb, mac->len) != 0;
	memset(&was_mac, 0, sizeof(was_mac));
	err = store_keys(net, keys, &changed);
	keys_changed = keys_changed || changed;
	if (err == ESP_OK) {
		err = config_set_blob(CFG_RADIO_MAC, mac, mac_blob_len(mac));
	}
	if (err == ESP_OK) {
		err = net_config_join_store(join, &join_changed);
	}
	if (err != ESP_OK) {
		net_config_unlock();
		ESP_LOGE(TAG, "storing the network configuration failed: %s",
		         esp_err_to_name(err));
		return err;
	}
	if (mac_changed) {
		net_config_cfg_changed();
	}
	push_all();
	net_config_unlock();
	if (join_changed) {
		tyBusPublish(NETCFG_EVENT_JOIN, NULL, 0);
	}
	if (keys_changed) {
		tyBusPublish(NETCFG_EVENT_KEYS, NULL, 0);
	}
	if (mac_changed) {
		tyBusPublish(NETCFG_EVENT_MAC, NULL, 0);
	}
	net_config_state_changed();
	return ESP_OK;
}

esp_err_t net_config_keys_change(const net_config_net_t *net, const net_config_keys_t *k)
{
	bool changed = false;
	esp_err_t err;

	net_config_lock();
	err = store_keys(net, k, &changed);
	if (err == ESP_OK) {
		push_net(); /* `!F` with the sealing pair, `!K` with both */
	}
	net_config_unlock();
	if (err != ESP_OK) {
		ESP_LOGE(TAG, "storing the keys failed: %s", esp_err_to_name(err));
		return err;
	}
	tyBusPublish(NETCFG_EVENT_KEYS, NULL, 0);
	net_config_state_changed();
	return ESP_OK;
}

/* The network was a cloud's (a follower's): its four parts leave NVS
 * (RAM holds none between uses); the radio gets the all-zero `!F` that
 * keeps its MAC down (doc/gateway/host-link.org: no network) and an
 * empty `!C`. */
void net_config_erase(void)
{
	net_config_lock();
	(void)config_erase(CFG_RADIO_NET);
	(void)config_erase(CFG_NET_KEYS);
	(void)config_erase(CFG_RADIO_MAC);
	(void)config_erase(CFG_JOIN_NET);
	net_config_cfg_changed();
	push_net();
	(void)slip_bridge_send_mac_config(NULL, 0);
	net_config_unlock();
	tyBusPublish(NETCFG_EVENT_JOIN, NULL, 0);
}

static void on_event(const TyBusEvent *e)
{
	(void)e;
	push_all();
}

static const TyBusStateTableRow kTable[] = {
	{ NULL, SLIP_EVENT_LINK_ALIVE,      NULL, on_event, NULL, NULL, false },
	{ NULL, SLIP_EVENT_FLEET_REQUESTED, NULL, on_event, NULL, NULL, false },
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER(
	"net_config", kTable, TB_TABLE_ROW_COUNT(kTable), NULL);

esp_err_t net_config_init(void)
{
	net_config_net_t n;
	esp_err_t err;

	s_mu = xSemaphoreCreateRecursiveMutexStatic(&s_mu_mem);
	err = net_config_cfg_init();
	if (err != ESP_OK) {
		return err;
	}
	tyBusSubscribe(&s_sub);
	net_config_role_init();
	net_config_state_init();
	if (!net_config_net_get(&n)) {
		err = net_config_make("its first start"); /* J3: every gateway runs its own */
	}
	memset(&n, 0, sizeof(n));
	err = err == ESP_OK ? net_config_rekey_init() : err;
	if (err != ESP_OK) {
		return err;
	}
	net_config_mqtt_init();
	ESP_LOGI(TAG, "armed (radio link up / ?F / cloud NetworkConfig), %s",
	         net_config_role() == NET_CONFIG_OWNER ? "runs its own network"
	                                               : "follows another gateway's network");
	return ESP_OK;
}
