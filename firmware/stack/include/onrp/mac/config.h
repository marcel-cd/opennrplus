// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ MAC network configuration (doc/architecture.md, C2): every
 * MAC timing and option, versioned, held by the cloud; the firmware
 * carries only the defaults (doc/stack/mac.md, "Configuration"). It
 * reaches a node by unicast (C1) and applies at runtime
 * (onrp_mac_config_set(), <onrp/mac/core.h>). Plain C.
 *
 * Values are kept in the units the keys are named in; derive() turns
 * them into what the MAC runs on and signals over the air.
 */

#ifndef ONRP_MAC_CONFIG_H_
#define ONRP_MAC_CONFIG_H_

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Layout of struct onrp_mac_cfg; bumped whenever a field changes. */
#define ONRP_MAC_CFG_FORMAT 1U

struct onrp_mac_cfg {
	uint16_t format;   /* ONRP_MAC_CFG_FORMAT */
	uint32_t version;  /* network configuration version (cloud); 0 = firmware defaults */
	struct {
		uint16_t cluster_period_ms; /* Cluster Beacon period (6.4.2.3, Table 6.4.2.2-1) */
		uint16_t network_period_ms; /* Network Beacon period (6.4.2.2, Table 6.4.2.2-1) */
	} beacon;
	struct {
		uint8_t every_frames;  /* RACH IE Repeat 01 + Repetition (6.4.3.4) */
		uint8_t length_slots;  /* RACH IE Length */
		uint8_t cw_min_sig;    /* RACH IE CW Min sig / CW Max sig */
		uint8_t cw_max_sig;
	} rach;
	struct {
		uint8_t repeat_frames_battery;       /* Resource Allocation Repetition (6.4.3.3) */
		uint8_t listen_every_battery;        /* use every n-th occurrence (impl.) */
		uint8_t repeat_frames_mains;
		uint8_t repeat_frames_router_parent;
	} alloc;
	struct {
		uint16_t ul_period_s;  /* Association Control ULPeriod (6.4.3.18) */
		uint8_t forget_after;  /* UL periods without a frame until a child is dropped */
	} keepalive;
	struct {
		int8_t tx_power_dbm;   /* PLCF TX power (Table 6.2.1-3a), Clusters Max TX Power */
		uint8_t mcs;           /* PLCF MCS */
		uint16_t channel;      /* absolute carrier (TS 103 636-2); 0 = scan band 1 */
	} radio;
	struct {
		uint8_t max_retx;      /* HARQ retransmissions per TB */
	} harq;
	struct {
		uint8_t max_missed;    /* appointments missed in a row = link lost */
	} loss;
	struct {
		uint8_t mode;          /* MAC security mode: 0 none, 1 mode 1 (S1, 5.9.1) */
	} security;
};

/* What the MAC runs on, derived from a valid configuration. */
struct onrp_mac_params {
	uint32_t cluster_period_frames; /* 10 ms frames between Cluster Beacons */
	uint8_t cb_period_code;         /* Table 6.4.2.2-1 codes */
	uint8_t nb_period_code;
	uint8_t tx_power_code;          /* Table 6.2.1-3a */
	uint8_t mcs;
	/* Carrier for operations; 0 = the PHY's configured one (until the
	 * scan picks one, 4.2d). */
	uint16_t carrier;
};

/* The firmware defaults (doc/stack/mac.md, Configuration). */
void onrp_mac_cfg_defaults(struct onrp_mac_cfg *c);

/* 0, or -EINVAL with the reason in *why (if why != NULL). */
int onrp_mac_cfg_validate(const struct onrp_mac_cfg *c, const char **why);

/* Validate and derive the run-time parameters; 0 or -EINVAL. */
int onrp_mac_cfg_derive(const struct onrp_mac_cfg *c, struct onrp_mac_params *p,
			const char **why);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_CONFIG_H_ */
