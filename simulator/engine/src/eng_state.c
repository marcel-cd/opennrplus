// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * How the network stands now: `state` — one line per node and one for
 * the network — and `status`, a node's MAC status in the words `mac
 * status` prints on a real board.
 */

#include <string.h>

#include "eng_priv.h"

void net_state(void)
{
	unsigned int linked = 0, routers = 0;

	for (int i = 0; i < eng.n; i++) {
		struct eng_node *nd = &eng.node[i];
		struct onrp_node_status st = {0};
		struct onrp_mac_status ms = {0};

		(void)onrp_node_status(nd->dev, &st);
		if (!nd->sink && nd->on && nd->dev->pt != NULL) {
			(void)onrp_mac_status_get(nd->dev->pt, &ms);
		}
		linked += nd->linked;
		routers += nd->routing;
		out("{\"ev\":\"node\",\"t\":%u,\"name\":%s,\"id\":%u,\"x\":%d,\"y\":%d,\"on\":%s,"
		    "\"sink\":%s,\"sleepy\":%s,\"linked\":%s,\"router\":%s,\"parent\":%s,\"ch\":%u,"
		    "\"rssi\":%d,\"mcs\":%u,\"children\":%u,\"sent\":%u,\"got\":%u,\"lost\":%u,\"fwd\":%u}",
		    eng_ms(), out_q(nd->name), (unsigned int)nd->long_id, (int)nd->x_mm, (int)nd->y_mm,
		    nd->on ? "true" : "false", nd->sink ? "true" : "false",
		    nd->sleepy ? "true" : "false", nd->linked ? "true" : "false",
		    nd->routing ? "true" : "false",
		    out_q(nd->linked && nd->parent != 0 ? net_name(nd->parent) : ""),
		    nd->sink ? st.channel : nd->channel, nd->linked ? nd->rssi_dbm : 0,
		    nd->linked ? ms.link_mcs : 0U, st.children, (unsigned int)nd->m.sent,
		    (unsigned int)nd->m.got, (unsigned int)nd->m.lost, (unsigned int)nd->fwd);
	}
	out("{\"ev\":\"net\",\"t\":%u,\"nodes\":%d,\"linked\":%u,\"routers\":%u,\"delivered\":%u,"
	    "\"lost\":%u,\"dropped\":%u,\"overflows\":%u}",
	    eng_ms(), eng.n, linked, routers, (unsigned int)eng.delivered, (unsigned int)eng.lost,
	    (unsigned int)out_dropped(), (unsigned int)onrp_sim_overflows(&eng.w));
}

void net_status(struct eng_node *nd)
{
	static char text[1600];
	struct onrp_mac *mac[2] = {nd->dev->pt, nd->dev->ft};

	for (unsigned int i = 0; i < 2U; i++) {
		struct onrp_mac_status st;
		char *line = text, *nl;

		if (mac[i] == NULL || !mac[i]->running || onrp_mac_status_get(mac[i], &st) != 0) {
			continue;
		}
		(void)onrp_mac_status_format(&st, text, sizeof(text));
		for (; line != NULL && *line != '\0'; line = nl != NULL ? nl + 1 : NULL) {
			nl = strchr(line, '\n');
			if (nl != NULL) {
				*nl = '\0';
			}
			out("{\"ev\":\"status\",\"t\":%u,\"node\":%s,\"s\":%s}", eng_ms(),
			    out_q(nd->name), out_q(line));
		}
	}
}
