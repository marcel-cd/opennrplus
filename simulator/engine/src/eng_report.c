// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * What a run showed, since the last `mark`: one line for the
 * network, one per node and per channel, then findings — in plain words,
 * each naming what to change — and the limits a scenario sets (`expect`).
 * A "problem" is something that does not work; a "hint" something a
 * developer may want to know before it becomes one.
 */

#include <errno.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "eng_priv.h"

static bool emit;

#define WEAK_DBM     (-95) /* a link at the edge of its reach */
#define TRIES_X10    15U   /* transmissions per block, times ten */
#define RA_NORESP_PM 200U  /* random-access sends without an answer, per mille */
#define BUSY_PM      300U  /* a channel on air */
#define BEHIND_MANY  12    /* nodes that send through one router */
#define SLOW_MS      10000U
#define SLOW_FORM_S  180U

struct sum {
	unsigned int nodes, linked, routers, problems, hints;
	int deepest;
	uint32_t sent, got, lost, dup, p50, p95, max;
	int up_s; /* -1: not every node has had a link yet */
};

static int cmp_u32(const void *a, const void *b)
{
	uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;

	return x < y ? -1 : x > y;
}

static unsigned int behind(const struct eng_node *r)
{
	unsigned int n = 0;

	for (int i = 0; i < eng.n; i++) {
		const struct eng_node *p = &eng.node[i];

		for (int h = 0; h < ENG_NODES && p != NULL && p->linked && !p->sink; h++) {
			p = net_by_id(p->parent);
			if (p == r) {
				n++;
				break;
			}
		}
	}
	return n;
}

static void node_line(struct eng_node *nd, int hops, unsigned int span_s)
{
	const struct eng_kind *k = &eng.kind[nd->kind];
	struct onrp_mac_status st = {0};
	struct onrp_node_status ns = {0};
	struct eng_cur c;
	uint64_t now = onrp_sim_now(&eng.w);
	uint64_t unl = nd->m.unlinked + (nd->m.unlinked_from != 0U ? now - nd->m.unlinked_from : 0U);
	uint32_t tbs = 0, retx = 0, ra = 0, ra_no = 0;

	meas_current(nd, &c);
	(void)onrp_node_status(nd->dev, &ns);
	if (!nd->sink && nd->on && nd->dev->pt != NULL && onrp_mac_status_get(nd->dev->pt, &st) == 0) {
		tbs = st.stats.data.tbs - nd->m.tbs0;
		retx = st.stats.data.retx - nd->m.retx0;
		ra = st.stats.ra_tx - nd->m.ra0;
		ra_no = st.stats.ra_noresp - nd->m.ra_noresp0;
	}
	if (emit) {
		out("{\"ev\":\"result\",\"name\":%s,\"kind\":%s,\"on\":%s,\"hops\":%d,\"parent\":%s,"
		    "\"rssi\":%d,\"mcs\":%u,\"router\":%s,\"children\":%u,\"first_link_s\":%d,"
		    "\"link_losses\":%u,\"unlinked_s\":%u,\"sent\":%u,\"got\":%u,\"lost\":%u,"
		    "\"dup\":%u,\"refused\":%u,\"lat_p50\":%u,\"lat_p95\":%u,\"lat_max\":%u,\"dl_sent\":%u,"
		    "\"dl_got\":%u,\"dl_dup\":%u,\"dl_refused\":%u,"
		    "\"dl_lat_avg\":%u,\"dl_lat_max\":%u,\"tries_x10\":%u,\"ra\":%u,\"ra_noresp\":%u,"
		    "\"fwd\":%u,\"fwd_lost\":%u,"
		    "\"tx_ms\":%u,\"rx_ms\":%u,\"wakes\":%u,\"ua_on\":%u,\"ua_off\":%u,"
		    "\"days_on\":%u,\"days_off\":%u}",
		    out_q(nd->name), out_q(nd->sink ? "sink" : nd->app ? "app" : k->name), nd->on ? "true" : "false",
		    hops, out_q(nd->linked ? net_name(nd->parent) : ""), nd->linked ? nd->rssi_dbm : 0,
		    nd->linked ? st.link_mcs : 0U, nd->routing ? "true" : "false", ns.children,
		    nd->first_link != 0U ? (int)(nd->first_link / ONRP_PHY_TICKS_PER_MS / 1000U) : -1,
		    (unsigned int)nd->m.link_losses,
		    (unsigned int)(unl / ONRP_PHY_TICKS_PER_MS / 1000U), (unsigned int)traffic_sent(nd),
		    (unsigned int)nd->m.got, (unsigned int)nd->m.lost, (unsigned int)nd->m.dup,
		    (unsigned int)nd->m.refused,
		    (unsigned int)meas_pct(nd, 50), (unsigned int)meas_pct(nd, 95),
		    (unsigned int)meas_pct(nd, 100), (unsigned int)nd->m.dl_sent,
		    (unsigned int)nd->m.dl_got, (unsigned int)nd->m.dl_dup,
		    (unsigned int)nd->m.dl_refused,
		    (unsigned int)(nd->m.dl_got ? nd->m.dl_lat_sum / nd->m.dl_got : 0U),
		    (unsigned int)nd->m.dl_lat_max,
		    tbs ? (unsigned int)((tbs + retx) * 10U / tbs) : 0U, (unsigned int)ra,
		    (unsigned int)ra_no, (unsigned int)nd->fwd,
		    (unsigned int)(nd->dev->net.stats.fwd_lost - nd->m.fwd_lost0), c.tx_ms, c.rx_ms,
		    c.wakes, c.ua_on, c.ua_off, c.days_on, c.days_off);
	}
	if (nd->sink || !nd->on) {
		return;
	}
	/* ---- What is noted about this node (findings()) ---- */
	if (!nd->linked) {
		find_note(R_NO_WAY, nd, 0, true);
		return;
	}
	if (traffic_sent(nd) >= 5U && (nd->m.got + 2U) * 100U < traffic_sent(nd) * 95U) {
		find_note(R_LOST, nd, (long)(nd->m.got * 100U / traffic_sent(nd)), false);
	}
	/* Since the mark, as every other count (before: since the start — a
	 * drop while the network formed showed as a problem of the run). */
	if (nd->dev->net.stats.fwd_lost != nd->m.fwd_lost0) {
		find_note(R_DROPPED, nd, (long)(nd->dev->net.stats.fwd_lost - nd->m.fwd_lost0), true);
	}
	if (nd->m.refused != 0U) {
		find_note(R_FULL, nd, (long)nd->m.refused, true);
	}
	if (nd->m.dl_refused > 3U * (nd->m.dl_sent + 1U)) {
		find_note(R_GW_FULL, nd, (long)nd->m.dl_refused, true);
	}
	if (nd->rssi_dbm <= WEAK_DBM) {
		find_note(R_WEAK, nd, nd->rssi_dbm, false);
	}
	if (ra >= 20U && ra_no * 1000U / ra > RA_NORESP_PM) {
		find_note(R_RA, nd, (long)(ra_no * 100U / ra), true);
	} else if (tbs >= 20U && (tbs + retx) * 10U / tbs >= TRIES_X10) {
		find_note(R_TRIES, nd, (long)((tbs + retx) * 10U / tbs), true);
	}
	if (nd->routing && behind(nd) >= BEHIND_MANY) {
		find_note(R_BEHIND, nd, (long)behind(nd), true);
	}
	if (meas_pct(nd, 95) > SLOW_MS) {
		find_note(R_SLOW, nd, (long)(meas_pct(nd, 100) / 1000U), true);
	}
	if (nd->sleepy && k->down_ms != 0U && nd->m.dl_lat_max > 5000U) {
		find_note(R_DL_SLOW, nd, (long)(nd->m.dl_lat_max / 1000U), true);
	}
	(void)span_s;
}

static void summarise(struct sum *s, bool with_output)
{
	static uint32_t all[ENG_NODES * ENG_LAT];
	uint64_t now = onrp_sim_now(&eng.w), span = now - eng.mark;
	unsigned int n_all = 0, span_s = (unsigned int)(span / ONRP_PHY_TICKS_PER_MS / 1000U);

	memset(s, 0, sizeof(*s));
	emit = with_output;
	find_begin(with_output, &s->problems, &s->hints);
	s->up_s = eng.formed != 0U ? (int)(eng.formed / ONRP_PHY_TICKS_PER_MS / 1000U) : -1;
	for (int i = 0; i < eng.n; i++) {
		struct eng_node *nd = &eng.node[i];
		unsigned int k = nd->m.lat_n < ENG_LAT ? nd->m.lat_n : ENG_LAT;
		int hops = net_hops(nd);

		s->nodes += !nd->sink && nd->on;
		s->linked += !nd->sink && nd->on && nd->linked;
		s->routers += nd->routing;
		s->deepest = hops > s->deepest ? hops : s->deepest;
		s->sent += traffic_sent(nd);
		s->got += nd->m.got;
		s->lost += nd->m.lost;
		s->dup += nd->m.dup;
		memcpy(&all[n_all], nd->m.lat, k * sizeof(all[0]));
		n_all += k;
		node_line(nd, hops, span_s);
	}
	find_end();
	if (n_all > 0U) {
		qsort(all, n_all, sizeof(all[0]), cmp_u32);
		s->p50 = all[(n_all - 1U) / 2U];
		s->p95 = all[(n_all - 1U) * 95U / 100U];
		s->max = all[n_all - 1U];
	}
	for (unsigned int i = 0; i < ENG_CHANS && eng.chan[i].ch != 0U && span != 0U; i++) {
		unsigned int pm = (unsigned int)(eng.chan[i].ticks * 1000U / span);

		if (emit) {
			out("{\"ev\":\"channel\",\"ch\":%u,\"busy_pm\":%u}", eng.chan[i].ch, pm);
		}
		if (pm > BUSY_PM) {
			find_say(false, "channel %u is on air %u %% of the time: little room "
				"is left. Longer report periods, shorter messages, or fewer nodes "
				"in that cell.", eng.chan[i].ch, pm / 10U);
		}
	}
	if (s->up_s > (int)SLOW_FORM_S) {
		find_say(false, "the network took %d s until every node had its way: each "
			"level of routers adds about half a minute.", s->up_s);
	}
	if (emit) {
		out("{\"ev\":\"summary\",\"t\":%u,\"span_s\":%u,\"nodes\":%u,\"linked\":%u,\"up_s\":%d,"
		    "\"routers\":%u,\"deepest\":%d,\"sent\":%u,\"delivered\":%u,\"lost\":%u,"
		    "\"dup\":%u,\"delivered_pm\":%u,\"lat_p50\":%u,\"lat_p95\":%u,\"lat_max\":%u,"
		    "\"problems\":%u,\"hints\":%u}",
		    eng_ms(), span_s, s->nodes, s->linked, s->up_s, s->routers, s->deepest,
		    (unsigned int)s->sent, (unsigned int)s->got, (unsigned int)s->lost,
		    (unsigned int)s->dup, s->sent ? (unsigned int)((uint64_t)s->got * 1000U / s->sent) : 0U,
		    (unsigned int)s->p50, (unsigned int)s->p95, (unsigned int)s->max, s->problems,
		    s->hints);
	}
}

void report_all(void)
{
	struct sum s;

	summarise(&s, true);
}

/* expect <what> <op> <number>: a limit of the scenario. 0 met, -ERANGE
 * not met, -EINVAL. */
int report_expect(int argc, char **argv)
{
	struct sum s;
	long v, lim;
	bool ok;

	if (argc < 4) {
		return -EINVAL;
	}
	summarise(&s, false);
	lim = strtol(argv[3], NULL, 0);
	v = strcmp(argv[1], "delivered_pm") == 0 ? (s.sent ? (long)((uint64_t)s.got * 1000U / s.sent) : 0)
	    : strcmp(argv[1], "lat_p95") == 0	  ? (long)s.p95
	    : strcmp(argv[1], "lat_max") == 0	  ? (long)s.max
	    : strcmp(argv[1], "linked") == 0	  ? (long)s.linked
	    : strcmp(argv[1], "unlinked") == 0	  ? (long)(s.nodes - s.linked)
	    : strcmp(argv[1], "up_s") == 0	  ? (long)(s.up_s < 0 ? 999999 : s.up_s)
	    : strcmp(argv[1], "lost") == 0	  ? (long)s.lost
	    : strcmp(argv[1], "problems") == 0	  ? (long)s.problems
	    : strcmp(argv[1], "hints") == 0	  ? (long)s.hints
	    : strcmp(argv[1], "routers") == 0	  ? (long)s.routers
	    : strcmp(argv[1], "deepest") == 0	  ? (long)s.deepest
						  : -1;
	if (v < 0) {
		return -EINVAL;
	}
	ok = strcmp(argv[2], ">=") == 0	  ? v >= lim
	     : strcmp(argv[2], "<=") == 0 ? v <= lim
	     : strcmp(argv[2], "==") == 0 ? v == lim
					  : false;
	out("{\"ev\":\"expect\",\"t\":%u,\"what\":%s,\"op\":%s,\"limit\":%ld,\"value\":%ld,\"ok\":%s}",
	    eng_ms(), out_q(argv[1]), out_q(argv[2]), lim, v, ok ? "true" : "false");
	return ok ? 0 : -ERANGE;
}
