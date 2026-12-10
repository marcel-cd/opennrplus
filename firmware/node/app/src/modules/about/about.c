// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * about — see about.h. The send runs on the system work queue, as the
 * report does: node_data_send() from one thread at a time.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/atomic.h>

#include <app_version.h>
#include <pb_encode.h>

#include <onrp/cvg/ep.h>

#include "about.h"
#include "events.h"
#include "mesh-messages_001.pb.h"
#include "node_data.h"
#include "node_mac.h"

LOG_MODULE_REGISTER(about, CONFIG_APP_LOG_LEVEL);

#ifndef ONRP_NODE_FW_VERSION
#define ONRP_NODE_FW_VERSION "unknown"
#endif

/* Owed: none queued since the start or the join, or the last not taken. */
static atomic_t owed = ATOMIC_INIT(1);

static void send_info(struct k_work *w)
{
	static onrp_mesh_Envelope env;
	uint8_t buf[onrp_mesh_OnrpNodeInfo_size + 8];
	pb_ostream_t out = pb_ostream_from_buffer(buf, sizeof(buf));
	onrp_mesh_OnrpNodeInfo *i = &env.payload.onrp_node_info;
	int h;

	ARG_UNUSED(w);
	if (!node_mac_member() || atomic_get(&owed) == 0) {
		return;
	}
	memset(&env, 0, sizeof(env));
	env.which_payload = onrp_mesh_Envelope_onrp_node_info_tag;
	i->hw_model = CONFIG_ONRP_NODE_HW_MODEL;
	strncpy(i->firmware, APP_VERSION_TWEAK_STRING, sizeof(i->firmware) - 1);
	strncpy(i->build, ONRP_NODE_FW_VERSION, sizeof(i->build) - 1);
	if (!pb_encode(&out, onrp_mesh_Envelope_fields, &env)) {
		LOG_ERR("node info does not encode");
		return;
	}
	/* QoS 1: it waits for a link and is repeated until confirmed. */
	h = node_data_send(ONRP_CVG_EP_ENVELOPE, ONRP_NODE_QOS_1, buf, out.bytes_written);
	if (h < 0) {
		LOG_WRN("node info not queued (%d), again with the next link", h);
		return;
	}
	atomic_set(&owed, 0);
	LOG_INF("node info: model %u, firmware %s (%s)", (unsigned int)i->hw_model, i->firmware,
		i->build);
}

static K_WORK_DEFINE(info_work, send_info);

/* Joined: a new membership, the backend learns again what the node is. */
static void on_joined(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	atomic_set(&owed, 1);
	(void)k_work_submit(&info_work);
}

/* Associated: one owed goes now. */
static void on_link_up(const TyBusEvent *e)
{
	ARG_UNUSED(e);
	if (atomic_get(&owed) != 0) {
		(void)k_work_submit(&info_work);
	}
}

static const TyBusStateTableRow table[] = {
	/* state, event, cond, entry, next, exit, stop */
	{NULL, APP_EVENT_JOINED, NULL, on_joined, NULL, NULL, false},
	{NULL, APP_EVENT_LINK_UP, NULL, on_link_up, NULL, NULL, false},
};

static TyBusSubscriber sub = TB_SUBSCRIBER("about", table, TB_ROW_COUNT(table), NULL);

int about_init(void)
{
	tyBusSubscribe(&sub);
	/* A member from flash: queued now, sent once the link is up. */
	(void)k_work_submit(&info_work);
	return 0;
}
