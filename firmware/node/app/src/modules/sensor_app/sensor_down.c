// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The demo node's application: what comes from the backend (an
 * onrp.mesh.Envelope, in the app's thread) — the operator's OnrpLedSet,
 * the DiagCommand (plan 01 6.2), the OnrpEventAck for the events' outbox
 * (plan 01 4.5f). Split from sensor_app.c.
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <pb_decode.h>

#include "led.h"
#include "mesh-messages_001.pb.h"
#include "node_diag.h"
#include "outbox.h"
#include "sensor_priv.h"

LOG_MODULE_DECLARE(sensor_app, CONFIG_APP_LOG_LEVEL);

static uint8_t byte_of(uint32_t v)
{
	return v > 255U ? 255U : (uint8_t)v;
}

void sensor_downlink(const uint8_t *data, size_t len)
{
	static onrp_mesh_Envelope env;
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
		outbox_ack(env.payload.onrp_event_ack.outbox_epoch, env.payload.onrp_event_ack.seq);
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
