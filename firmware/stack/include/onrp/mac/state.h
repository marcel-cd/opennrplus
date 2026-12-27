// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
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
#include <onrp/mac/state_win.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ONRP_MAC_CHAN_MAX   16U /* candidate channels (band 1: 11) */
#define ONRP_MAC_CAND_MAX   8U  /* FTs a PT remembers per search pass */
#define ONRP_MAC_BACKUPS    2U  /* ... and keeps with its choice */
#define ONRP_MAC_NONCES     3U  /* Beacon Nonces the FT accepts (impl., doc/stack/mac.org) */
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
	uint8_t mcs;          /* its beacon's PLCF MCS: ours until associated (C2) */
	uint16_t route_cost;  /* ONRP_MAC_ROUTE_COST_NONE: no Route Info IE */
	uint32_t route_sink;  /* its Route Info IE's sink */
	uint8_t app_seq;      /* its CDC's number, from its unicast answers (CDD) */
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
	bool joining;         /* its last beacon announced joining (J1) */
	bool full;            /* its last Cluster Beacon's Load Info: no room (A1) */
};

/* An allocation (R1) in frame numbers: occurrences at first + j × repeat
 * (FT: its frame numbers; PT: its frame count, pt.base_frame). A block
 * of the grid of its part length (fmap.c). */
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
	uint8_t mcs_max;        /* the highest MCS of its link: its own, the network's */
	/* Its airtime profile and the link it gave; always_listen:
	 * its DL goes at once (ft_ra.c). */
	const struct onrp_airtime_profile *pol;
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
	/* Routing (E1): it said it may route (RD Capability: both
	 * modes); its appointment (enum onrp_mac_route) and since when; its
	 * UL link's cost × 8 as measured here (A1, mesh_cost.c). */
	bool can_route;
	bool route_lapsed;      /* asked, did not take it up: the others first (ft_route.c) */
	uint8_t route;
	uint64_t route_at;
	uint16_t link_q;
	uint16_t cell;          /* a router child: its cell's channel (its FT Mode request) */
	/* It passed on "route for me" (ft_route.c): when, the asker,
	 * the RSSI it heard it with, whether it came plain (a pledge); the
	 * asker it was made a router for (0: by the edge rule). */
	uint32_t route_for;
	/* A move of its slot (ft_move.c): the old one, served too until
	 * it is heard in the new one; as a router its beacon frames (its
	 * request's Time to next), which a new one keeps out of. */
	bool moving;
	struct onrp_mac_alloc old;
	uint32_t cb_phase;
	uint16_t cb_period;
	uint8_t cb_n;
	uint64_t ask_at;
	uint32_t ask_for;
	int8_t ask_rssi;
	bool ask_plain;
	uint8_t win;            /* enum onrp_mac_win_child: its part in the window */
	bool win_own;           /* named when the FT opened its own window */
	/* Its transfer slot: enum onrp_mac_xfer_child, the slot
	 * (Repetition 1), bumped when it changes (a TB for an older one
	 * counts for nothing). */
	uint8_t xfer;
	uint8_t xgen;
	struct onrp_mac_alloc xa;
	struct onrp_mac_child_data d; /* data on the allocation */
};

/* A child's routing (E1): asked to route (the route IE goes in every
 * answer) until its Association Request says FT Mode; a router; asked
 * to stop (the IE says no longer) until it says PT only. */
enum onrp_mac_route {
	ONRP_MAC_ROUTE_NONE = 0,
	ONRP_MAC_ROUTE_ASKED,
	ONRP_MAC_ROUTE_ROUTER,
	ONRP_MAC_ROUTE_ENDING,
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

/* FT: where its frames are — frame n starts at
 * t + (n - frame) × frame length × (1 + ppb / 1e9). A gateway's own grid
 * (frame 0, rate 0); a router's, its PT's parent grid. */
struct onrp_mac_ft_anchor {
	uint32_t frame;
	uint64_t t;
	int32_t ppb;
};

/* FT of a router: a time its PT uses, kept free in the cell's frames
 * (rule T3): subslots [lo, hi) of the frames first + j × repeat — lo < 0
 * reaches into the frame before, hi > 48 into the frame after. */
struct onrp_mac_ft_resv {
	bool valid;
	int8_t lo, hi;
	uint32_t repeat;
	uint32_t first;       /* 0 .. repeat - 1 */
};
/* The slot with the parent, the parent's Cluster Beacon, the parent's
 * broadcast window while its PT listens there, its PT's
 * transfer slot while it has one. */
#define ONRP_MAC_FT_RESV 4U

/* FT of a router: time its PT claimed (rule T3 a), [t0, t1). */
struct onrp_mac_ft_claim {
	uint64_t t0, t1;
};

struct onrp_mac_ft_state {
	uint16_t carrier;     /* cluster channel */
	uint64_t frame0;      /* start of frame 0 */
	struct onrp_mac_ft_anchor anc;
	/* A router's FT (onrp_mac_ft_follow()): its frame n starts delta
	 * ticks after its PT's frame n + off (rule N1: |delta| < half a
	 * frame); the PT's slot reserved; waiting for the PT's slot before
	 * its first beacon. */
	const struct onrp_mac *follow;
	uint32_t parent;      /* ... the parent its plan was made for */
	uint32_t off;
	int32_t delta;
	struct onrp_mac_ft_resv resv[ONRP_MAC_FT_RESV];
	bool wait;
	uint32_t door_phase;  /* door frames: f % rach.every_frames == door_phase */
	uint64_t route_next;  /* the next look for a child to make a router (E1) */
	bool by_need;         /* a router child gave its role back: routers on need only */
	uint32_t next_cb;     /* frame of the next Cluster Beacon (promised, 6.4.2.3) */
	uint32_t next_nb;     /* frame of the next Network Beacon */
	uint32_t seq;         /* beacons scheduled */
	bool tx_busy;         /* buf is with the PHY until OP_DONE */
	uint8_t tx_kind;
	uint32_t tx_frame;
	uint8_t buf[ONRP_MAC_TB_MAX];
	/* Its Network Beacon on beacon.network_channel too (ft_nbc.c) */
	bool nbc_busy;        /* nbc_buf is with the PHY until OP_DONE */
	uint32_t nbc_frame;   /* ... sent in this frame, from this subslot */
	uint8_t nbc_ss;
	uint8_t nbc_buf[ONRP_MAC_TB_MAX];
	/* Scan */
	struct onrp_mac_chan chan[ONRP_MAC_CHAN_MAX];
	uint8_t n_chan;
	uint8_t scan_ix;      /* channel being measured */
	uint8_t scan_retry;
	uint16_t scan_left;   /* frames of it still to measure */
	/* A router's first scan listens on the network's beacon channel
	 * first (ft_scan_run.c): frames of it still to listen, and the
	 * channels the parents heard there announce as theirs. */
	uint16_t listen_left;
	uint16_t near[ONRP_MAC_CHAN_MAX];
	uint8_t n_near;
	uint16_t scan_run;    /* ... in the measurement with the radio, */
	uint32_t scan_frame;  /* ... from this frame (a re-scan or a router's, T3) */
	int8_t scan_max[ONRP_PHY_SUBSLOTS_PER_FRAME]; /* its subslots' highest RSSI-1 */
	bool rescan;          /* a re-scan while beaconing */
	/* No whole frame to measure in (ft_scan.c): a router's first scan
	 * waits for its timer; and when it, or the next re-scan, is due; how
	 * often the first scan waited so (MAC_SCAN_TRIES: then no more). */
	bool scan_wait;
	uint64_t scan_again;
	uint8_t scan_tries;
	bool scanned;         /* channel from a scan (else radio.channel) */
	uint32_t scan_seq;
	uint64_t scan_valid_until; /* scanStatusValid expiry */
	/* A channel change (rule F1, ft_chmove.c): announced, then every
	 * operation from frame mv_frame on is on mv_carrier. */
	bool mv_on;
	bool mv_want;         /* the re-scan running chooses the channel to move to */
	uint16_t mv_carrier;
	uint32_t mv_frame;
	/* Beacon content */
	uint32_t nonce[ONRP_MAC_NONCES]; /* the last Beacon Nonces, newest first */
	uint32_t route_sink;
	uint8_t route_cost;
	uint8_t app_seq;      /* the CDC's number, told by unicast (C1) */
	/* A router (L1, H1): its cost before it said "no route", and
	 * since when it says so (0: it has a route). */
	uint8_t last_cost;
	uint64_t noroute_at;
	uint64_t letgo_at;    /* ... it lets its children go since (H1, ft_hold.c) */
	struct onrp_mac_ft_claim claim[2]; /* its PT's: a window, random access (T3 a) */
	bool mem_full;        /* "memory full" in every answer (onrp_mac_memory_full_set()) */
	/* Frame map, door, last-minute scan, children */
	struct onrp_mac_fmap_info fm;
	uint32_t next_door;   /* frame of the next door RX */
	uint32_t next_lms;    /* frame of the next last-minute scan */
	uint32_t lms_frame;   /* frame being measured (UINT32_MAX: before frame 0) */
	uint8_t lms_off;      /* ... from this subslot (a router: its parent's window) */
	bool lms_busy_op;     /* the RSSI measurement is with the PHY */
	uint64_t lms_at;      /* when the last measurement ended */
	uint64_t lms_possible; /* bit s: subslot s "possible" */
	uint32_t door_seq, lms_seq, utx_seq;
	struct onrp_mac_ft_tx utx[ONRP_MAC_FT_TX_SLOTS];
	struct onrp_mac_child child[ONRP_MAC_CHILD_MAX];
	struct onrp_sec_tx_ctr anon_tx; /* rejects: no link yet */
	/* Data: DL SDUs of all children, the last T2 measured */
	struct onrp_mac_sdu_q dlq[ONRP_MAC_DL_QUEUE];
	bool t2_valid;
	int32_t t2_last;
	struct onrp_mac_ft_win win; /* its broadcast window */
	struct onrp_mac_ft_xg xg;   /* the update's transfer region */
	struct onrp_mac_ft_xtx xtx; /* ... and its DL TBs */
};

#include <onrp/mac/state_pt.h>

/* One MAC instance. Allocated by the caller; the fields are private. */
struct onrp_mac {
	const struct onrp_mac_env *env;
	struct onrp_mac_cfg cfg;
	struct onrp_mac_params par;
	uint8_t role;          /* enum onrp_mac_role */
	uint8_t state;         /* enum onrp_mac_state */
	uint32_t long_id;      /* own Long RD ID (TS 103 636-4 4.2.3.2) */
	bool running;
	uint64_t wake_at;      /* onrp_mac_wake_at(): an ONRP_MAC_IND_WAKE then, 0 none */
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
	bool search_on;        /* PT: no pauses between search passes (onrp_mac_search_on_set(), N1) */
	bool pledge;           /* PT: joins without MAC security (onrp_mac_pledge_set()) */
	uint32_t ignore_ft;    /* PT, development: an FT it never takes, 0 none,
				* broadcast: every gateway */
	uint64_t join_until;   /* FT: joining open until then, 0 closed, UINT64_MAX until
				* closed (onrp_mac_join_open(), J2) */
	struct onrp_mac_pledge_search pledge_search; /* PT */
	uint32_t data_seq;     /* handles of onrp_mac_data_send() */
	/* PT of a router: its FT (onrp_mac_ft_follow()); the Association
	 * Request says FT Mode with that FT's channel and beacons. */
	struct onrp_mac *router_ft; /* it claims time from it (rule T3 a) */
	uint8_t own_cost;      /* mesh.own_cost: the application's (onrp_mac_own_cost_set()) */
	uint32_t routed_for;   /* PT: a node its cell routed for (onrp_mac_routed_for_set()) */
	uint32_t proven;       /* PT: the last parent that answered with a valid seal, kept
				* over a stop (pt_trust.c); 0 none */
	/* The role's memory, the caller's (onrp_mac_mem_set()): an FT's
	 * cell, a PT's link to its parent; NULL where the role has none. */
	struct onrp_mac_ft_state *ft;
	struct onrp_mac_pt_state *pt;
};

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_STATE_H_ */
