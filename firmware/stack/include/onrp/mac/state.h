// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ MAC core — the instance's state, so a caller can allocate it
 * (static, in a shell's struct). The fields are private: use
 * <onrp/mac/core.h>.
 */

#ifndef ONRP_MAC_STATE_H_
#define ONRP_MAC_STATE_H_

#include <stdbool.h>
#include <stdint.h>

#include <onrp/mac/airtime.h>
#include <onrp/mac/assoc.h>
#include <onrp/mac/config.h>
#include <onrp/mac/ie.h>
#include <onrp/mac/ind.h>
#include <onrp/mac/sec.h>
#include <onrp/mac/state_data.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ONRP_MAC_CHAN_MAX   16U /* candidate channels (band 1: 11) */
#define ONRP_MAC_CAND_MAX   8U  /* FTs a PT remembers per search pass */
#define ONRP_MAC_NONCES     3U  /* Beacon Nonces the FT accepts (impl., doc/stack/mac.md) */
/* ONRP_MAC_TB_MAX: <onrp/mac/state_data.h>. */
/* Largest association-signalling PDU before padding, MIC included (ours:
 * 47 / 54 octets). The slot planning counts with it; 77 keeps its block
 * within ONRP_MAC_TB_MAX at every MCS 0..4 (at MCS3, 78 octets take 3
 * subslots = 141 octets). */
#define ONRP_MAC_PDU_MAX    77U
#define ONRP_MAC_FT_TX_SLOTS 2U /* unicast PDUs (responses, releases) with the PHY at once */

struct onrp_mac_env;

/* One channel of a background scan (TS 103 636-4 5.1.2). */
struct onrp_mac_chan {
	uint16_t carrier;
	uint8_t free, possible, busy; /* subslots of the measured frame */
	int8_t max_dbm;               /* strongest RSSI-1 seen */
	bool done;                    /* measured */
};

/* An FT a PT heard (5.1.4). */
struct onrp_mac_ft_seen {
	uint32_t network_id;  /* 24 MSB from its Beacon header, 8 LSB from the PLCF (4.2.3.1) */
	uint32_t long_id;
	uint16_t short_id;
	uint16_t carrier;     /* where its Cluster Beacons are */
	int16_t rssi_2;       /* last beacon, 0.5 dBm */
	uint8_t mcs;          /* its beacon's PLCF MCS: ours until associated (4.10) */
	uint16_t route_cost;  /* ONRP_MAC_ROUTE_COST_NONE: no Route Info IE */
	uint8_t min_quality;  /* code, from its Cluster Beacon (else ours) */
	uint8_t cb_period;    /* code */
	bool has_cb;          /* cb_stf / sfn valid */
	uint64_t cb_stf;
	uint8_t sfn;
	bool has_next;        /* next_cb from a Network Beacon */
	uint64_t next_cb;
	uint32_t next_age;    /* frames from that Network Beacon to next_cb */
	/* For the association (5.3.3, 5.8.4): its last RACH IE, Beacon
	 * Nonce and HARQ feedback delay. */
	bool has_rach, has_nonce;
	struct onrp_mac_rach rach;
	uint32_t nonce;
	uint8_t harq_delay;
	bool joining;         /* its last beacon announced joining (4.9) */
};

/* An allocation (R1) in frame numbers: occurrences at first + j × repeat
 * (FT: its frame numbers; PT: its frame count, pt.base_frame). A block
 * of the grid of its part length (fmap.c, plan 4.6). */
struct onrp_mac_alloc {
	bool valid;
	uint8_t block;
	uint8_t part;          /* UL / DL part, subslots */
	uint8_t repeat;
	uint8_t listen_every;
	uint32_t first;
};

/* An FT's child (5.8.5): identities, allocation, link security (S1). */
struct onrp_mac_child {
	bool used;
	bool release_pending;   /* Association Release waits for a DL occurrence */
	uint8_t release_cause;
	bool power_const;       /* its Association Request (6.4.2.4) */
	bool ft_mode;
	/* Its airtime policy and the link it gave (plan 4.7); always_listen:
	 * its DL goes at once (ft_ra.c). */
	const struct onrp_airtime_policy *pol;
	struct onrp_airtime_link lk;
	uint8_t sec;            /* enum onrp_mac_link_sec */
	uint16_t short_id;
	uint32_t long_id;
	struct onrp_mac_alloc alloc;
	uint32_t release_frame; /* the occurrence the release goes in */
	uint64_t last_seen;
	uint64_t since;         /* associated with this security state (join.pledge_time_s) */
	int16_t rssi_2, snr;
	struct onrp_sec_tx_ctr tx; /* FT -> child: SN and HPC of this link */
	uint32_t req_hpc;       /* the request accepted last: a replay of it is dropped */
	uint16_t req_psn;
	struct onrp_mac_child_data d; /* data on the allocation (4.2f) */
};

/* A unicast PDU the FT handed to the PHY (RA response, release). */
struct onrp_mac_ft_tx {
	bool busy;
	uint8_t kind;           /* assoc_priv.h, MAC_UTX_* */
	uint32_t seq;
	uint32_t frame;
	uint8_t block;
	uint64_t span;          /* its subslots and the radio's gap after them */
	uint32_t peer;          /* Long RD ID of the receiver */
	uint16_t len;
	uint8_t buf[ONRP_MAC_TB_MAX];
};

struct onrp_mac_ft_state {
	uint16_t carrier;     /* cluster channel */
	uint64_t frame0;      /* start of frame 0 */
	uint32_t next_cb;     /* frame of the next Cluster Beacon (promised, 6.4.2.3) */
	uint32_t next_nb;     /* frame of the next Network Beacon */
	uint32_t seq;         /* beacons scheduled */
	bool tx_busy;         /* buf is with the PHY until OP_DONE */
	uint8_t tx_kind;
	uint32_t tx_frame;
	uint8_t buf[ONRP_MAC_TB_MAX];
	/* Scan */
	struct onrp_mac_chan chan[ONRP_MAC_CHAN_MAX];
	uint8_t n_chan;
	uint8_t scan_ix;      /* channel being measured */
	uint8_t scan_retry;
	bool rescan;          /* a re-scan while beaconing */
	bool scanned;         /* channel from a scan (else radio.channel) */
	uint32_t scan_seq;
	uint64_t scan_valid_until; /* scanStatusValid expiry */
	/* Beacon content */
	uint32_t nonce[ONRP_MAC_NONCES]; /* the last Beacon Nonces, newest first */
	uint32_t route_sink;
	uint8_t route_cost;
	/* Frame map, door, last-minute scan, children (4.2e) */
	struct onrp_mac_fmap_info fm;
	uint32_t next_door;   /* frame of the next door RX */
	uint32_t next_lms;    /* frame of the next last-minute scan */
	uint32_t lms_frame;   /* frame being measured (UINT32_MAX: before frame 0) */
	bool lms_busy_op;     /* the RSSI measurement is with the PHY */
	uint64_t lms_at;      /* when the last measurement ended */
	uint64_t lms_possible; /* bit s: subslot s "possible" */
	uint32_t door_seq, lms_seq, utx_seq;
	struct onrp_mac_ft_tx utx[ONRP_MAC_FT_TX_SLOTS];
	struct onrp_mac_child child[ONRP_MAC_CHILD_MAX];
	struct onrp_sec_tx_ctr anon_tx; /* rejects: no link yet */
	/* Data (4.2f): DL SDUs of all children, the last T2 measured */
	struct onrp_mac_sdu_q dlq[ONRP_MAC_DL_QUEUE];
	bool t2_valid;
	int32_t t2_last;
};

/* PT: random access (5.3) towards its FT. */
struct onrp_mac_pt_ra {
	/* From the FT's latest beacons (5.3.3) */
	bool rach_ok;
	struct onrp_mac_rach rach;
	uint32_t rach_frame;  /* our frame count of that Cluster Beacon */
	uint8_t rach_sfn;
	uint8_t ft_delay;     /* its HARQ feedback delay (RD capability short IE) */
	bool has_nonce;
	uint32_t nonce;       /* Beacon Nonce of its latest beacon (Access Token) */
	/* Backoff and the transmission */
	uint16_t cw;          /* CW_CURRENT */
	bool cw_set;
	uint16_t backoff;     /* start positions still to count */
	bool need_plan;       /* a start position is to be chosen */
	uint8_t job;          /* assoc_priv.h, MAC_RA_* (0 = none) */
	uint32_t cur_frame;   /* backoff cursor: door occurrence (frame count) ... */
	uint16_t cur_pos;     /* ... and start position */
	uint32_t tx_frame;
	uint64_t tx_time;     /* planned start position */
	uint64_t wake;        /* when to hand it to the PHY; 0 = not planned */
	bool on_air;          /* TX with the PHY */
	bool rx_open;         /* response window with the PHY */
	uint32_t tx_seq, rx_seq;
	bool fail_running;    /* dectRachResourceFailure (7.3: 10 s) */
	uint64_t fail_at;
	uint8_t pdu[ONRP_MAC_TB_MAX];
	uint16_t len;
	uint8_t subslots;
	uint32_t req_hpc;     /* HPC of the request: the Association Nonce expected back */
	uint32_t pdu_nonce;   /* the Beacon Nonce the request carries */
};

/* PT: its association (5.8). */
struct onrp_mac_pt_assoc {
	uint8_t state;        /* enum onrp_mac_assoc_state */
	bool was_assoc;       /* setup cause "re-association after error" */
	uint64_t hold_until;  /* no request to hold_ft before (rejectTime) */
	uint32_t hold_ft;
	struct onrp_sec_tx_ctr tx; /* PT -> FT: SN and HPC of this link (S1) */
	bool tx_ready;
	uint32_t tx_peer;
	struct onrp_mac_alloc alloc;
	uint8_t ul_start, dl_start, len, first_sfn;
	uint32_t rx_hpc;      /* the FT's (HPC, SN) of the response: later PDUs must be newer */
	uint16_t rx_sn;
};

struct onrp_mac_pt_state {
	uint16_t chan[ONRP_MAC_CHAN_MAX]; /* channels to search */
	uint8_t n_chan;
	uint8_t ch_ix;
	uint32_t passes;      /* search passes without a usable FT */
	struct onrp_mac_ft_seen cand[ONRP_MAC_CAND_MAX];
	uint8_t n_cand;
	struct onrp_mac_ft_seen ft;  /* the FT we follow */
	/* Grid: base = start of a frame of the FT's grid in our time. */
	uint64_t base;
	uint32_t age;         /* frames between base and what it was predicted from */
	bool locked;          /* base is a measured Cluster Beacon STF */
	uint8_t base_sfn;
	uint32_t period;      /* frames between its Cluster Beacons */
	int32_t drift_ppb;
	bool drift_valid;
	uint32_t n_next;      /* frames from base to the next expected beacon */
	uint64_t expect;      /* its predicted STF */
	bool got;             /* the current window caught it */
	uint8_t missed;
	uint32_t rx_seq;      /* RX windows opened */
	uint32_t base_frame;  /* frames from the first lock to base */
	uint32_t cb_frame;    /* frame count of the last Cluster Beacon received */
	uint64_t t_cb;        /* wake for the next Cluster Beacon window (or a retry); 0 = none */
	bool cb_open;         /* a search or Cluster Beacon window is with the PHY */
	struct onrp_mac_pt_ra ra;
	struct onrp_mac_pt_assoc as;
	struct onrp_mac_pt_data d; /* data on the allocation (4.2f) */
	/* Its link as the FT gave it (plan 4.7; pt_resp.c). */
	struct onrp_airtime_link lk;
};

/* PT, a pledge: the networks it searches (onrp_mac_pledge_search_set(),
 * plan 5.2c). */
#define ONRP_MAC_PLEDGE_EXCLUDE_MAX 4U
struct onrp_mac_pledge_search {
	bool any;               /* every network that announces joining */
	uint8_t n_exclude;
	uint32_t exclude[ONRP_MAC_PLEDGE_EXCLUDE_MAX]; /* Network IDs skipped */
};

/* One MAC instance. Allocated by the caller; the fields are private. */
struct onrp_mac {
	const struct onrp_mac_env *env;
	struct onrp_mac_cfg cfg;
	struct onrp_mac_params par;
	uint8_t role;          /* enum onrp_mac_role */
	uint8_t state;         /* enum onrp_mac_state */
	uint32_t long_id;      /* own Long RD ID (TS 103 636-4 4.2.3.2) */
	bool running;
	uint8_t gen;           /* bumped by start / stop, part of every handle */
	struct onrp_mac_stats stats;
	/* MAC security mode 1 key pairs (S1), two by Key Index (cl. 6.4.3.1,
	 * K2): keys[key_seal] seals, the other only opens (src/mac/core/keys.c). */
	struct {
		struct onrp_sec_keys k;
		uint8_t index;      /* Key Index 0..3 */
	} keys[2];
	uint8_t key_seal;
	bool assoc_off;        /* PT: do not associate (onrp_mac_pt_assoc_set()) */
	bool power_const;      /* PT: Power Const (onrp_mac_power_constrained_set(), 6.4.2.4) */
	bool pledge;           /* PT: joins without MAC security (onrp_mac_pledge_set()) */
	uint64_t join_until;   /* FT: joining open until then, 0 closed, UINT64_MAX until
				* closed (onrp_mac_join_open(), 4.9) */
	struct onrp_mac_pledge_search pledge_search; /* PT (5.2c) */
	uint32_t data_seq;     /* handles of onrp_mac_data_send() */
	struct onrp_mac_ft_state ft;
	struct onrp_mac_pt_state pt;
};

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_STATE_H_ */
