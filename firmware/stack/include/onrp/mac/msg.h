// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * MAC messages — TS 103 636-4 cl. 6.4.2: Network / Cluster Beacon,
 * Association Request / Response / Release, Reconfiguration Request /
 * Response. Fields hold on-air codes (onrp/mac/codes.h converts).
 * Coders: onrp/mac/pdu.h. Conventions: onrp/mac.h.
 */

#ifndef ONRP_MAC_MSG_H_
#define ONRP_MAC_MSG_H_

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Network Beacon message (cl. 6.4.2.2, Fig. 6.4.2.2-1). */
struct onrp_mac_network_beacon {
	bool tx_power;                 /* Clusters Max TX Power present */
	bool power_const;
	bool current;                  /* Current Cluster Channel present */
	uint8_t nb_period;             /* enum onrp_mac_nb_period */
	uint8_t cb_period;             /* enum onrp_mac_cb_period */
	uint16_t next_cluster_channel;
	uint32_t time_to_next_us;      /* from the start of this PHY packet */
	uint8_t clusters_max_tx_power; /* Table 6.2.1-3b code (4..15) */
	uint16_t current_cluster_channel;
	uint8_t n_nb_channels;         /* 0..3 Additional Network Beacon Channels */
	uint16_t nb_channels[3];
};

/* Cluster Beacon message (cl. 6.4.2.3, Fig. 6.4.2.3-1). */
struct onrp_mac_cluster_beacon {
	uint8_t sfn;
	bool tx_power;                 /* Clusters Max TX Power present */
	bool power_const;
	bool fo;                       /* Frame Offset present */
	bool next_channel;             /* Next Cluster Channel present */
	bool time_to_next;             /* Time to next present */
	uint8_t nb_period;             /* enum onrp_mac_nb_period */
	uint8_t cb_period;             /* enum onrp_mac_cb_period */
	uint8_t count_to_trigger;      /* code 0..15 (1, 2, … 256 times) */
	uint8_t rel_quality;           /* code 0..3 (0, 3, 6, 9 dB) */
	uint8_t min_quality;           /* code 0..3 */
	uint8_t clusters_max_tx_power; /* Table 6.2.1-3b code (4..15) */
	uint8_t frame_offset;          /* subslots (μ ≤ 4) */
	uint16_t next_cluster_channel;
	uint32_t time_to_next_us;
};

/* HARQ configuration octet (cl. 6.4.2.4, 6.4.2.5, 6.4.2.7, 6.4.2.8).
 * processes is the raw 3-bit code: the spec does not say whether it is
 * the count or count − 1 (digest 9.4); the MAC decides (impl.). */
struct onrp_mac_harq_cfg {
	uint8_t processes;      /* 3-bit code */
	uint8_t max_retx_delay; /* code 0..30 (0.105 … 500 ms) */
};

/* Setup cause, Table 6.4.2.4-2 (111 reserved). */
enum onrp_mac_setup_cause {
	ONRP_MAC_SETUP_INITIAL = 0,
	ONRP_MAC_SETUP_NEW_FLOWS,
	ONRP_MAC_SETUP_MOBILITY,
	ONRP_MAC_SETUP_REASSOC_ERROR,
	ONRP_MAC_SETUP_CHANNEL_CHANGE,
	ONRP_MAC_SETUP_MODE_CHANGE,
	ONRP_MAC_SETUP_PAGING_RESPONSE,
};

#define ONRP_MAC_MAX_FLOWS 6U  /* "Number of flows": 0..6 (111 is special) */
#define ONRP_MAC_FLOWS_ALL 7U  /* responses: all requested flows accepted */

/* Association Request message (cl. 6.4.2.4, Fig. 6.4.2.4-1). */
struct onrp_mac_assoc_req {
	uint8_t setup_cause;           /* enum onrp_mac_setup_cause */
	uint8_t n_flows;               /* 0..6 */
	bool power_const;
	bool ft_mode;                  /* the FT-mode fields below are present */
	bool current;                  /* Current Cluster Channel present (FT mode only) */
	struct onrp_mac_harq_cfg harq_tx;
	struct onrp_mac_harq_cfg harq_rx;
	uint8_t flow_ids[ONRP_MAC_MAX_FLOWS]; /* flow IE types 1..6 (Table 6.3.4-2) */
	uint8_t nb_period;             /* FT mode */
	uint8_t cb_period;             /* FT mode */
	uint16_t next_cluster_channel; /* FT mode */
	uint32_t time_to_next_us;      /* FT mode: from the receiving FT's previous Cluster Beacon */
	uint16_t current_cluster_channel; /* FT mode + current */
};

/* Reject Cause, Table 6.4.2.5-2 (6..15 reserved). */
enum onrp_mac_reject_cause {
	ONRP_MAC_REJECT_NO_RADIO_CAPACITY = 0,
	ONRP_MAC_REJECT_NO_HW_CAPACITY,
	ONRP_MAC_REJECT_SHORT_ID_CONFLICT,
	ONRP_MAC_REJECT_NON_SECURED,
	ONRP_MAC_REJECT_OTHER,
	ONRP_MAC_REJECT_SECURITY_ERROR,
};

/* Association Response message (cl. 6.4.2.5, Fig. 6.4.2.5-1). A reject
 * is 2 octets and uses only reject_cause / reject_timer. */
struct onrp_mac_assoc_resp {
	bool accepted;                 /* ACK/NACK */
	uint8_t reject_cause;          /* enum onrp_mac_reject_cause */
	uint8_t reject_timer;          /* code 0..8 (0 … 600 s) */
	bool harq_mod;                 /* HARQ octets present */
	struct onrp_mac_harq_cfg harq_rx; /* on air before harq_tx */
	struct onrp_mac_harq_cfg harq_tx;
	uint8_t n_flows;               /* 0..6, or ONRP_MAC_FLOWS_ALL */
	uint8_t flow_ids[ONRP_MAC_MAX_FLOWS];
	bool group;                    /* Group ID and Resource Tag present */
	uint8_t group_id;              /* 7 bit */
	uint8_t resource_tag;          /* 7 bit */
};

/* Release cause, Table 6.4.2.6-1 (11, 14, 15 reserved). */
enum onrp_mac_release_cause {
	ONRP_MAC_RELEASE_TERMINATION = 0,
	ONRP_MAC_RELEASE_MOBILITY = 1,
	ONRP_MAC_RELEASE_INACTIVITY = 2,
	ONRP_MAC_RELEASE_INCOMPATIBLE_CFG = 3,
	ONRP_MAC_RELEASE_NO_HW_RESOURCES = 4,
	ONRP_MAC_RELEASE_NO_RADIO_RESOURCES = 5,
	ONRP_MAC_RELEASE_BAD_RADIO = 6,
	ONRP_MAC_RELEASE_SECURITY_ERROR = 7,
	ONRP_MAC_RELEASE_SHORT_ID_CONFLICT_PT = 8,
	ONRP_MAC_RELEASE_SHORT_ID_CONFLICT_FT = 9,
	ONRP_MAC_RELEASE_NOT_ASSOCIATED = 10,
	ONRP_MAC_RELEASE_NOT_FT = 12,
	ONRP_MAC_RELEASE_OTHER = 13,
};

/* Association Release message (cl. 6.4.2.6), 1 octet. */
struct onrp_mac_assoc_release {
	uint8_t cause; /* enum onrp_mac_release_cause */
};

/* Radio Resource field, Tables 6.4.2.7-1 / 6.4.2.8-1. */
enum onrp_mac_radio_resource {
	ONRP_MAC_RR_NO_CHANGE = 0,
	ONRP_MAC_RR_MORE,
	ONRP_MAC_RR_LESS,
	ONRP_MAC_RR_RES_ALLOC_IE, /* a Resource Allocation IE follows */
};

/* Reconfiguration Request / Response message (cl. 6.4.2.7, 6.4.2.8),
 * same layout. Request: tx_harq / rx_harq = modify, n_flows 0..6.
 * Response: tx_harq / rx_harq = not accepted (counter-proposal follows),
 * n_flows 0..6 or ONRP_MAC_FLOWS_ALL. */
struct onrp_mac_reconfig {
	bool tx_harq;
	bool rx_harq;
	bool rd_capability;            /* an RD Capability IE follows */
	uint8_t n_flows;
	uint8_t radio_resource;        /* enum onrp_mac_radio_resource */
	struct onrp_mac_harq_cfg harq_tx;
	struct onrp_mac_harq_cfg harq_rx;
	struct {
		bool release;          /* 0 setup / reconfigure, 1 release */
		uint8_t flow_id;
	} flows[ONRP_MAC_MAX_FLOWS];
};

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_MSG_H_ */
