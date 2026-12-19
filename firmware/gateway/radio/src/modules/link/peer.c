// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * peer.c — frames between nodes under different gateways (rule D2;
 * doc/gateway/host-link.org, link version 15): `N` a node's message to a
 * node under another gateway, to the host; `T` one from under another
 * gateway, from the host; `W` the word on one, both ways; `G` from the
 * host: other gateways reached or not. `N` / `T`: from (4), to (4),
 * endpoint (2), QoS (1), the sender's number (2), the hops up (1), its
 * age (4, ms; all ones: not known), its life (4, ms), the payload. `W`:
 * the sender (4), its number (2), 1 delivered / 0 not, the life (4, ms).
 * `G`: 1 reached / 0 not. Numbers little-endian.
 */

#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/byteorder.h>

#include "link_priv.h"

LOG_MODULE_DECLARE(link, CONFIG_LINK_LOG_LEVEL);

#define MSG_HDR  23U /* tag, from, to, endpoint, QoS, number, hops, age, life */
#define WORD_LEN 12U /* tag, sender, number, delivered, life */
BUILD_ASSERT(MSG_HDR + 1488U <= FRAME_MAX, "a message between nodes fits a frame");

static const struct link_peer_cb *peer_cb;

int link_peer_up(const struct link_peer_msg *m)
{
	uint8_t h[MSG_HDR];

	if (m->len + MSG_HDR > FRAME_MAX) {
		return -EMSGSIZE;
	}
	h[0] = TAG_PEER_UP;
	sys_put_le32(m->from, &h[1]);
	sys_put_le32(m->to, &h[5]);
	sys_put_le16(m->ep, &h[9]);
	h[11] = m->qos;
	sys_put_le16(m->num, &h[12]);
	h[14] = m->hops;
	sys_put_le32(m->age_ms, &h[15]);
	sys_put_le32(m->life_ms, &h[19]);
	return link_send2(h, sizeof(h), m->data, m->len);
}

int link_peer_word(uint32_t to, uint16_t num, bool delivered, uint32_t life_ms)
{
	uint8_t w[WORD_LEN];

	w[0] = TAG_PEER_WORD;
	sys_put_le32(to, &w[1]);
	sys_put_le16(num, &w[5]);
	w[7] = delivered ? 1U : 0U;
	sys_put_le32(life_ms, &w[8]);
	return link_send(w, sizeof(w));
}

void link_peer_handlers_set(const struct link_peer_cb *cb)
{
	peer_cb = cb;
}

/* Link work queue: `T`, `W`, `G`. */
void link_peer_on_frame(const uint8_t *f, size_t len)
{
	struct link_peer_msg m;

	if (peer_cb == NULL) {
		link_counters.unknown++;
		return;
	}
	if (f[0] == TAG_PEER_DOWN && len >= MSG_HDR && peer_cb->down != NULL) {
		m = (struct link_peer_msg){
			.from = sys_get_le32(&f[1]), .to = sys_get_le32(&f[5]),
			.ep = sys_get_le16(&f[9]), .qos = f[11], .num = sys_get_le16(&f[12]),
			.hops = f[14], .age_ms = sys_get_le32(&f[15]),
			.life_ms = sys_get_le32(&f[19]), .data = &f[MSG_HDR], .len = len - MSG_HDR};
		peer_cb->down(&m);
	} else if (f[0] == TAG_PEER_WORD && len >= WORD_LEN && peer_cb->word != NULL) {
		peer_cb->word(sys_get_le32(&f[1]), sys_get_le16(&f[5]), f[7] != 0U);
	} else if (f[0] == TAG_GATEWAYS && len >= 2U && peer_cb->gateways != NULL) {
		peer_cb->gateways(f[1] != 0U);
	} else {
		link_counters.unknown++;
		LOG_WRN("%c frame (%u B) dropped: too short or no handler", f[0], (unsigned int)len);
	}
}
