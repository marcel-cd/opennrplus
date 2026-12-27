// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A join server and nodes in memory for the robustness tests with random
 * input, as tests/flow/src/harness.c has them for the unit tests. Their
 * keys come from the stand-in's random numbers: the same at every run.
 * A world of them is one block of memory and may be copied as a whole
 * back to where it was made (its pointers point into itself).
 */

#ifndef WORLD_H_
#define WORLD_H_

#include <onrp/join/jrc.h>
#include <onrp/join/pledge.h>

#define WORLD_REPLY_MS    60000U
#define WORLD_UNPROVEN_MS (WORLD_REPLY_MS + WORLD_REPLY_MS / 2U)
#define WORLD_SESSION_MS  180000U
#define WORLD_ATTEMPTS    3U
/* Where the worlds' clocks start: 33 s before the 32-bit count of
 * milliseconds comes round, so every join here runs across that. */
#define WORLD_START_MS    0xFFFF8000U

struct world_node {
	uint8_t sk[32], x[32], y[32], eui64[8], cred[ONRP_EDHOC_CRED_MAX];
	size_t cred_len;
	struct onrp_pledge_cfg cfg;
	struct onrp_pledge p;
};

struct world_net {
	uint8_t sk[32], x[32], y[32], cred[ONRP_EDHOC_CRED_MAX], kid;
	size_t cred_len;
	struct onrp_jrc_cfg cfg;
	struct onrp_jrc jrc;
	struct onrp_jrc_waiting waiting[ONRP_JRC_WAITING];
	/* admit(): the node it knows (EUI-64 and key) gets "pending" this
	 * many times and then "ok"; every other key gets `other`. */
	uint8_t known_eui64[8], known_x[32], known_y[32];
	unsigned int pending;
	enum onrp_cojp_status other;
	uint32_t network_id; /* in its "ok" */
	/* What happened: admit() calls, those for the known node, joined()
	 * calls, the events by kind; the context admit() saw last and the
	 * one of the last joined(). */
	unsigned int admits, admits_known, joined, events[3];
	struct onrp_oscore admit_osc, joined_osc;
	struct onrp_jrc_node joined_node;
};

void world_net_make(struct world_net *n, uint8_t kid);
/* A node whose EUI-64 ends with last_octet. */
void world_node_make(struct world_node *d, uint8_t last_octet);
void world_net_knows(struct world_net *n, const struct world_node *d);

/*
 * The message in msg (len octets) goes from the node to the join server,
 * the answer back to the node, and so on, at most max messages. What
 * would go next is left in msg (ONRP_COJP_MSG_MAX octets): its length, 0
 * when one side had nothing to send.
 */
size_t world_carry(struct world_node *d, struct world_net *n, uint64_t via, uint64_t peer,
		   uint32_t now_ms, uint8_t *msg, size_t len, unsigned int max);
/* The node starts a join and its messages are carried to the end. */
void world_join(struct world_node *d, struct world_net *n, uint64_t via, uint64_t peer,
		uint32_t now_ms);
/* A node in the middle of a join goes on until it has joined or given up:
 * its timers run (*now_ms moves on) and its messages are carried. */
void world_go_on(struct world_node *d, struct world_net *n, uint64_t via, uint64_t peer,
		 uint32_t *now_ms);
/* Every place of the join server is free and holds nothing. */
bool world_net_empty(const struct world_net *n);

#endif /* WORLD_H_ */
