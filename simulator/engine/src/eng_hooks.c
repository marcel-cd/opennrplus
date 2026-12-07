// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The built-in apps (plan 9.1), on the node's hooks as a firmware's app
 * is: a member reports to the backend at the network's pace; the sink
 * counts what arrives. What happens to a node goes out as events. The
 * watchers of the radio and of the MAC's log are here too.
 *
 * A message's first octet says what it is: 'R' a report (sequence number,
 * when it was sent), 'M' one the simulator's user sent.
 */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include <onrp/cvg.h>

#include "eng_priv.h"

#define KIND_REPORT 'R'
#define KIND_MSG    'M'
#define HDR         12U /* kind, 3 spare, sequence (4), sent at ms (4) */

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
	p[2] = (uint8_t)(v >> 16);
	p[3] = (uint8_t)(v >> 24);
}

static uint32_t get32(const uint8_t *p)
{
	return (uint32_t)p[0] | ((uint32_t)p[1] << 8) | ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

size_t eng_payload(uint8_t *p, size_t len, bool report, uint32_t seq)
{
	len = len < HDR ? HDR : len;
	memset(p, 0x5A, len);
	p[0] = report ? KIND_REPORT : KIND_MSG;
	put32(&p[4], seq);
	put32(&p[8], eng_ms());
	return len;
}

void eng_report(struct eng_node *nd)
{
	uint8_t p[HDR];

	(void)eng_payload(p, sizeof(p), true, nd->seq);
	if (onrp_node_send(&nd->dev, ONRP_NODE_BACKEND, ONRP_CVG_EP_APP, ONRP_NODE_QOS_0, p,
			   sizeof(p)) > 0) {
		nd->seq++;
	}
}

static void on_link(void *user, enum onrp_node_link state)
{
	struct eng_node *nd = user;
	bool up = state == ONRP_NODE_LINK_UP;
	uint64_t now = onrp_sim_now(&eng.w);

	if (up == nd->linked) {
		return;
	}
	nd->linked = up;
	out("{\"ev\":\"link\",\"t\":%u,\"node\":%s,\"up\":%s,\"after\":%u}", eng_ms(),
	    out_q(nd->name), up ? "true" : "false",
	    (unsigned int)((now - nd->since) / ONRP_PHY_TICKS_PER_MS));
	nd->since = now;
	if (!up) {
		nd->parent = 0;
	} else if (nd->next_report < now) {
		nd->next_report = now + ONRP_PHY_MS_TO_TICKS(1000); /* what it held: soon */
	}
}

static void on_parent(void *user, const struct onrp_node_ft *parent)
{
	struct eng_node *nd = user;

	nd->parent = parent != NULL ? parent->long_id : 0;
	if (parent == NULL) {
		return;
	}
	nd->rssi_dbm = parent->rssi_dbm;
	nd->channel = parent->channel;
	out("{\"ev\":\"parent\",\"t\":%u,\"node\":%s,\"parent\":%s,\"ch\":%u,\"rssi\":%d,\"cost\":%u}",
	    eng_ms(), out_q(nd->name), out_q(net_name(parent->long_id)), parent->channel,
	    parent->rssi_dbm, parent->cost);
}

/* A node that sleeps routes for nobody (the app's choice, rule E1). */
static int before_route(void *user)
{
	const struct eng_node *nd = user;

	return nd->sleepy ? ONRP_NODE_REFUSE : ONRP_NODE_GO;
}

static void on_role(void *user, bool routing)
{
	struct eng_node *nd = user;

	nd->routing = routing;
	out("{\"ev\":\"role\",\"t\":%u,\"node\":%s,\"router\":%s}", eng_ms(), out_q(nd->name),
	    routing ? "true" : "false");
}

static void on_sent(void *user, int handle, bool delivered)
{
	struct eng_node *nd = user;

	if (handle == nd->msg_handle && handle != 0) {
		nd->msg_handle = 0;
		out("{\"ev\":\"sent\",\"t\":%u,\"node\":%s,\"ok\":%s}", eng_ms(), out_q(nd->name),
		    delivered ? "true" : "false");
	} else if (!delivered) {
		nd->lost++;
		eng.lost++;
	}
}

static void on_data(void *user, const struct onrp_node_msg *msg)
{
	struct eng_node *nd = user, *src = net_by_id(msg->from);
	bool report = msg->len >= HDR && msg->data[0] == KIND_REPORT;
	uint32_t lat = msg->len >= HDR ? eng_ms() - get32(&msg->data[8]) : 0;

	if (report && nd->sink && src != NULL) {
		src->got++;
		eng.delivered++;
	}
	out("{\"ev\":%s,\"t\":%u,\"node\":%s,\"from\":%s,\"len\":%u,\"hops\":%u,\"lat\":%u,\"qos\":%u}",
	    report ? "\"data\"" : "\"msg\"", eng_ms(), out_q(nd->name),
	    out_q(msg->from == ONRP_NODE_BACKEND ? "backend" : net_name(msg->from)),
	    (unsigned int)msg->len, msg->hops, (unsigned int)lat, (unsigned int)msg->qos);
}

static void on_forwarded(void *user, uint32_t from, bool up)
{
	struct eng_node *nd = user;

	(void)from;
	(void)up;
	nd->fwd++;
}

const struct onrp_node_hooks eng_hooks = {
	.link = on_link,
	.parent = on_parent,
	.before_route = before_route,
	.role = on_role,
	.sent = on_sent,
	.data = on_data,
	.forwarded = on_forwarded,
};

/* ---- Watchers: the air, the MAC's log ------------------------------------------- */

static void on_air(void *user, const struct onrp_sim_air *a)
{
	static const char *const kind[] = {"tx", "rx", "rx_err"};

	(void)user;
	if (!eng.radio || a->node >= (unsigned int)eng.n) {
		return;
	}
	out("{\"ev\":\"air\",\"k\":\"%s\",\"node\":%s,\"peer\":%s,\"t0\":%llu,\"t1\":%llu,\"ch\":%u,"
	    "\"beacon\":%s,\"len\":%u,\"rssi\":%d}",
	    kind[a->kind], out_q(eng.node[a->node].name), out_q(eng.node[a->peer].name),
	    (unsigned long long)eng_us(a->start), (unsigned long long)eng_us(a->end), a->carrier,
	    a->plcf_type == ONRP_PHY_PLCF_TYPE_1 ? "true" : "false", a->len, a->rssi_q1 / 2);
}

static void on_log(void *user, int node, const char *fmt, va_list ap)
{
	char line[200];

	(void)user;
	if (!eng.log || node < 0 || node >= eng.n) {
		return;
	}
	(void)vsnprintf(line, sizeof(line), fmt, ap);
	out("{\"ev\":\"log\",\"t\":%u,\"node\":%s,\"s\":%s}", eng_ms(), out_q(eng.node[node].name),
	    out_q(line));
}

void eng_watch(void)
{
	onrp_sim_air_watch(&eng.w, on_air, NULL);
	onrp_sim_log_set(&eng.w, on_log, NULL);
}
