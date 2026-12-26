// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_data — see gw_data.h. The node runs the data service
 * (DLC + CVG); this file carries its messages to and from the host. An
 * uplink comes in the node's thread and is queued — in a ring, each
 * message as long as it is (up to ONRP_NET_SDU_MAX, most far
 * shorter); the tybus thread names the node (fleet table or pseudo
 * EUI-64) and sends the `M` frame (link_send2() blocks), with the hops
 * the message took and its delay. A `D` / `P` frame arrives on the link
 * work queue and goes to the node (onrp_node_send(), a `P`
 * onrp_sink_join_send(), any thread). One
 * with a reference (`Q`): the node's word on what became of it — in its
 * thread — is queued the same way and goes to the host as `R`.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/ring_buffer.h>

#include <onrp/cvg.h>
#include <onrp/id.h>
#include <onrp/mac/data.h>
#include <onrp/mac/hdr.h>
#include <onrp/node_adv.h>
#include <onrp/sink.h>
#include <tybus/tybus.h>

#include "gw_data.h"
#include "gw_mac.h"
#include "link.h"

LOG_MODULE_REGISTER(gw_data, CONFIG_APP_LOG_LEVEL);

/* The endpoints the host handles (doc/gateway/host-link.org), with CVG
 * service type 2 and duplicate removal (TS 103 636-5 6.2.2.4, 6.2.5);
 * OpenNR+'s own messages and the app's own also with QoS 1 (rule Q1:
 * service type 4, under the number <onrp/cvg/ep.h> gives). To the host a
 * message's QoS is the number it travelled under, in `M` and in `D`. */
const uint16_t gw_data_eps[] = {
	ONRP_CVG_EP_ENVELOPE,  ONRP_NODE_ENDPOINT_APP,
	ONRP_CVG_EP_COJP,      ONRP_CVG_EP_COJP_MGMT,
	ONRP_CVG_EP_COJP_RELAY,
};
const uint8_t gw_data_n_eps = ARRAY_SIZE(gw_data_eps);

/* What stands before each message in the ring. */
struct up_hdr {
	uint32_t long_id; /* the source */
	uint32_t to;      /* 0, or a node under another gateway (gw_peer.c) */
	uint32_t delay_ms; /* LINK_DELAY_UNKNOWN: not known */
	uint16_t ep;      /* the wire's; to another gateway the app's */
	uint16_t len;
	uint16_t num;     /* to another gateway: the sender's number */
	uint8_t hops;
	uint8_t qos;
	bool join;        /* over a join link: long_id is a claim */
};

/* One writer (the node's thread), one reader (the tybus thread): the
 * ring needs no lock. */
RING_BUF_DECLARE(up_ring, CONFIG_ONRP_RADIO_UP_BYTES);
BUILD_ASSERT(CONFIG_ONRP_RADIO_UP_BYTES >= CONFIG_ONRP_NET_SDU_MAX + sizeof(struct up_hdr),
	     "CONFIG_ONRP_RADIO_UP_BYTES must hold the largest message");
TB_EVENT_NAME(GWDATA, UP);

/* The number a message of that QoS travels under (the host's view), and
 * back: the endpoint and the QoS behind one from the host
 * (<onrp/cvg/ep.h>). */
static uint16_t wire_ep(uint16_t ep, uint8_t qos)
{
	const uint16_t q1 = onrp_cvg_ep_q1(ep);

	return qos == ONRP_NODE_QOS_1 && q1 != 0U ? q1 : ep;
}

static uint16_t app_ep(uint16_t wire, enum onrp_node_qos *qos)
{
	const uint16_t ep = onrp_cvg_ep_of_q1(wire);

	*qos = ep != 0U ? ONRP_NODE_QOS_1 : ONRP_NODE_QOS_0;
	return ep != 0U ? ep : wire;
}

/* ---- Uplink: child → host ------------------------------------------------------- */

void gw_data_on_msg(const struct onrp_node_msg *msg)
{
	const struct up_hdr h = {
		.long_id = msg->from,
		.to = msg->to,
		.delay_ms = msg->delay_ms >= 0 ? (uint32_t)msg->delay_ms : LINK_DELAY_UNKNOWN,
		.ep = msg->to != 0U ? msg->endpoint : wire_ep(msg->endpoint, msg->qos),
		.len = (uint16_t)msg->len,
		.num = msg->num,
		.hops = msg->hops,
		.qos = msg->qos,
		.join = msg->join,
	};

	LOG_INF("data from 0x%08x, endpoint 0x%04x (%s), %u octets, %u hop(s), %d ms, %d dBm",
		msg->from, msg->endpoint, onrp_cvg_ep_name(msg->endpoint), (unsigned int)msg->len, msg->hops,
		(int)msg->delay_ms, msg->rssi_dbm);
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

/* tybus thread: one to a node under another gateway, as `N`. */
static void up_peer(const struct up_hdr *m, const uint8_t *data)
{
	const struct onrp_node_msg pm = {
		.from = m->long_id, .to = m->to, .num = m->num, .endpoint = m->ep, .qos = m->qos,
		.hops = m->hops, .data = data, .len = m->len,
		.delay_ms = m->delay_ms == LINK_DELAY_UNKNOWN ? ONRP_NODE_DELAY_UNKNOWN
							      : (int32_t)m->delay_ms};
	int err = gw_peer_up(&pm);

	LOG_INF("N to the host: 0x%08x to 0x%08x, endpoint 0x%04x, %u octets%s", m->long_id,
		m->to, m->ep, m->len, err ? " — link send failed" : "");
}

/* tybus thread: `M` frames. */
static void on_up(const TyBusEvent *ev)
{
	static uint8_t data[ONRP_NET_SDU_MAX]; /* tybus thread only */
	struct up_hdr m;
	uint8_t eui[LINK_EUI64_LEN];

	ARG_UNUSED(ev);
	gw_ref_flush(); /* `R` frames owed */
	gw_peer_flush(); /* `W` frames owed */
	while (up_next(&m, data)) {
		if (m.to != 0U) {
			up_peer(&m, data);
			continue;
		}
		/* A pledge by its pseudo EUI-64: never by the EUI-64 of the
		 * node whose Long RD ID it claims. */
		if (m.join) {
			onrp_id_pseudo_eui(m.long_id, eui);
		} else {
			link_eui_of(m.long_id, eui);
		}

		int err = link_uplink(eui, m.ep, m.hops, m.delay_ms, data, m.len);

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
	if (gw_peer_sent(handle, delivered)) {
		return; /* from under another gateway: told with `W` */
	}
	gw_ref_sent(handle, delivered); /* the host asked: told with `R` */
}

void gw_data_kick(void)
{
	(void)tyBusPublish(GWDATA_EVENT_UP, NULL, 0);
}

int gw_data_send(uint32_t long_id, uint16_t ep, enum onrp_node_qos qos, const uint8_t *data,
		 size_t len, bool pledge, size_t *max)
{
	struct onrp_mac *m = gw_mac_lock();

	*max = 0;
	if (m == NULL) {
		return -EAGAIN;
	}
	*max = onrp_net_payload_max(onrp_node_net(gw_mac_node()), long_id, ep);
	gw_mac_unlock();
	/* `P` only over a join link, `D` never over one: a Join Response
	 * must not go out as if it were authenticated, nor data for a joined
	 * node in the clear — also while a pledge claims that node's ID. */
	if (pledge) {
		return ep == ONRP_CVG_EP_COJP ? onrp_sink_join_send(gw_mac_node(), long_id, data, len)
					      : -EPERM;
	}
	return onrp_node_send(gw_mac_node(), long_id, ep, qos, data, len);
}

bool gw_data_is_pledge(uint32_t long_id)
{
	struct onrp_mac *m = gw_mac_lock();
	/* Not when a member with that ID has a way: the pledge claims it. */
	bool p = m != NULL && onrp_mac_link_pledge(m, long_id) &&
		 !onrp_net_reaches(onrp_node_net(gw_mac_node()), m, long_id);

	if (m != NULL) {
		gw_mac_unlock();
	}
	return p;
}

/* Link work queue: a `D` frame, a `Q` frame (ref not 0), or a `P` frame
 * (pledge). */
static void on_down(const uint8_t eui64[LINK_EUI64_LEN], uint16_t ep, const uint8_t *payload,
		    size_t len, uint16_t ref, bool pledge)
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
		if (ref != 0U) {
			gw_ref_result(ref, false);
		}
		return;
	}
	/* QoS 1: the host names the endpoint it travels on (link version 9). */
	ep = app_ep(ep, &qos);
	h = gw_data_send(id, ep, qos, payload, len, pledge, &max);
	if (ref != 0U && h > 0) {
		gw_ref_pending(h, ref);
	} else if (ref != 0U) {
		gw_ref_result(ref, false); /* refused: the reasons below */
	}
	if (h > 0) {
		LOG_INF("%c to 0x%08x, endpoint 0x%04x, QoS %u, %u octets: data %d queued", tag, id,
			ep, (unsigned int)qos, (unsigned int)len, h);
	} else if (h == -EMSGSIZE) {
		LOG_WRN("%c to 0x%08x: %u octets, at most %u (the reassembly buffer)", tag, id,
			(unsigned int)len, (unsigned int)max);
	} else if (h == -EPERM) {
		LOG_WRN("%c to 0x%08x, endpoint 0x%04x: refused — P goes to a pledge on the "
			"CoJP endpoint only", tag, id, ep);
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
	gw_peer_init();
}

void gw_data_started(void)
{
	gw_peer_started(); /* before the MAC's lock: it takes the node's */
	struct onrp_mac *m = gw_mac_lock();
	const struct onrp_net *net = onrp_node_net(gw_mac_node());

	if (m == NULL) {
		return;
	}
	LOG_INF("data: up to %u octets of application payload to a child, %u of them in one "
		"DL (MAC SDU %u - DLC 2 - routing/CVG %u); longer in CVG segments",
		(unsigned int)onrp_net_payload_max(net, 1, ONRP_NODE_ENDPOINT_APP),
		(unsigned int)onrp_net_send_one_max(net, m, 1, ONRP_NODE_ENDPOINT_APP),
		(unsigned int)onrp_mac_data_max(m),
		(unsigned int)onrp_net_overhead(net, 1, ONRP_NODE_ENDPOINT_APP));
	gw_mac_unlock();
}

void gw_data_stats(struct onrp_net_stats *out)
{
	onrp_node_lock(gw_mac_node());
	*out = onrp_node_net(gw_mac_node())->stats;
	onrp_node_unlock(gw_mac_node());
}
