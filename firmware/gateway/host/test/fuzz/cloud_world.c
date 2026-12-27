// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* See cloud_world.h: what the handlers of the cloud's messages call, with
 * the checks on what they hand on — to the stored network, to the radio,
 * to the join server. */

#include "cloud_world.h"

#include <string.h>

#include "bus/tybus.h"
#include "cloud/identity.h"
#include "esp_timer.h"
#include "fuzz_common.h"
#include "modules/gw_diag/gw_diag_priv.h"
#include "modules/join_server/join_priv.h"
#include "modules/join_server/join_server.h"
#include "modules/mesh_relay/mesh_relay.h"
#include "modules/net_config/net_config_priv.h"
#include "modules/net_config/net_id.h"
#include "modules/slip_bridge/slip_bridge.h"
#include "modules/update/update_priv.h"
#include "nvs.h"

struct w_topic w_topic[W_TOPICS];
unsigned int w_topics;
struct w_gateway W;

void w_start(net_config_role_t role, unsigned int nodes, bool has_net)
{
	memset(&W, 0, sizeof(W));
	W.has_net = has_net;
	W.role = role;
	W.nodes = nodes;
	W.net = (net_config_net_t){.network_id = 0x5C3A91E7, .sink_long_rd_id = 1, .channel = 1671};
	memset(W.net.key_cipher, 0x11, sizeof(W.net.key_cipher));
	memset(W.net.key_integrity, 0x22, sizeof(W.net.key_integrity));
	W.keys.other_index = NET_CONFIG_KEY_NONE;
}

static bool zero(const uint8_t *p, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		if (p[i] != 0U) {
			return false;
		}
	}
	return true;
}

/* ---- the broker, the bus, the clock ---- */

/* A file that is started again for an input subscribes again: its topic
 * keeps its place. */
esp_err_t mqtt_subscribe_tb(const char *suffix, int qos, mqtt_data_handler_t handler, void *user)
{
	unsigned int i = 0;

	while (i < w_topics && strcmp(w_topic[i].suffix, suffix) != 0) {
		i++;
	}
	FUZZ_CHECK(i < W_TOPICS);
	w_topic[i] = (struct w_topic){suffix, handler, user};
	w_topics += i == w_topics ? 1U : 0U;
	return ESP_OK;
}

int mqtt_publish_tb_proto(const char *suffix, const void *buf, size_t len)
{
	FUZZ_CHECK(buf != NULL && len > 0U && len <= 64U);
	return 1;
}

int tyBusPublish(const char *event, void *data, size_t len) { return 0; }
int tyBusSubscribe(TyBusSubscriber *sub) { return 0; }
int64_t esp_timer_get_time(void) { return 1000000; }
esp_err_t esp_timer_create(const esp_timer_create_args_t *a, esp_timer_handle_t *o) { return ESP_OK; }
esp_err_t esp_timer_stop(esp_timer_handle_t t) { return ESP_OK; }

/* A round of diagnostics: no more often than every 10 s. */
esp_err_t esp_timer_start_periodic(esp_timer_handle_t t, uint64_t period_us)
{
	FUZZ_CHECK(period_us >= 10ULL * 1000000ULL && period_us <= 3600ULL * 1000000ULL);
	return ESP_OK;
}

bool identity_is_enrolled(void) { return true; }

esp_err_t identity_get_code(char *out, size_t cap)
{
	strlcpy(out, "GW-01", cap);
	return ESP_OK;
}

/* The flash takes what it is given; nothing is read back from it. */
esp_err_t nvs_open(const char *ns, int mode, nvs_handle_t *out) { return ESP_OK; }
void nvs_close(nvs_handle_t h) {}
esp_err_t nvs_commit(nvs_handle_t h) { return ESP_OK; }
esp_err_t nvs_get_blob(nvs_handle_t h, const char *k, void *o, size_t *n) { return ESP_FAIL; }

esp_err_t nvs_set_blob(nvs_handle_t h, const char *key, const void *value, size_t len)
{
	FUZZ_CHECK(value != NULL && len == sizeof(update_ctl_t));
	return ESP_OK;
}

void gw_diag_pub_host(uint32_t seq) {}
void gw_diag_pub_radio(uint32_t seq, const uint8_t *report, size_t len) {}
esp_err_t slip_bridge_send_diag_query(uint32_t seq) { return ESP_OK; }
void slip_bridge_on_diag(slip_bridge_diag_cb_t cb) {}

/* ---- the radio: a frame no longer than the link's largest ---- */

esp_err_t slip_bridge_send(const uint8_t *data, size_t len)
{
	FUZZ_CHECK(data != NULL && len > 0U && len <= SLIP_FRAME_MAX);
	return (len & 1U) != 0U ? ESP_OK : ESP_FAIL; /* now and then it is away */
}

esp_err_t slip_bridge_send_mac_config(const uint8_t *pb, size_t len)
{
	struct onrp_mac_cfg c;
	static onrp_cfg_MacConfig msg;
	const char *why = NULL;

	/* What the radio is to run, taken as the radio takes it (onto
	 * nothing): it fits a frame, decodes, names every field and is valid. */
	FUZZ_CHECK(len > 0U && len <= ONRP_MAC_CFG_PB_MAX);
	FUZZ_CHECK(onrp_mac_cfg_pb_decode(pb, len, &msg) == 0 && onrp_mac_cfg_pb_complete(&msg));
	memset(&c, 0, sizeof(c));
	c.format = ONRP_MAC_CFG_FORMAT;
	FUZZ_CHECK(onrp_mac_cfg_from_pb(&c, &msg) >= 0);
	FUZZ_CHECK(onrp_mac_cfg_validate(&c, &why) == 0);
	return ESP_OK;
}

uint16_t mesh_result_expect(const uint8_t eui64[8], uint32_t cloud_ref)
{
	return (uint16_t)(cloud_ref & 0x7U); /* now and then none */
}

esp_err_t mesh_peer_word_to_radio(uint32_t to, uint16_t num, bool delivered, uint32_t life_ms)
{
	return ESP_OK;
}

void mesh_result_now(const uint8_t eui64[8], uint32_t cloud_ref, bool delivered) {}
void mesh_result_init(void) {}
void update_link_send_control(void) {}

/* ---- the join server ---- */

void join_server_remote(uint32_t open_s) {}

/* A member's join record from the cloud: no longer than a record. */
bool join_server_queue_wait(const item_t *it, uint32_t wait_ms)
{
	FUZZ_CHECK(it->kind == JOIN_ITEM_RECORD && it->record.rec_len <= sizeof(it->record.rec));
	return true;
}

unsigned int join_registry_count(void) { return W.nodes; }

/* ---- the stored network ---- */

void net_config_lock(void) {}
void net_config_unlock(void) {}
net_config_role_t net_config_role(void) { return W.role; }

bool net_config_net_get(net_config_net_t *out)
{
	*out = W.net;
	return W.has_net;
}

bool net_config_mac_get(net_config_mac_t *out)
{
	*out = W.mac;
	return W.mac.len > 0U;
}

bool net_config_join_get(net_config_join_t *out)
{
	*out = W.join;
	return W.has_net;
}

void net_config_keys_get(net_config_keys_t *out) { *out = W.keys; }

esp_err_t net_config_make(const char *why)
{
	W.has_net = true;
	return ESP_OK;
}

esp_err_t net_config_role_set(net_config_role_t role)
{
	W.role = role; /* which network it follows: checked where that is stored */
	return ESP_OK;
}

/* What goes into the flash is a usable network, whatever the message
 * held: the checks of net_config_take.h, made here again. */
esp_err_t net_config_set(const net_config_net_t *net, const net_config_mac_t *mac,
			 const net_config_join_t *join, const net_config_keys_t *keys)
{
	FUZZ_CHECK(net_id_ok(net->network_id));
	FUZZ_CHECK(net->sink_long_rd_id >= 1U && net->sink_long_rd_id <= 0xFFFFFFFDU);
	FUZZ_CHECK(!zero(net->key_cipher, NET_CONFIG_KEY_LEN) &&
		   !zero(net->key_integrity, NET_CONFIG_KEY_LEN));
	FUZZ_CHECK(mac->len <= sizeof(mac->pb));
	FUZZ_CHECK((join->long_first == 0U && join->long_last == 0U) ||
		   (join->long_first >= 1U && join->long_first <= join->long_last &&
		    join->long_last <= 0xEFFFU));
	FUZZ_CHECK(keys->seal_index <= 3U);
	FUZZ_CHECK(keys->other_index == NET_CONFIG_KEY_NONE ||
		   (keys->other_index <= 3U && keys->other_index != keys->seal_index));
	/* J3: a gateway with nodes keeps the network it runs, its own or one
	 * it follows. */
	FUZZ_CHECK(!(W.has_net && W.nodes > 0U && net->network_id != W.net.network_id));
	W.net = *net;
	W.mac = *mac;
	W.join = *join;
	W.keys = *keys;
	W.has_net = true;
	W.sets++;
	net_config_cfg_changed();
	return ESP_OK;
}

/* A dead gateway's network taken over: never by a gateway with nodes. */
esp_err_t net_config_adopt(const net_config_adopt_t *a, const char *why)
{
	if (W.nodes > 0U) {
		return ESP_ERR_INVALID_STATE;
	}
	FUZZ_CHECK(net_id_ok(a->network_id) && a->has_keys && a->settings != NULL);
	FUZZ_CHECK(a->sink_long_rd_id >= 1U && a->sink_long_rd_id <= 0xFFFFFFFDU);
	W.net.network_id = a->network_id;
	W.net.sink_long_rd_id = a->sink_long_rd_id;
	memcpy(W.net.key_cipher, a->key_cipher, NET_CONFIG_KEY_LEN);
	memcpy(W.net.key_integrity, a->key_integrity, NET_CONFIG_KEY_LEN);
	W.keys = a->keys;
	W.mac = *a->settings;
	W.role = NET_CONFIG_OWNER;
	W.has_net = true;
	W.adopts++;
	return ESP_OK;
}

void net_config_rekey_from_keys(const char *why) {}
void net_config_rekey_followers(uint32_t followers, uint32_t away) {}
void net_config_rekey_requests(uint32_t asked) {}
