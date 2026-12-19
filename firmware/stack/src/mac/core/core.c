// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC core: the instance, the upper-layer requests, the dispatch of
 * PHY events and timer expiries to the role, and the scheduling lead.
 * Plain C; everything the outside world does goes through mac->env.
 */

#include <errno.h>
#include <stdarg.h>
#include <string.h>

#include <onrp/mac/core.h>
#include <onrp/util.h>

#include "assoc_priv.h"

/* ---- Helpers ------------------------------------------------------------------ */

void mac_log(const struct onrp_mac *mac, enum onrp_mac_log_level lvl, const char *fmt, ...)
{
	if (mac->env->log == NULL) {
		return;
	}

	va_list ap;

	va_start(ap, fmt);
	mac->env->log(mac->env->ctx, lvl, fmt, ap);
	va_end(ap);
}

void mac_indicate(const struct onrp_mac *mac, const struct onrp_mac_ind *ind)
{
	if (mac->env->indicate != NULL) {
		mac->env->indicate(mac->env->ctx, ind);
	}
}

bool mac_due(const struct onrp_mac *mac, uint64_t t, uint64_t now)
{
	return t != 0 && t <= now + mac->env->margin;
}

uint64_t mac_now(const struct onrp_mac *mac)
{
	return mac->env->now(mac->env->ctx);
}

uint64_t mac_earliest(const struct onrp_mac *mac, uint64_t now, enum onrp_phy_op op)
{
	const struct onrp_phy_caps *c = onrp_phy_caps(mac->env->phy);
	uint32_t lead = 0;

	if (c->timing_valid) {
		const struct onrp_phy_timing *t = &c->timing[onrp_phy_profile(mac->env->phy)];

		lead = ONRP_MAX(t->lead[op], t->gap);
	}
	return now + lead + mac->env->margin;
}

uint32_t mac_radio_gap(const struct onrp_mac *mac)
{
	const struct onrp_phy_caps *c = onrp_phy_caps(mac->env->phy);

	return c->timing_valid ? c->timing[onrp_phy_profile(mac->env->phy)].gap : 0U;
}

/* The radio's lead plus the shell's margin twice: the timer may fire
 * late, and the call that schedules takes time too. */
uint64_t mac_wake_ahead(const struct onrp_mac *mac, enum onrp_phy_op op)
{
	return mac_earliest(mac, 0, op) + mac->env->margin;
}

/* TS 103 636-4 4.2.3.3: a random Short RD ID, neither 0x0000 (reserved)
 * nor 0xFFFF (broadcast); regenerated on a collision (later). */
static int short_id_pick(struct onrp_mac *mac)
{
	uint16_t id;

	do {
		id = (uint16_t)mac->env->random(mac->env->ctx);
	} while (id == 0x0000U || id == ONRP_PHY_SHORT_ID_BROADCAST);
	return onrp_phy_short_id_set(mac->env->phy, id);
}

/* ---- Instance and requests ------------------------------------------------------ */

void onrp_mac_mem_set(struct onrp_mac *mac, struct onrp_mac_ft_state *ft,
		      struct onrp_mac_pt_state *pt)
{
	if (mac != NULL) {
		mac->ft = ft;
		mac->pt = pt;
	}
}

int onrp_mac_init(struct onrp_mac *mac, const struct onrp_mac_env *env,
		  enum onrp_mac_role role, uint32_t long_id, const struct onrp_mac_cfg *cfg)
{
	struct onrp_mac_cfg def;
	const char *why = NULL;

	if (mac == NULL || env == NULL || env->phy == NULL || env->now == NULL ||
	    env->timer_start == NULL || env->timer_stop == NULL || env->random == NULL ||
	    (role != ONRP_MAC_ROLE_FT && role != ONRP_MAC_ROLE_PT)) {
		return -EINVAL;
	}
	/* TS 103 636-4 4.2.3.2: 0x00000000, 0xFFFFFFFE (backend) and
	 * 0xFFFFFFFF (broadcast) are not device addresses. */
	if (long_id == ONRP_MAC_LONG_ID_NONE || long_id == ONRP_MAC_LONG_ID_BACKEND ||
	    long_id == ONRP_MAC_LONG_ID_BROADCAST) {
		return -EINVAL;
	}
	if (onrp_mac_fixed_check(&env->fixed, &why) != 0) {
		return -EINVAL;
	}
	/* The role's memory, given before (onrp_mac_mem_set()). */
	struct onrp_mac_ft_state *ft = mac->ft;
	struct onrp_mac_pt_state *pt = mac->pt;

	if ((role == ONRP_MAC_ROLE_FT && ft == NULL) || (role == ONRP_MAC_ROLE_PT && pt == NULL)) {
		return -EINVAL;
	}
	if (cfg == NULL) {
		onrp_mac_cfg_defaults(&def);
		cfg = &def;
	}

	memset(mac, 0, sizeof(*mac));
	mac->ft = ft;
	mac->pt = pt;
	if (role == ONRP_MAC_ROLE_FT) {
		memset(ft, 0, sizeof(*ft));
	} else {
		memset(pt, 0, sizeof(*pt));
	}
	mac->env = env;
	mac->role = (uint8_t)role;
	mac->long_id = long_id;
	if (onrp_mac_cfg_derive(cfg, &mac->par, &why) != 0) {
		mac->env = NULL;
		return -EINVAL;
	}
	mac->cfg = *cfg;
	/* FT: the network's MCS; PT: its highest, until it hears its FT. */
	mac->par.mcs = env->fixed.mcs;
	if (role == ONRP_MAC_ROLE_FT) {
		/* The gateway is the sink: Route Info names itself, cost 0. */
		ft->route_sink = long_id;
		ft->route_cost = 0;
		ft->xtx.ix = -1; /* no child's update TBs */
	}
	return 0;
}

int onrp_mac_start(struct onrp_mac *mac)
{
	if (mac == NULL || mac->env == NULL) {
		return -EINVAL;
	}
	if (mac->running) {
		return -EALREADY;
	}

	int err = short_id_pick(mac);

	if (err) {
		return err;
	}

	uint64_t now = mac_now(mac);

	mac->gen++;
	mac->running = true;
	if (MAC_FT(mac)) {
		mac_ft_start(mac, now);
	} else {
		mac_pt_start(mac, now);
	}
	return 0;
}

int onrp_mac_stop(struct onrp_mac *mac)
{
	if (mac == NULL || mac->env == NULL) {
		return -EINVAL;
	}
	if (!mac->running) {
		return -EALREADY;
	}
	mac->running = false;
	mac->wake_at = 0;
	mac->state = ONRP_MAC_STATE_IDLE;
	mac->gen++; /* events of the operations below are ignored */
	if (MAC_FT(mac)) {
		mac->ft->tx_busy = false;
		mac->ft->nbc_busy = false;
	}
	(void)onrp_phy_harq_responder_set(mac->env->phy, NULL, NULL);
	mac->env->timer_stop(mac->env->ctx);
	(void)onrp_phy_cancel(mac->env->phy, ONRP_PHY_HANDLE_ALL);
	mac_log(mac, ONRP_MAC_LOG_INF, "stopped");
	return 0;
}

int onrp_mac_config_set(struct onrp_mac *mac, const struct onrp_mac_cfg *cfg)
{
	struct onrp_mac_params p;
	const char *why = NULL;

	if (mac == NULL || mac->env == NULL) {
		return -EINVAL;
	}
	if (onrp_mac_cfg_derive(cfg, &p, &why) != 0) {
		mac_log(mac, ONRP_MAC_LOG_WRN, "configuration %u refused: %s",
			(unsigned int)(cfg != NULL ? cfg->version : 0U), why ? why : "?");
		return -EINVAL;
	}
	/* C2: applies from the next operation on. The FT keeps its grid,
	 * its channel and the beacon times it already announced; the frame
	 * map and the MCS are fixed. */
	p.mcs = mac->par.mcs;
	mac->cfg = *cfg;
	mac->par = p;
	mac_log(mac, ONRP_MAC_LOG_INF, "configuration %u applied", (unsigned int)cfg->version);
	if (MAC_FT(mac) && mac->running) {
		mac_ft_child_limit(mac);
	}
	return 0;
}

int onrp_mac_ft_route_set(struct onrp_mac *mac, uint32_t sink, uint8_t cost)
{
	if (mac == NULL || mac->env == NULL || !MAC_FT(mac) ||
	    sink == ONRP_MAC_LONG_ID_NONE || sink == ONRP_MAC_LONG_ID_BROADCAST) {
		return -EINVAL;
	}
	mac->ft->route_sink = sink;
	mac->ft->route_cost = cost;
	return 0;
}

/* ---- Inputs ----------------------------------------------------------------------- */

void onrp_mac_on_phy_evt(struct onrp_mac *mac, const struct onrp_phy_evt *evt)
{
	if (mac == NULL || mac->env == NULL || evt == NULL || !mac->running ||
	    MAC_H_GEN(evt->handle) != (mac->gen & 0xFU)) {
		return;
	}
	if (MAC_FT(mac)) {
		mac_ft_on_evt(mac, evt);
	} else {
		mac_pt_on_evt(mac, evt);
	}
}

void onrp_mac_wake_at(struct onrp_mac *mac, uint64_t at)
{
	if (mac == NULL || mac->env == NULL) {
		return;
	}
	mac->wake_at = at;
	if (!mac->running) {
		return;
	}
	/* An FT outside its frame work (scanning, waiting for its PT) is
	 * woken by that; the wake-up follows at its next timer. */
	if (!MAC_FT(mac)) {
		mac_pt_timer_arm(mac);
	} else if (mac->state == ONRP_MAC_STATE_BEACON) {
		mac_ft_arm(mac);
	}
}

void onrp_mac_on_timer(struct onrp_mac *mac)
{
	if (mac == NULL || mac->env == NULL || !mac->running) {
		return;
	}
	if (mac->wake_at != 0 && mac->env->now(mac->env->ctx) >= mac->wake_at) {
		const struct onrp_mac_ind ind = {.type = ONRP_MAC_IND_WAKE};

		mac->wake_at = 0;
		mac_indicate(mac, &ind);
	}
	if (MAC_FT(mac)) {
		mac_ft_on_timer(mac);
	} else {
		mac_pt_on_timer(mac);
	}
}
