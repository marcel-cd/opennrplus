// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file mesh_down.c
 * @brief The cloud's commands to a node: DeviceCommandFrame
 *        on tb/<gw>/dev/<eui64>/cmd (proto/cloud-downlink_001, not
 *        retained) as a `D` frame to the radio (doc/gateway/host-link.org):
 *
 *          'D'  eui64[8]  cvg_endpoint(2 LE)  the message
 *
 * and one the cloud gave a reference (DeviceCommandFrame.ref, link version
 * 14) as a `Q` frame — the same behind a number of the host's (2 LE) —
 * whose fate the radio tells with `R` (mesh_result.c).
 *
 * The frame's mesh Envelope goes on OpenNR+'s endpoint, its app_message
 * (from the app's backend, doc/cloud/app-messages.org) on the app's.
 *
 * The radio maps the EUI-64 to the node's Long RD ID (its fleet table,
 * from the roster) and sends it MAC-secured through DLC + CVG; it drops
 * and logs what it cannot deliver. The gateway never decodes the inner
 * Envelope: it is the node's.
 */

#include <string.h>

#include "esp_log.h"

#include "cloud-downlink_001.pb.h"
#include "pb_decode.h"

#include <onrp/cvg/ep.h>

#include "bus/events.h"
#include "bus/tybus.h"
#include "cloud/identity.h"
#include "mesh_relay.h"
#include "modules/mqtt/mqtt.h"
#include "modules/slip_bridge/slip_bridge.h"

static const char *TAG = "mesh_down";

#define CMD_TOPIC "dev/+/cmd" /* below tb/<gw>/ */
#define D_HDR     (1U + 8U + 2U)
#define REF_LEN   2U /* a `Q` frame's number, before the `D` frame's content */

static bool s_subscribed;

/* The message for the node, read straight into the `D` frame behind its
 * header (up to MESH_MSG_MAX; no copy in the envelope). */
struct msg_in {
	uint8_t *buf;
	size_t cap, len;
	bool too_long;
	bool app; /* the app's own message, not an Envelope */
};

static bool on_msg(pb_istream_t *stream, const pb_field_t *field, void **arg)
{
	struct msg_in *in = *arg;
	size_t n = stream->bytes_left;

	in->app = field->tag == onrp_cloud_DeviceCommandFrame_app_message_tag;
	in->too_long = n > in->cap;
	in->len = in->too_long ? 0U : n;
	return pb_read(stream, in->too_long ? NULL : in->buf, n);
}

/* The oneof's hook: nanopb clears the variant before it decodes it. */
static bool on_variant(pb_istream_t *stream, const pb_field_t *field, void **arg)
{
	(void)stream;
	if (field->tag == onrp_cloud_DownlinkEnvelope_device_command_tag) {
		onrp_cloud_DeviceCommandFrame *c = field->pData;

		c->mesh_envelope.funcs.decode = on_msg;
		c->mesh_envelope.arg = *arg;
		c->app_message.funcs.decode = on_msg;
		c->app_message.arg = *arg;
	}
	return true;
}

static void on_cmd(const char *topic, size_t topic_len, const void *data, size_t data_len,
		   void *user)
{
	/* esp-mqtt task, one message at a time */
	static onrp_cloud_DownlinkEnvelope env;
	/* The message behind room for a `Q` frame's header; a `D` frame starts
	 * REF_LEN later. */
	static uint8_t frame[REF_LEN + D_HDR + MESH_MSG_MAX];
	struct msg_in in = {.buf = &frame[REF_LEN + D_HDR], .cap = MESH_MSG_MAX};
	pb_istream_t stream = pb_istream_from_buffer(data, data_len);

	(void)user;
	memset(&env, 0, sizeof(env));
	env.cb_payload.funcs.decode = on_variant;
	env.cb_payload.arg = &in;
	if (!pb_decode(&stream, onrp_cloud_DownlinkEnvelope_fields, &env) ||
	    env.which_payload != onrp_cloud_DownlinkEnvelope_device_command_tag) {
		ESP_LOGW(TAG, "%.*s: not a DeviceCommandFrame", (int)topic_len, topic);
		return;
	}
	const onrp_cloud_DeviceCommandFrame *c = &env.payload.device_command;
	size_t n = in.len;

	if (n == 0U || in.too_long) {
		ESP_LOGW(TAG, "%.*s: %s", (int)topic_len, topic,
			 in.too_long ? "longer than the network's largest message" : "no message");
		return;
	}
	/* QoS 1 (rule Q1): on the endpoint the radio runs the ARQ on. */
	const uint16_t ep = in.app ? (c->qos == 1U ? ONRP_CVG_EP_APP_Q1 : ONRP_CVG_EP_APP)
				   : (c->qos == 1U ? ONRP_CVG_EP_ENVELOPE_Q1 : ONRP_CVG_EP_ENVELOPE);
	const uint16_t ref = c->ref != 0U ? mesh_result_expect(c->target_eui64, c->ref) : 0U;
	uint8_t *d = &frame[REF_LEN]; /* the `D` frame's content */
	esp_err_t err;

	memcpy(&d[1], c->target_eui64, 8);
	d[9] = (uint8_t)(ep & 0xFFU);
	d[10] = (uint8_t)(ep >> 8);
	if (ref != 0U) {
		frame[0] = 'Q';
		frame[1] = (uint8_t)(ref & 0xFFU);
		frame[2] = (uint8_t)(ref >> 8);
		err = slip_bridge_send(frame, REF_LEN + D_HDR + n);
	} else {
		d[0] = 'D';
		err = slip_bridge_send(d, D_HDR + n);
	}
	if (err != ESP_OK && c->ref != 0U) {
		mesh_result_now(c->target_eui64, c->ref, false); /* the radio never got it */
	}

	ESP_LOGI(TAG, "%02x%02x%02x%02x%02x%02x%02x%02x: %u octets%s to the radio, QoS %u%s%s",
		 c->target_eui64[0], c->target_eui64[1], c->target_eui64[2], c->target_eui64[3],
		 c->target_eui64[4], c->target_eui64[5], c->target_eui64[6], c->target_eui64[7],
		 (unsigned int)n, in.app ? " (the app's)" : "", c->qos == 1U ? 1U : 0U,
		 err == ESP_OK ? "" : " — not sent: ",
		 err == ESP_OK ? "" : esp_err_to_name(err));
}

static void subscribe(void)
{
	if (!s_subscribed && mqtt_subscribe_tb(CMD_TOPIC, 1, on_cmd, NULL) == ESP_OK) {
		s_subscribed = true;
	}
}

static void on_enrolled(const TyBusEvent *e)
{
	(void)e;
	subscribe();
}

static const TyBusStateTableRow kTable[] = {
	{NULL, CLOUD_EVENT_ENROLLED, NULL, on_enrolled, NULL, NULL, false},
};

static TyBusSubscriber s_sub = TB_SUBSCRIBER("mesh_down", kTable, TB_TABLE_ROW_COUNT(kTable), NULL);

void mesh_down_init(void)
{
	mesh_result_init();
	tyBusSubscribe(&s_sub);
	if (identity_is_enrolled()) {
		subscribe(); /* enrolled before this boot: no ENROLLED event */
	}
}
