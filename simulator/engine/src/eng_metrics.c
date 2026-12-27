// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * What a run is measured by, since the last `mark`: each
 * node's messages and their time on the way, the time it had no link,
 * its radio's on-time, each channel's load. From the radio's on-time a
 * rough current: what the radio draws while it transmits and receives,
 * and between — once with the radio left activated (as the firmware does
 * today), once switched off between its exchanges (what waking it again
 * costs is added per wake-up). An estimate from a model, not a
 * measurement (doc/simulator/engine.org).
 */

#include <string.h>

#include "eng_priv.h"

void meas_mark(void)
{
	uint64_t now = onrp_sim_now(&eng.w);

	eng.mark = now;
	eng.delivered = eng.lost = 0;
	memset(eng.chan, 0, sizeof(eng.chan));
	for (int i = 0; i < eng.n; i++) {
		struct eng_node *nd = &eng.node[i];
		struct onrp_mac_status st = {0};

		memset(&nd->m, 0, sizeof(nd->m));
		nd->m.seq0 = nd->seq;
		nd->m.fwd_lost0 = nd->dev != NULL ? nd->dev->net.stats.fwd_lost : 0U;
		onrp_sim_node_radio(&eng.w, nd->ix, &nd->m.radio0);
		if (!nd->sink && nd->on && nd->dev->pt != NULL &&
		    onrp_mac_status_get(nd->dev->pt, &st) == 0) {
			nd->m.tbs0 = st.stats.data.tbs;
			nd->m.retx0 = st.stats.data.retx;
			nd->m.ra0 = st.stats.ra_tx;
			nd->m.ra_noresp0 = st.stats.ra_noresp;
		}
		nd->m.unlinked_from = nd->on && !nd->sink && !nd->linked ? now : 0U;
	}
}

void meas_latency(struct eng_node *src, uint32_t ms)
{
	src->m.lat[src->m.lat_n % ENG_LAT] = ms;
	src->m.lat_n++;
}

void meas_link(struct eng_node *nd, bool up, uint64_t now)
{
	if (up) {
		if (nd->m.unlinked_from != 0U) {
			nd->m.unlinked += now - nd->m.unlinked_from;
		}
		nd->m.unlinked_from = 0;
		if (nd->first_link == 0U) {
			nd->first_link = now;
		}
		return;
	}
	nd->m.link_losses += nd->on; /* a node switched off did not lose it */
	nd->m.unlinked_from = nd->on ? now : 0U;
}

void meas_air(uint16_t ch, uint64_t ticks)
{
	for (unsigned int i = 0; i < ENG_CHANS; i++) {
		if (eng.chan[i].ch == ch || eng.chan[i].ch == 0U) {
			eng.chan[i].ch = ch;
			eng.chan[i].ticks += ticks;
			return;
		}
	}
}

/* The pct-th percentile of the node's recorded latencies (100: the
 * longest), 0 without any. */
uint32_t meas_pct(const struct eng_node *nd, unsigned int pct)
{
	uint32_t v[ENG_LAT];
	unsigned int n = nd->m.lat_n < ENG_LAT ? nd->m.lat_n : ENG_LAT;

	if (n == 0U) {
		return 0;
	}
	memcpy(v, nd->m.lat, n * sizeof(v[0]));
	for (unsigned int i = 1; i < n; i++) { /* a few dozen numbers: insertion sort */
		uint32_t x = v[i];
		unsigned int j = i;

		for (; j > 0U && v[j - 1U] > x; j--) {
			v[j] = v[j - 1U];
		}
		v[j] = x;
	}
	return v[(n - 1U) * pct / 100U];
}

void meas_current(const struct eng_node *nd, struct eng_cur *c)
{
	const struct eng_power *p = &eng.power;
	uint64_t span = onrp_sim_now(&eng.w) - eng.mark;
	struct onrp_sim_radio r;
	uint64_t tx, rx, active, wake;

	memset(c, 0, sizeof(*c));
	onrp_sim_node_radio(&eng.w, nd->ix, &r);
	if (span == 0U) {
		return;
	}
	tx = r.tx_ticks - nd->m.radio0.tx_ticks;
	rx = r.rx_ticks - nd->m.radio0.rx_ticks;
	c->wakes = r.wakes - nd->m.radio0.wakes;
	c->tx_ms = (uint32_t)(tx / ONRP_PHY_TICKS_PER_MS);
	c->rx_ms = (uint32_t)(rx / ONRP_PHY_TICKS_PER_MS);
	/* Average µA: mA x 1000 x the share of the time. */
	active = (tx * p->tx_ma + rx * p->rx_ma) * 1000U / span;
	wake = (uint64_t)c->wakes * p->wake_ms * ONRP_PHY_TICKS_PER_MS * p->wake_ma * 1000U / span;
	c->ua_on = (uint32_t)(active + p->floor_on_ua);
	c->ua_off = (uint32_t)(active + wake + p->floor_off_ua);
	/* No current (a floor set to 0 and the radio never on): no days. */
	if (p->battery_mah != 0U && c->ua_on != 0U) {
		c->days_on = (uint32_t)((uint64_t)p->battery_mah * 1000U / c->ua_on / 24U);
	}
	if (p->battery_mah != 0U && c->ua_off != 0U) {
		c->days_off = (uint32_t)((uint64_t)p->battery_mah * 1000U / c->ua_off / 24U);
	}
}
