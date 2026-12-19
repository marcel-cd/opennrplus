// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * gw_peer — messages between nodes under different gateways (rule D2,
 * <onrp/sink.h> "Nodes under other gateways"; doc/gateway/host-link.org,
 * link version 15). The host says whether other gateways are reached
 * (`G`: it has a cloud); the sink then hands a message for a node it has
 * no way to to gw_data, which sends it to the host as `N`. A message from
 * under another gateway (`T`) goes down with onrp_sink_send_from(); with
 * QoS 1 its handle is kept until the node's word, which goes to the host
 * as `W` from the tybus thread (the link's send blocks), as gw_data_ref's
 * `R`. A `W` from the host tells a sender here (onrp_sink_tell()).
 */

#include <errno.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/util.h>

#include <onrp/node_adv.h>
#include <onrp/sink.h>

#include "gw_data.h"
#include "gw_mac.h"
#include "link.h"

LOG_MODULE_DECLARE(gw_data, CONFIG_APP_LOG_LEVEL);

/* QoS 1 messages from under another gateway on their way down at once,
 * each until the node's word: as many as the sink turns (impl.). */
#define WAY ONRP_NODE_PEER_WAY

struct way {
	int handle; /* 0: free */
	uint32_t from;
	uint16_t num;
};
struct word {
	uint32_t to;
	uint16_t num;
	bool delivered;
};

static struct way way[WAY];
static K_MUTEX_DEFINE(way_lock);
K_MSGQ_DEFINE(words, sizeof(struct word), WAY + 2U, 4);
static atomic_t others; /* the host's last `G` */

static uint32_t life_ms(void)
{
	return onrp_node_net(gw_mac_node())->cfg.arq_life_ms;
}

static void word(uint32_t to, uint16_t num, bool delivered)
{
	const struct word w = {.to = to, .num = num, .delivered = delivered};

	if (k_msgq_put(&words, &w, K_NO_WAIT) != 0) {
		LOG_WRN("word on 0x%08x's message %u not told to the host (queue full)", to, num);
		return;
	}
	gw_data_kick();
}

/* Link work queue: `T`. */
static void on_down(const struct link_peer_msg *t)
{
	const struct onrp_node_msg m = {
		.endpoint = t->ep, .from = t->from, .to = t->to, .num = t->num,
		.data = t->data, .len = t->len, .qos = t->qos, .hops = t->hops,
		.delay_ms = t->age_ms == LINK_DELAY_UNKNOWN || t->age_ms > INT32_MAX
				    ? ONRP_NODE_DELAY_UNKNOWN
				    : (int32_t)t->age_ms};
	int h = onrp_sink_send_from(gw_mac_node(), &m);
	bool kept = false;

	LOG_INF("T 0x%08x to 0x%08x, endpoint 0x%04x, QoS %u, %u octets, %u ms old: %d",
		t->from, t->to, t->ep, t->qos, (unsigned int)t->len, t->age_ms, h);
	if (h > 0 && t->qos == ONRP_NODE_QOS_1) {
		k_mutex_lock(&way_lock, K_FOREVER);
		for (size_t i = 0; !kept && i < ARRAY_SIZE(way); i++) {
			if (way[i].handle == 0) {
				way[i] = (struct way){.handle = h, .from = t->from, .num = t->num};
				kept = true;
			}
		}
		k_mutex_unlock(&way_lock);
	}
	if (t->qos == ONRP_NODE_QOS_1 && !kept) {
		word(t->from, t->num, false); /* refused, or no place to wait for its word */
	}
}

/* Link work queue: `W` for a sender here. */
static void on_word(uint32_t to, uint16_t num, bool delivered)
{
	int err = onrp_sink_tell(gw_mac_node(), to, num, delivered);

	LOG_INF("W to 0x%08x, message %u %s%s", to, num,
		delivered ? "delivered" : "not delivered", err ? " — not told" : "");
}

/* Link work queue: `G`. */
static void on_gateways(bool on)
{
	atomic_set(&others, on);
	(void)onrp_sink_other_gateways_set(gw_mac_node(), on); /* again at the start */
	LOG_INF("other gateways %s", on ? "reached (the host has a cloud)" : "not reached");
}

bool gw_peer_sent(int handle, bool delivered)
{
	struct way w = {0};

	k_mutex_lock(&way_lock, K_FOREVER);
	for (size_t i = 0; w.handle == 0 && i < ARRAY_SIZE(way); i++) {
		if (way[i].handle == handle) {
			w = way[i];
			way[i].handle = 0;
		}
	}
	k_mutex_unlock(&way_lock);
	if (w.handle != 0) {
		word(w.from, w.num, delivered);
	}
	return w.handle != 0;
}

void gw_peer_flush(void)
{
	struct word w;

	while (k_msgq_get(&words, &w, K_NO_WAIT) == 0) {
		int err = link_peer_word(w.to, w.num, w.delivered, life_ms());

		LOG_INF("W to the host: 0x%08x's message %u %s%s", w.to, w.num,
			w.delivered ? "delivered" : "not delivered",
			err ? " — link send failed" : "");
	}
}

int gw_peer_up(const struct onrp_node_msg *msg)
{
	const struct link_peer_msg n = {
		.from = msg->from, .to = msg->to, .ep = msg->endpoint, .num = msg->num,
		.qos = msg->qos, .hops = msg->hops,
		.age_ms = msg->delay_ms >= 0 ? (uint32_t)msg->delay_ms : LINK_DELAY_UNKNOWN,
		.life_ms = life_ms(), .data = msg->data, .len = msg->len};

	return link_peer_up(&n);
}

void gw_peer_started(void)
{
	(void)onrp_sink_other_gateways_set(gw_mac_node(), atomic_get(&others) != 0);
}

void gw_peer_init(void)
{
	static const struct link_peer_cb cb = {
		.down = on_down, .word = on_word, .gateways = on_gateways};

	link_peer_handlers_set(&cb);
}
