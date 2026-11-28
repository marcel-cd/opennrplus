// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* Shared helpers of the simulator tests (scenario.h). */

#include <string.h>

#include <zephyr/ztest.h>

#include "scenario.h"

void world_init(struct onrp_sim *w, uint64_t seed, uint8_t fading_db)
{
	struct onrp_sim_cfg c;

	onrp_sim_cfg_defaults(&c);
	c.seed = seed;
	c.fading_db = fading_db;
	onrp_sim_init(w, &c);
}

int node_at(struct onrp_sim *w, int32_t x_m, int32_t y_m)
{
	const struct onrp_sim_node_cfg nc = {.x_mm = M(x_m), .y_mm = M(y_m)};
	int n = onrp_sim_node_add(w, &nc);

	zassert_true(n >= 0, "node table full");
	return n;
}

/* ---- Raw radios ------------------------------------------------------------------- */

static void rec_cb(struct onrp_phy *phy, const struct onrp_phy_evt *evt, void *user)
{
	struct rec *r = user;

	ARG_UNUSED(phy);
	if (r->n >= REC_MAX) {
		r->overflow++;
		return;
	}
	r->ev[r->n++] = *evt;
}

struct onrp_phy *raw_radio(struct onrp_sim *w, int node, struct rec *r)
{
	struct onrp_phy *phy = onrp_sim_phy(w, node);
	const struct onrp_phy_cfg cfg = test_phy_cfg();

	memset(r, 0, sizeof(*r));
	zassert_not_null(phy);
	zassert_ok(onrp_phy_init(phy, &cfg, rec_cb, r));
	return phy;
}

int rec_count(const struct rec *r, enum onrp_phy_evt_type type)
{
	int c = 0;

	for (int i = 0; i < r->n; i++) {
		c += r->ev[i].type == type;
	}
	return c;
}

const struct onrp_phy_evt *rec_nth(const struct rec *r, enum onrp_phy_evt_type type, int nth)
{
	for (int i = 0; i < r->n; i++) {
		if (r->ev[i].type == type && nth-- == 0) {
			return &r->ev[i];
		}
	}
	return NULL;
}

const struct onrp_phy_evt *rec_done(const struct rec *r, uint32_t handle)
{
	for (int i = 0; i < r->n; i++) {
		if (r->ev[i].type == ONRP_PHY_EVT_OP_DONE && r->ev[i].handle == handle) {
			return &r->ev[i];
		}
	}
	return NULL;
}

/* ---- MAC nodes -------------------------------------------------------------------- */

static void ind_cb(struct onrp_sim *w, int node, const struct onrp_mac_ind *ind, void *user)
{
	struct ind_log *log = user;

	ARG_UNUSED(w);
	ARG_UNUSED(node);
	if (ind->type == ONRP_MAC_IND_RX_PDU) {
		if (log->rx < IND_MAX) {
			log->rx_pdu[log->rx] = ind->rx;
			log->rx_pdu[log->rx].pdu = NULL;
		}
		log->rx++;
	} else if (ind->type == ONRP_MAC_IND_TX_DONE) {
		log->tx_done++;
		log->tx_ok += ind->tx.result == ONRP_PHY_OK;
	}
}

void mac_node(struct onrp_sim *w, int node, struct onrp_mac *mac, enum onrp_mac_role role,
	      uint32_t long_id, const struct onrp_mac_cfg *cfg, struct ind_log *log)
{
	const struct onrp_sim_mac_cfg mc = {
		.role = role,
		.long_id = long_id,
		.mac_cfg = cfg,
		.phy = test_phy_cfg(),
		.indicate = ind_cb,
		.user = log,
	};

	memset(log, 0, sizeof(*log));
	zassert_ok(onrp_sim_mac_attach(w, node, mac, &mc));
	zassert_ok(onrp_mac_start(mac));
}
