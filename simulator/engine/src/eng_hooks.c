// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The built-in apps on the node's hooks, as a firmware's app is:
 * what happens to a node goes out as events and into the
 * measurements (eng_metrics.c); their traffic is in eng_traffic.c. The
 * watchers of the radio and of the MAC's log are here too.
 */

#include <stdarg.h>
#include <stdio.h>
#include <string.h>

#include "eng_priv.h"

static void on_link(void *user, enum onrp_node_link state)
{
	struct eng_node *nd = user;
	bool up = state == ONRP_NODE_LINK_UP, all = true;
	uint64_t now = onrp_sim_now(&eng.w);

	if (up == nd->linked) {
		return;
	}
	nd->linked = up;
	meas_link(nd, up, now);
	out("{\"ev\":\"link\",\"t\":%u,\"node\":%s,\"up\":%s,\"after\":%u}", eng_ms(),
	    out_q(nd->name), up ? "true" : "false",
	    (unsigned int)((now - nd->since) / ONRP_PHY_TICKS_PER_MS));
	nd->since = now;
	if (!up) {
		nd->parent = 0;
		return;
	}
	if (nd->next_report < now) {
		nd->next_report = now + ONRP_PHY_MS_TO_TICKS(1000); /* what it held: soon */
	}
	for (int i = 0; i < eng.n; i++) {
		all = all && (eng.node[i].sink || !eng.node[i].on || eng.node[i].linked);
	}
	if (all && eng.formed == 0U) {
		eng.formed = now; /* every node that is on has its way */
	}
}

static void on_parent(void *user, const struct onrp_node_parent *parent)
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
	} else if (!delivered && !nd->sink) {
		nd->m.lost++; /* a report its link, or with QoS 1 the sink, did not take */
		eng.lost++;
	}
}

/* An app's message, its octets in hex (the first HEX_MAX). */
#define HEX_MAX 256U
static const char *hex(const struct onrp_node_msg *msg)
{
	static char h[2U * HEX_MAX + 1U];
	size_t n = msg->len < HEX_MAX ? msg->len : HEX_MAX;

	for (size_t i = 0; i < n; i++) {
		(void)snprintf(&h[2U * i], 3, "%02x", msg->data[i]);
	}
	h[2U * n] = '\0';
	return h;
}

static void on_message(void *user, const struct onrp_node_msg *msg)
{
	struct eng_node *nd = user, *src = net_by_id(msg->from);
	uint32_t sent_ms;
	/* An app's message is its own: never the built-in apps' traffic. */
	bool app = (nd->sink && src != NULL && src->app) || (!nd->sink && nd->app);
	bool traffic = !app && traffic_is_report(msg->data, msg->len, &sent_ms);
	uint32_t lat = traffic && msg->len >= 12U ? eng_ms() - sent_ms : 0U;
	/* Sent before the measuring began (`mark`): it arrives, but is not of
	 * this measurement — its sending was not counted either. (Before: it
	 * counted as delivered, and a run could have more delivered than
	 * sent.) */
	bool early = traffic && eng.mark != 0U &&
		     sent_ms <= (uint32_t)(eng.mark / ONRP_PHY_TICKS_PER_MS);

	if (app) {
		if (nd->sink) {
			src->m.got++; /* a report of the app's: delivered, its time not known */
			eng.delivered++;
		} else {
			nd->m.dl_got++;
		}
		out("{\"ev\":\"msg\",\"t\":%u,\"node\":%s,\"from\":%s,\"len\":%u,\"hops\":%u,"
		    "\"delay_ms\":%d,\"qos\":%u%s,\"hex\":\"%s\"}",
		    eng_ms(), out_q(nd->name),
		    out_q(msg->from == ONRP_NODE_BACKEND ? "backend" : net_name(msg->from)),
		    (unsigned int)msg->len, msg->hops, (int)msg->delay_ms, (unsigned int)msg->qos,
		    msg->broadcast ? ",\"all\":true" : "", hex(msg));
		return;
	}
	bool dup = false;

	if (traffic && nd->sink && src != NULL) {
		dup = !traffic_first(&src->up_seen, msg->data);
		if (early) {
			/* not counted */
		} else if (dup) {
			src->m.dup++;
		} else {
			src->m.got++;
			eng.delivered++;
			meas_latency(src, lat);
		}
	} else if (traffic && !nd->sink) {
		dup = !traffic_first(&nd->dl_seen, msg->data);
		if (early) {
			/* not counted */
		} else if (dup) {
			nd->m.dl_dup++;
		} else {
			nd->m.dl_got++;
			nd->m.dl_lat_sum += lat;
			nd->m.dl_lat_max = lat > nd->m.dl_lat_max ? lat : nd->m.dl_lat_max;
		}
	}
	out("{\"ev\":%s,\"t\":%u,\"node\":%s,\"from\":%s,\"len\":%u,\"hops\":%u,\"lat\":%u,"
	    "\"delay_ms\":%d,\"qos\":%u%s%s}",
	    traffic ? "\"data\"" : "\"msg\"", eng_ms(), out_q(nd->name),
	    out_q(msg->from == ONRP_NODE_BACKEND ? "backend" : net_name(msg->from)),
	    (unsigned int)msg->len, msg->hops, (unsigned int)lat, (int)msg->delay_ms,
	    (unsigned int)msg->qos, msg->broadcast ? ",\"all\":true" : "",
	    dup ? ",\"dup\":true" : "");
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
	.received = on_message,
	.forwarded = on_forwarded,
};

/* ---- Watchers: the air, the MAC's log ------------------------------------------- */

static void on_air(void *user, const struct onrp_sim_air *a)
{
	static const char *const kind[] = {"tx", "rx", "rx_err"};

	(void)user;
	if (a->kind == ONRP_SIM_AIR_TX) {
		meas_air(a->carrier, a->end - a->start); /* the channel's load */
	}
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
