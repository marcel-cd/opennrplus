// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * node_data — see node_data.h. The node runs the data service
 * (DLC + CVG); this file hands each message to whom it is for and sends
 * the app's.
 */

#include <errno.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <onrp/cvg.h>
#include <onrp/mac/data.h>
#include <onrp/mac/hdr.h>
#include <onrp/node_adv.h>

#include "node_data.h"
#include "node_mac.h"
#include "downlink.h"
#include "sensor_app.h"

LOG_MODULE_REGISTER(node_data, CONFIG_APP_LOG_LEVEL);

/* The endpoints served (TS 103 636-5 6.2.4.2), others are dropped and
 * counted; all with CVG service type 2 and duplicate removal (6.2.2.4,
 * 6.2.5). CoJP is the stack's join's (it takes them before the `received` hook); CoJP
 * management is logged until a node serves it. */
const uint16_t node_data_eps[] = {
	/* OpenNR+'s own messages and the app's own (`mac send`'s text). */
	ONRP_CVG_EP_ENVELOPE,
	ONRP_NODE_ENDPOINT_APP,
	ONRP_CVG_EP_COJP,
	ONRP_CVG_EP_COJP_MGMT,
};
const uint8_t node_data_n_eps = ARRAY_SIZE(node_data_eps);

void node_data_on_msg(const struct onrp_node_msg *m)
{
	if (m->endpoint == ONRP_CVG_EP_ENVELOPE) {
		LOG_INF("data from the backend, %u octets, %u hop(s), %d ms, %d dBm",
			(unsigned int)m->len, m->hops, (int)m->delay_ms, m->rssi_dbm);
		downlink_on_data(m->data, m->len); /* queued, decoded on the work queue */
	} else if (m->endpoint == ONRP_NODE_ENDPOINT_APP && m->from != ONRP_NODE_BACKEND) {
		/* From another node (`mac send-to` there), to this one or to all. */
		LOG_INF("app message from node 0x%08x%s, %u octets, %u hop(s), %d ms: %.*s",
			m->from, m->broadcast ? " to all" : "", (unsigned int)m->len, m->hops,
			(int)m->delay_ms, (int)MIN(m->len, 64U), (const char *)m->data);
	} else if (m->endpoint == ONRP_NODE_ENDPOINT_APP) {
		/* The app's own: from its backend (app/<eui64>/down). */
		LOG_INF("app message from the backend, %u octets, %u hop(s), %d ms: %.*s",
			(unsigned int)m->len, m->hops, (int)m->delay_ms, (int)MIN(m->len, 64U),
			(const char *)m->data);
	} else {
		LOG_INF("data on endpoint 0x%04x (%s), %u octets: not handled", m->endpoint,
			onrp_cvg_ep_name(m->endpoint), (unsigned int)m->len);
	}
}

int node_data_send(uint16_t ep, enum onrp_node_qos qos, const uint8_t *data, size_t len)
{
	return onrp_node_send(node_mac_node(), ONRP_NODE_BACKEND, ep, qos, data, len);
}
