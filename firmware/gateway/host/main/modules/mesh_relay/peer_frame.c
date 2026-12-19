// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   peer_frame.c
 * @brief  See peer_frame.h.
 */

#include "peer_frame.h"

static uint32_t get32(const uint8_t *p)
{
	return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24;
}

static uint16_t get16(const uint8_t *p)
{
	return (uint16_t)(p[0] | p[1] << 8);
}

static void put32(uint8_t *p, uint32_t v)
{
	for (unsigned int i = 0; i < 4U; i++) {
		p[i] = (uint8_t)(v >> (8U * i));
	}
}

bool peer_frame_msg(const uint8_t *frame, size_t len, struct peer_frame *f)
{
	if (len < PEER_MSG_HDR || (frame[0] != 'N' && frame[0] != 'T')) {
		return false;
	}
	*f = (struct peer_frame){.from = get32(&frame[1]), .to = get32(&frame[5]),
				 .ep = get16(&frame[9]), .qos = frame[11],
				 .num = get16(&frame[12]), .hops = frame[14],
				 .age_ms = get32(&frame[15]), .life_ms = get32(&frame[19]),
				 .data = &frame[PEER_MSG_HDR], .len = len - PEER_MSG_HDR};
	return true;
}

bool peer_frame_word(const uint8_t *frame, size_t len, struct peer_frame *f)
{
	if (len < PEER_WORD_LEN || frame[0] != 'W') {
		return false;
	}
	*f = (struct peer_frame){.to = get32(&frame[1]), .num = get16(&frame[5]),
				 .qos = frame[7] != 0U ? 1U : 0U, .life_ms = get32(&frame[8])};
	return true;
}

void peer_frame_put_msg(uint8_t *hdr, char tag, const struct peer_frame *f)
{
	hdr[0] = (uint8_t)tag;
	put32(&hdr[1], f->from);
	put32(&hdr[5], f->to);
	hdr[9] = (uint8_t)f->ep;
	hdr[10] = (uint8_t)(f->ep >> 8);
	hdr[11] = f->qos;
	hdr[12] = (uint8_t)f->num;
	hdr[13] = (uint8_t)(f->num >> 8);
	hdr[14] = f->hops;
	put32(&hdr[15], f->age_ms);
	put32(&hdr[19], f->life_ms);
}

void peer_frame_put_word(uint8_t *w, uint32_t to, uint16_t num, bool delivered, uint32_t life_ms)
{
	w[0] = 'W';
	put32(&w[1], to);
	w[5] = (uint8_t)num;
	w[6] = (uint8_t)(num >> 8);
	w[7] = delivered ? 1U : 0U;
	put32(&w[8], life_ms);
}

uint32_t peer_frame_left(const uint8_t *frame, size_t len, uint32_t held_ms)
{
	struct peer_frame f;
	uint64_t spent;

	if (peer_frame_msg(frame, len, &f)) {
		spent = (uint64_t)(f.age_ms == PEER_AGE_UNKNOWN ? 0U : f.age_ms) + held_ms;
	} else if (peer_frame_word(frame, len, &f)) {
		spent = held_ms;
	} else {
		return 0;
	}
	return spent >= f.life_ms ? 0U : (uint32_t)(f.life_ms - spent);
}
