// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file mesh_peer_down.c
 * @brief The cloud's messages between nodes for this gateway (rule D2;
 *        proto/peer_001), on tb/<gw>/peer/cmd: a node's message from under
 *        another gateway as `T` to the radio, whose sink sends it down;
 *        the word on a message a node here sent as `W`, whose sink tells
 *        the sender (doc/gateway/host-link.org, link version 15). A
 *        message the radio did not take is told to the cloud as not
 *        delivered (QoS 1). The message is read straight into the frame.
 */

#include <string.h>

#include "esp_heap_caps.h"
#include "esp_log.h"

#include "cloud-downlink_001.pb.h"
#include "cloud-uplink_001.pb.h"
#include "pb_decode.h"
#include "pb_encode.h"

#include "cloud/identity.h"
#include "mesh_peer.h"
#include "modules/mqtt/mqtt.h"
#include "modules/slip_bridge/slip_bridge.h"

static const char *TAG = "mesh_peer";

static bool s_subscribed;

/* The esp-mqtt task's, one message at a time; in the large memory. */
static struct {
	onrp_cloud_DownlinkEnvelope env;
	onrp_cloud_UplinkEnvelope up;
	uint8_t frame[PEER_MSG_HDR + MESH_MSG_MAX];
} *s_d;

struct msg_in {
	uint8_t *buf;
	size_t cap, len;
	bool too_long;
};

static bool on_payload(pb_istream_t *stream, const pb_field_t *field, void **arg)
{
	struct msg_in *in = *arg;
	size_t n = stream->bytes_left;

	(void)field;
	in->too_long = n > in->cap;
	in->len = in->too_long ? 0U : n;
	return pb_read(stream, in->too_long ? NULL : in->buf, n);
}

/* The oneof's hook: nanopb clears the variant before it decodes it. */
static bool on_variant(pb_istream_t *stream, const pb_field_t *field, void **arg)
{
	(void)stream;
	if (field->tag == onrp_cloud_DownlinkEnvelope_peer_message_tag) {
		onrp_peer_PeerMessage *m = field->pData;

		m->payload.funcs.decode = on_payload;
		m->payload.arg = *arg;
	}
	return true;
}

/* The radio did not take a QoS 1 message: the cloud tells its sender. */
static void not_taken(const onrp_peer_PeerMessage *m)
{
	onrp_cloud_UplinkEnvelope *env = &s_d->up;
	uint8_t buf[64];
	pb_ostream_t out = pb_ostream_from_buffer(buf, sizeof(buf));

	memset(env, 0, sizeof(*env));
	(void)identity_get_code(env->gateway_code, sizeof(env->gateway_code));
	env->which_payload = onrp_cloud_UplinkEnvelope_peer_word_tag;
	env->payload.peer_word = (onrp_peer_PeerWord){
		.to_long_rd_id = m->from_long_rd_id, .num = m->num, .delivered = false,
		.life_ms = m->life_ms};
	if (!pb_encode(&out, onrp_cloud_UplinkEnvelope_fields, env) ||
	    mqtt_publish_tb_proto(PEER_TOPIC_UP, buf, out.bytes_written) < 0) {
		ESP_LOGW(TAG, "0x%08lx's message %lu: not told", (unsigned long)m->from_long_rd_id,
			 (unsigned long)m->num);
	}
}

static void on_cmd(const char *topic, size_t topic_len, const void *data, size_t data_len,
		   void *user)
{
	onrp_cloud_DownlinkEnvelope *env = &s_d->env;
	uint8_t *frame = s_d->frame;
	struct msg_in in = {.buf = &frame[PEER_MSG_HDR], .cap = MESH_MSG_MAX};
	pb_istream_t stream = pb_istream_from_buffer(data, data_len);
	esp_err_t err;

	(void)user;
	memset(env, 0, sizeof(*env));
	env->cb_payload.funcs.decode = on_variant;
	env->cb_payload.arg = &in;
	if (!pb_decode(&stream, onrp_cloud_DownlinkEnvelope_fields, env)) {
		ESP_LOGW(TAG, "%.*s: not a DownlinkEnvelope", (int)topic_len, topic);
		return;
	}
	if (env->which_payload == onrp_cloud_DownlinkEnvelope_peer_word_tag) {
		const onrp_peer_PeerWord *w = &env->payload.peer_word;

		err = mesh_peer_word_to_radio(w->to_long_rd_id, (uint16_t)w->num, w->delivered,
					      w->life_ms);
		ESP_LOGI(TAG, "word for 0x%08lx, message %lu: %s%s",
			 (unsigned long)w->to_long_rd_id, (unsigned long)w->num,
			 w->delivered ? "delivered" : "not delivered",
			 err == ESP_OK ? "" : " — not to the radio");
		return;
	}
	if (env->which_payload != onrp_cloud_DownlinkEnvelope_peer_message_tag) {
		ESP_LOGW(TAG, "%.*s: neither a message nor a word", (int)topic_len, topic);
		return;
	}
	const onrp_peer_PeerMessage *m = &env->payload.peer_message;
	const struct peer_frame f = {
		.from = m->from_long_rd_id, .to = m->to_long_rd_id, .ep = (uint16_t)m->endpoint,
		.qos = m->qos == 1U ? 1U : 0U, .num = (uint16_t)m->num,
		.hops = (uint8_t)(m->hops > 255U ? 255U : m->hops),
		.age_ms = m->has_age_ms ? m->age_ms : PEER_AGE_UNKNOWN, .life_ms = m->life_ms};

	if (in.too_long) {
		err = ESP_ERR_INVALID_SIZE;
	} else {
		peer_frame_put_msg(frame, 'T', &f);
		err = slip_bridge_send(frame, PEER_MSG_HDR + in.len);
	}
	if (err != ESP_OK && f.qos == 1U) {
		not_taken(m);
	}
	ESP_LOGI(TAG, "0x%08lx to 0x%08lx from under another gateway, %u octets, QoS %u: %s",
		 (unsigned long)f.from, (unsigned long)f.to, (unsigned int)in.len, f.qos,
		 err == ESP_OK ? "to the radio" : esp_err_to_name(err));
}

void mesh_peer_down_subscribe(void)
{
	if (s_d == NULL) {
		s_d = heap_caps_malloc(sizeof(*s_d), MALLOC_CAP_SPIRAM);
	}
	if (s_d != NULL && !s_subscribed &&
	    mqtt_subscribe_tb(PEER_TOPIC_DOWN, 1, on_cmd, NULL) == ESP_OK) {
		s_subscribed = true;
	}
}
