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

#include <onrp/mac/config.h>
#include <onrp/mac/ind.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ONRP_MAC_CHAN_MAX   16U /* candidate channels (band 1: 11) */
#define ONRP_MAC_CAND_MAX   8U  /* FTs a PT remembers per search pass */
#define ONRP_MAC_BEACON_MAX 64U /* largest beacon PDU the FT builds */
#define ONRP_MAC_NONCES     3U  /* Beacon Nonces the FT accepts (impl., doc/stack/mac.md) */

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
	uint32_t long_id;
	uint16_t short_id;
	uint16_t carrier;     /* where its Cluster Beacons are */
	int16_t rssi_2;       /* last beacon, 0.5 dBm */
	uint16_t route_cost;  /* ONRP_MAC_ROUTE_COST_NONE: no Route Info IE */
	uint8_t min_quality;  /* code, from its Cluster Beacon (else ours) */
	uint8_t cb_period;    /* code */
	bool has_cb;          /* cb_stf / sfn valid */
	uint64_t cb_stf;
	uint8_t sfn;
	bool has_next;        /* next_cb from a Network Beacon */
	uint64_t next_cb;
	uint32_t next_age;    /* frames from that Network Beacon to next_cb */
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
	uint8_t buf[ONRP_MAC_BEACON_MAX];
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
	struct onrp_mac_ft_state ft;
	struct onrp_mac_pt_state pt;
};

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_STATE_H_ */
