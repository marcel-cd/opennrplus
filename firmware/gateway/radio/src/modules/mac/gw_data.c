// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_data — see gw_data.h. The node (plan 4.5n) runs the data service
 * (DLC + CVG); this file carries its messages to and from the host. An
 * uplink comes in the node's thread and is queued — in a ring, each
 * message as long as it is (plan 4.8: up to ONRP_NET_SDU_MAX, most far
 * shorter); the tybus thread names the node (fleet table or pseudo
 * EUI-64) and sends the `M` frame (link_send2() blocks). A `D` / `P`
 * frame arrives on the link work queue and goes to the node
 * (onrp_node_send(), any thread).
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/ring_buffer.h>

#include <onrp/cvg.h>
#include <onrp/mac/data.h>
#include <onrp/mac/hdr.h>
#include <onrp/node_adv.h>
#include <tybus/tybus.h>

#include "gw_data.h"
#include "gw_mac.h"
#include "link.h"

LOG_MODULE_REGISTER(gw_data, CONFIG_APP_LOG_LEVEL);

/* The endpoints the host handles (doc/gateway/host-link.org), with CVG
 * service type 2 and duplicate removal (TS 103 636-5 6.2.2.4, 6.2.5);
 * OpenNR+'s own messages and the app's own also with QoS 1 (rule Q1:
 * service type 4, on the _Q1 endpoint). To the host a message's QoS is
 * the endpoint it travelled on, in `M` and in `D`. */
const struct onrp_node_ep gw_data_eps[] = {
	{ONRP_CVG_EP_ENVELOPE, ONRP_CVG_EP_ENVELOPE_Q1},
	{ONRP_CVG_EP_APP, ONRP_CVG_EP_APP_Q1},
	{ONRP_CVG_EP_COJP},
	{ONRP_CVG_EP_COJP_MGMT},
	{ONRP_CVG_EP_COJP_RELAY},
};
const uint8_t gw_data_n_eps = ARRAY_SIZE(gw_data_eps);

/* What stands before each message in the ring. */
struct up_hdr {
	uint32_t long_id; /* the source */
	uint16_t ep;
	uint16_t len;
};

/* One writer (the node's thread), one reader (the tybus thread): the
 * ring needs no lock. */
RING_BUF_DECLARE(up_ring, CONFIG_ONRP_RADIO_UP_BYTES);
BUILD_ASSERT(CONFIG_ONRP_RADIO_UP_BYTES >= CONFIG_ONRP_NET_SDU_MAX + sizeof(struct up_hdr),
	     "CONFIG_ONRP_RADIO_UP_BYTES must hold the largest message");
TB_EVENT_NAME(GWDATA, UP);

/* The endpoint a message of that QoS travels on (the host's view), and
 * back: the app's endpoint and the QoS behind one from the host. */
static uint16_t wire_ep(uint16_t ep, uint8_t qos)
{
	for (unsigned int i = 0; qos == ONRP_NODE_QOS_1 && i < ARRAY_SIZE(gw_data_eps); i++) {
		if (gw_data_eps[i].ep == ep && gw_data_eps[i].ep_q1 != 0U) {
			return gw_data_eps[i].ep_q1;
		}
	}
	return ep;
}

static uint16_t app_ep(uint16_t wire, enum onrp_node_qos *qos)
{
	*qos = ONRP_NODE_QOS_0;
	for (unsigned int i = 0; i < ARRAY_SIZE(gw_data_eps); i++) {
		if (gw_data_eps[i].ep_q1 == wire && wire != 0U) {
			*qos = ONRP_NODE_QOS_1;
			return gw_data_eps[i].ep;
		}
	}
	return wire;
}

/* ---- Uplink: child → host ------------------------------------------------------- */

void gw_data_on_msg(const struct onrp_node_msg *msg)
{
	const struct up_hdr h = {.long_id = msg->from, .ep = wire_ep(msg->ep, msg->qos),
				 .len = (uint16_t)msg->len};

	LOG_INF("data from 0x%08x, endpoint 0x%04x (%s), %u octets, %u hop(s), %d dBm",
		msg->from, msg->ep, onrp_cvg_ep_name(msg->ep), (unsigned int)msg->len, msg->hops,
		msg->rssi_dbm);
	if (ring_buf_space_get(&up_ring) < sizeof(h) + msg->len) {
		LOG_WRN("uplink queue full: data from 0x%08x dropped", msg->from);
		return;
	}
	(void)ring_buf_put(&up_ring, (const uint8_t *)&h, sizeof(h));
	(void)ring_buf_put(&up_ring, msg->data, (uint32_t)msg->len);
	(void)tyBusPublish(GWDATA_EVENT_UP, NULL, 0);
}

/* The next message out of the ring; false: none, or its octets are still
 * being written (its event comes after them). */
static bool up_next(struct up_hdr *h, uint8_t *data)
{
	if (ring_buf_peek(&up_ring, (uint8_t *)h, sizeof(*h)) != sizeof(*h) ||
	    ring_buf_size_get(&up_ring) < sizeof(*h) + h->len) {
		return false;
	}
	(void)ring_buf_get(&up_ring, NULL, sizeof(*h));
	(void)ring_buf_get(&up_ring, data, h->len);
	return true;
}

/* tybus thread: `M` frames. */
static void on_up(const TyBusEvent *ev)
{
	static uint8_t data[ONRP_NET_SDU_MAX]; /* tybus thread only */
	struct up_hdr m;
	uint8_t eui[LINK_EUI64_LEN];

	ARG_UNUSED(ev);
	while (up_next(&m, data)) {
		link_eui_of(m.long_id, eui);

		int err = link_uplink(eui, m.ep, data, m.len);

		LOG_INF("M to the host: %02x%02x%02x%02x%02x%02x%02x%02x, endpoint 0x%04x, "
			"%u octets%s", eui[0], eui[1], eui[2], eui[3], eui[4], eui[5], eui[6],
			eui[7], m.ep, m.len, err ? " — link send failed" : "");
	}
}

/* ---- Downlink: host / shell → child -------------------------------------------------- */

void gw_data_on_sent(int handle, bool delivered)
{
	/* QoS 0: its link took it; QoS 1: the node's CVG confirmed it. */
	LOG_INF("data %d: %s", handle, delivered ? "delivered" : "lost");
}

int gw_data_send(uint32_t long_id, uint16_t ep, enum onrp_node_qos qos, const uint8_t *data,
		 size_t len, bool pledge, size_t *max)
{
	struct onrp_mac *m = gw_mac_lock();
	struct onrp_mac_child_info ci;
	bool known = false;

	*max = 0;
	if (m == NULL) {
		return -EAGAIN;
	}
	for (unsigned int i = 0; !known && onrp_mac_child_get(m, i, &ci) == 0; i++) {
		known = ci.long_id == long_id;
	}
	/* `P` only over a join link, `D` only over a secured one: a Join
	 * Response must not go out as if it were authenticated, nor data
	 * for a joined node in the clear (4.3b). */
	if (known && onrp_mac_link_pledge(m, long_id) != pledge) {
		gw_mac_unlock();
		return -EPERM;
	}
	*max = onrp_net_payload_max(onrp_node_net(gw_mac_node()), long_id, ep);
	gw_mac_unlock();
	return onrp_node_send(gw_mac_node(), long_id, ep, qos, data, len);
}

bool gw_data_is_pledge(uint32_t long_id)
{
	struct onrp_mac *m = gw_mac_lock();
	bool p = m != NULL && onrp_mac_link_pledge(m, long_id);

	if (m != NULL) {
		gw_mac_unlock();
	}
	return p;
}

/* Link work queue: a `D` frame, or a `P` frame (pledge). */
static void on_down(const uint8_t eui64[LINK_EUI64_LEN], uint16_t ep, const uint8_t *payload,
		    size_t len, bool pledge)
{
	const char tag = pledge ? 'P' : 'D';
	const uint8_t *e = eui64;
	enum onrp_node_qos qos;
	uint32_t id;
	size_t max;
	int h;

	if (!link_long_id_of(e, &id)) {
		LOG_WRN("%c for %02x%02x%02x%02x%02x%02x%02x%02x: not in the fleet table, not "
			"a pseudo EUI-64 — dropped", tag, e[0], e[1], e[2], e[3], e[4], e[5],
			e[6], e[7]);
		return;
	}
	/* QoS 1: the host names the endpoint it travels on (link version 9). */
	ep = app_ep(ep, &qos);
	h = gw_data_send(id, ep, qos, payload, len, pledge, &max);
	if (h > 0) {
		LOG_INF("%c to 0x%08x, endpoint 0x%04x, QoS %u, %u octets: data %d queued", tag, id,
			ep, (unsigned int)qos, (unsigned int)len, h);
	} else if (h == -EMSGSIZE) {
		LOG_WRN("%c to 0x%08x: %u octets, at most %u (the reassembly buffer)", tag, id,
			(unsigned int)len, (unsigned int)max);
	} else if (h == -EPERM) {
		LOG_WRN("%c to 0x%08x, endpoint 0x%04x: refused — P goes to a pledge on the "
			"CoJP endpoint only, D to a joined node only", tag, id, ep);
	} else {
		LOG_WRN("%c to 0x%08x, endpoint 0x%04x: refused (%d)", tag, id, ep, h);
	}
}

/* ---- Setup, counters ----------------------------------------------------------------- */

static const TyBusStateTableRow table[] = {
	{NULL, GWDATA_EVENT_UP, NULL, on_up, NULL, NULL, false},
};

static TyBusSubscriber sub = TB_SUBSCRIBER("gw_data", table, TB_ROW_COUNT(table), NULL);

void gw_data_init(void)
{
	tyBusSubscribe(&sub);
	link_down_handler_set(on_down);
}

void gw_data_started(void)
{
	struct onrp_mac *m = gw_mac_lock();
	const struct onrp_net *net = onrp_node_net(gw_mac_node());

	if (m == NULL) {
		return;
	}
	LOG_INF("data: up to %u octets of application payload to a child, %u of them in one "
		"DL (MAC SDU %u - DLC 2 - routing/CVG %u); longer in CVG segments",
		(unsigned int)onrp_net_payload_max(net, 1, ONRP_CVG_EP_APP),
		(unsigned int)onrp_net_send_one_max(net, m, 1, ONRP_CVG_EP_APP),
		(unsigned int)onrp_mac_data_max(m),
		(unsigned int)onrp_net_overhead(net, 1, ONRP_CVG_EP_APP));
	gw_mac_unlock();
}

void gw_data_stats(struct onrp_net_stats *out)
{
	onrp_node_lock(gw_mac_node());
	*out = onrp_node_net(gw_mac_node())->stats;
	onrp_node_unlock(gw_mac_node());
}
