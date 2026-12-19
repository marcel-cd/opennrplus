// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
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

/* Band 1 as the sim radio has it (carriers 1657..1677): 11 channels. */
#define TEST_CHANNELS   11
#define TEST_CHANNEL(i) ((uint16_t)(1657U + 2U * (i)))

/* ---- World ------------------------------------------------------------------- */

/* Defaults with this seed (fading as given, 0 = off). */
void world_init(struct onrp_sim *w, uint64_t seed, uint8_t fading_db);
/* The MAC logs of every node on the console, with world time. */
void world_log(struct onrp_sim *w);
/* A node at (x, y) metres; asserts it fits. */
int node_at(struct onrp_sim *w, int32_t x_m, int32_t y_m);
/* A continuous background interferer at `dbm` on `carrier`. */
void interferer(struct onrp_sim *w, uint16_t carrier, int dbm);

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
/* The same for any port instance (a user of <onrp/phy/mux.h>). */
struct onrp_phy *raw_phy(struct onrp_phy *phy, struct rec *r);
int rec_count(const struct rec *r, enum onrp_phy_evt_type type);
/* The nth event of a type (0 = first), or NULL. */
const struct onrp_phy_evt *rec_nth(const struct rec *r, enum onrp_phy_evt_type type, int nth);
/* The OP_DONE of a handle, or NULL. */
const struct onrp_phy_evt *rec_done(const struct rec *r, uint32_t handle);

/* ---- MAC nodes: indications collected --------------------------------------------- */

#define IND_MAX 40
#define DATA_MAX 8

struct ind_log {
	int rx;              /* RX_PDU indications */
	struct onrp_mac_rx_pdu rx_pdu[IND_MAX]; /* the first ones (pdu pointer not kept) */
	int tx_done;         /* TX_DONE indications */
	int tx_ok;           /* ... with ONRP_PHY_OK */
	struct onrp_mac_tx_done tx[IND_MAX];
	int channel;         /* CHANNEL indications; the last one: */
	struct onrp_mac_channel_sel chan;
	int beacons;         /* BEACON indications */
	struct onrp_mac_beacon_rx beacon[IND_MAX];
	int sync;            /* SYNC indications */
	struct onrp_mac_sync syncs[IND_MAX];
	int locked, lost;
	uint64_t locked_at;  /* world time of the first LOCKED */
	/* ONRP_MAC_IND_ASSOC by event, and the last one of each */
	int assoc[4];
	struct onrp_mac_assoc_ind assoc_last[4];
	uint64_t assoc_at[4]; /* world time of the last one */
	/* ONRP_MAC_IND_DATA (the first DATA_MAX kept) and _DATA_TX */
	int data_rx;
	struct {
		uint32_t peer;
		uint16_t len;
		uint8_t sdu[32];
		uint64_t at;   /* world time */
	} data[DATA_MAX];
	int data_tx, data_ok;
	struct onrp_mac_data_tx dtx_last;
	uint64_t dtx_at;
	/* Called after each indication is logged (set after mac_attach()). */
	void (*hook)(struct ind_log *log, const struct onrp_mac_ind *ind);
	void *hook_user;
};

/* The tests' network app (airtime_app.c): Power Const ->
 * test_battery (every 250 frames, listened to every 4th), FT Mode ->
 * test_router (every 10), may route -> test_spare (default, always
 * listening), else and a pledge default. world_init() sets it. */
extern const struct onrp_airtime_profile test_battery, test_router, test_spare;
const struct onrp_airtime_profile *test_airtime_select(const struct onrp_airtime_who *who);
void test_airtime_app(void);

/* The defaults with radio.channel = TEST_CARRIER (no scan, no search);
 * test_fixed: MCS1, parts of 2 subslots, a door of 4 (the MAC tests'
 * numbers). */
struct onrp_mac_cfg cfg_on_carrier(void);
/* The same; test_fixed as the firmware's settings file:
 * MCS3, parts of 4 subslots, a door of 8. */
struct onrp_mac_cfg cfg_firmware(void);
/* The fixed settings the next mac_attach() gives a node (C2); a test
 * may change them in between. */
extern struct onrp_mac_fixed test_fixed;

/* The network's pre-shared MAC keys of the tests (S1, mode 1). */
extern const uint8_t test_cipher_key[16];
extern const uint8_t test_integrity_key[16];
/* mac_node() with the test keys set before the start. */
void mac_node_keyed(struct onrp_sim *w, int node, struct onrp_mac *mac, enum onrp_mac_role role,
		    uint32_t long_id, const struct onrp_mac_cfg *cfg, struct ind_log *log);

/* Run in 100 ms steps until the PT's link HPC is set up (its
 * first uplink after the association); asserts it happens in time. */
void until_link(struct onrp_sim *w, const struct onrp_mac *pt, uint32_t max_ms);

/* Memory for both roles of a MAC the test sets up itself, until the next
 * world_init() (onrp_mac_mem_set(); mac_attach() gives it). */
void test_mac_mem(struct onrp_mac *mac);

/* Attach a MAC to the node (indications into log), don't start it. */
void mac_attach(struct onrp_sim *w, int node, struct onrp_mac *mac, enum onrp_mac_role role,
		uint32_t long_id, const struct onrp_mac_cfg *cfg, struct ind_log *log);
/* ... and start it. */
void mac_node(struct onrp_sim *w, int node, struct onrp_mac *mac, enum onrp_mac_role role,
	      uint32_t long_id, const struct onrp_mac_cfg *cfg, struct ind_log *log);

#endif /* ONRP_TEST_SIM_SCENARIO_H_ */
