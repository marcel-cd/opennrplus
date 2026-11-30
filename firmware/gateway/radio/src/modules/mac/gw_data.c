// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_data — see gw_data.h. Threads: an uplink arrives in the PHY event
 * thread (MAC lock held) and is queued; the tybus thread names the node
 * (fleet table or pseudo EUI-64) and sends the `M` frame (link_send()
 * blocks). A `D` frame arrives on the link work queue and is queued; the
 * system work queue (the MAC's own) hands it to the MAC.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include <onrp/mac/data.h>
#include <onrp/mac/hdr.h>
#include <tybus/tybus.h>

#include "gw_data.h"
#include "gw_mac.h"
#include "link.h"

LOG_MODULE_REGISTER(gw_data, CONFIG_APP_LOG_LEVEL);

/* The endpoints the host handles (doc/gateway/host-link.md): the
 * application numbered with duplicate removal (TS 103 636-5 6.2.2.3,
 * 6.2.5), the CoJP ones transparent (CoAP / OSCORE number their own). */
static const struct onrp_net_ep eps[] = {
	{ONRP_CVG_EP_APP, ONRP_NET_CVG_SEQ},
	{ONRP_CVG_EP_COJP, ONRP_NET_CVG_TRANSPARENT},
	{ONRP_CVG_EP_COJP_MGMT, ONRP_NET_CVG_TRANSPARENT},
	{ONRP_CVG_EP_COJP_RELAY, ONRP_NET_CVG_TRANSPARENT},
};

static struct onrp_net net; /* under the MAC lock, like the MAC */

struct data_msg {
	uint32_t long_id; /* uplink: the source; downlink: the destination */
	uint16_t ep;
	uint16_t len;
	uint8_t eui64[LINK_EUI64_LEN]; /* downlink: as the host named it */
	uint8_t data[ONRP_NET_SDU_MAX];
};

/* 4 + 2 messages of up to ONRP_NET_SDU_MAX: ~1.6 KiB. */
K_MSGQ_DEFINE(up_q, sizeof(struct data_msg), 4, 4);
K_MSGQ_DEFINE(down_q, sizeof(struct data_msg), 2, 4);
TB_EVENT_NAME(GWDATA, UP);

static void down_work_fn(struct k_work *w);
static K_WORK_DEFINE(down_work, down_work_fn);

/* ---- Uplink: child → host ------------------------------------------------------- */

void gw_data_on_mac_data(struct onrp_mac *mac, const struct onrp_mac_data_rx *d)
{
	struct onrp_net_rx rx;
	/* Under the MAC lock (PHY event thread, work queue): off the stack. */
	static struct data_msg m;
	static char line[200];
	int err = onrp_net_on_mac_data(&net, mac, d, &rx);

	if (err == -EINPROGRESS) {
		LOG_DBG("data from 0x%08x: a segment, %u octets", d->peer_long_id, d->len);
		return;
	}
	if (err) {
		LOG_WRN("data from 0x%08x, %u octets, endpoint 0x%04x: dropped (%d)",
			d->peer_long_id, d->len, rx.ep, err);
		return;
	}
	(void)onrp_net_rx_format(&rx, line, sizeof(line));
	LOG_INF("data %s", line);
	m = (struct data_msg){.long_id = rx.src, .ep = rx.ep, .len = (uint16_t)rx.len};
	memcpy(m.data, rx.data, rx.len);
	if (k_msgq_put(&up_q, &m, K_NO_WAIT) != 0) {
		LOG_WRN("uplink queue full: data from 0x%08x dropped", rx.src);
		return;
	}
	(void)tyBusPublish(GWDATA_EVENT_UP, NULL, 0);
}

/* tybus thread: `M` frames. */
static void on_up(const TyBusEvent *ev)
{
	static struct data_msg m; /* tybus thread only */
	uint8_t eui[LINK_EUI64_LEN];

	ARG_UNUSED(ev);
	while (k_msgq_get(&up_q, &m, K_NO_WAIT) == 0) {
		link_eui_of(m.long_id, eui);

		int err = link_uplink(eui, m.ep, m.data, m.len);

		LOG_INF("M to the host: %02x%02x%02x%02x%02x%02x%02x%02x, endpoint 0x%04x, "
			"%u octets%s", eui[0], eui[1], eui[2], eui[3], eui[4], eui[5], eui[6],
			eui[7], m.ep, m.len, err ? " — link send failed" : "");
	}
}

/* ---- Downlink: host / shell → child -------------------------------------------------- */

void gw_data_on_mac_tx(struct onrp_mac *mac, const struct onrp_mac_data_tx *t)
{
	struct onrp_net_tx done;

	if (onrp_net_on_mac_tx(&net, mac, t, &done) == 1) {
		LOG_INF("data %u to 0x%08x: %s, %u segment(s)", (unsigned int)done.handle, done.dst,
			done.delivered ? "delivered" : "lost (a segment not delivered)", done.segs);
	}
}

int gw_data_send(uint32_t long_id, uint16_t ep, const uint8_t *data, size_t len, size_t *max)
{
	struct onrp_mac *m = gw_mac_lock();

	*max = 0;
	if (m == NULL) {
		return -EAGAIN;
	}

	int h = onrp_net_send(&net, m, long_id, ep, data, len);

	*max = onrp_net_payload_max(&net, long_id, ep);
	gw_mac_unlock();
	return h;
}

/* Link work queue: a `D` frame. */
static void on_down(const uint8_t eui64[LINK_EUI64_LEN], uint16_t ep, const uint8_t *payload,
		    size_t len)
{
	static struct data_msg m; /* link work queue only */

	m.ep = ep;
	m.len = (uint16_t)len;
	if (len > sizeof(m.data)) {
		LOG_WRN("D frame, %u octets: longer than any MAC SDU, dropped", (unsigned)len);
		return;
	}
	memcpy(m.eui64, eui64, LINK_EUI64_LEN);
	memcpy(m.data, payload, len);
	if (k_msgq_put(&down_q, &m, K_NO_WAIT) != 0) {
		LOG_WRN("D frame, %u octets: queue full, dropped", (unsigned)len);
		return;
	}
	(void)k_work_submit(&down_work);
}

static void down_work_fn(struct k_work *w)
{
	static struct data_msg m; /* system work queue only */
	uint32_t id;
	size_t max;

	ARG_UNUSED(w);
	while (k_msgq_get(&down_q, &m, K_NO_WAIT) == 0) {
		const uint8_t *e = m.eui64;

		if (!link_long_id_of(e, &id)) {
			LOG_WRN("D for %02x%02x%02x%02x%02x%02x%02x%02x: not in the fleet table, "
				"not a pseudo EUI-64 — dropped", e[0], e[1], e[2], e[3], e[4],
				e[5], e[6], e[7]);
			continue;
		}

		int h = gw_data_send(id, m.ep, m.data, m.len, &max);

		if (h > 0) {
			LOG_INF("D to 0x%08x, endpoint 0x%04x, %u octets: data %d queued", id, m.ep,
				m.len, h);
		} else if (h == -EMSGSIZE) {
			LOG_WRN("D to 0x%08x: %u octets, at most %u (the reassembly buffer)", id,
				m.len, (unsigned)max);
		} else {
			LOG_WRN("D to 0x%08x, endpoint 0x%04x: refused (%d)", id, m.ep, h);
		}
	}
}

/* ---- Setup, counters ----------------------------------------------------------------- */

static const TyBusStateTableRow table[] = {
	{NULL, GWDATA_EVENT_UP, NULL, on_up, NULL, NULL, false},
};

static TyBusSubscriber sub = TB_SUBSCRIBER("gw_data", table, TB_ROW_COUNT(table), NULL);

void gw_data_init(void)
{
	onrp_net_init(&net, 1, true, eps, ARRAY_SIZE(eps), NULL);
	tyBusSubscribe(&sub);
	link_down_handler_set(on_down);
}

void gw_data_start(struct onrp_mac *mac, uint32_t sink_long_id)
{
	onrp_net_init(&net, sink_long_id, true, eps, ARRAY_SIZE(eps), NULL);
	/* A random first CVG sequence number: after a restart ours do not
	 * look like duplicates to a child that kept its flow. */
	onrp_net_sn_seed(&net, mac->env->random(mac->env->ctx));
	LOG_INF("data: up to %u octets of application payload to a child, %u of them in one "
		"DL (MAC SDU %u - DLC 2 - routing/CVG %u); longer in DLC segments",
		(unsigned int)onrp_net_payload_max(&net, 1, ONRP_CVG_EP_APP),
		(unsigned int)onrp_net_send_one_max(&net, mac, 1, ONRP_CVG_EP_APP),
		(unsigned int)onrp_mac_data_max(mac),
		(unsigned int)onrp_net_overhead(&net, 1, ONRP_CVG_EP_APP));
}

void gw_data_child(uint32_t long_id)
{
	onrp_net_peer_reset(&net, long_id);
}

void gw_data_stats(struct onrp_net_stats *out)
{
	struct onrp_mac *m = gw_mac_lock();

	*out = net.stats;
	if (m != NULL) {
		gw_mac_unlock();
	}
}
