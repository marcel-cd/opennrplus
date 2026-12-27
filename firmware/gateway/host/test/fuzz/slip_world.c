// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* See slip_world.h: what the host link's files and the handlers of the
 * radio's frames call, with the checks on what they hand on. */

#include "slip_world.h"

#include <errno.h>
#include <string.h>

#include "bus/events.h"
#include "bus/tybus.h"
#include "cloud/identity.h"
#include "esp_timer.h"
#include "fuzz_common.h"
#include "modules/join_server/join_priv.h"
#include "modules/join_server/join_server.h"
#include "modules/mesh_relay/mesh_peer.h"
#include "modules/mesh_relay/mesh_relay.h"
#include "modules/mqtt/mqtt.h"
#include "modules/slip_bridge/slip_priv.h"
#include "modules/update/update_priv.h"
#include "time_sync/time_sync.h"

const uint8_t *w_frame;
size_t w_frame_len;
int64_t w_now_us;
unsigned int w_heard, w_lost, w_published, w_told, w_sent, w_armed, w_alive;
uint8_t w_tx[2048];
size_t w_tx_len;

/* ---- the clock, the bus ---- */

int64_t esp_timer_get_time(void)
{
	return w_now_us;
}

esp_err_t esp_timer_create(const esp_timer_create_args_t *args, esp_timer_handle_t *out)
{
	return ESP_OK;
}

esp_err_t esp_timer_start_periodic(esp_timer_handle_t timer, uint64_t period_us)
{
	return ESP_OK;
}

esp_err_t esp_timer_stop(esp_timer_handle_t timer)
{
	return ESP_OK;
}

bool time_sync_is_synced(void)
{
	return true;
}

int tyBusPublish(const char *event, void *data, size_t len)
{
	w_alive += event == SLIP_EVENT_LINK_ALIVE ? 1U : 0U;
	return 0;
}

/* The files that subscribed: w_bus() calls their rows. */
static const TyBusSubscriber *w_sub[4];
static unsigned int w_subs;
bool w_broker_stays;

int tyBusSubscribe(TyBusSubscriber *sub)
{
	FUZZ_CHECK(w_subs < sizeof(w_sub) / sizeof(w_sub[0]));
	w_sub[w_subs++] = sub;
	return 0;
}

void w_begin(void)
{
	w_now_us += 600LL * 1000000LL;
	w_now_us -= w_now_us % 3000; /* mqtt_is_connected() goes by the millisecond */
}

void w_bus(const char *event)
{
	const TyBusEvent e = TB_EVENT(event, NULL, 0);

	for (unsigned int i = 0; i < w_subs; i++) {
		for (size_t k = 0; k < w_sub[i]->tableRowCount; k++) {
			const TyBusStateTableRow *row = &w_sub[i]->table[k];

			if (row->event == event && row->entryAction != NULL) {
				row->entryAction(&e);
			}
		}
	}
}

/* ---- the UART and the supervision: not here ---- */

esp_err_t slip_uart_tx_init(void) { return ESP_OK; }
esp_err_t slip_uart_setup(void) { return ESP_OK; }
esp_err_t slip_uart_rx_start(void) { return ESP_OK; }
esp_err_t slip_supervise_reset_line_init(void) { return ESP_OK; }
void slip_supervise_start(void) {}

void slip_supervise_arm(void)
{
	w_armed++;
}

/* A frame to the radio: no longer than its receiver takes. */
esp_err_t slip_bridge_send(const uint8_t *data, size_t len)
{
	FUZZ_CHECK(len > 0U && len <= SLIP_RX_FRAME_MAX - CRC_LEN && len <= sizeof(w_tx));
	memcpy(w_tx, data, len);
	w_tx_len = len;
	w_sent++;
	return ESP_OK;
}

/* ---- the cloud ---- */

esp_err_t identity_get_code(char *out, size_t cap)
{
	strlcpy(out, "GW-01", cap);
	return ESP_OK;
}

bool identity_is_enrolled(void)
{
	return true;
}

bool mqtt_is_connected(void)
{
	return w_broker_stays || (w_now_us / 1000) % 3 != 0; /* now and then not */
}

/* A node's message for the cloud: its topic names the node, and it is no
 * longer than the network's largest message with what stands around it. */
int mqtt_publish_tb_proto_kept(const char *suffix, const void *buf, size_t len)
{
	FUZZ_CHECK(strncmp(suffix, "dev/", 4) == 0 && strlen(suffix) >= 4U + 16U + 4U &&
		   strlen(suffix) < 40U);
	FUZZ_CHECK(buf != NULL && len > 0U && len <= MESH_MSG_MAX + 96U);
	w_published++;
	w_told += strcmp(&suffix[strlen(suffix) - 5U], "/sent") == 0 ? 1U : 0U;
	return 1;
}

int mqtt_publish_tb_proto(const char *suffix, const void *buf, size_t len)
{
	FUZZ_CHECK(strcmp(suffix, PEER_TOPIC_UP) == 0);
	FUZZ_CHECK(buf != NULL && len > 0U && len <= PEER_MSG_HDR + MESH_MSG_MAX + 96U);
	w_published++;
	return mqtt_is_connected() ? 1 : -1;
}

void mesh_down_init(void) {}
void mesh_peer_down_subscribe(void) {}

/* ---- the join server ---- */

void join_server_heard(const uint8_t eui64[8])
{
	FUZZ_CHECK(eui64 >= w_frame && eui64 + 8 <= w_frame + w_frame_len);
	w_heard++;
}

void join_server_queue_lost(const uint8_t eui64[8])
{
	FUZZ_CHECK(eui64 >= w_frame && eui64 + 8 <= w_frame + w_frame_len);
	w_lost++;
}

void join_server_post(uint8_t kind) {}

/* One node is a member; the others are strangers. */
bool join_registry_find(const uint8_t eui64[8], join_registry_entry_t *out)
{
	static const uint8_t member[8] = {0x02, 0, 0, 0, 0, 0, 0, 0x01};

	memset(out, 0, sizeof(*out));
	return memcmp(eui64, member, 8) == 0;
}

void join_eui64_str(const uint8_t eui64[8], char out[17])
{
	static const char hex[] = "0123456789abcdef";

	for (int i = 0; i < 8; i++) {
		out[2 * i] = hex[eui64[i] >> 4];
		out[2 * i + 1] = hex[eui64[i] & 0x0fU];
	}
	out[16] = '\0';
}

/* ---- the node update's file: one of 100 octets, image 0x1234 ---- */

int update_store_read(uint16_t image_id, uint32_t off, uint8_t *buf, size_t n)
{
	FUZZ_CHECK(n <= SLIP_FRAME_MAX);
	if (image_id != 0x1234U) {
		return -ENOENT;
	}
	if (off >= 100U) {
		return -ERANGE;
	}
	n = n < 100U - off ? n : 100U - off;
	memset(buf, 0x5A, n);
	return (int)n;
}

void update_ctl_get(update_ctl_t *out)
{
	memset(out, 0, sizeof(*out));
}
