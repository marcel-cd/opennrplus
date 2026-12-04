// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * join_client — the node joins a network (plan 01, 5.2; doc/join/protocol.org;
 * doc/architecture.org J1, J2, K1). The join intent (the button,
 * join_button.c, or `join start`) restarts the MAC as a pledge — a
 * member's only to its own network, else to every network that
 * announces joining (5.2c, join_run.c); once it is associated the pledge
 * (firmware/join pledge.h) runs EDHOC and the CoJP Join Request over the
 * join link. Joined: the MAC keys, Network ID,
 * Long RD ID and the network's join key are stored (join_store.h,
 * node_mac_store.h) and the PT starts again, secured, with its own Long
 * RD ID. The protocol runs on the join thread, never in the PHY event
 * thread or the MAC's work queue.
 *
 * Without CONFIG_ONRP_NODE_JOIN (the measurement builds) the calls are
 * stubs.
 */

#ifndef JOIN_CLIENT_H_
#define JOIN_CLIENT_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#if defined(CONFIG_ONRP_NODE_JOIN)

#include <onrp/join/pledge.h>

/* After node_mac_init() and node_mac_store_init(): the stored membership
 * (its Long RD ID to the MAC). */
int join_client_init(void);
/* The Network ID for the PHY: the joined network's, else `fallback`. */
uint32_t join_client_network_id(uint32_t fallback);
/* A member of a network (its membership stored). */
bool join_client_member(void);
/* The Join Response's report interval (C1, plan 5.3); 0: none given. */
uint32_t join_client_report_interval_s(void);

/* The join intent: a join as a pledge now. -EALREADY: one runs. */
int join_client_start(void);
void join_client_stop(void);
/* Leave the network: membership, pinned key and MAC keys forgotten,
 * the temporary Long RD ID again. */
int join_client_forget(void);

/* From the MAC (its lock held, PHY event thread or work queue): only
 * queued. The PT associated (up) or lost the association. */
void join_client_on_assoc(bool up);
/* A message on the CoJP endpoint while a pledge. */
void join_client_on_cojp(const uint8_t *data, size_t len);
/* One on the CoJP endpoint while a member: the join server's Parameter
 * Update (plan 5.5), queued for the join thread. */
void join_client_on_member_cojp(const uint8_t *data, size_t len);

struct join_client_info {
	bool joined;
	bool running;
	bool searching;         /* not associated yet (5.2c) */
	uint32_t search_left_s; /* until join.search_s ends the join */
	uint8_t excluded;       /* networks that refused it, this join */
	enum onrp_pledge_state state;
	int err;
	uint32_t network_id, long_rd_id;
	char net_fp[33]; /* the pinned network key's fingerprint */
	size_t stack_unused;
};

void join_client_info(struct join_client_info *out);

#else

static inline int join_client_init(void)
{
	return 0;
}

static inline uint32_t join_client_network_id(uint32_t fallback)
{
	return fallback;
}

static inline void join_client_on_assoc(bool up)
{
	(void)up;
}

static inline void join_client_on_member_cojp(const uint8_t *data, size_t len)
{
	(void)data;
	(void)len;
}

static inline void join_client_on_cojp(const uint8_t *data, size_t len)
{
	(void)data;
	(void)len;
}

#endif /* CONFIG_ONRP_NODE_JOIN */

#endif /* JOIN_CLIENT_H_ */
