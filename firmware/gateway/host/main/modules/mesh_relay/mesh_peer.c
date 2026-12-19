// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file mesh_peer.c
 * @brief Messages between nodes under different gateways (rule D2;
 *        doc/gateway/host-link.org, link version 15; proto/peer_001):
 *
 *  - The radio is told whether other gateways are reached (`G`): yes
 *    while the gateway is enrolled with a cloud; again at every radio
 *    start. Without, its sink keeps such messages in its own tree.
 *  - A node's message to a node under another gateway (`N`) and the word
 *    on one sent down here (`W`) go to the cloud on tb/<gw>/gw/peer.
 *    While the cloud is out of reach they are held (peer_hold.c), each
 *    as long as its life has left, the hold added to its age; one whose
 *    time ran out is dropped, and a QoS 1 message's sender is told not
 *    delivered (a `W` to the radio).
 *  - From the cloud on tb/<gw>/peer/cmd (mesh_peer_down.c): a message
 *    from under another gateway as `T` to the radio, a word as `W`.
 */

#include "mesh_peer.h"

#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"
#include "esp_timer.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"

#include "cloud-uplink_001.pb.h"
#include "pb_encode.h"

#include "bus/events.h"
#include "bus/tybus.h"
#include "cloud/identity.h"
#include "modules/mqtt/mqtt.h"
#include "modules/slip_bridge/slip_bridge.h"
#include "peer_hold.h"

static const char *TAG = "mesh_peer";

#define HOLD_BYTES (64U * 1024U) /* about forty of the longest (impl.) */

#define FRAME_BYTES (PEER_MSG_HDR + MESH_MSG_MAX)
#define REC_BYTES  (PEER_HOLD_REC_HDR + FRAME_BYTES)
#define BUF_BYTES  (PEER_MSG_HDR + MESH_MSG_MAX + 96U)

static struct peer_hold s_hold;
static SemaphoreHandle_t s_lock;
/* Under s_lock, in the large memory with the hold: a frame from the
 * radio with its tag again, a record taken from the hold, the encoded
 * envelope. */
static uint8_t *s_in, *s_rec, *s_buf;
static onrp_cloud_UplinkEnvelope *s_env;

static uint64_t now_ms(void)
{
	return (uint64_t)(esp_timer_get_time() / 1000);
}

static bool payload_out(pb_ostream_t *s, const pb_field_t *field, void *const *arg)
{
	const struct peer_frame *f = *arg;

	return pb_encode_tag_for_field(s, field) && pb_encode_string(s, f->data, f->len);
}

/* One `N` or `W` frame of the radio's to the cloud, `held_ms` added to its
 * age. */
static bool publish(const uint8_t *frame, size_t len, uint32_t held_ms)
{
	onrp_cloud_UplinkEnvelope *env = s_env;
	struct peer_frame f;
	pb_ostream_t out = pb_ostream_from_buffer(s_buf, BUF_BYTES);

	memset(env, 0, sizeof(*env));
	(void)identity_get_code(env->gateway_code, sizeof(env->gateway_code));
	if (peer_frame_msg(frame, len, &f)) {
		onrp_peer_PeerMessage *m = &env->payload.peer_message;

		env->which_payload = onrp_cloud_UplinkEnvelope_peer_message_tag;
		*m = (onrp_peer_PeerMessage){.from_long_rd_id = f.from, .to_long_rd_id = f.to,
					     .endpoint = f.ep, .qos = f.qos, .num = f.num,
					     .hops = f.hops, .life_ms = f.life_ms};
		m->has_age_ms = f.age_ms != PEER_AGE_UNKNOWN;
		m->age_ms = m->has_age_ms ? f.age_ms + held_ms : 0U;
		m->payload.funcs.encode = payload_out;
		m->payload.arg = &f;
	} else if (peer_frame_word(frame, len, &f)) {
		env->which_payload = onrp_cloud_UplinkEnvelope_peer_word_tag;
		env->payload.peer_word = (onrp_peer_PeerWord){
			.to_long_rd_id = f.to, .num = f.num, .delivered = f.qos != 0U,
			.life_ms = peer_frame_left(frame, len, held_ms)}; /* what is left */
	} else {
		ESP_LOGW(TAG, "%c frame of %u octets: not a message nor a word, dropped",
			 len > 0U ? frame[0] : '-', (unsigned int)len);
		return true; /* nothing to send again */
	}
	return pb_encode(&out, onrp_cloud_UplinkEnvelope_fields, env) &&
	       mqtt_publish_tb_proto(PEER_TOPIC_UP, s_buf, out.bytes_written) >= 0;
}

/* A message whose time ran out: its sender told, if it waits (QoS 1). */
static void gone(const uint8_t *frame, size_t len, void *user)
{
	struct peer_frame f;

	(void)user;
	if (peer_frame_msg(frame, len, &f)) {
		ESP_LOGW(TAG, "0x%08lx to 0x%08lx: its life ran out here", (unsigned long)f.from,
			 (unsigned long)f.to);
		if (f.qos == 1U) {
			(void)mesh_peer_word_to_radio(f.from, f.num, false, f.life_ms);
		}
	}
}

/* What the hold has, to the cloud, while it takes them. */
static void flush(void)
{
	uint32_t held;
	size_t n;

	xSemaphoreTake(s_lock, portMAX_DELAY);
	while (mqtt_is_connected() &&
	       (n = peer_hold_take(&s_hold, now_ms(), s_rec, REC_BYTES, &held, gone, NULL)) >
		       0U) {
		if (!publish(s_rec, n, held)) {
			/* Again at the next connection: at the end now, its
			 * time counted from here. */
			(void)peer_hold_put(&s_hold, now_ms(), peer_frame_left(s_rec, n, held), s_rec,
					    n);
			break;
		}
	}
	xSemaphoreGive(s_lock);
}

/* slip_rx task: `N` and `W` from the radio; the bridge hands the frame
 * without its tag. */
static void on_frame(uint8_t tag, const uint8_t *payload, size_t n)
{
	struct peer_frame f;
	const uint8_t *frame = s_in;
	size_t len = n + 1U;
	bool sent = false;

	if (len > FRAME_BYTES) {
		ESP_LOGW(TAG, "%c frame of %u octets: too long", tag, (unsigned int)len);
		return;
	}
	xSemaphoreTake(s_lock, portMAX_DELAY);
	s_in[0] = tag;
	memcpy(&s_in[1], payload, n);
	if (!identity_is_enrolled()) {
		gone(frame, len, NULL); /* no cloud: nowhere to go */
	} else {
		sent = peer_hold_count(&s_hold) == 0U && mqtt_is_connected() &&
		       publish(frame, len, 0U);
		if (!sent && !peer_hold_put(&s_hold, now_ms(), peer_frame_left(frame, len, 0U),
					    frame, len)) {
			ESP_LOGW(TAG, "%c frame of %u octets: not held", tag, (unsigned int)len);
		}
	}
	if (peer_frame_msg(frame, len, &f)) {
		ESP_LOGI(TAG, "0x%08lx to 0x%08lx under another gateway, %u octets: %s",
			 (unsigned long)f.from, (unsigned long)f.to, (unsigned int)f.len,
			 sent ? "to the cloud" : "held");
	} else if (peer_frame_word(frame, len, &f)) {
		ESP_LOGI(TAG, "word for 0x%08lx, message %u: %s", (unsigned long)f.to, f.num,
			 sent ? "to the cloud" : "held");
	}
	xSemaphoreGive(s_lock);
}

static void on_msg(const uint8_t *payload, size_t n, void *user)
{
	(void)user;
	on_frame('N', payload, n);
}

static void on_word(const uint8_t *payload, size_t n, void *user)
{
	(void)user;
	on_frame('W', payload, n);
}

esp_err_t mesh_peer_word_to_radio(uint32_t to, uint16_t num, bool delivered, uint32_t life_ms)
{
	uint8_t w[PEER_WORD_LEN];

	peer_frame_put_word(w, to, num, delivered, life_ms);
	return slip_bridge_send(w, sizeof(w));
}

/* `G`: other gateways reached while enrolled. */
static void tell_gateways(const TyBusEvent *e)
{
	const uint8_t g[2] = {'G', identity_is_enrolled() ? 1U : 0U};

	(void)e;
	if (slip_bridge_send(g, sizeof(g)) == ESP_OK) {
		ESP_LOGI(TAG, "radio told: other gateways %s", g[1] ? "reached" : "not reached");
	}
}

static void on_connected(const TyBusEvent *e)
{
	(void)e;
	flush();
}

static void on_enrolled(const TyBusEvent *e)
{
	tell_gateways(e);
	mesh_peer_down_subscribe();
}

static const TyBusStateTableRow kTable[] = {
	{NULL, SLIP_EVENT_LINK_ALIVE, NULL, tell_gateways, NULL, NULL, false},
	{NULL, SLIP_EVENT_FLEET_REQUESTED, NULL, tell_gateways, NULL, NULL, false},
	{NULL, CLOUD_EVENT_ENROLLED, NULL, on_enrolled, NULL, NULL, false},
	{NULL, CLOUD_EVENT_FORGOTTEN, NULL, tell_gateways, NULL, NULL, false},
	{NULL, BROKER_EVENT_CONNECTED, NULL, on_connected, NULL, NULL, false},
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER("mesh_peer", kTable, TB_TABLE_ROW_COUNT(kTable), NULL);

void mesh_peer_init(void)
{
	uint8_t *mem =
		heap_caps_malloc(FRAME_BYTES + REC_BYTES + BUF_BYTES + HOLD_BYTES, MALLOC_CAP_SPIRAM);

	s_env = heap_caps_malloc(sizeof(*s_env), MALLOC_CAP_SPIRAM);
	s_lock = xSemaphoreCreateMutex();
	if (mem == NULL || s_env == NULL || s_lock == NULL) {
		ESP_LOGE(TAG, "no memory: messages to nodes under other gateways are lost");
		return;
	}
	s_in = mem;
	s_rec = &mem[FRAME_BYTES];
	s_buf = &mem[FRAME_BYTES + REC_BYTES];
	peer_hold_init(&s_hold, &mem[FRAME_BYTES + REC_BYTES + BUF_BYTES], HOLD_BYTES);
	if (slip_bridge_register_app_handler('N', on_msg, NULL) != ESP_OK ||
	    slip_bridge_register_app_handler('W', on_word, NULL) != ESP_OK) {
		ESP_LOGE(TAG, "not set up: messages to nodes under other gateways are lost");
		return;
	}
	tyBusSubscribe(&s_sub);
	if (identity_is_enrolled()) {
		mesh_peer_down_subscribe(); /* enrolled before this boot: no ENROLLED event */
	}
	tell_gateways(NULL);
}
