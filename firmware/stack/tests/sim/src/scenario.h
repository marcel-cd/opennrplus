// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * Shared helpers of the simulator tests: building worlds, recording the
 * events of raw radios, collecting MAC indications.
 */

#ifndef ONRP_TEST_SIM_SCENARIO_H_
#define ONRP_TEST_SIM_SCENARIO_H_

#include <stdint.h>

#include <onrp/mac/core.h>
#include <onrp/phy.h>
#include <onrp/sim.h>

#define TEST_NETWORK_ID 0x00DECE01U
#define TEST_CARRIER    1677U

#define MS(ms) ONRP_PHY_MS_TO_TICKS(ms)
#define M(m)   ((int32_t)(m) * 1000) /* metres -> position units (mm) */

/* ---- World ------------------------------------------------------------------- */

/* Defaults with this seed (fading as given, 0 = off). */
void world_init(struct onrp_sim *w, uint64_t seed, uint8_t fading_db);
/* A node at (x, y) metres; asserts it fits. */
int node_at(struct onrp_sim *w, int32_t x_m, int32_t y_m);

static inline struct onrp_phy_cfg test_phy_cfg(void)
{
	return (struct onrp_phy_cfg){
		.network_id = TEST_NETWORK_ID,
		.carrier = TEST_CARRIER,
		.profile = ONRP_PHY_PROFILE_IMMEDIATE,
	};
}

/* ---- Raw radios: every event recorded ------------------------------------------- */

#define REC_MAX 48

struct rec {
	int n;
	uint32_t overflow;
	struct onrp_phy_evt ev[REC_MAX];
};

/* onrp_phy_init() the node's radio with the recorder as callback. */
struct onrp_phy *raw_radio(struct onrp_sim *w, int node, struct rec *r);
int rec_count(const struct rec *r, enum onrp_phy_evt_type type);
/* The nth event of a type (0 = first), or NULL. */
const struct onrp_phy_evt *rec_nth(const struct rec *r, enum onrp_phy_evt_type type, int nth);
/* The OP_DONE of a handle, or NULL. */
const struct onrp_phy_evt *rec_done(const struct rec *r, uint32_t handle);

/* ---- MAC nodes: indications collected --------------------------------------------- */

#define IND_MAX 16

struct ind_log {
	int rx;              /* RX_PDU indications */
	int tx_done;         /* TX_DONE indications */
	int tx_ok;           /* ... with ONRP_PHY_OK */
	struct onrp_mac_rx_pdu rx_pdu[IND_MAX]; /* the first ones (pdu pointer not kept) */
};

/* Attach a MAC to the node (indications into log) and start it. */
void mac_node(struct onrp_sim *w, int node, struct onrp_mac *mac, enum onrp_mac_role role,
	      uint32_t long_id, const struct onrp_mac_cfg *cfg, struct ind_log *log);

#endif /* ONRP_TEST_SIM_SCENARIO_H_ */
