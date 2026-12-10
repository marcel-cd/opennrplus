// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * The simulator's state, so a scenario can allocate a world (static or
 * on the stack of a test). The fields are private: use <onrp/sim.h>.
 */

#ifndef ONRP_SIM_STATE_H_
#define ONRP_SIM_STATE_H_

#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>

#include <onrp/mac/core.h>
#include <onrp/phy.h>

#define ONRP_SIM_MAX_NODES 64   /* plan 4.5: meshes of up to 64 (was 16) */
#define SIM_MAX_OPS        16   /* scheduled operations per radio (a router: two MACs) */
#define SIM_MAX_TX         192  /* transmissions the medium remembers */
#define SIM_MAX_EVENTS     4096 /* pending events */
#define ONRP_SIM_MAX_STORES 4  /* stores with a read latency */
#define SIM_MAX_HOSTS      2    /* MAC instances per node: a router has two (4.5) */
#define SIM_PAYLOAD_MAX    700  /* largest transport block (MCS4, 4 slots) */
#define SIM_MAX_INTERF     16   /* background interferers */

struct onrp_sim;
struct sim_node;

typedef void (*onrp_sim_ind_cb_t)(struct onrp_sim *w, int node, const struct onrp_mac_ind *ind,
				  void *user);
typedef void (*onrp_sim_log_cb_t)(void *user, int node, const char *fmt, va_list ap);

/* What a watcher of the air sees (onrp_sim_air_watch()): a transmission
 * put on the medium, or the end of a reception at one node. World time. */
enum onrp_sim_air_kind {
	ONRP_SIM_AIR_TX,
	ONRP_SIM_AIR_RX,     /* decoded */
	ONRP_SIM_AIR_RX_ERR, /* locked on, the payload failed */
};
struct onrp_sim_air {
	uint8_t kind;      /* enum onrp_sim_air_kind */
	uint8_t node;      /* who sent / who received */
	uint8_t peer;      /* a reception: the sender */
	uint8_t plcf_type; /* ONRP_PHY_PLCF_TYPE_*: 1 a beacon, 2 unicast */
	uint16_t carrier;
	uint16_t len;      /* the transport block, octets */
	uint64_t start, end;
	int16_t rssi_q1;   /* a reception: its level, 0.5 dBm */
};
typedef void (*onrp_sim_air_cb_t)(void *user, const struct onrp_sim_air *a);

/* A node's wake-up (onrp_sim_wake_at()): what runs beside its MAC — an
 * app's timers, its hooks from a queue — at the time it asked for. */
typedef void (*onrp_sim_wake_cb_t)(void *user, int node);

/* How long a node's radio was on (onrp_sim_node_radio()): transmitting,
 * with its receiver on (reception windows, RSSI measurements), and how
 * often it came on after more than ONRP_SIM_WAKE_GAP_MS off. World ticks. */
#define ONRP_SIM_WAKE_GAP_MS 5U
struct onrp_sim_radio {
	uint64_t tx_ticks;
	uint64_t rx_ticks;
	uint32_t wakes;
};

/* A background interferer on one carrier (not a node): heard at every
 * node with the same level, on for `on` ticks of every `period` from
 * `phase` (period 0: always on). World time. */
struct onrp_sim_interferer {
	uint16_t carrier;
	int16_t power_q1;       /* received level, 0.5 dBm */
	uint32_t period;        /* ticks, 0 = continuous */
	uint32_t on;            /* ticks on per period */
	uint64_t phase;         /* start of an on-time */
};

struct onrp_sim_cfg {
	uint64_t seed;          /* all randomness (MAC random(), fading) */
	int16_t noise_dbm_q1;   /* noise floor, 0.5 dBm steps */
	int16_t capture_db_q1;  /* a reception survives an overlap only this much above it */
	int16_t pl0_db_q1;      /* path loss at 1 m */
	uint8_t pl_exp_x10;     /* path-loss exponent × 10 */
	uint8_t fading_db;      /* per packet and receiver: uniform ± this, 0 = off */
};

/* One event of the discrete-event queue. */
typedef void (*sim_fn_t)(struct onrp_sim *w, struct sim_node *n, uint32_t a, uint32_t b);

struct sim_evt {
	uint64_t t;
	uint64_t seq;   /* FIFO among equal times: the run is deterministic */
	sim_fn_t fn;
	struct sim_node *n;
	uint32_t a, b;
};

/* A transmission on the medium. */
struct sim_tx {
	uint32_t id;            /* unique, 0 = free slot */
	uint8_t node;
	uint16_t carrier;
	uint64_t start, end;    /* STF start, end of the packet */
	int16_t power_q1;       /* TX power, 0.5 dBm */
	uint8_t plcf_type;      /* ONRP_PHY_PLCF_TYPE_* */
	uint8_t plcf[ONRP_PHY_PLCF_MAX_LEN]; /* on-air octets (6.2.1) */
	uint16_t len;           /* the whole transport block (sim_medium.c) */
	bool corrupt;           /* its payload fails at every receiver (onrp_sim_payload_drop) */
	uint8_t data[SIM_PAYLOAD_MAX];
};

enum sim_op_kind { SIM_OP_FREE, SIM_OP_TX, SIM_OP_RX, SIM_OP_RSSI };

struct sim_op {
	uint8_t kind;           /* enum sim_op_kind */
	bool active;            /* started */
	bool closing;           /* RX: window over, finishing the reception */
	uint32_t gen;           /* matches the op's queued events */
	uint32_t handle;
	uint64_t start, end;    /* on air / window; TX with LBT: assessed before start */
	uint64_t lstart, lend;  /* the same in the node's clock, where the radio counts
				 * its lead and gap */
	uint16_t carrier;
	union {
		struct {
			struct onrp_phy_plcf plcf;
			uint32_t lbt_period;
			int8_t lbt_threshold_dbm;
			uint32_t harq_for;  /* HARQ response: id of the reception it answers */
			uint16_t len;
			uint8_t data[SIM_PAYLOAD_MAX];
		} tx;
		struct {
			uint8_t mode;       /* enum onrp_phy_rx_mode */
			uint16_t filter;
			bool any_network;   /* no Short Network ID filter (5.2c) */
		} rx;
		struct {
			uint32_t subslots;
			uint32_t done;      /* subslots reported */
			uint8_t per_report; /* subslots per RSSI event */
		} rssi;
	};
};

/* The reception a radio is locked on (one at a time). */
struct sim_rx_lock {
	bool active;
	uint8_t op;             /* the RX op */
	uint32_t op_gen;
	uint16_t tx;            /* medium slot */
	uint32_t tx_id;
};

/* A MAC instance hosted on a node: its environment and its timer. A
 * router runs two, its PT and its FT, on one radio (plan 4.5). */
struct sim_host {
	struct sim_node *node;
	uint8_t slot;
	struct onrp_mac *mac;
	struct onrp_mac_env env;
	bool timer_armed;
	uint64_t timer_at;      /* world time it expires */
	uint64_t timer_q[4];    /* times of the timer events queued (sim_env.c) */
	uint8_t timer_n;
	onrp_sim_ind_cb_t indicate;
	void *ind_user;
};

struct sim_node {
	struct onrp_sim *w;
	uint8_t ix;
	struct onrp_phy phy;    /* the sim backend instance, ctx = this node */
	int32_t x_mm, y_mm;
	/* Clock: local = clk_off + world × (1 + clk_ppb / 1e9) (sim_clock.c). */
	uint64_t clk_off;
	int32_t clk_ppb;
	/* Radio */
	bool inited;
	enum onrp_phy_power power;
	enum onrp_phy_profile profile;
	uint32_t network_id;
	uint16_t carrier;
	uint16_t short_id;
	struct onrp_phy_caps caps;
	onrp_phy_harq_responder_t harq_fn;
	void *harq_user;
	bool harq_grid_set;
	uint64_t harq_grid;
	uint8_t harq_delay;
	struct sim_op ops[SIM_MAX_OPS];
	uint32_t op_gen;
	struct sim_rx_lock lock;
	uint8_t drop_payloads;  /* the next n transmissions: payload fails (tests) */
	uint64_t deaf_t2;       /* senders (bits; 64 nodes) whose type 2 packets it misses (tests) */
	uint64_t deaf_t1;       /* senders (bits) whose type 1 packets — beacons — it misses (tests) */
	/* MAC instances hosted on this node (onrp_sim_mac_attach*()) */
	struct sim_host host[SIM_MAX_HOSTS];
	uint64_t rng;
	struct onrp_sim_radio radio; /* its on-time (sim_ops.c) */
	uint64_t radio_off_at;       /* its last operation ended */
};

struct onrp_sim_store;

/* A node's event thread held up (onrp_sim_node_stall(), sim_stall.c). */
#define SIM_STALL_MAX 32
struct sim_stall {
	uint8_t node;
	uint64_t until;         /* 0: none */
	uint8_t cap;            /* the backend's queue */
	bool keep_done;         /* OP_DONEs beyond it kept */
	uint8_t n, queued;
	uint32_t dropped, dropped_done;
	struct onrp_phy_evt ev[SIM_STALL_MAX];
};

struct onrp_sim {
	struct onrp_sim_cfg cfg;
	uint64_t now;
	uint64_t seq;
	uint64_t rng;
	struct sim_evt heap[SIM_MAX_EVENTS];
	uint16_t n_evt;
	struct sim_node node[ONRP_SIM_MAX_NODES];
	uint8_t n_nodes;
	struct sim_tx tx[SIM_MAX_TX];
	uint32_t tx_id;
	struct onrp_sim_interferer interf[SIM_MAX_INTERF];
	uint8_t n_interf;
	int16_t loss_q1[ONRP_SIM_MAX_NODES][ONRP_SIM_MAX_NODES];
	bool loss_set[ONRP_SIM_MAX_NODES][ONRP_SIM_MAX_NODES];
	uint32_t trace_hash;
	uint32_t trace_n;
	uint32_t overflows;     /* event queue or medium full (a scenario bug) */
	onrp_sim_log_cb_t log;
	void *log_user;
	onrp_sim_air_cb_t air; /* onrp_sim_air_watch(): looks on, changes nothing */
	void *air_user;
	onrp_sim_wake_cb_t wake; /* onrp_sim_wake_set() */
	void *wake_user;
	/* Update stores whose reads end after a latency (onrp_sim_store_latency()) */
	struct onrp_sim_store *store[ONRP_SIM_MAX_STORES];
	uint8_t n_store;
	struct sim_stall stall;
};

#endif /* ONRP_SIM_STATE_H_ */
