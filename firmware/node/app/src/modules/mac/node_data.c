// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * node_data — see node_data.h. The node (plan 4.5n) runs the data service
 * (DLC + CVG); this file hands each message to whom it is for and sends
 * the app's.
 */

#include <errno.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <onrp/cvg.h>
#include <onrp/mac/data.h>
#include <onrp/mac/hdr.h>

#include "join_client.h"
#include "node_data.h"
#include "node_mac.h"
#include "sensor_app.h"

LOG_MODULE_REGISTER(node_data, CONFIG_APP_LOG_LEVEL);

/* The endpoints served (TS 103 636-5 6.2.4.2), others are dropped and
 * counted; all with CVG service type 2 and duplicate removal (6.2.2.4,
 * 6.2.5). CoJP goes to the join client while a pledge (5.2); CoJP
 * management is logged until a node serves it. */
const struct onrp_node_ep node_data_eps[] = {
	{ONRP_CVG_EP_APP},
	{ONRP_CVG_EP_COJP},
	{ONRP_CVG_EP_COJP_MGMT},
};
const uint8_t node_data_n_eps = ARRAY_SIZE(node_data_eps);

void node_data_on_msg(const struct onrp_node_msg *m)
{
	if (m->ep == ONRP_CVG_EP_APP) {
		LOG_INF("data from the backend, %u octets, %u hop(s), %d dBm", (unsigned int)m->len,
			m->hops, m->rssi_dbm);
		sensor_app_on_data(m->data, m->len); /* queued for the app's thread */
	} else if (m->ep == ONRP_CVG_EP_COJP && node_mac_pledge()) {
		LOG_DBG("CoJP, %u octets", (unsigned int)m->len);
		join_client_on_cojp(m->data, m->len); /* queued for the join thread */
	} else if (m->ep == ONRP_CVG_EP_COJP) {
		/* a member: the join server's Parameter Update (5.5) */
		LOG_INF("CoJP from the backend, %u octets", (unsigned int)m->len);
		join_client_on_member_cojp(m->data, m->len);
	} else {
		LOG_INF("data on endpoint 0x%04x (%s), %u octets: not handled", m->ep,
			onrp_cvg_ep_name(m->ep), (unsigned int)m->len);
	}
}

int node_data_send(uint16_t ep, const uint8_t *data, size_t len)
{
	return onrp_node_send(node_mac_node(), ONRP_NODE_BACKEND, ep, data, len);
}

size_t node_data_max(void)
{
	size_t max;

	/* The reassembly buffer, not the MAC: longer goes in segments. */
	onrp_node_lock(node_mac_node());
	max = onrp_net_payload_max(onrp_node_net(node_mac_node()), ONRP_NODE_BACKEND,
				   ONRP_CVG_EP_APP);
	onrp_node_unlock(node_mac_node());
	return max;
}

void node_data_stats(struct onrp_net_stats *out)
{
	onrp_node_lock(node_mac_node());
	*out = onrp_node_net(node_mac_node())->stats;
	onrp_node_unlock(node_mac_node());
}
