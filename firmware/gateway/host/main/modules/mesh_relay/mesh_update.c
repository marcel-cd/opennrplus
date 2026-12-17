// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file mesh_update.c
 * @brief A node's update report to the cloud.
 *
 * The node's 8 octets on the endpoint 0x1C73 (doc/stack/update.org, "The
 * node's report": version 1, process, image (big endian), state, percent,
 * flags, reason) become an UplinkEnvelope with a NodeUpdateReport
 * (proto/cloud-uplink_001.proto) on tb/<gw>/dev/<eui64>/update. Flags bit
 * 0: the file is the node's own; bit 1: its header is read, bit 0 holds
 * (rule O1: the cloud does not wait for a node whose file it is not).
 */
#include "mesh_relay.h"

#include <stdio.h>
#include <time.h>

#include "esp_log.h"
#include "pb_encode.h"
#include "cloud-uplink_001.pb.h"

#include "cloud/identity.h"
#include "modules/mqtt/mqtt.h"

static const char *TAG = "mesh_relay";

#define REPORT_LEN 8u

void mesh_update_report(const char *eui_hex, const uint8_t *p, size_t len)
{
	onrp_cloud_UplinkEnvelope env = onrp_cloud_UplinkEnvelope_init_zero;
	onrp_cloud_NodeUpdateReport *r = &env.payload.node_update;
	uint8_t buf[96];
	pb_ostream_t out = pb_ostream_from_buffer(buf, sizeof(buf));
	char suffix[40];
	time_t now = 0;

	if (len < REPORT_LEN || p[0] != 1u || p[4] == 0u ||
	    p[4] > (uint8_t)_onrp_cloud_NodeUpdateReport_State_MAX) {
		ESP_LOGW(TAG, "%s: update report of %u octets not understood", eui_hex,
		         (unsigned)len);
		return;
	}
	time(&now);
	env.has_ts = true;
	env.ts.seconds = (int64_t)now;
	(void)identity_get_code(env.gateway_code, sizeof(env.gateway_code));
	env.which_payload = onrp_cloud_UplinkEnvelope_node_update_tag;
	r->process_id = p[1];
	r->image_id = (uint32_t)(p[2] << 8 | p[3]);
	r->state = (onrp_cloud_NodeUpdateReport_State)p[4];
	r->percent = p[5] > 100u ? 100u : p[5];
	r->for_this_node = (p[6] & 1u) != 0u;
	r->header_read = (p[6] & 2u) != 0u;
	/* A reason newer than this firmware's proto: unspecified. */
	r->reason = p[7] <= (uint8_t)_onrp_cloud_NodeUpdateReport_Reason_MAX
	                ? (onrp_cloud_NodeUpdateReport_Reason)p[7]
	                : onrp_cloud_NodeUpdateReport_Reason_REASON_UNSPECIFIED;
	if (!pb_encode(&out, onrp_cloud_UplinkEnvelope_fields, &env)) {
		ESP_LOGW(TAG, "update report encode failed: %s", PB_GET_ERROR(&out));
		return;
	}
	int n = snprintf(suffix, sizeof(suffix), "dev/%s/update", eui_hex);

	if (n > 0 && n < (int)sizeof(suffix)) {
		(void)mqtt_publish_tb_proto_kept(suffix, buf, out.bytes_written);
	}
}
