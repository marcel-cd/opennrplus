// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ MAC core — the PT's part of the instance's state: random
 * access, association, the FT it follows. Part of <onrp/mac/state.h>,
 * included there after the types it uses; include that.
 */

#ifndef ONRP_MAC_STATE_PT_H_
#define ONRP_MAC_STATE_PT_H_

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
	uint8_t mcs;          /* of this transmission: signalling, or the link's */
	uint32_t req_hpc;     /* HPC of the request: the Association Nonce expected back */
	uint32_t pdu_nonce;   /* the Beacon Nonce the request carries */
	bool req_ft_mode;     /* the request says FT Mode (E1) */
	uint16_t req_cell;    /* ... and this channel of its cell */
};

/* PT: its association (5.8). */
/* PT: a change of operating mode (E1: router, or PT only again). */
enum onrp_mac_mode_change {
	MAC_MODE_NONE = 0,
	MAC_MODE_WANT,        /* beacons for a fresh nonce, then the request */
	MAC_MODE_SENT,        /* the request went; the old slot meanwhile */
};

struct onrp_mac_pt_assoc {
	uint8_t state;        /* enum onrp_mac_assoc_state */
	bool ft_mode;         /* this association was asked for with FT Mode (a router) */
	uint16_t told_cell;   /* ... its cell's channel in that request (F1: told again) */
	bool cb_skip;         /* CB_M 1 granted: no Cluster Beacons while T2 (6.4.3.18) */
	uint8_t mode_change;  /* enum onrp_mac_mode_change */
	uint8_t noresp;       /* requests unanswered in a row (since an answer, a new start) */
	uint8_t mode_errs;    /* mode changes refused in a row for their nonce ... */
	uint64_t mode_at;     /* ... and none asked for before (pt_route.c) */
	uint64_t mute_since;  /* could not ask the FT it follows since (0: did, or need not) */
	bool appointed;       /* the parent made it a router (route IE, E1) */
	uint64_t ask_off;     /* its cell's first scan gave up: no ask taken up before */
	struct onrp_mac_route_ie avoid; /* ... and the channels near it, for the cell */
	uint64_t idle_since;  /* a router: its cell without a child since (0: has one) */
	bool had_child;       /* ... a child since it was made (E1: its first one) */
	bool was_assoc;       /* setup cause "re-association after error" */
	uint64_t hold_until;  /* no request to hold_ft before (rejectTime) */
	uint32_t hold_ft;
	struct onrp_sec_tx_ctr tx; /* PT -> FT: SN and HPC of this link (S1) */
	bool tx_ready;
	uint32_t tx_peer;
	struct onrp_mac_alloc alloc;
	uint8_t ul_start, dl_start, len, first_sfn;
};

/* What an accepted Association Response gives the PT (pt_resp.c); that of
 * the FT a router moves to is kept until its old parent has its release
 * (pt_try.c). */
struct onrp_mac_pt_answer {
	uint64_t stf;         /* when it came ... */
	int16_t rssi_2;       /* ... and how */
	int16_t snr;
	uint16_t short_id;    /* its sender's */
	uint16_t sn;
	uint32_t hpc;
	bool secured;         /* its sender is proven (S1) */
	uint8_t harq_delay;   /* its sender's HARQ feedback delay (6.4.3.5) ... */
	bool has_cap;         /* ... if it said it */
	bool has_alloc, has_ctrl, has_airtime;
	struct onrp_mac_res_alloc alloc;
	struct onrp_mac_assoc_ctrl ctrl;
	struct onrp_mac_airtime_ie airtime;
};

/* An FT heard cheaper than its parent on every look since (pt_cheaper.c). */
struct onrp_mac_pt_cheap {
	uint32_t long_id;     /* 0 free */
	uint32_t since_s;     /* in s of the MAC's clock */
	uint16_t carrier;
	uint8_t missed;       /* looks on that channel in a row that did not hear it */
};
#define ONRP_MAC_CHEAPER 4U

/* A router looks around for a better parent (TS 103 636-4
 * 5.7; pt_look.c). */
struct onrp_mac_pt_look {
	uint64_t wake;        /* the next look or measuring window (0: none) */
	uint8_t ch;           /* the channel it looks on next (index into chan) */
	uint16_t carrier;     /* the window's channel */
	uint64_t end;         /* a look's window ends (0: no look running) */
	bool open;            /* a window is with the PHY */
	uint32_t seq;
	struct onrp_mac_ft_seen tgt; /* measured in its beacons (5.7); long_id 0: none */
	uint8_t margin;       /* by how much it must stay cheaper (move_gain, or 0) */
	uint8_t count;        /* beacons in a row still to hear it so (countToTrigger) */
	bool heard;           /* the current measuring window caught it */
	uint8_t skipped;      /* windows in a row its cell had the time of */
	uint64_t stf0;        /* tgt's beacon the measurement began with ... */
	int32_t drift_ppb;    /* ... and its frame rate against our clock since */
	struct onrp_mac_pt_cheap cheap[ONRP_MAC_CHEAPER];
	/* The move (pt_try.c). */
	bool trying;          /* asks tgt beside its association, until wake at most */
	bool moving;          /* tgt took it, its parent gets the release: its cell keeps its cost */
	uint8_t asked;        /* requests tgt left unanswered */
	uint8_t fails;        /* moves that failed in a row */
	uint64_t not_before;  /* ... and none before this */
	struct onrp_sec_tx_ctr tx; /* towards an FT it only tried (S1) ... */
	uint32_t tx_peer;     /* ... this one; 0 none */
	struct onrp_mac_pt_answer ans;
};

/* An FT that gave no valid answer (pt_trust.c). */
struct onrp_mac_pt_doubt {
	uint32_t long_id;
	uint32_t until_s;     /* in s of the MAC's clock; 0 free */
};
#define ONRP_MAC_DOUBTS 8U

struct onrp_mac_pt_state {
	uint16_t chan[ONRP_MAC_CHAN_MAX]; /* channels to search */
	uint8_t n_chan;
	uint8_t ch_ix;
	uint32_t passes;      /* search passes without a usable FT */
	uint64_t dwell_end;   /* the channel's search window ends (its parts: rule T3 a) */
	bool asked;           /* ... "route for me" sent in it */
	bool dwell_wait;      /* ... nothing left free in it: on at its end */
	uint8_t n_first;      /* channels first, an FT heard there taken at once */
	uint16_t parent_carrier; /* the last parent's channel: next in every pass */
	uint32_t parent_id;      /* the last parent: asked even when it says it is full (A1) */
	/* A parent that had no room for it (pt_lost.c): not asked again
	 * while it says it is full; until wait_until the node waits for a
	 * router there — short passes, the ask in each. */
	uint32_t full_id;
	uint16_t full_ch;
	uint64_t wait_until;
	/* Its parent's cell changes the channel (rule F1, pt_chmove.c): from
	 * frame mv_frame (our count of its frames) on mv_carrier. */
	bool mv_on;
	uint16_t mv_carrier;
	uint32_t mv_frame;
	struct onrp_mac_ft_seen backup[ONRP_MAC_BACKUPS]; /* the next FTs it would take */
	uint8_t n_backup;
	struct onrp_mac_ft_seen cand[ONRP_MAC_CAND_MAX];
	uint8_t n_cand;
	struct onrp_mac_pt_doubt doubt[ONRP_MAC_DOUBTS];
	uint8_t unproven;     /* FTs it chose in a row that gave no valid answer */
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
	uint32_t cb_frame;    /* frame count of the last Cluster Beacon received, or of the
			       * next as its parent named it (pt_cb.c) */
	uint64_t t_cb;        /* wake for the next Cluster Beacon window (or a retry); 0 = none */
	bool cb_open;         /* a search or Cluster Beacon window is with the PHY */
	struct onrp_mac_pt_ra ra;
	struct onrp_mac_pt_assoc as;
	struct onrp_mac_pt_data d; /* data on the allocation */
	/* The link's cost × 8: 8 per transmission its TBs needed, each TB
	 * 1/8 of the average (rule A1, doc/stack/mesh.org section 3); the
	 * estimate from the beacon until measured; 0 not associated. */
	uint16_t link_q;
	/* Its link as the FT gave it (pt_resp.c). */
	struct onrp_airtime_link lk;
	/* "Route for me" (pt_ask.c). Without a parent: the
	 * counter of its broadcasts (IV, 5.9.1.3). A member: the ask it
	 * heard, until its next uplink passes it on. */
	struct onrp_sec_tx_ctr ask_tx;
	bool ask_tx_ready;
	uint32_t ask_seq;
	uint8_t ask_pdu[ONRP_MAC_TB_MAX];
	struct onrp_mac_ask_ie ask;
	bool ask_pending;
	bool mem_full;        /* "memory full" in our uplinks (onrp_mac_memory_full_set()) */
	/* A router's cell without a route, or waiting for a frame to scan
	 * in: the next look at it (is its hold over? did it give up?) */
	uint64_t orphan_poll;
	struct onrp_mac_pt_look look;
	/* Its last registration (-5 5.2.9.3, mesh_sr.c): with whom, when
	 * again; a new association registers at once. */
	uint32_t sr_sink;
	uint32_t sr_id;
	uint64_t sr_due;
	bool sr_new;
	struct onrp_mac_pt_win win; /* its parent's broadcast window */
	struct onrp_mac_pt_xfer xfer; /* its parent's transfer slot */
};

/* PT, a pledge: the networks it searches (onrp_mac_pledge_search_set()).
 * */
#define ONRP_MAC_PLEDGE_EXCLUDE_MAX 4U
struct onrp_mac_pledge_search {
	bool any;               /* every network that announces joining */
	/* Not any: a member of its own network coming back (its keys lost a
	 * key change, K2): any FT of it, also one that does not
	 * announce joining (its parent takes it, the join server decides). */
	bool member;
	uint8_t n_exclude;
	uint32_t exclude[ONRP_MAC_PLEDGE_EXCLUDE_MAX]; /* Network IDs skipped */
};

#endif /* ONRP_MAC_STATE_PT_H_ */
