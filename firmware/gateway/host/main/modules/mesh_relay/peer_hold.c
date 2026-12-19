// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   peer_hold.c
 * @brief  See peer_hold.h. A record: when it came (8, LE), how long it may
 *         stay (4, LE), the frame.
 */

#include "peer_hold.h"

#include <string.h>

void peer_hold_init(struct peer_hold *p, uint8_t *mem, size_t cap)
{
	pub_hold_init(&p->h, mem, cap);
	p->expired = 0;
}

bool peer_hold_put(struct peer_hold *p, uint64_t now_ms, uint32_t left_ms, const uint8_t *frame,
		   size_t len)
{
	uint8_t hdr[PEER_HOLD_REC_HDR];
	uint8_t rec[PEER_HOLD_REC_HDR + 1600U];

	if (len == 0U || len > sizeof(rec) - sizeof(hdr)) {
		return false;
	}
	for (unsigned int i = 0; i < 8U; i++) {
		hdr[i] = (uint8_t)(now_ms >> (8U * i));
	}
	for (unsigned int i = 0; i < 4U; i++) {
		hdr[8U + i] = (uint8_t)(left_ms >> (8U * i));
	}
	memcpy(rec, hdr, sizeof(hdr));
	memcpy(&rec[sizeof(hdr)], frame, len);
	return pub_hold_put(&p->h, rec, sizeof(hdr) + len);
}

size_t peer_hold_take(struct peer_hold *p, uint64_t now_ms, uint8_t *out, size_t cap,
		      uint32_t *held_ms, peer_hold_gone_t gone, void *user)
{
	size_t n;

	while ((n = pub_hold_take(&p->h, out, cap)) > PEER_HOLD_REC_HDR) {
		uint64_t at = 0;
		uint32_t left = 0;
		size_t len = n - PEER_HOLD_REC_HDR;

		for (unsigned int i = 0; i < 8U; i++) {
			at |= (uint64_t)out[i] << (8U * i);
		}
		for (unsigned int i = 0; i < 4U; i++) {
			left |= (uint32_t)out[8U + i] << (8U * i);
		}
		memmove(out, &out[PEER_HOLD_REC_HDR], len);
		if (now_ms >= at && now_ms - at < left) {
			*held_ms = (uint32_t)(now_ms - at);
			return len;
		}
		p->expired++;
		if (gone != NULL) {
			gone(out, len, user);
		}
	}
	return 0;
}
