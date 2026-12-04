// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * node_data — see node_data.h. The service instance lives here; it runs
 * under the MAC shell's lock like the MAC itself (the indication holds
 * it, node_data_send() takes it).
 */

#include <errno.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <onrp/mac/data.h>
#include <onrp/mac/hdr.h>

#include "join_client.h"
#include "node_data.h"
#include "node_mac.h"
#include "sensor_app.h"

LOG_MODULE_REGISTER(node_data, CONFIG_APP_LOG_LEVEL);

static struct onrp_net net;
/* The endpoints served (TS 103 636-5 6.2.4.2), others are dropped and
 * counted; all with CVG service type 2 and duplicate removal (6.2.2.4,
 * 6.2.5). CoJP goes to the join client while a pledge (5.2); CoJP
 * management is logged until a node serves it. */
static const struct onrp_net_ep eps[] = {
	{ONRP_CVG_EP_APP},
	{ONRP_CVG_EP_COJP},
	{ONRP_CVG_EP_COJP_MGMT},
};

void node_data_init(uint32_t long_id)
{
	onrp_net_init(&net, long_id, false, eps, ARRAY_SIZE(eps), NULL);
}

static void on_data(struct onrp_mac *mac, const struct onrp_mac_data_rx *d)
{
	struct onrp_net_rx rx;
	char line[200];
	int err = onrp_net_on_mac_data(&net, mac, d, &rx);

	if (err == -EINPROGRESS) {
		LOG_DBG("data from 0x%08x: a segment, %u octets", d->peer_long_id, d->len);
		return;
	}
	if (err == -EALREADY) {
		LOG_INF("data from 0x%08x on endpoint 0x%04x #%u: duplicate, dropped",
			d->peer_long_id, rx.ep, rx.sn);
		return;
	}
	if (err == -ENOENT) {
		LOG_WRN("data from 0x%08x on endpoint 0x%04x (%s): not served, dropped",
			d->peer_long_id, rx.ep, onrp_cvg_ep_name(rx.ep));
		return;
	}
	if (err) {
		LOG_WRN("data from 0x%08x, %u octets: dropped (%d)", d->peer_long_id, d->len, err);
		return;
	}
	(void)onrp_net_rx_format(&rx, line, sizeof(line));
	if (rx.ep == ONRP_CVG_EP_APP) {
		LOG_INF("data %s", line);
		sensor_app_on_data(rx.data, rx.len); /* queued for the app's thread */
	} else if (rx.ep == ONRP_CVG_EP_COJP && node_mac_pledge()) {
		LOG_DBG("data %s", line);
		join_client_on_cojp(rx.data, rx.len); /* queued for the join thread */
	} else if (rx.ep == ONRP_CVG_EP_COJP) {
		/* a member: the join server's Parameter Update (5.5) */
		LOG_INF("data %s", line);
		join_client_on_member_cojp(rx.data, rx.len);
	} else {
		LOG_INF("data %s (not handled)", line);
	}
}

static void on_tx(struct onrp_mac *mac, const struct onrp_mac_data_tx *t)
{
	struct onrp_net_tx done;

	if (onrp_net_on_mac_tx(&net, mac, t, &done) == 1) {
		LOG_INF("data %u to the backend: %s, %u segment(s), %u sent again",
			(unsigned int)done.handle,
			done.delivered ? "delivered"
			: done.expired ? "lost (dlc.tx_discard_ms over)"
				       : "lost (the association ended)",
			done.segs, done.retx);
	}
}

void node_data_on_ind(struct onrp_mac *mac, const struct onrp_mac_ind *ind)
{
	if (ind->type == ONRP_MAC_IND_DATA) {
		on_data(mac, &ind->data);
	} else if (ind->type == ONRP_MAC_IND_DATA_TX) {
		on_tx(mac, &ind->data_tx);
	} else if (ind->type == ONRP_MAC_IND_SOURCE_ROUTING) {
		onrp_net_on_mac_sr(&net, mac, &ind->sr); /* its Route Register (D1, 4.5d) */
	} else if (ind->type == ONRP_MAC_IND_ASSOC && ind->assoc.event == ONRP_MAC_ASSOC_ACCEPTED) {
		/* A new association: new CVG entities on both sides (6.1), with
		 * a random first sequence number (the sink may have kept an
		 * older flow of ours). */
		onrp_net_sn_seed(&net, mac->env->random(mac->env->ctx));
		onrp_net_peer_reset(&net, ONRP_MAC_LONG_ID_BACKEND);
		/* Longer payloads go in CVG segments, one per occurrence. */
		LOG_INF("data: up to %u octets of application payload, %u of them in one "
			"uplink (MAC SDU %u - DLC 2 - routing/CVG %u)",
			(unsigned int)onrp_net_payload_max(&net, ONRP_MAC_LONG_ID_BACKEND,
							   ONRP_CVG_EP_APP),
			(unsigned int)onrp_net_send_one_max(&net, mac, ONRP_MAC_LONG_ID_BACKEND,
							    ONRP_CVG_EP_APP),
			(unsigned int)onrp_mac_data_max(mac),
			(unsigned int)onrp_net_overhead(&net, ONRP_MAC_LONG_ID_BACKEND,
							ONRP_CVG_EP_APP));
	}
}

int node_data_send(uint16_t ep, const uint8_t *data, size_t len)
{
	struct onrp_mac *m = node_mac_lock();

	if (m == NULL) {
		return -EAGAIN;
	}

	int h = onrp_net_send(&net, m, ONRP_MAC_LONG_ID_BACKEND, ep, data, len);

	node_mac_unlock();
	return h;
}

size_t node_data_max(void)
{
	/* The reassembly buffer, not the MAC: longer goes in segments. */
	return onrp_net_payload_max(&net, ONRP_MAC_LONG_ID_BACKEND, ONRP_CVG_EP_APP);
}

void node_data_stats(struct onrp_net_stats *out)
{
	struct onrp_mac *m = node_mac_lock();

	*out = net.stats;
	if (m != NULL) {
		node_mac_unlock();
	}
}
