// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* A stranger's beacons (forge.h). */

#include <zephyr/ztest.h>

#include <onrp/mac/codes.h>
#include <onrp/mac/pdu.h>

#include "../../../src/mac/core/assoc_priv.h"
#include "forge.h"
#include "scenario.h"

static struct rec seen;
static struct onrp_phy *radio;

void forge_init(struct mesh *m, int32_t x, int32_t y)
{
	radio = raw_radio(m->w, node_at(m->w, x, y), &seen);
}

/* One IE of the parent's beacon as the stranger sends it; false: left out. */
static bool change(enum forge_what what, struct onrp_mac_ie_val *v)
{
	switch (v->type) {
	case ONRP_MAC_IE_CLUSTER_BEACON:
		if (what == FORGE_CHANNEL) {
			v->cb.next_channel = v->cb.time_to_next = true;
			v->cb.next_cluster_channel = FORGE_TO;
			v->cb.time_to_next_us = 500000U;
		} else if (what == FORGE_PERIOD_LONG) {
			v->cb.cb_period = (uint8_t)onrp_mac_cb_period_code(32000);
		} else if (what == FORGE_PERIOD_SHORT) {
			v->cb.cb_period = (uint8_t)onrp_mac_cb_period_code(100);
		} else if (what == FORGE_PERIOD_2S) {
			v->cb.cb_period = (uint8_t)onrp_mac_cb_period_code(2000);
		}
		break;
	case ONRP_MAC_IE_ROUTE_INFO:
		if (what == FORGE_NO_ROUTE || what == FORGE_COST) {
			v->route_info.route_cost = what == FORGE_COST ? 90U : 255U;
		} else if (what == FORGE_SINK) {
			v->route_info.sink_addr = FORGE_SINK_ID;
		}
		break;
	case ONRP_MAC_IE_RD_CAP_SHORT:
		v->rd_cap_short.harq_fb_delay = what == FORGE_HARQ_DELAY
							? 0U
							: v->rd_cap_short.harq_fb_delay;
		break;
	case ONRP_MAC_IE_ACCESS_TOKEN:
		v->access_token.nonce ^= what == FORGE_NONCE ? 0x5A5A5A5AU : 0U;
		break;
	case ONRP_MAC_IE_RACH:
		if (what == FORGE_DOOR) {
			v->rach.res.start_subslot = (uint8_t)((v->rach.res.start_subslot + 14U) % 36U);
		} else if (what == FORGE_SHUT) {
			v->rach.validity = 0;
		}
		return what != FORGE_NO_RACH;
	case ONRP_MAC_IE_JOINING_INFO:
		return what != FORGE_JOIN_CLOSED && what != FORGE_JOIN_OPEN;
	default:
		return v->type != ONRP_MAC_IE_PADDING && v->type != ONRP_MAC_IE_LOAD_INFO;
	}
	return true;
}

/* The beacon of the cell `ft` for its frame f, changed: its length. */
static uint16_t build(struct onrp_mac *ft, uint32_t f, enum forge_what what, uint8_t *out,
		      size_t cap)
{
	uint8_t real[ONRP_PHY_RX_MAX_LEN];
	struct onrp_mac_pdu_builder b;
	struct onrp_mac_ie_iter it;
	struct onrp_mac_ie ie;
	struct onrp_mac_ie_val v;
	struct onrp_mac_hdr h;
	int len = mac_ft_beacon_build(ft, ONRP_MAC_BEACON_CLUSTER, f, ft->ft->nonce[0], real,
				      sizeof(real));

	zassert_true(len > 0);
	zassert_true(onrp_mac_pdu_parse(real, (size_t)len, &h, &it) > 0);
	zassert_true(onrp_mac_pdu_begin(&b, out, cap, &h) >= 0);
	while (onrp_mac_ie_next(&it, &ie) > 0) {
		if (onrp_mac_ie_parse(&ie, &v) == 0 && change(what, &v)) {
			zassert_ok(onrp_mac_pdu_add(&b, &v));
		}
	}
	if (what == FORGE_JOIN_OPEN) {
		mac_ft_joining_ie(&v);
		zassert_ok(onrp_mac_pdu_add(&b, &v));
	}
	zassert_true(mac_tb_fill(&b, 1, 0) > 0);
	return (uint16_t)onrp_mac_pdu_len(&b);
}

void forge_beacon(struct mesh *m, int i, enum forge_what what)
{
	const struct onrp_mac *pt = m->node[i].dev.pt;
	int p = mesh_parent(m, i);
	uint8_t buf[ONRP_PHY_RX_MAX_LEN];
	struct onrp_mac *ft;
	uint64_t t;

	for (int s = 0; s < 4000 && pt->pt->expect <= onrp_sim_now(m->w) + MS(15); s++) {
		onrp_sim_run_for(m->w, MS(10));
		p = mesh_parent(m, i);
	}
	t = pt->pt->expect;
	if (what == FORGE_NOTHING || p < 0) {
		onrp_sim_run_until(m->w, MAX(t, onrp_sim_now(m->w)) + MS(30));
		return; /* it has no parent any more: nobody to speak for */
	}
	ft = m->node[p].dev.ft;
	zassert_ok(onrp_phy_short_id_set(radio, (uint16_t)(onrp_phy_short_id(ft->env->phy) ^
							   (what == FORGE_SHORT_ID ? 0x0101U : 0U))));

	const struct onrp_phy_tx tx = {
		.start_time = t,
		.handle = 0x777,
		.carrier = pt->pt->ft.carrier,
		.mcs = 1,
		.tx_power = onrp_phy_tx_power_code(10),
		.hdr = ONRP_PHY_HDR_T1,
		.data = buf,
		.len = build(ft, mac_ft_frame_of(ft, t + ONRP_PHY_FRAME_TICKS / 2U), what, buf,
			     sizeof(buf)),
	};

	zassert_ok(onrp_phy_tx(radio, &tx));
	onrp_sim_run_until(m->w, t + MS(30));
}
