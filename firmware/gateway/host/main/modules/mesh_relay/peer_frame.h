// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   peer_frame.h
 * @brief  The radio's frames for messages between nodes under different
 *         gateways (doc/gateway/host-link.org, link version 15; rule D2),
 *         read and made (plain C, tested on the PC: test/t_peer_hold.c).
 *
 *   'N' / 'T'  from(4) to(4) endpoint(2) qos(1) num(2) hops(1) age_ms(4)
 *              life_ms(4) payload — age all ones: not known
 *   'W'        to(4) num(2) delivered(1) life_ms(4)
 *
 * Numbers little-endian.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define PEER_MSG_HDR     23U
#define PEER_WORD_LEN    12U
#define PEER_AGE_UNKNOWN 0xFFFFFFFFU
#define PEER_TOPIC_UP    "gw/peer"  /* below tb/<gw>/ */
#define PEER_TOPIC_DOWN  "peer/cmd" /* below tb/<gw>/ */

/** A frame's fields; for a `W` `to`, `num`, `life_ms`, `qos` 1 delivered. */
struct peer_frame {
	uint32_t from, to, age_ms, life_ms;
	uint16_t ep, num;
	uint8_t qos, hops;
	const uint8_t *data;
	size_t len;
};

/** An `N` or `T` frame read into *f; false: not one, or too short. */
bool peer_frame_msg(const uint8_t *frame, size_t len, struct peer_frame *f);

/** A `W` frame read into *f; false: not one, or too short. */
bool peer_frame_word(const uint8_t *frame, size_t len, struct peer_frame *f);

/** The header of an `N` / `T` frame (tag given) into hdr[PEER_MSG_HDR]. */
void peer_frame_put_msg(uint8_t *hdr, char tag, const struct peer_frame *f);

/** A `W` frame into w[PEER_WORD_LEN]. */
void peer_frame_put_word(uint8_t *w, uint32_t to, uint16_t num, bool delivered, uint32_t life_ms);

/**
 * How long a frame may still be held after `held_ms` more: a message its
 * life less its age (an unknown age counts as none), a word its life; 0
 * when that is over or the frame is not one of these.
 */
uint32_t peer_frame_left(const uint8_t *frame, size_t len, uint32_t held_ms);
