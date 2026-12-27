// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ MAC core — what the upper layer sees: roles, states,
 * indications, status and counters. Part of <onrp/mac/core.h>; include
 * that. Times are stack ticks of the instance's own PHY clock.
 */

#ifndef ONRP_MAC_IND_H_
#define ONRP_MAC_IND_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/mac/assoc.h>
#include <onrp/mac/data.h>
#include <onrp/mac/hdr.h>
#include <onrp/mac/win.h>

#ifdef __cplusplus
extern "C" {
#endif

enum onrp_mac_role {
	ONRP_MAC_ROLE_FT, /* fixed termination point: owns the frame grid */
	ONRP_MAC_ROLE_PT, /* portable termination point */
};

enum onrp_mac_state {
	ONRP_MAC_STATE_IDLE,    /* stopped */
	ONRP_MAC_STATE_SCAN,    /* FT: background scan, channel selection (TS 103 636-4 5.1.2) */
	ONRP_MAC_STATE_BEACON,  /* FT: Network and Cluster Beacons on its channel (5.2) */
	ONRP_MAC_STATE_SEARCH,  /* PT: looking for beacons of its network (5.1.4) */
	ONRP_MAC_STATE_ACQUIRE, /* PT: FT chosen from a Network Beacon, waiting for its Cluster Beacon */
	ONRP_MAC_STATE_SYNCED,  /* PT: on the FT's frame grid, tracking its Cluster Beacons */
};

/* Name for logs; "?" out of range. */
const char *onrp_mac_state_str(uint8_t state);

enum onrp_mac_beacon_kind {
	ONRP_MAC_BEACON_NETWORK = 1, /* Network Beacon message (6.4.2.2) */
	ONRP_MAC_BEACON_CLUSTER = 2, /* Cluster Beacon message (6.4.2.3) */
};

/* No Route Info IE in the beacon. */
#define ONRP_MAC_ROUTE_COST_NONE 0x100U
/* A Route Info IE that says "no route" (rule L1; -4 6.4.3.2 allows
 * 0-255, a tree needs at most 254). */
#define ONRP_MAC_ROUTE_COST_NO 255U

/* ---- Indications ------------------------------------------------------------ */

enum onrp_mac_ind_type {
	ONRP_MAC_IND_RX_PDU,  /* PT: a decoded MAC PDU (any) */
	ONRP_MAC_IND_TX_DONE, /* FT: a beacon went out (or failed) */
	ONRP_MAC_IND_CHANNEL, /* FT: cluster channel selected (scan or radio.channel) */
	ONRP_MAC_IND_BEACON,  /* PT: a beacon of its network decoded */
	ONRP_MAC_IND_SYNC,    /* PT: synced to an FT, a Cluster Beacon tracked, sync lost */
	ONRP_MAC_IND_ASSOC,   /* both: association accepted, rejected, released, lost (5.8) */
	ONRP_MAC_IND_DATA,    /* both: a MAC SDU arrived (<onrp/mac/data.h>) */
	ONRP_MAC_IND_DATA_TX, /* both: an SDU sent was delivered or given up */
	ONRP_MAC_IND_ROUTE,   /* PT: its parent made it a router, or ended that (E1) */
	ONRP_MAC_IND_SOURCE_ROUTING, /* PT: register with the sink (-4 5.13.3, D1) */
	ONRP_MAC_IND_WAKE,    /* the time onrp_mac_wake_at() named has come */
	ONRP_MAC_IND_WIN_TX,  /* FT: an SDU of its broadcast window went or was dropped */
};

struct onrp_mac_rx_pdu {
	uint64_t stf_time;     /* the packet's STF */
	int16_t rssi_2;        /* RSSI-2, 0.5 dBm steps */
	int16_t snr;           /* SNR, 0.25 dB steps */
	uint16_t tx_short_id;  /* PLCF Transmitter Identity */
	uint16_t carrier;
	uint8_t plcf_type;     /* ONRP_PHY_PLCF_TYPE_* */
	struct onrp_mac_hdr hdr;
	/* The whole MAC PDU; valid during the indication only. */
	const uint8_t *pdu;
	uint16_t len;
};

struct onrp_mac_tx_done {
	uint8_t kind;          /* enum onrp_mac_beacon_kind */
	uint32_t frame;        /* FT frame number (SFN = its 8 LSB) */
	uint64_t start_time;   /* planned start on air = start of that frame */
	uint8_t result;        /* enum onrp_phy_result */
};

struct onrp_mac_channel_sel {
	uint16_t carrier;      /* the cluster channel */
	bool scanned;          /* false: radio.channel set it */
	bool moved;            /* the running cell changed to it (rule F1), from `was` */
	uint16_t was;
	uint8_t channels;      /* channels measured */
	/* Subslots of the chosen channel's frame (5.1.2 step 3). */
	uint8_t free, possible, busy;
};

struct onrp_mac_beacon_rx {
	uint8_t kind;          /* enum onrp_mac_beacon_kind */
	uint32_t ft_long_id;   /* Beacon header Transmitter Address */
	uint16_t ft_short_id;  /* PLCF Transmitter Identity */
	uint16_t carrier;
	uint64_t stf_time;
	int16_t rssi_2;        /* 0.5 dBm */
	int16_t snr;           /* 0.25 dB */
	uint8_t sfn;           /* Cluster Beacon */
	uint8_t cb_period;     /* codes, Table 6.4.2.2-1 */
	uint8_t nb_period;
	uint16_t route_cost;   /* Route Info IE; ONRP_MAC_ROUTE_COST_NONE */
	uint32_t sink;
	uint32_t nonce;        /* Access Token IE (Beacon Nonce), 0 if none */
	uint32_t time_to_next_us; /* Network Beacon: to the next Cluster Beacon */
	uint16_t next_channel;    /* Network Beacon: Next Cluster Channel */
};

enum onrp_mac_sync_event {
	ONRP_MAC_SYNC_LOCKED,  /* first Cluster Beacon of the chosen FT: grid known */
	ONRP_MAC_SYNC_TRACKED, /* a further Cluster Beacon, grid corrected */
	ONRP_MAC_SYNC_LOST,    /* loss.max_missed Cluster Beacons missed: searching again */
};

struct onrp_mac_sync {
	uint8_t event;         /* enum onrp_mac_sync_event */
	uint32_t ft_long_id;
	uint16_t ft_short_id;
	uint16_t carrier;
	uint8_t sfn;           /* SFN of the frame below */
	uint64_t frame_start;  /* our time of that frame's start (= its Cluster Beacon STF) */
	int32_t offset;        /* measured minus predicted STF, ticks (0 at LOCKED) */
	int32_t drift_ppb;     /* FT's frame rate against our clock */
	bool drift_valid;
	int16_t rssi_2;
	uint16_t route_cost;
	uint8_t missed;        /* LOST: beacons missed in a row */
};

/* ONRP_MAC_IND_ROUTE: start the node's FT (route), or stop it; the PT
 * then tells its parent (Association Request, "change operating mode"). */
struct onrp_mac_route_ind {
	bool route;
	uint32_t parent_long_id;
};

/* ONRP_MAC_IND_SOURCE_ROUTING: the routing service sends a Route Register
 * with id, the parent's Long RD ID, to the backend (-5 5.2.9.3; rule D1):
 * a new association, another sink, or (refresh) the validity ran out. */
struct onrp_mac_sr_ind {
	uint32_t sink;
	uint32_t id;
	bool refresh;
};

struct onrp_mac_ind {
	enum onrp_mac_ind_type type;
	union {
		struct onrp_mac_rx_pdu rx;
		struct onrp_mac_tx_done tx;
		struct onrp_mac_channel_sel channel;
		struct onrp_mac_beacon_rx beacon;
		struct onrp_mac_sync sync;
		struct onrp_mac_assoc_ind assoc;
		struct onrp_mac_data_rx data;
		struct onrp_mac_data_tx data_tx;
		struct onrp_mac_route_ind route;
		struct onrp_mac_sr_ind sr;
		struct onrp_mac_win_tx win_tx;
	};
};

/* One log line for an indication (no newline); returns the length
 * snprintf would write. */
int onrp_mac_ind_format(const struct onrp_mac_ind *ind, char *buf, size_t cap);

/* ---- Counters and status ------------------------------------------------------- */

struct onrp_mac_stats {
	uint32_t tx;       /* FT: beacons sent */
	uint32_t tx_err;   /* TX operations that failed */
	uint32_t nbc;      /* FT: Network Beacons sent on beacon.network_channel too */
	uint32_t nbc_busy; /* FT: ... not sent, the channel was busy */
	uint32_t rx;       /* MAC PDUs decoded */
	uint32_t rx_err;   /* packets with header or payload CRC errors */
	uint32_t rx_bad;   /* received, but not a decodable MAC PDU */
	uint32_t late;     /* operations skipped because the core ran late */
	uint32_t late_beacon; /* FT: of late, beacons (the radio still busy with the one before too) */
	uint32_t late_door;   /* FT: of late, random access doors; the rest: channel measurements */
	/* FT of a router: its cell could not be planned around its PT's times
	 * (T3), or its first scan found no whole frame free of them */
	uint32_t plan_err;
	uint32_t appointed; /* FT: children made routers (E1); PT: times it was made one */
	uint32_t appoint_lapsed; /* FT: appointments the child did not take up in time */
	/* PT: times it gave its role back: its cell had no child, or its
	 * first scan could not run and it never had a cell */
	uint32_t gave_back;
	uint32_t asks;     /* PT without a parent: "route for me" sent */
	uint32_t asks_passed; /* PT: "route for me" heard and passed on to its parent */
	uint32_t appointed_need; /* FT: of appointed, on a member's "route for me" */
	uint32_t loops;    /* PT: parents left on a loop (rule L1, 4) */
	uint32_t let_go;   /* FT: holds that ran out, children let go (rule H1) */
	uint32_t moved;    /* FT: children's slots moved; PT: times its slot was */
	uint32_t looks;    /* PT: look-around windows */
	uint32_t moves;    /* PT: moves to a better parent (5.7) */
	uint32_t moves_failed; /* PT: ... that did not take it: it stayed with its own */
	uint32_t claim_skip; /* PT: beacon windows its cell had the time of (T3 a) */
	uint32_t scans;    /* FT: channel scans run */
	uint32_t scan_skip; /* FT: re-scans left out, no whole frame without work of its own */
	uint32_t ch_moves; /* FT: its cell changed the channel; PT: followed its parent's (F1) */
	uint32_t beacons;  /* PT: beacons of its network decoded */
	uint32_t missed;   /* PT: expected Cluster Beacons not received */
	uint32_t syncs;    /* PT: times it locked to an FT */
	uint32_t lost;     /* PT: times it lost the FT */
	/* Random access and association (5.3, 5.8) */
	uint32_t ra_tx;    /* PT: RA transmissions sent */
	uint32_t ra_busy;  /* PT: LBT found the channel busy (5.3.3) */
	uint32_t ra_noresp; /* PT: response windows without a response (collision, 5.3.4) */
	/* PT: Association Responses received and dropped, by why */
	uint32_t resp_late;   /* in an older window (answered, given up) */
	uint32_t resp_state;  /* in it, while it waited for none (no request, no mode change) */
	uint32_t resp_sender; /* from another FT than the one it follows */
	uint32_t assoc_req; /* FT: Association Requests received (MIC verified) */
	uint32_t assoc_ok; /* FT: accepted; PT: associations */
	uint32_t assoc_rej; /* FT: rejected; PT: rejects received */
	uint32_t releases; /* both: Association Releases sent or received */
	uint32_t sec_err;  /* secured PDUs dropped: MIC wrong, foreign key, no keys (5.9.1.2) */
	uint32_t replay;   /* secured PDUs dropped as replays */
	struct onrp_mac_data_stats data; /* data on the allocation */
};

struct onrp_mac_status {
	uint8_t role;          /* enum onrp_mac_role */
	uint8_t state;         /* enum onrp_mac_state */
	uint32_t long_id;
	uint16_t short_id;
	uint16_t carrier;      /* FT: cluster channel; PT: the FT's (0 = none) */
	uint8_t mcs;           /* the network's: the highest a link's data takes (C2) */
	uint8_t sig_mcs;       /* beacons and association */
	uint8_t link_mcs;      /* PT: its uplink's now (link adaptation) */
	uint8_t link_cqi;      /* PT: its FT's last CQI (Table 6.2.2-3 code), 0 none */
	/* FT */
	uint32_t frame;        /* frame of the next beacon */
	uint64_t frame0;       /* start of frame 0 of its grid */
	bool scan_valid;       /* scanStatusValid running (5.1.2 step 6) */
	/* PT */
	uint32_t ft_long_id;
	uint16_t ft_short_id;
	uint64_t anchor;       /* the grid's anchor: last Cluster Beacon STF or T2 anchor */
	uint8_t anchor_sfn;
	int32_t drift_ppb;
	bool drift_valid;
	int16_t rssi_2;
	uint16_t route_cost;
	uint32_t route_sink;   /* PT: its FT's Route Info IE: the sink, ... */
	uint8_t app_seq;       /* ... and the Application Sequence Number (CDD) */
	uint8_t link_cost;     /* PT, associated: its link's (8 per transmission, A1) */
	uint8_t candidates;    /* FTs seen in the last search pass */
	uint8_t assoc;         /* enum onrp_mac_assoc_state */
	uint16_t cw;           /* CW_CURRENT (5.3) */
	uint32_t hold_ms;      /* HOLD: until the next request */
	struct onrp_mac_alloc_info alloc;
	struct onrp_airtime_link link; /* associated: as the FT gave it */
	/* FT */
	uint8_t children;
	uint8_t children_max;
	uint32_t join_left_s;  /* onrp_mac_join_left_s() (J2) */
	struct onrp_mac_fmap_info fmap;
	uint8_t door_phase;    /* door frames: frame % rach.every_frames (drawn, rule N1) */
	struct onrp_mac_data_status data; /* both */
	struct onrp_mac_stats stats;
};

/* Up to four lines (newline between) describing a status. */
int onrp_mac_status_format(const struct onrp_mac_status *st, char *buf, size_t cap);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_IND_H_ */
