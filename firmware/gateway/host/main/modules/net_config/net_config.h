// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/**
 * @file net_config.h
 * @brief The OpenNR+ network this gateway runs, for its radio.
 *
 * The network lives in its gateway (doc/architecture.org J3): the host
 * makes it at its first start (net_config_make.c) and keeps it in NVS;
 * adding or removing a cloud changes nothing in it. Its parts, pushed to
 * the radio at every link-up, `?F` and change (doc/gateway/host-link.org):
 *   - the network: Network ID, the sink's Long RD ID, the MAC keys, the
 *     channel — the `!F` frame;
 *   - the MAC configuration (rule C2, doc/stack/mac.org): stored, the
 *     cloud's onrp.cfg.MacConfig — the fields the operator set. The host
 *     is the master of what the network runs: its starting values with
 *     those changes on top (net_config_cfg(), the one place that works it
 *     out), sent whole to the radio — `!C`;
 *   - the join part: the network's join key and the block of Long RD IDs
 *     of its nodes, for the join server (net_config_join.c,
 *     NETCFG_EVENT_JOIN when it changes);
 *   - the rekey part: the Key Index and a second pair during a key change
 *     (K2) — `!K`; the owner runs the change (net_config_rekey.c).
 * What the gateway takes of its cloud's NetworkConfig on tb/<gw>/network
 * goes by its role (net_config_mqtt.c): an owner the settings and the
 * requests, a follower the whole network of the gateway it follows. The
 * owner reports the network to its cloud (NetworkState,
 * net_config_state.c). The dev shell `radio-net set` writes the network
 * part by hand (a bench).
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

#include "esp_err.h"

#include <onrp/mac/config_pb.h>

#define NET_CONFIG_KEY_LEN     16

/* The network part: `!F`. */
typedef struct {
	uint32_t network_id;
	uint32_t sink_long_rd_id;
	uint8_t  key_cipher[NET_CONFIG_KEY_LEN];
	uint8_t  key_integrity[NET_CONFIG_KEY_LEN];
	uint16_t channel;    /* 0 = the radio scans */
} net_config_net_t;

/* The MAC configuration part as stored: what the cloud
 * changed — an encoded onrp.cfg.MacConfig, numbered, never by name; its
 * version its own field (up only when the MAC settings change: what the
 * nodes are sent by). */
typedef struct {
	uint32_t version; /* the MacConfig's, 0: none from the cloud */
	uint16_t len;     /* 0: none set, the starting values */
	uint8_t  pb[ONRP_MAC_CFG_PB_MAX];
} net_config_mac_t;

/* The join part, and what the join server tells each node (C1). Without
 * a key the join server uses its own (join/sk); without a block the
 * Long RD IDs from 0x0100 up. */
#define NET_CONFIG_JOIN_KEY_LEN 32
typedef struct {
	bool     has_key;
	uint8_t  key[NET_CONFIG_JOIN_KEY_LEN]; /* P-256 private key; never logged */
	uint32_t long_first, long_last;        /* 0, 0: no block */
	uint32_t report_interval_s;            /* 0: the join server's default */
} net_config_join_t;

/* The rekey part (doc/architecture.org K2): the Key Index of the
 * `!F` pair and, during a rekey, a second pair — the next one while it is
 * handed out, the previous one in the grace after the switch. */
#define NET_CONFIG_KEY_NONE 0xFFu
typedef struct {
	uint8_t seal_index;  /* of net_config_net_t's pair */
	uint8_t other_index; /* NET_CONFIG_KEY_NONE: none */
	uint8_t other_cipher[NET_CONFIG_KEY_LEN];
	uint8_t other_integrity[NET_CONFIG_KEY_LEN];
} net_config_keys_t;

esp_err_t net_config_init(void);

/* The stored network part. false (and *out zeroed) if none is stored. */
bool net_config_net_get(net_config_net_t *out);
/* Store the network part (NVS) and push `!F` now — by hand, a bench (the
 * dev shell's `radio-net`). NULL clears it (the radio then gets an
 * all-zero `!F` and keeps its MAC down; the next start makes a network). */
esp_err_t net_config_net_set(const net_config_net_t *net);

/* The stored MAC configuration: the cloud's changes, as the nodes are
 * sent them. false (and *out empty) if none. */
bool net_config_mac_get(net_config_mac_t *out);
/* The network's MAC configuration (rule C2, net_config_cfg.c): the host's
 * starting values — its settings file's — with the cloud's stored changes
 * on top, validated; changes that are not valid: the starting values
 * (said once). The one place it is worked out: the join server takes it
 * from here, the radio gets it whole (`!C`). */
void net_config_cfg(struct onrp_mac_cfg *c);
/* The starting values alone: "initial" in the gateway's settings report,
 * and the channel when the cloud names none. */
void net_config_cfg_initial(struct onrp_mac_cfg *c);
/* The stored join part. false (and *out zeroed) if none. */
bool net_config_join_get(net_config_join_t *out);
/* The stored rekey part; none stored: Key Index 0, no second pair. */
void net_config_keys_get(net_config_keys_t *out);
/* The network part and the rekey part as they belong together, never
 * halfway through a key change, for what a node is given; *pairs: the
 * count below that goes with them. false: no network. Any task (it may
 * wait for a change to be stored). */
bool net_config_keys_all(net_config_net_t *net, net_config_keys_t *keys, unsigned int *pairs);
/* Counts the pairs that another one took the place of, since the start. A
 * node given a pair read under a lower count may hold the pair from
 * before under the same Key Index: it does not count as holding it. */
unsigned int net_config_pairs(void);
/* The newest pair the nodes must hold: the second one while it
 * is handed out (its index the sealing one + 1 mod 4), else the sealing
 * one; *seal the sealing one's index, *pairs as above. false: no keys. */
bool net_config_keys_newest(uint8_t *index, uint8_t cipher[NET_CONFIG_KEY_LEN],
                            uint8_t integrity[NET_CONFIG_KEY_LEN], uint8_t *seal,
                            unsigned int *pairs);

/* Store all four parts, push `!F`, `!K` and `!C`, and publish
 * NETCFG_EVENT_JOIN / NETCFG_EVENT_KEYS / NETCFG_EVENT_MAC if those parts
 * changed. */
esp_err_t net_config_set(const net_config_net_t *net, const net_config_mac_t *mac,
                         const net_config_join_t *join, const net_config_keys_t *keys);

/* What the gateway takes of its cloud's NetworkConfig (J3; NVS
 * radio/role). A gateway that replaces a dead one (NetworkConfig RESTORE)
 * takes its network and is an owner from then on. */
typedef enum {
	NET_CONFIG_OWNER = 0,    /* it runs its own network: a fresh gateway */
	NET_CONFIG_FOLLOWER = 1, /* it runs another gateway's network */
} net_config_role_t;

net_config_role_t net_config_role(void);

/* The network goes: a follower's when it leaves its cloud, and the one of
 * a board whose cloud put a new board in its place with that network
 * (rule G1, cloud/hello.c). Erased from NVS (the radio stops it), the
 * join server drops its nodes, their records and the log
 * (NETCFG_EVENT_LEFT), nothing of its key change stays (K2), and the
 * gateway makes a network of its own as at a first start, role OWNER.
 * why: for the log. ESP_OK, or why no new network was made (logged; the
 * next start makes one). Any task. */
esp_err_t net_config_leave(const char *why);

/* A key change of the network (K2), as the owner runs it. */
#define NET_CONFIG_REASON_MAX 32 /* with the NUL: NetworkState.reason */
typedef struct {
	uint8_t phase;   /* rekey_phase_t: NONE, HANDING_OUT, GRACE */
	uint32_t age_s;  /* since the phase began (since the start, if it restarted in it) */
	char reason[NET_CONFIG_REASON_MAX];
	uint32_t requests; /* the cloud's NetworkConfig.rekey_requests taken */
	bool waiting;      /* a start waits; for what: */
	uint8_t waits_for; /* rekey_wait_t (rekey_step.h) */
	char waiting_reason[NET_CONFIG_REASON_MAX];
	uint8_t stands_for; /* rekey_wait_t: the phase stands still for the cloud or
			     * a follower, without them nodes cannot be sent
			     * keys; REKEY_GO: it goes on */
	uint32_t followers, followers_away; /* the cloud's NetworkConfig's */
} net_config_rekey_t;

void net_config_rekey_get(net_config_rekey_t *out);

/* Start a key change (a node removed, the page's or the shell's request,
 * the cloud's): a grace under way ends first; the next pair (Key Index +
 * 1 mod 4, random) beside the one the radio seals with — the join server
 * hands it out (NETCFG_EVENT_KEYS), the radio opens with both (`!K`).
 * One that hands its pair out starts over with a new pair, for every node.
 * It waits while the nodes could not all be told — a gateway with a cloud
 * and no session with it, a follower away, nodes that have not changed
 * over since the last change (rekey_wait_t) — and starts by itself after.
 * reason: a few words, for the cloud (cut at NET_CONFIG_REASON_MAX - 1
 * octets). ESP_OK started; ESP_ERR_NOT_FINISHED it waits
 * (net_config_rekey_get(): waits_for; REKEY_GO: the flash took no new
 * keys, tried again); ESP_ERR_INVALID_STATE a follower (its key changes
 * come from the owner) or no network. Any task. */
esp_err_t net_config_rekey_start(const char *reason);
/* A key change will be due: noted in NVS as a start that waits, before
 * what makes it due is done (a node removed), so that a power loss in
 * between does not lose it. net_config_rekey_start() follows. A follower:
 * nothing. Any task. */
void net_config_rekey_due(const char *reason);

/* A network taken over as this gateway's own: from a dead gateway's
 * backup (modules/backup) or the cloud's NetworkConfig RESTORE. */
typedef struct {
	uint32_t network_id;      /* TS 103 636-4 4.2.3.1: neither part zero */
	uint32_t sink_long_rd_id; /* 1 .. 0xFFFFFFFD (4.2.3.2) */
	uint32_t long_first, long_last; /* the nodes' block: within 1 .. 0xEFFF */
	uint8_t join_key[NET_CONFIG_JOIN_KEY_LEN]; /* P-256 private key */
	bool has_keys; /* false: new MAC keys, Key Index 0, no second pair */
	uint8_t key_cipher[NET_CONFIG_KEY_LEN], key_integrity[NET_CONFIG_KEY_LEN];
	net_config_keys_t keys; /* with has_keys: their Key Index, a second pair */
	/* The network's settings with their version (the nodes go by it);
	 * NULL: the gateway's. */
	const net_config_mac_t *settings;
} net_config_adopt_t;

/* Take it: stored with the channel and the report interval the gateway
 * has, the MAC configuration given or the gateway's, the role OWNER, a key change under way from
 * the keys (none, or the phase the second pair shows); the radio starts
 * the network again (`!F`, `!K`, `!C`), the join server takes its join
 * key. ESP_OK; ESP_ERR_INVALID_STATE the gateway has nodes in its
 * registry; ESP_ERR_INVALID_ARG a value out of its range; an NVS error.
 * Any task. */
esp_err_t net_config_adopt(const net_config_adopt_t *a, const char *why);

/* Something the cloud is shown of the network changed — its nodes among
 * them: the owner's NetworkState goes to the cloud again, on the bus
 * task (net_config_state.c; one pending at a time). Any task. */
void net_config_state_changed(void);
