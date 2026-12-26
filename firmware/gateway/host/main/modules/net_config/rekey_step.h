// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * A key change's phases (doc/architecture.org K2) and what the owner does
 * at each tick (net_config_rekey.c): the MAC keys change by Key Index (TS
 * 103 636-4 6.4.3.1, "increase of the key index by one when taking a new
 * key in use"). Plain C, no ESP-IDF: tested on the PC (test/t_rekey.c).
 *
 *   NONE         one pair, the radio seals and opens with it;
 *   HANDING_OUT  the next pair (Key Index + 1 mod 4) beside it: the join
 *                server hands it to every node, the radio opens with both;
 *   GRACE        the radio seals with the new pair and still opens with
 *                the old one.
 * The numbers are NetworkState.Phase's (proto/cloud-uplink_001.proto).
 *
 * The nodes get the pair and the switch in the join server's updates, and
 * a gateway of a cloud sends none without a session with it
 * (join_server_may_send()); the nodes of a gateway that follows this one
 * get them only while that one is there. So neither a start nor a phase's
 * time goes on without: the phase would end with nodes that could not be
 * told, and they would lose the network.
 */

#pragma once

#include <stdbool.h>
#include <stdint.h>

typedef enum {
	REKEY_NONE = 0,
	REKEY_HANDING_OUT = 1,
	REKEY_GRACE = 2,
} rekey_phase_t;

typedef enum {
	REKEY_STAY,   /* nothing to do yet */
	REKEY_SWITCH, /* seal with the next pair: HANDING_OUT -> GRACE */
	REKEY_DONE,   /* the old pair goes: GRACE -> NONE */
} rekey_step_t;

/* What the join server's record says of one node: the pair it holds and
 * the one it seals with; seal: the Key Index the radio seals with. It has
 * all this phase gives it: in HANDING_OUT the next pair, in GRACE the new
 * one and the switch to it. */
bool rekey_node_done(rekey_phase_t phase, uint8_t holds, uint8_t seals, uint8_t seal);

/* What a start waits for, or a phase that stands still (K2). */
typedef enum {
	REKEY_GO = 0, /* nothing: it may go on now */
	/* The gateway has no session with its cloud: no node would get the
	 * new keys, nor a follower. A gateway without a cloud never waits. */
	REKEY_WAIT_CLOUD,
	/* A follower is away (the cloud's word): its nodes would not get them. */
	REKEY_WAIT_FOLLOWERS,
	/* A start only: the last change is in its grace, and a node has not
	 * changed over yet — or may not have, at a follower, whose nodes are
	 * not known here. A new change ends the grace, and that node would
	 * lose the network. At the latest until the grace is over. */
	REKEY_WAIT_SWITCH,
} rekey_wait_t;

/* Whether a phase's time runs (REKEY_GO), or what it stands still for.
 * may_send: updates go to the nodes; all_done: rekey_node_done() for every
 * node of the registry (none counts as all); followers: other gateways of
 * the network; followers_away: of these, not connected. Without updates it
 * runs only when no node waits for one: then the keys a removed node knows
 * go in time also without the cloud. */
rekey_wait_t rekey_stands(bool may_send, uint32_t followers, uint32_t followers_away,
			  bool all_done);

/* The time a phase ran: from one tick to the next, if it ran at both.
 * Begun anew at a phase's start, and at the gateway's: a phase it
 * restarted in may last longer, never shorter. */
typedef struct {
	int64_t at_us; /* the last tick */
	int64_t ran_us;
	bool ran; /* at the last tick */
} rekey_clock_t;

void rekey_clock_start(rekey_clock_t *c);
/* A tick; the seconds it ran so far. */
uint32_t rekey_clock_tick(rekey_clock_t *c, int64_t now_us, bool runs);

/* What a tick does, ran_s from the clock above: nothing while the phase
 * does not run; in HANDING_OUT, switch once every node is done or after
 * switch_s; in GRACE, done after grace_s. */
rekey_step_t rekey_step(rekey_phase_t phase, bool runs, uint32_t ran_s, bool all_done,
			uint32_t switch_s, uint32_t grace_s);

/* changing: in the grace, and a node may not have changed over yet. */
rekey_wait_t rekey_waits(bool may_send, uint32_t followers, uint32_t followers_away,
			 bool changing);
/* In words, for the log, the shell and the page: "the gateway has ...". */
const char *rekey_waits_str(rekey_wait_t w);

/* The Key Index after seal. */
uint8_t rekey_next(uint8_t seal);

/* The phase a pair of Key Indexes shows (a network taken over, a store
 * from before the phases were kept): no second pair (0xFF) NONE; the
 * next one HANDING_OUT; any other GRACE (it goes after the grace). */
rekey_phase_t rekey_phase_of(uint8_t seal, uint8_t other);
