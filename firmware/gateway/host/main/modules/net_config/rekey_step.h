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

/* What a tick does: in HANDING_OUT, switch once every node holds the next
 * pair (all_hold: every node of the registry, none counts as all) or
 * switch_s after the phase began; in GRACE, done grace_s after it began.
 * age_s: seconds since the phase began. */
rekey_step_t rekey_step(rekey_phase_t phase, uint32_t age_s, bool all_hold, uint32_t switch_s,
			uint32_t grace_s);

/* A key change may start now (K2): the owner has no followers (a gateway
 * without a cloud has none), or every one of them is reached
 * (followers_away 0, the cloud's word) and the owner has its session with
 * the cloud, through which the followers get the new keys. Otherwise the
 * start waits — the new keys would not reach an away follower's nodes. */
bool rekey_may_start(uint32_t followers, uint32_t followers_away, bool session);

/* The Key Index after seal. */
uint8_t rekey_next(uint8_t seal);

/* The phase a pair of Key Indexes shows (a network taken over, a store
 * from before the phases were kept): no second pair (0xFF) NONE; the
 * next one HANDING_OUT; any other GRACE (it goes after the grace). */
rekey_phase_t rekey_phase_of(uint8_t seal, uint8_t other);
