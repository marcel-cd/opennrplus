// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OpenNR+ MAC network configuration (doc/architecture.org, C2): the MAC
 * timings and options that no value in their safe range can break,
 * versioned, held by the cloud; the firmware carries their initial
 * values (the settings file, firmware/conf/; doc/stack/mac.org,
 * "Configuration"). It applies at runtime (onrp_mac_config_set(),
 * <onrp/mac/core.h>). What would break a running network is not here:
 * struct onrp_mac_fixed. Plain C.
 *
 * Values are kept in the units the keys are named in; derive() turns
 * them into what the MAC runs on and signals over the air.
 */

#ifndef ONRP_MAC_CONFIG_H_
#define ONRP_MAC_CONFIG_H_

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Layout of struct onrp_mac_cfg; bumped whenever a field changes. */
#define ONRP_MAC_CFG_FORMAT 8U /* The hold, the search pause */

/* Airtime profile fields the configuration sets
 * (<onrp/mac/airtime.h>): at most this many; the others keep their
 * profile's value. */
#define ONRP_MAC_AIRTIME_KV_MAX 16U
#define ONRP_MAC_PART_MIN  2U /* UL / DL part of a dedicated slot, subslots */
#define ONRP_MAC_PART_MAX  8U

/* The network's fixed settings (doc/architecture.org C2): set
 * when building (the settings file, firmware/conf/), given to the MAC
 * once with its environment (struct onrp_mac_env, <onrp/mac/core.h>).
 * Nothing changes them while it runs: a change would break the network.
 * onrp_mac_fixed_check() says whether they fit together. */
struct onrp_mac_fixed {
	/* PLCF MCS (TS 103 636-3 Table A-1), 0..4. FT: of everything it
	 * sends and every link (the Association Response names it). PT: the
	 * highest it takes (its RD Capability); it sends at its FT's — the
	 * beacon's until associated, then the link's. */
	uint8_t mcs;
	/* FT: subslots of a link's UL and DL part where its airtime profile
	 * leaves the length open (0). Its transport block at `mcs` fits
	 * ONRP_PHY_RX_MAX_LEN. */
	uint8_t part_len;
	/* FT: subslots of the random access door (RACH IE Length); a part by
	 * random access takes at most half of it, so it holds two parts. */
	uint8_t door;
	/* MAC security mode: 0 none, 1 mode 1 (S1, 5.9.1). */
	uint8_t security;
};

/* 0, or -EINVAL with the reason in *why (if why != NULL). */
int onrp_mac_fixed_check(const struct onrp_mac_fixed *f, const char **why);

/* mesh.cost (doc/stack/mesh.org section 3). */
enum onrp_mac_cost {
	ONRP_MAC_COST_QUALITY = 0, /* 8 per transmission a block needs, measured */
	ONRP_MAC_COST_HOPS = 1,    /* 8 per link, whatever the link */
};

struct onrp_mac_cfg {
	uint16_t format;   /* ONRP_MAC_CFG_FORMAT */
	uint32_t version;  /* network configuration version (cloud); 0 = firmware defaults */
	struct {
		uint16_t cluster_period_ms; /* Cluster Beacon period (6.4.2.3, Table 6.4.2.2-1) */
		uint16_t network_period_ms; /* Network Beacon period (6.4.2.2, Table 6.4.2.2-1) */
		/* The network's beacon channel (5.1.5), 0: none. Every parent
		 * sends its Network Beacon there too; a node that searches
		 * listens there first. */
		uint16_t network_channel;
		/* Cluster Beacon mobility / selection fields (6.4.2.3,
		 * Table 6.4.2.3-1): countToTrigger (times), RelQuality and
		 * MinQuality (dB; MIN_QUALITY gates the PT's FT choice,
		 * 5.1.4). */
		uint16_t count_to_trigger;
		uint8_t rel_quality_db;
		uint8_t min_quality_db;
	} beacon;
	struct {
		uint8_t every_frames;  /* RACH IE Repeat 01 + Repetition (6.4.3.4) */
		uint8_t cw_min_sig;    /* RACH IE CW Min sig / CW Max sig */
		uint8_t cw_max_sig;
	} rach;
	struct {
		/* The airtime profile fields set (C2): by numbers. */
		uint8_t n;
		struct {
			uint8_t profile; /* struct onrp_airtime_profile id */
			uint8_t field;  /* enum onrp_airtime_field */
			int32_t value;
		} kv[ONRP_MAC_AIRTIME_KV_MAX];
	} airtime;
	struct {
		/* The mesh (doc/stack/mesh.org; rules E1, A1): routers
		 * a parent appoints among its children (<= max_children); a
		 * node says it can route only while its cost through its parent
		 * is at most router_max_cost; the cost counts a link's
		 * transmissions (quality) or 8 per link (hops). */
		uint8_t routers_per_parent;
		uint8_t router_max_cost;
		uint8_t cost;          /* enum onrp_mac_cost */
		/* A router without a child this long gives the role back; one
		 * made on need waits for its first child search_pause_max_s
		 * and two passes (E1). */
		uint16_t router_idle_s;
		/* A cell announces a channel change this long before it changes
		 * (rule F1, ft_chmove.c). */
		uint16_t channel_lead_s;
		/* A router that lost its parent holds its children this long
		 * before it lets them go (rule H1). */
		uint16_t orphan_hold_s;
		/* The pause between search passes that found nothing doubles
		 * up to this; 0: no pause (doc/stack/mesh.org section 6). */
		uint32_t search_pause_max_s;
		/* A router looks around for a better parent: every channel
		 * within scan_interval_s (0: never); it moves when its cost
		 * through another is lower by more than move_gain, or lower
		 * at all for move_after_s (doc/stack/mesh.org section 7). */
		uint16_t scan_interval_s;
		uint8_t move_gain;
		uint16_t move_after_s;
		/* Downlink by source routes (rule D1). On (1): a node
		 * registers its parent with the sink, again each
		 * sr_validity_s (a Table 6.4.3.16-1 value), and the sink
		 * writes the path. Off (0): no registrations, every downlink
		 * flooded down the tree. */
		uint8_t source_routing;
		uint32_t sr_validity_s;
	} mesh;
	struct {
		/* FT: children it accepts (<= ONRP_MAC_CHILD_LIMIT; a cell
		 * takes at most its table, ONRP_MAC_CHILD_MAX); more get
		 * reject cause "no sufficient HW capacity" (Table 6.4.2.5-2). */
		uint8_t max_children;
		/* rejectTime of a reject (Table 6.4.2.5-2 code); also the
		 * PT's pause after the FT released it (impl.). */
		uint16_t reject_time_s;
	} assoc;
	struct {
		/* FT, security.mode 1: children it accepts without MAC
		 * security at a time, for the join only (pledges);
		 * 0: none, a plain request is rejected (cause 3). */
		uint8_t max_pledges;
		/* ... and how long one may stay before the FT releases it. */
		uint16_t pledge_time_s;
		/* The join protocol (doc/join/protocol.org), not the MAC's: the
		 * join server's Local window (J2) and session lifetime, the
		 * retry_after_s it gives a pending pledge; the pledge's wait
		 * for an answer, its EDHOC runs per network, and how long it
		 * searches for a network that announces joining. */
		uint16_t window_s;
		uint16_t session_s;
		uint16_t retry_after_s;
		uint16_t reply_s;
		uint8_t attempts;
		uint16_t search_s;
	} join;
	struct {
		/* The rekey (K2), not the MAC's either: the join
		 * server's wait before it hands a node the next pair again
		 * (gateway host); how long the cloud hands it out before the
		 * gateways seal with it, and how long they still open with the
		 * old one after (the cloud). */
		uint16_t retry_s;
		uint16_t switch_s;
		uint16_t grace_s;
	} rekey;
	struct {
		uint16_t ul_period_s;  /* Association Control ULPeriod (6.4.3.18) */
		uint8_t forget_after;  /* UL periods without a frame until a child is dropped */
	} keepalive;
	struct {
		int8_t tx_power_dbm;   /* PLCF TX power (Table 6.2.1-3a), Clusters Max TX Power */
		uint16_t channel;      /* absolute carrier (TS 103 636-2); 0 = scan band 1 */
	} radio;
	struct {
		uint8_t max_retx;      /* HARQ retransmissions per TB */
	} harq;
	struct {
		/* T2 (time sync through the ACK): the fixed guard of the
		 * windows on the allocation, sized from measured jitter
		 * (doc/architecture.org T2; capped by the radio's gap). */
		uint16_t guard_us;
		/* PT: UL periods without a correction until it follows the
		 * Cluster Beacons again (impl.). */
		uint8_t fallback_after;
	} t2;
	struct {
		uint8_t max_missed;    /* appointments missed in a row = link lost; answers:
					* and none for as many Cluster Beacon periods */
		/* PT with a slot: keep-alive periods without an answered uplink
		 * = link lost — also when it sent nothing (impl.). */
		uint8_t unanswered_after;
	} loss;
};

/* What the MAC runs on, derived from a valid configuration. */
struct onrp_mac_params {
	uint32_t cluster_period_frames; /* 10 ms frames between Cluster Beacons */
	uint32_t network_period_frames; /* ... between Network Beacons */
	uint8_t cb_period_code;         /* Table 6.4.2.2-1 codes */
	uint8_t nb_period_code;
	uint8_t count_to_trigger_code;  /* Table 6.4.2.3-1 codes */
	uint8_t rel_quality_code;
	uint8_t min_quality_code;
	uint8_t tx_power_code;          /* Table 6.2.1-3a */
	/* The MCS it sends at now (not from the configuration: struct
	 * onrp_mac_fixed; a PT: its FT's, see there). */
	uint8_t mcs;
	/* Cluster channel; 0 = select by scan (FT, 5.1.2) / search every
	 * candidate channel (PT, 5.1.4). */
	uint16_t carrier;
	uint8_t reject_timer_code;      /* Table 6.4.2.5-2 */
	uint8_t ul_period_code;         /* Table 6.4.3.18-1 */
};

/* Profile p's link with c's values for its tunable fields (set
 * by name: onrp_mac_cfg_key_set(), "airtime.<profile>.<field>"). */
struct onrp_airtime_profile;
struct onrp_airtime_link;
void onrp_mac_cfg_airtime_link(const struct onrp_mac_cfg *c, const struct onrp_airtime_profile *p,
			       struct onrp_airtime_link *out);

/* The firmware defaults (doc/stack/mac.org, Configuration). */
void onrp_mac_cfg_defaults(struct onrp_mac_cfg *c);

/* 0, or -EINVAL with the reason in *why (if why != NULL). */
int onrp_mac_cfg_validate(const struct onrp_mac_cfg *c, const char **why);

/* Validate and derive the run-time parameters; 0 or -EINVAL. */
int onrp_mac_cfg_derive(const struct onrp_mac_cfg *c, struct onrp_mac_params *p,
			const char **why);

/* The keys by name, as in doc/stack/mac.org ("beacon.cluster_period_ms",
 * "radio.channel", …): for people, the shells. Settings travel only as
 * MacConfig (<onrp/mac/config_pb.h>, rule C2). set: -ENOENT unknown key,
 * -ERANGE the value does not fit the field (the whole configuration is
 * checked only by onrp_mac_cfg_validate()). name: the i-th key, NULL past
 * the last; the registered airtime profiles' tunable fields come after
 * the fixed keys, their names in a buffer the next call overwrites. */
int onrp_mac_cfg_key_set(struct onrp_mac_cfg *c, const char *key, int32_t value);
int onrp_mac_cfg_key_get(const struct onrp_mac_cfg *c, const char *key, int32_t *value);
const char *onrp_mac_cfg_key_name(unsigned int i);

#ifdef __cplusplus
}
#endif

#endif /* ONRP_MAC_CONFIG_H_ */
