// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   peer_hold.h
 * @brief  Messages between nodes under different gateways, held while the
 *         cloud is out of reach, each only as long as its life has left
 *         (rule D2; plain C, tested on the PC: test/t_peer_hold.c).
 *
 * A record is the radio's frame (`N` or `W`, doc/gateway/host-link.org)
 * with when it came and how long it may stay. Oldest first; when a new one
 * does not fit, the oldest go (pub_hold). Taking skips what stayed too
 * long, handing it to `gone` first. No locking: the caller's.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "modules/mqtt/pub_hold.h"

#define PEER_HOLD_REC_HDR 12U /* when it came (8, ms), how long it may stay (4, ms) */

struct peer_hold {
	struct pub_hold h;
	uint32_t expired; /* records that stayed past their time, since the start */
};

/** An expired frame: what to do about it (tell its sender). */
typedef void (*peer_hold_gone_t)(const uint8_t *frame, size_t len, void *user);

/** An empty list in mem[cap]. */
void peer_hold_init(struct peer_hold *p, uint8_t *mem, size_t cap);

/**
 * Keep frame[len], come at now_ms, for at most left_ms.
 * @return false if it can never fit (len 0, or longer than the block holds)
 */
bool peer_hold_put(struct peer_hold *p, uint64_t now_ms, uint32_t left_ms, const uint8_t *frame,
		   size_t len);

/**
 * The oldest frame still within its time into out[cap] (cap at least
 * PEER_HOLD_REC_HDR more than the longest frame), and out of the list;
 * *held_ms how long it was held. Those before it that stayed too long go
 * to gone (NULL: dropped).
 * @return its length; 0: none left
 */
size_t peer_hold_take(struct peer_hold *p, uint64_t now_ms, uint8_t *out, size_t cap,
		      uint32_t *held_ms, peer_hold_gone_t gone, void *user);

/** Frames held now. */
static inline uint32_t peer_hold_count(const struct peer_hold *p)
{
	return p->h.count;
}
