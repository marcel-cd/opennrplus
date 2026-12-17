// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The node's own messages to and from the backend (CONFIG_ONRP_NODE_DIAG):
 * OpenNR+'s Envelope (proto/mesh-messages_001.proto) on its endpoint,
 * beside the app's — every app's node has them, without a line in the app.
 *
 *  - What the node is (OnrpNodeInfo: its hardware model, the app's
 *    version, the source it was built from): once after each start and
 *    each join, QoS 1; one the backend did not confirm goes again with
 *    the next link.
 *  - The operator's DiagCommand: the diagnostics on for a time
 *    (node_diag.c).
 *
 * Both in the node's thread, before the app's hooks (node_zephyr.c). A
 * DiagCommand never reaches the app; another Envelope message goes on to
 * an app that declared the endpoint, and is dropped for one that did not.
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <pb_decode.h>
#include <pb_encode.h>

#include <onrp/cvg/ep.h>
#include <onrp/node.h>

#include "../node_zephyr_priv.h"
#include "mesh-messages_001.pb.h"
#include "node_own_priv.h"

#if __has_include(<app_version.h>)
#include <app_version.h>
#endif

LOG_MODULE_DECLARE(onrp_node, CONFIG_ONRP_NODE_LOG_LEVEL);

#ifndef APP_VERSION_TWEAK_STRING
#define APP_VERSION_TWEAK_STRING "0.0.0+0" /* an app without a VERSION file */
#endif
#ifndef ONRP_NODE_BUILD
#define ONRP_NODE_BUILD "unknown"
#endif

static struct onrp_node *node;
/* The node's thread only. */
static bool info_owed = true; /* none since the start or the join, or not confirmed */
static int info_handle;       /* the one on its way, 0: none */

struct onrp_node *node_own_node(void)
{
	return node;
}

static void info_send(void)
{
	onrp_mesh_OnrpNodeInfo i = onrp_mesh_OnrpNodeInfo_init_zero;
	uint8_t buf[onrp_mesh_OnrpNodeInfo_size + 8];
	pb_ostream_t out = pb_ostream_from_buffer(buf, sizeof(buf));
	int h;

	if (!info_owed || info_handle != 0) {
		return;
	}
	i.hw_model = node->cfg.hw_model;
	strncpy(i.firmware, APP_VERSION_TWEAK_STRING, sizeof(i.firmware) - 1);
	strncpy(i.build, ONRP_NODE_BUILD, sizeof(i.build) - 1);
	/* An Envelope with this one field (its other fields are left out). */
	if (!pb_encode_tag(&out, PB_WT_STRING, onrp_mesh_Envelope_onrp_node_info_tag) ||
	    !pb_encode_submessage(&out, onrp_mesh_OnrpNodeInfo_fields, &i)) {
		return;
	}
	h = onrp_node_own_send(node, ONRP_CVG_EP_ENVELOPE, ONRP_NODE_QOS_1, buf, out.bytes_written);
	if (h <= 0) {
		LOG_WRN("node info not queued (%d), again with the next link", h);
		return;
	}
	info_owed = false;
	info_handle = h;
	LOG_INF("node info: model %u, firmware %s (%s)", (unsigned int)i.hw_model, i.firmware,
		i.build);
}

/* An Envelope with a DiagCommand: served. Its other fields are skipped,
 * so the Envelope itself (every message's union) needs no place here. */
static bool command(const uint8_t *data, size_t len)
{
	pb_istream_t in = pb_istream_from_buffer(data, len);
	pb_wire_type_t wt;
	uint32_t tag;
	bool eof;

	while (pb_decode_tag(&in, &wt, &tag, &eof)) {
		onrp_diag_DiagCommand c = onrp_diag_DiagCommand_init_zero;
		pb_istream_t sub;

		if (tag != onrp_mesh_Envelope_onrp_diag_cmd_tag || wt != PB_WT_STRING) {
			if (!pb_skip_field(&in, wt)) {
				return false;
			}
			continue;
		}
		if (!pb_make_string_substream(&in, &sub) ||
		    !pb_decode(&sub, onrp_diag_DiagCommand_fields, &c)) {
			return false;
		}
		node_diag_command(c.seconds, c.interval_s);
		return true;
	}
	return false;
}

/* The app declared the Envelope's endpoint: its other messages are its. */
static bool apps(void)
{
	for (uint8_t i = 0; i < node->cfg.endpoint_count; i++) {
		if (node->cfg.endpoints[i] == ONRP_CVG_EP_ENVELOPE) {
			return true;
		}
	}
	return false;
}

bool node_own_evt(const struct onrp_node_evt *e)
{
	if (node == NULL) {
		return false;
	}
	switch (e->type) {
	case ONRP_NODE_EVT_JOINED:
		info_owed = info_owed || e->joined == 0; /* a new membership */
		return false;
	case ONRP_NODE_EVT_LINK:
		if (!e->join && e->link == ONRP_NODE_LINK_UP) {
			info_send();
		}
		return false;
	case ONRP_NODE_EVT_SENT:
		if (info_handle != 0 && e->sent.handle == info_handle) {
			info_handle = 0;
			info_owed = !e->sent.delivered;
		}
		return false;
	case ONRP_NODE_EVT_DATA:
		if (e->msg.endpoint != ONRP_CVG_EP_ENVELOPE) {
			return false;
		}
		return command(e->msg.data, e->msg.len) || !apps();
	default:
		return false;
	}
}

void node_own_init(struct onrp_node *n)
{
	if (n->cfg.role != ONRP_NODE_ROLE_NODE) {
		return; /* a sink has its host */
	}
	onrp_node_own_endpoint(n, ONRP_CVG_EP_ENVELOPE);
	node = n;
}
