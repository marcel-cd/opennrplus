// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The backend's messages to this node, on every member (a DK without the
 * sensor app too): decoded here, each served where it belongs — the
 * diagnostics, the LED, the sensor app's outbox.
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <pb_decode.h>

#include "downlink.h"
#include "led.h"
#include "mesh-messages_001.pb.h"
#include "node_diag.h"
#include "sensor_app.h"

LOG_MODULE_REGISTER(downlink, CONFIG_APP_LOG_LEVEL);

#define DATA_MAX 32U /* a downlink Envelope (an OnrpLedSet is ~10) */

struct msg {
	uint8_t len;
	uint8_t data[DATA_MAX];
};

K_MSGQ_DEFINE(downlink_q, sizeof(struct msg), 4, 4);

static uint8_t byte_of(uint32_t v)
{
	return v > 255U ? 255U : (uint8_t)v;
}

static void serve(const uint8_t *data, size_t len)
{
	static onrp_mesh_Envelope env; /* the work queue's only */
	pb_istream_t in = pb_istream_from_buffer(data, len);

	memset(&env, 0, sizeof(env));
	if (!pb_decode(&in, onrp_mesh_Envelope_fields, &env)) {
		LOG_WRN("downlink, %u octets: not an Envelope", (unsigned int)len);
		return;
	}
	switch (env.which_payload) {
	case onrp_mesh_Envelope_onrp_diag_cmd_tag:
		node_diag_command(env.payload.onrp_diag_cmd.seconds,
				  env.payload.onrp_diag_cmd.interval_s);
		break;
	case onrp_mesh_Envelope_onrp_event_ack_tag:
		sensor_app_event_ack(env.payload.onrp_event_ack.outbox_epoch,
				     env.payload.onrp_event_ack.seq);
		break;
	case onrp_mesh_Envelope_onrp_led_set_tag: {
		const onrp_mesh_OnrpLedSet *l = &env.payload.onrp_led_set;

		led_set_user(byte_of(l->red), byte_of(l->green), byte_of(l->blue));
		break;
	}
	default:
		LOG_INF("downlink: variant %u not served", (unsigned int)env.which_payload);
		break;
	}
}

static void work(struct k_work *w)
{
	struct msg m;

	ARG_UNUSED(w);
	while (k_msgq_get(&downlink_q, &m, K_NO_WAIT) == 0) {
		serve(m.data, m.len);
	}
}

static K_WORK_DEFINE(downlink_work, work);

void downlink_on_data(const uint8_t *data, size_t len)
{
	struct msg m;

	if (len > sizeof(m.data)) {
		LOG_WRN("downlink of %u octets: too long, dropped", (unsigned int)len);
		return;
	}
	m.len = (uint8_t)len;
	memcpy(m.data, data, len);
	if (k_msgq_put(&downlink_q, &m, K_NO_WAIT) != 0) {
		LOG_WRN("downlink: queue full, dropped");
		return;
	}
	(void)k_work_submit(&downlink_work);
}
