// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC information elements — TS 103 636-4 cl. 6.4.3 — and the OpenNR+
 * proprietary time-correction IE (T2). Zero-length IEs (Keep alive,
 * Configuration Request, Security Info short form) have no struct.
 * Coders: onrp/mac/pdu.h. Conventions: onrp/mac.h.
 */

#ifndef ONRP_MAC_IE_H_
#define ONRP_MAC_IE_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Security IV type for Mode 1, Table 6.4.3.1-2 (0011.. reserved). */
enum onrp_mac_iv_type {
	ONRP_MAC_IV_ONE_TIME_HPC = 0,
	ONRP_MAC_IV_RESYNC_HPC = 1,
	ONRP_MAC_IV_ONE_TIME_HPC_REQ = 2, /* One time HPC, with HPC request */
};

/* MAC Security Info IE (cl. 6.4.3.1, Fig. 6.4.3.1-1), 5 octets. The
 * payload-length-0 form is type ONRP_MAC_IE_SEC_INFO_SHORT. */
struct onrp_mac_sec_info {
	uint8_t version;   /* 0 = Mode 1 (Table 6.4.3.1-1, rest reserved) */
	uint8_t key_index; /* 0..3 */
	uint8_t iv_type;   /* enum onrp_mac_iv_type */
	uint32_t hpc;
};

/* Route Info IE (cl. 6.4.3.2), 6 octets. */
struct onrp_mac_route_info {
	uint32_t sink_addr;
	uint8_t route_cost;
	uint8_t app_seq;
};

/* Load Info IE (cl. 6.4.3.10), 4 to 9 octets. A share: 0x00 = 0 %, 0xFF =
 * 100 %; onrp_mac_load_share() makes one from a count and the maximum,
 * onrp_mac_load_count() the count again (exact up to a maximum of 255). */
struct onrp_mac_load_info {
	uint8_t traffic;     /* of the traffic the FT can route */
	uint16_t max_assoc;  /* MAX number associated RDs */
	uint8_t ft_share;    /* associated RDs in FT mode, of max_assoc */
	bool has_pt, has_rach, has_channel;
	uint8_t pt_share;    /* associated RDs in PT mode, of max_assoc */
	uint8_t rach;        /* RACH resources used */
	uint8_t free, busy;  /* subslots detected "free", "busy" (5.1.2) */
};

uint8_t onrp_mac_load_share(unsigned int n, unsigned int max);
unsigned int onrp_mac_load_count(uint8_t share, unsigned int max);

/* Source Routing IE (6.4.3.16): the next source routing RD, how far
 * source routing goes from the sink, this RD's hops from it, the
 * registration validity (code, ONRP_MAC_CODE_SR_VALIDITY_S). */
struct onrp_mac_source_routing {
	uint32_t id;
	uint8_t hop_limit; /* 0..15 */
	uint8_t hop_count;
	uint8_t validity;
};

/* Allocation Type, Table 6.4.3.3-1. */
enum onrp_mac_alloc_type {
	ONRP_MAC_ALLOC_RELEASE_ALL = 0,
	ONRP_MAC_ALLOC_DL = 1,
	ONRP_MAC_ALLOC_UL = 2,
	ONRP_MAC_ALLOC_DL_UL = 3,
};

/* Repeat, Tables 6.4.3.3-1 / 6.4.3.4-1. */
enum onrp_mac_alloc_repeat {
	ONRP_MAC_REPEAT_SINGLE = 0,
	ONRP_MAC_REPEAT_FRAMES = 1,
	ONRP_MAC_REPEAT_SUBSLOTS = 2,
	ONRP_MAC_REPEAT_FRAMES_GROUP = 3,   /* Resource Allocation only */
	ONRP_MAC_REPEAT_SUBSLOTS_GROUP = 4, /* Resource Allocation only */
};

/* Start subslot + length of one resource (μ ≤ 4). */
struct onrp_mac_resource {
	uint8_t start_subslot;
	bool len_slots; /* Length type: 0 subslots, 1 slots */
	uint8_t length; /* 7 bit, the value as sent (no "+1" stated, digest 9.5) */
};

/* Resource Allocation IE (cl. 6.4.3.3, Fig. 6.4.3.3-1). RELEASE_ALL is
 * the 1-octet form. With DL_UL res[0] is DL and res[1] UL, otherwise
 * only res[0] is used. OpenNR+ sends it by unicast only (R1). */
struct onrp_mac_res_alloc {
	uint8_t alloc_type;  /* enum onrp_mac_alloc_type */
	bool add;
	bool id;             /* Short RD ID present (beacon form) */
	uint8_t repeat;      /* enum onrp_mac_alloc_repeat */
	bool sfn;            /* SFN value present */
	bool channel;        /* Channel present */
	bool rlf;            /* dectScheduledResourceFailure present */
	struct onrp_mac_resource res[2];
	uint16_t short_id;
	uint8_t repetition;  /* ≠ 0 ("0x0 is not defined") */
	uint8_t validity;    /* frames, 0xFF = permanent */
	uint8_t sfn_value;
	uint16_t channel_no;
	uint8_t sched_res_failure; /* code 2..11 (Table 6.4.3.3-2) */
};

/* Random Access Resource IE (cl. 6.4.3.4, Fig. 6.4.3.4-1). */
struct onrp_mac_rach {
	uint8_t repeat;          /* enum onrp_mac_alloc_repeat, 0..2 */
	bool sfn;                /* SFN value present */
	bool channel;            /* Channel present */
	bool chan2;              /* Channel_2 present (RA response channel) */
	struct onrp_mac_resource res;
	bool max_len_slots;      /* MAX Len type */
	uint8_t max_rach_length; /* 4 bit (width from the figure, digest 9.5) */
	uint8_t cw_min_sig;      /* 3 bit: CW_MIN = 8 × value */
	bool dect_delay;
	uint8_t response_window; /* 4 bit: value + 1 subslots */
	uint8_t cw_max_sig;      /* 3 bit: CW_MAX = 256 × value */
	uint8_t repetition;      /* repeat ≠ 0, ≠ 0 */
	uint8_t validity;        /* repeat ≠ 0 */
	uint8_t sfn_value;
	uint16_t channel_no;
	uint16_t channel2_no;
};

/* One physical layer capability set (cl. 6.4.3.5, Table 6.4.3.5-1). */
struct onrp_mac_phy_cap {
	uint8_t power_class;   /* 0..7 = class I..VIII */
	uint8_t max_nss_rx;    /* 2-bit code: 1, 2, 4, 8 (figure; digest 9.3) */
	uint8_t rx_tx_div;     /* 2-bit code: 1, 2, 4, 8 */
	uint8_t rx_gain;       /* code 0..8 (−10 … +6 dB) */
	uint8_t max_mcs;       /* 0..11 */
	uint8_t soft_buffer;   /* code 0..8 (16 000 … 2 048 000 B) */
	uint8_t harq_procs;    /* 2-bit code: 1, 2, 4, 8 */
	uint8_t harq_fb_delay; /* 0..6 subslots */
};

/* An additional numerology. D_Delay / HalfDup exist only once. */
struct onrp_mac_phy_cap_ext {
	uint8_t mu;   /* code 0..3: μ = 1, 2, 4, 8 */
	uint8_t beta; /* code 0..5: β = 1, 2, 4, 8, 12, 16 */
	struct onrp_mac_phy_cap cap;
};

#define ONRP_MAC_RD_CAP_MAX_EXT 7U

/* Operating modes, Table 6.4.3.5-1 (11 reserved). */
enum onrp_mac_op_modes {
	ONRP_MAC_OP_PT = 0,
	ONRP_MAC_OP_FT = 1,
	ONRP_MAC_OP_FT_PT = 2,
};

/* RD Capability IE (cl. 6.4.3.5, Fig. 6.4.3.5-1), 7 + 5 × n_ext octets. */
struct onrp_mac_rd_cap {
	uint8_t release;       /* 1..4; OpenNR+ sends 2 (A.2.0) */
	bool group_assignment;
	bool paging;
	uint8_t op_modes;      /* enum onrp_mac_op_modes */
	bool mesh;
	bool scheduled;
	uint8_t mac_security;  /* 0 none, 1 Mode 1 */
	uint8_t dlc_service;   /* code 0..4 */
	struct onrp_mac_phy_cap phy;
	bool d_delay;
	bool half_dup;
	uint8_t n_ext;         /* "Number of PHY capabilities": extra sets */
	struct onrp_mac_phy_cap_ext ext[ONRP_MAC_RD_CAP_MAX_EXT];
};

/* Access Token IE (cl. 6.4.3.19): Beacon / Association / Data Nonce. */
struct onrp_mac_access_token {
	uint32_t nonce;
};

/* Joining Information IE (cl. 6.4.3.17): the endpoints (TS 103 636-5
 * Annex A) of the authentication protocols a network that has joining
 * open takes, 1..4. OpenNR+: the CoJP endpoint (J1). */
#define ONRP_MAC_JOIN_EP_MAX 4U

struct onrp_mac_joining_info {
	uint8_t n_ep; /* 1..ONRP_MAC_JOIN_EP_MAX */
	uint16_t ep[ONRP_MAC_JOIN_EP_MAX];
};

/* Status flag, Table 6.4.3.13-1 (00, 11 reserved). */
enum onrp_mac_rd_status_flag {
	ONRP_MAC_RD_STATUS_MEMORY_FULL = 1,
	ONRP_MAC_RD_STATUS_NORMAL = 2,
};

/* Radio Device Status IE (cl. 6.4.3.13), short IE + 1 octet. */
struct onrp_mac_rd_status {
	bool association; /* PT shall (re-)associate */
	uint8_t status;   /* enum onrp_mac_rd_status_flag */
	uint8_t duration; /* code 0..11 (50 ms … 4000 ms, 11 = unknown) */
};

/* RD capability short IE (cl. 6.4.3.15), short IE + 1 octet. */
struct onrp_mac_rd_cap_short {
	uint8_t max_mcs;       /* 0..3: beacon MCS + value */
	bool cb_mc;            /* association without Cluster Beacon monitoring */
	uint8_t harq_fb_delay; /* 0..6 subslots */
	bool dwa;
};

/* Association Control IE (cl. 6.4.3.18), short IE + 1 octet. */
struct onrp_mac_assoc_ctrl {
	bool cb_m;                 /* 1: PT does not receive Cluster Beacons */
	uint8_t dl_data_reception; /* code 0..5 (0 … 80 ms) */
	uint8_t ul_period;         /* code 0..11 (10 s … 48 h) */
};

/* OpenNR+ time correction (T2) — proprietary IE. cl. 6.3.4 reserves 111110
 * / short 11110 "for proprietary extensions" and defines no sub-header.
 * Value: signed modem ticks (69.12 MHz), the measured uplink STF minus
 * the parent's slot grid, > 0 = the child is late (impl.). On air (impl.):
 *   short  ONRP_MAC_IE_SHORT1_ESCAPE (0xFE) + 1 octet: int8 ticks;
 *   normal ONRP_MAC_IE_ESCAPE (0x7E, length 5): sub-type octet
 *          ONRP_MAC_PROP_TIME_CORR, then int32 big endian;
 *   tagged ONRP_MAC_IE_ESCAPE (0x7E, length 5): sub-type octet
 *          ONRP_MAC_PROP_TIME_CORR_REF, then the uplink it was measured
 *          on — RV (2 bits) | reserved (2) | MAC sequence number (12) —
 *          then int16 big endian (the DL PDU is sealed before the
 *          uplink it answers, so it carries the correction of an
 *          earlier one, doc/stack/mac.org "T2 implementation").
 * The sub-type octet keeps 111110 open for further OpenNR+ IEs; another
 * sub-type decodes as -ENOTSUP. */
#define ONRP_MAC_PROP_TIME_CORR     0x01U
#define ONRP_MAC_PROP_TIME_CORR_REF 0x02U

struct onrp_mac_time_corr {
	int32_t ticks;       /* tagged form: -32768..32767 */
	bool has_ref;        /* the tagged form (normal escape only) */
	uint16_t ref_sn;     /* the uplink's MAC sequence number, 12 bit */
	uint8_t ref_rv;      /* its DF Redundancy Version, 0..3 */
};

/* OpenNR+ airtime IE — proprietary, in an accepted
 * Association Response: what the standard leaves to the implementation
 * of the link the FT chose for the PT (<onrp/mac/airtime.h>); the
 * Resource Allocation IE carries its Repetition and Length, none: random
 * access only. On air (impl.): ONRP_MAC_IE_ESCAPE (length 3): sub-type
 * octet ONRP_MAC_PROP_AIRTIME, then Always listen (1 bit) | reserved (3)
 * | Length (4: subslots of its part), then Listen every (8: the PT
 * listens in every n-th allocation, 1..255). */
#define ONRP_MAC_PROP_AIRTIME 0x03U

struct onrp_mac_airtime_ie {
	uint8_t length;       /* 1..15 subslots */
	uint8_t listen_every; /* 1..255 */
	bool always_listen;   /* its receiver on between its operations */
	uint8_t mcs;          /* the link's MCS, 0..11 */
};

/* OpenNR+ route IE (rule E1) — proprietary: the parent makes a
 * child a router, or ends it; the standard has no message for it (-4
 * 6.3.4). Repeated in the parent's answers until the child re-associates
 * as a router (setup cause "change operating mode", 6.4.2.4), with the
 * channels the cells near the parent use — its own, its parent's, its
 * routers' — for the new router's cell to keep off (doc/stack/mesh.org
 * section 12). On air (impl.): ONRP_MAC_IE_ESCAPE (length 2 + 2n):
 * sub-type octet ONRP_MAC_PROP_ROUTE, then Route (1 bit: 1 route, 0 no
 * longer) | Need (1 bit: for a node that asked, "route for me"; it waits
 * longer for its first child, E1) | reserved (3) | n (3 bits, 0..6), then
 * n × (reserved (3) | channel (13), big endian). */
#define ONRP_MAC_PROP_ROUTE 0x04U
#define ONRP_MAC_ROUTE_CH_MAX 6U

struct onrp_mac_route_ie {
	bool route;
	bool need;
	uint8_t n_ch;
	uint16_t ch[ONRP_MAC_ROUTE_CH_MAX];
};

/* OpenNR+ "route for me" IE (rule E1) — proprietary: a node
 * that finds no parent asks for a router in an RD Broadcast (-4 6.3.3.4)
 * that names nobody (doc/stack/mesh.org section 1);
 * a member that heard it and may route passes it to its parent in its
 * next uplink, which decides. On air (impl.): ONRP_MAC_IE_ESCAPE (length
 * 7): sub-type octet ONRP_MAC_PROP_ASK, then Plain (1 bit: the asker's
 * broadcast was not sealed — a pledge) | reserved (7), the asker's Long
 * RD ID (32), the RSSI the member heard it with (int8, dBm; 0 in the
 * asker's own). */
#define ONRP_MAC_PROP_ASK 0x05U

struct onrp_mac_ask_ie {
	uint32_t asker;
	int8_t rssi_dbm;
	bool plain;
};

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_IE_H_ */
