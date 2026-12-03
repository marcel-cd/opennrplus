// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_diag's sections out (plan 6.2): each one UplinkEnvelope{GatewayDiag}
 * on tb/<gw>/gw/diag. The report field by callback: the radio's bytes as
 * they came, or the host's own Report. The radio's come in slip_rx (4 KB
 * stack), the host's in the tybus task: each its own static envelope and
 * buffer.
 */

#include <string.h>
#include <time.h>

#include "esp_log.h"
#include "esp_system.h"
#include "esp_timer.h"
#include "sdkconfig.h"

#include "cloud-uplink_001.pb.h"
#include "diagnostics_001.pb.h"
#include "pb_encode.h"

#include "cloud/identity.h"
#include "config/config.h"
#include "gw_diag_priv.h"
#include "modules/join_server/join_server.h"
#include "modules/mesh_relay/mesh_relay.h"
#include "modules/mqtt/mqtt.h"
#include "modules/slip_bridge/slip_bridge.h"
#include "time_sync/time_sync.h"

static const char *TAG = "gw_diag";

#define TOPIC "gw/diag" /* below tb/<gw>/ */

struct raw {
	const uint8_t *p;
	size_t n;
};

static bool enc_raw(pb_ostream_t *s, const pb_field_t *f, void *const *arg)
{
	const struct raw *r = *arg;

	return pb_encode_tag_for_field(s, f) && pb_encode_string(s, r->p, r->n);
}

/* The Report, and inside it its one section, the host's. */
static bool enc_report(pb_ostream_t *s, const pb_field_t *f, void *const *arg)
{
	return pb_encode_tag_for_field(s, f) &&
	       pb_encode_submessage(s, onrp_diag_Report_fields, *arg);
}

static bool enc_host(pb_ostream_t *s, const pb_field_t *f, void *const *arg)
{
	return pb_encode_tag_for_field(s, f) &&
	       pb_encode_submessage(s, onrp_diag_HostDiag_fields, *arg);
}

static void gateway_code(char *out, size_t cap)
{
	if (identity_is_enrolled() && identity_get_serial(out, cap) == ESP_OK && out[0] != '\0') {
		return;
	}
	(void)config_get_str(CFG_GW_CODE, out, cap, NULL);
}

static void publish(onrp_cloud_UplinkEnvelope *env, uint8_t *buf, size_t cap, uint32_t seq)
{
	time_t now = 0;

	time(&now);
	env->has_ts = true;
	env->ts.seconds = (int64_t)now;
	gateway_code(env->gateway_code, sizeof(env->gateway_code));
	env->which_payload = onrp_cloud_UplinkEnvelope_gateway_diag_tag;

	pb_ostream_t out = pb_ostream_from_buffer(buf, cap);

	if (!pb_encode(&out, onrp_cloud_UplinkEnvelope_fields, env)) {
		ESP_LOGW(TAG, "round %u: encode failed: %s", (unsigned)seq, PB_GET_ERROR(&out));
		return;
	}
	if (mqtt_publish_tb_proto(TOPIC, buf, out.bytes_written) < 0) {
		ESP_LOGW(TAG, "round %u: not published", (unsigned)seq);
	}
}

void gw_diag_pub_radio(uint32_t seq, const uint8_t *report, size_t len)
{
	static onrp_cloud_UplinkEnvelope env;
	static uint8_t buf[704]; /* a link frame and the envelope */
	struct raw r = {report, len};

	memset(&env, 0, sizeof(env));
	env.payload.gateway_diag.source = onrp_cloud_GatewayDiag_Source_SOURCE_RADIO;
	env.payload.gateway_diag.report.funcs.encode = enc_raw;
	env.payload.gateway_diag.report.arg = &r;
	publish(&env, buf, sizeof(buf), seq);
}

static void host_of(onrp_diag_HostDiag *h)
{
	slip_bridge_link_info_t li;
	join_server_status_t js;
	uint8_t how = 0;

	slip_bridge_link_info(&li);
	join_server_status(&js);
	h->uptime_s = (uint32_t)(esp_timer_get_time() / 1000000);
	strncpy(h->firmware, CONFIG_ONRP_GW_FIRMWARE_VERSION, sizeof(h->firmware) - 1);
	h->reset_reason = (uint32_t)esp_reset_reason();
	h->heap_free = esp_get_free_heap_size();
	h->heap_min = esp_get_minimum_free_heap_size();
	h->link_alive = li.link_alive;
	h->link_version = li.link_version;
	h->hb_age_ms = li.hb_age_ms;
	h->crc_errors = li.crc_errors;
	h->rx_frames = li.rx_frames_total;
	h->radio_resets = li.radio_resets;
	h->radio_uptime_s = li.radio_uptime_s;
	h->radio_crc_errors = li.radio_crc_errors;
	h->radio_rx_frames = li.radio_rx_frames;
	h->radio_tx_frames = li.radio_tx_frames;
	h->time_synced = time_sync_is_synced();
	mqtt_counts(&h->mqtt_publishes, &h->mqtt_errors);
	mesh_relay_counts(&h->mesh_up, &h->mesh_up_errors);
	join_server_joining(&h->joining_left_s, &how);
	h->nodes_known = js.nodes;
}

void gw_diag_pub_host(uint32_t seq)
{
	static onrp_cloud_UplinkEnvelope env;
	static onrp_diag_Report rep;
	static onrp_diag_HostDiag host;
	static uint8_t buf[320];

	memset(&env, 0, sizeof(env));
	memset(&rep, 0, sizeof(rep));
	memset(&host, 0, sizeof(host));
	host_of(&host);
	rep.seq = seq;
	rep.full = true;
	rep.host.funcs.encode = enc_host;
	rep.host.arg = &host;
	env.payload.gateway_diag.source = onrp_cloud_GatewayDiag_Source_SOURCE_HOST;
	env.payload.gateway_diag.report.funcs.encode = enc_report;
	env.payload.gateway_diag.report.arg = &rep;
	publish(&env, buf, sizeof(buf), seq);
}
