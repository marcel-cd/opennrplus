// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* Shared helpers of the simulator tests (scenario.h). */

#include <string.h>

#include <zephyr/ztest.h>

#include "scenario.h"

static void console_log(void *user, int node, const char *fmt, va_list ap)
{
	const struct onrp_sim *w = user;

	printk("[%u ms] n%d: ", (unsigned int)(onrp_sim_now(w) / ONRP_PHY_TICKS_PER_MS), node);
	vprintk(fmt, ap);
	printk("\n");
}

void world_log(struct onrp_sim *w)
{
	onrp_sim_log_set(w, console_log, w);
}

/* The role memory of the MACs a test sets up itself (onrp_mac_mem_set()):
 * each instance its own, both roles, until the next world_init(). */
#define MEM_MAX 16U
static struct {
	const struct onrp_mac *mac;
	struct onrp_mac_ft_state ft;
	struct onrp_mac_pt_state pt;
} mem[MEM_MAX];

void test_mac_mem(struct onrp_mac *mac)
{
	size_t i = 0;

	while (i < MEM_MAX && mem[i].mac != NULL && mem[i].mac != mac) {
		i++;
	}
	zassert_true(i < MEM_MAX, "more than %u MACs in one test", MEM_MAX);
	mem[i].mac = mac;
	onrp_mac_mem_set(mac, &mem[i].ft, &mem[i].pt);
}

void world_init(struct onrp_sim *w, uint64_t seed, uint8_t fading_db)
{
	struct onrp_sim_cfg c;

	for (size_t i = 0; i < MEM_MAX; i++) {
		mem[i].mac = NULL;
	}

	onrp_sim_cfg_defaults(&c);
	c.seed = seed;
	c.fading_db = fading_db;
	onrp_sim_init(w, &c);
	onrp_airtime_profiles_reset(); /* each scenario its app's profiles */
	test_airtime_app();
}

int node_at(struct onrp_sim *w, int32_t x_m, int32_t y_m)
{
	const struct onrp_sim_node_cfg nc = {.x_mm = M(x_m), .y_mm = M(y_m)};
	int n = onrp_sim_node_add(w, &nc);

	zassert_true(n >= 0, "node table full");
	return n;
}

void interferer(struct onrp_sim *w, uint16_t carrier, int dbm)
{
	const struct onrp_sim_interferer i = {.carrier = carrier, .power_q1 = (int16_t)(2 * dbm)};

	zassert_true(onrp_sim_interferer_add(w, &i) >= 0, "interferer table full");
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

struct onrp_phy *raw_phy(struct onrp_phy *phy, struct rec *r)
{
	const struct onrp_phy_cfg cfg = test_phy_cfg();

	memset(r, 0, sizeof(*r));
	zassert_not_null(phy);
	zassert_ok(onrp_phy_init(phy, &cfg, rec_cb, r));
	return phy;
}

struct onrp_phy *raw_radio(struct onrp_sim *w, int node, struct rec *r)
{
	return raw_phy(onrp_sim_phy(w, node), r);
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

	ARG_UNUSED(node);
	switch (ind->type) {
	case ONRP_MAC_IND_RX_PDU:
		if (log->rx < IND_MAX) {
			log->rx_pdu[log->rx] = ind->rx;
			log->rx_pdu[log->rx].pdu = NULL;
		}
		log->rx++;
		break;
	case ONRP_MAC_IND_TX_DONE:
		if (log->tx_done < IND_MAX) {
			log->tx[log->tx_done] = ind->tx;
		}
		log->tx_done++;
		log->tx_ok += ind->tx.result == ONRP_PHY_OK;
		break;
	case ONRP_MAC_IND_CHANNEL:
		log->channel++;
		log->chan = ind->channel;
		break;
	case ONRP_MAC_IND_BEACON:
		if (log->beacons < IND_MAX) {
			log->beacon[log->beacons] = ind->beacon;
		}
		log->beacons++;
		break;
	case ONRP_MAC_IND_SYNC:
		if (log->sync < IND_MAX) {
			log->syncs[log->sync] = ind->sync;
		}
		log->sync++;
		if (ind->sync.event == ONRP_MAC_SYNC_LOCKED && log->locked++ == 0) {
			log->locked_at = onrp_sim_now(w);
		}
		log->lost += ind->sync.event == ONRP_MAC_SYNC_LOST;
		break;
	case ONRP_MAC_IND_DATA:
		if (log->data_rx < DATA_MAX) {
			log->data[log->data_rx].peer = ind->data.peer_long_id;
			log->data[log->data_rx].len = ind->data.len;
			log->data[log->data_rx].at = onrp_sim_now(w);
			memcpy(log->data[log->data_rx].sdu, ind->data.sdu,
			       MIN(ind->data.len, sizeof(log->data[0].sdu)));
		}
		log->data_rx++;
		break;
	case ONRP_MAC_IND_DATA_TX:
		log->data_tx++;
		log->data_ok += ind->data_tx.delivered;
		log->dtx_last = ind->data_tx;
		log->dtx_at = onrp_sim_now(w);
		break;
	case ONRP_MAC_IND_ASSOC:
		if (ind->assoc.event < 4) {
			log->assoc[ind->assoc.event]++;
			log->assoc_last[ind->assoc.event] = ind->assoc;
			log->assoc_at[ind->assoc.event] = onrp_sim_now(w);
		}
		break;
	default:
		break;
	}
	if (log->hook != NULL) {
		log->hook(log, ind);
	}
}

void until_link(struct onrp_sim *w, const struct onrp_mac *pt, uint32_t max_ms)
{
	struct onrp_mac_status st;

	for (uint32_t t = 0; t < max_ms; t += 100) {
		onrp_sim_run_for(w, MS(100));
		zassert_ok(onrp_mac_status_get(pt, &st));
		if (st.data.link) {
			return;
		}
	}
	zassert_unreachable("no link HPC within %u ms", max_ms);
}

struct onrp_mac_cfg cfg_on_carrier(void)
{
	struct onrp_mac_cfg c;

	onrp_mac_cfg_defaults(&c);
	c.radio.channel = TEST_CARRIER;
	/* The octets, sizes and times the MAC tests check are MCS1's with
	 * parts of 2 subslots and a door of 4; the firmware's (cfg_firmware())
	 * run in test_net_data.c and test_airtime.c. */
	test_fixed = (struct onrp_mac_fixed){.mcs = 1, .part_len = 2, .door = 4, .security = 1};
	return c;
}

struct onrp_mac_cfg cfg_firmware(void)
{
	struct onrp_mac_cfg c;

	onrp_mac_cfg_defaults(&c);
	c.radio.channel = TEST_CARRIER;
	test_fixed = (struct onrp_mac_fixed){.mcs = 3, .part_len = 4, .door = 8, .security = 1};
	return c;
}

struct onrp_mac_fixed test_fixed = {.mcs = 1, .part_len = 2, .door = 4, .security = 1};

void mac_attach(struct onrp_sim *w, int node, struct onrp_mac *mac, enum onrp_mac_role role,
		uint32_t long_id, const struct onrp_mac_cfg *cfg, struct ind_log *log)
{
	const struct onrp_sim_mac_cfg mc = {
		.role = role,
		.long_id = long_id,
		.mac_cfg = cfg,
		.fixed = test_fixed,
		.phy = test_phy_cfg(),
		.indicate = ind_cb,
		.user = log,
	};

	memset(log, 0, sizeof(*log));
	test_mac_mem(mac);
	zassert_ok(onrp_sim_mac_attach(w, node, mac, &mc));
}

void mac_node(struct onrp_sim *w, int node, struct onrp_mac *mac, enum onrp_mac_role role,
	      uint32_t long_id, const struct onrp_mac_cfg *cfg, struct ind_log *log)
{
	mac_attach(w, node, mac, role, long_id, cfg, log);
	zassert_ok(onrp_mac_start(mac));
}

const uint8_t test_cipher_key[16] = {0x00, 0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77,
				     0x88, 0x99, 0xAA, 0xBB, 0xCC, 0xDD, 0xEE, 0xFF};
const uint8_t test_integrity_key[16] = {0x0F, 0x0E, 0x0D, 0x0C, 0x0B, 0x0A, 0x09, 0x08,
					0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01, 0x00};

void mac_node_keyed(struct onrp_sim *w, int node, struct onrp_mac *mac, enum onrp_mac_role role,
		    uint32_t long_id, const struct onrp_mac_cfg *cfg, struct ind_log *log)
{
	mac_attach(w, node, mac, role, long_id, cfg, log);
	zassert_ok(onrp_mac_keys_set(mac, test_cipher_key, test_integrity_key));
	zassert_ok(onrp_mac_start(mac));
}
