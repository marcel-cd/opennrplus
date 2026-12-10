// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The built-in apps' traffic (plan 9.2): a node reports to the backend
 * as its kind says (size, period, QoS); the backend sends each node of a
 * kind its messages through the sink. A message's first octet says what
 * it is — 'R' a report, 'D' a message from the backend, 'M' one of the
 * `send` command — then its number and when it was sent.
 */

#include <string.h>

#include <onrp/cvg.h>

#include "eng_priv.h"

#define HDR 12U /* kind, 3 spare, number (4), sent at ms (4) */

static void put32(uint8_t *p, uint32_t v)
{
	p[0] = (uint8_t)v;
	p[1] = (uint8_t)(v >> 8);
	p[2] = (uint8_t)(v >> 16);
	p[3] = (uint8_t)(v >> 24);
}

static size_t fill(uint8_t *p, size_t len, char what, uint32_t seq)
{
	len = len < HDR ? HDR : len;
	memset(p, 0x5A, len);
	p[0] = (uint8_t)what;
	put32(&p[4], seq);
	put32(&p[8], eng_ms());
	return len;
}

size_t eng_payload(uint8_t *p, size_t len, bool report, uint32_t seq)
{
	return fill(p, len, report ? 'R' : 'M', seq);
}

bool traffic_is_report(const uint8_t *data, size_t len, uint32_t *sent_ms)
{
	*sent_ms = len >= HDR ? (uint32_t)data[8] | ((uint32_t)data[9] << 8) |
					((uint32_t)data[10] << 16) | ((uint32_t)data[11] << 24)
			      : 0U;
	return len >= HDR && (data[0] == 'R' || data[0] == 'D');
}

void traffic_tick(uint64_t now)
{
	static uint8_t p[ONRP_NET_SDU_MAX];
	struct eng_node *gw = net_by_id(ENG_GW_ID);

	for (int i = 0; i < eng.n; i++) {
		struct eng_node *nd = &eng.node[i];
		const struct eng_kind *k = &eng.kind[nd->kind];

		if (!nd->on || nd->sink || nd->app || !nd->linked) {
			continue;
		}
		if (k->every_ms != 0U && now >= nd->next_report) {
			size_t len = fill(p, k->size, 'R', nd->seq);

			nd->next_report = now + ONRP_PHY_MS_TO_TICKS(k->every_ms);
			if (onrp_node_send(nd->dev, ONRP_NODE_BACKEND, ONRP_CVG_EP_APP,
					   k->qos ? ONRP_NODE_QOS_1 : ONRP_NODE_QOS_0, p, len) > 0) {
				nd->seq++;
				nd->m.sent++;
			} else {
				nd->m.refused++; /* its buffers are full: this report is gone */
			}
		}
		if (k->down_ms != 0U && gw != NULL && gw->on && now >= nd->next_down) {
			size_t len = fill(p, k->down_size, 'D', nd->m.dl_sent);

			nd->next_down = now + ONRP_PHY_MS_TO_TICKS(k->down_ms);
			if (onrp_node_send(gw->dev, nd->long_id, ONRP_CVG_EP_APP,
					   k->qos ? ONRP_NODE_QOS_1 : ONRP_NODE_QOS_0, p, len) > 0) {
				nd->m.dl_sent++;
			} else {
				/* The sink has no room (or no way there) now: as a
				 * backend would, again a little later. */
				nd->m.dl_refused++;
				nd->next_down = now + ONRP_PHY_MS_TO_TICKS(2000U);
			}
		}
	}
}
