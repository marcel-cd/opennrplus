// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* A join server and pledges in memory, for the flow tests. */

#ifndef HARNESS_H_
#define HARNESS_H_

#include <onrp/join/jrc.h>
#include <onrp/join/pledge.h>

#define SESSION_MS 180000U
#define REPLY_MS   60000U
#define UNPROVEN_MS (REPLY_MS + REPLY_MS / 2U)
#define ATTEMPTS   3U

struct net {
	uint8_t sk[32], x[32], y[32], cred[ONRP_EDHOC_CRED_MAX], kid;
	size_t cred_len;
	struct onrp_jrc_cfg cfg;
	struct onrp_jrc jrc;
	struct onrp_jrc_waiting waiting[4U * ONRP_JRC_WAITING]; /* ONRP_JRC_WAITING in use */
	uint64_t via; /* the path carry() takes; 0: the join server's own radio */
	/* admit(): the answers in turn, then ok */
	enum onrp_cojp_status verdict[4];
	unsigned int n_verdict, calls;
	uint32_t retry_after_s; /* pending: 0 uses 30 s */
	struct onrp_jrc_node last;
	unsigned int events[3];
	struct onrp_oscore admit_osc; /* what admit() saw last */
	/* joined(): the context of the last node that got "ok" */
	struct onrp_oscore joined_osc;
	unsigned int joined;
};

struct node {
	uint8_t sk[32], x[32], y[32], eui64[8], cred[ONRP_EDHOC_CRED_MAX];
	size_t cred_len;
	struct onrp_pledge_cfg cfg;
	struct onrp_pledge p;
};

/* Message sizes of the last carry(), in order. */
extern size_t carried[8];

void make_net(struct net *n);
void make_node(struct node *d, uint8_t last_octet);
/* Carry `msg` from the pledge to the join server and the answers back
 * and forth until one side has nothing to send. Bit i of drop: the i-th
 * message is lost. The number of messages handed on. */
unsigned int carry(struct node *d, struct net *n, uint64_t peer, uint32_t now_ms,
		   const uint8_t *msg, size_t len, uint32_t drop);
/* Start the pledge and carry. */
unsigned int join(struct node *d, struct net *n, uint64_t peer, uint32_t now_ms, uint32_t drop);

#endif /* HARNESS_H_ */
