// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * fuzz_stack.c: the frames of an input (stack.h). After the state's
 * octet, each frame is
 *
 *   octet 0   the node (bits 0-2), which of its reception windows (3-4:
 *             of those open or planned then, or the next one the radio
 *             plans), how the frame is made (5-6: enum stack_make), a
 *             type 1 header (7)
 *   octet 1   STACK_F_BAD_CRC, _BAD_HDR, _WEAK (bits 0-2); bits 3-7: which
 *             peer's name it bears, how far its counters are ahead, and
 *             how many subslots after the window's start it comes (the
 *             two highest)
 *   octet 2   the time before it: bits 0-5 times 1, 4, 16 or 64 ms (6-7);
 *             then it waits for the radio's next window (stack_radio.c)
 *   5 or 10   the physical header (TS 103 636-4 6.2.1)
 *   2 octets  the payload's length, then the payload
 *
 * As it is, a frame is what anybody can send. A stranger also reads the
 * identities on the air (STACK_NAMED). A holder of the network's keys —
 * a member gone wrong — can seal: the payload is then the IEs of a PDU
 * in the name of the receiver's parent or child, with a counter the
 * receiver takes (STACK_SEALED: its own HPC in a Security Info IE;
 * STACK_DATA: the link's).
 */

#include <string.h>

#include <onrp/mac/pdu.h>
#include <onrp/mac/sec.h>

#include "../../src/mac/core/core_priv.h"
#include "fuzz_common.h"
#include "stack.h"

#define PAYLOAD_MAX ONRP_PHY_RX_MAX_LEN

bool stack_frame_next(struct fuzz_in *in, struct stack_frame *f, uint32_t *wait_ms)
{
	uint8_t a, b, c;
	size_t n;

	if (fuzz_left(in) < 3U + 5U + 2U) {
		return false;
	}
	a = fuzz_u8(in);
	b = fuzz_u8(in);
	c = fuzz_u8(in);
	*f = (struct stack_frame){
		.node = (uint8_t)((a & 7U) % STACK_NODES),
		.window = (a >> 3) & 3U,
		.make = (a >> 5) & 3U,
		.flags = (uint8_t)(((a & 0x80U) != 0 ? STACK_F_TYPE1 : 0U) | ((b & 7U) << 1)),
		.peer = b >> 3,
	};
	*wait_ms = (uint32_t)(c & 0x3FU) << (2U * (c >> 6));
	n = (f->flags & STACK_F_TYPE1) != 0 ? 5U : 10U;
	memcpy(f->plcf, fuzz_take(in, &n), n);
	n = fuzz_u16(in) % (PAYLOAD_MAX + 1U);
	f->data = fuzz_take(in, &n);
	f->len = (uint16_t)n;
	return true;
}

/* The receiver's peer whose name the frame bears: a PT's parent, an FT's
 * child — the one whose window it is, else the pick-th. Its receive
 * counter at the receiver into *rx. False: there is none. */
static bool peer_of(struct onrp_mac *mac, uint32_t handle, uint8_t pick, uint32_t *long_id,
		    uint16_t *short_id, const struct onrp_sec_rx_ctr **rx)
{
	if (mac->role != ONRP_MAC_ROLE_FT) {
		*long_id = mac->pt->ft.long_id;
		*short_id = mac->pt->ft.short_id;
		*rx = &mac->pt->d.rx;
		return *long_id != 0;
	}
	if (MAC_H_KIND(handle) == MAC_H_FT_UL) {
		pick = (uint8_t)(MAC_H_SEQ(handle) & 0x1FU);
	}
	for (unsigned int i = 0; i < ONRP_MAC_CHILD_MAX; i++) {
		const struct onrp_mac_child *c = &mac->ft->child[(pick + i) % ONRP_MAC_CHILD_MAX];

		if (c->used) {
			*long_id = c->long_id;
			*short_id = c->short_id;
			*rx = &c->d.rx;
			return true;
		}
	}
	return false;
}

/* A member's PDU: header, [Security Info IE,] the payload as its IEs,
 * sealed with the network's keys. 0: it cannot be made (no counter). */
static uint16_t sealed(const struct stack_frame *f, const struct onrp_mac *mac, uint32_t peer,
		       const struct onrp_sec_rx_ctr *rx, uint8_t *out, uint16_t cap)
{
	const uint16_t sn = (uint16_t)((rx->psn + 1U + (f->peer & 3U)) & ONRP_MAC_SN_MAX);
	struct onrp_mac_hdr hdr = {.sec = ONRP_MAC_SEC_NO_IE, .type = ONRP_MAC_HDR_DATA, .sn = sn};
	struct onrp_mac_ie_val si = {.type = ONRP_MAC_IE_SEC_INFO};
	struct onrp_mac_pdu_builder b;
	struct onrp_sec_iv iv;
	uint32_t hpc = 0;
	size_t n;
	int len;

	if (f->make == STACK_SEALED || onrp_sec_rx_hpc(rx, sn, &hpc) != 0) {
		/* Its own HPC, a little above the highest the receiver took;
		 * the payload's first octet says which kind (Table 6.4.3.1-2). */
		hpc = rx->hpc + ((f->peer >> 2) & 7U);
		hdr = (struct onrp_mac_hdr){.sec = ONRP_MAC_SEC_WITH_IE, .type = ONRP_MAC_HDR_UNICAST,
					    .sn = sn, .rx_addr = mac->long_id, .tx_addr = peer};
		si.sec_info.hpc = hpc;
		si.sec_info.iv_type = f->len != 0 ? f->data[0] % 3U : 0U;
		si.sec_info.key_index = (uint8_t)(onrp_mac_keys_index(mac) & 3);
	}
	if (cap < ONRP_MAC_HDR_LEN_UNICAST + 8U + ONRP_SEC_MIC_LEN ||
	    onrp_mac_pdu_begin(&b, out, cap - ONRP_SEC_MIC_LEN, &hdr) != 0 ||
	    (hdr.sec == ONRP_MAC_SEC_WITH_IE && onrp_mac_pdu_add(&b, &si) != 0)) {
		return 0;
	}
	n = cap - ONRP_SEC_MIC_LEN - onrp_mac_pdu_len(&b);
	n = f->len < n ? f->len : n;
	memcpy(&out[onrp_mac_pdu_len(&b)], f->data, n);
	n += onrp_mac_pdu_len(&b);
	if (onrp_sec_iv_from_hdr(&hdr, hpc, peer, mac->long_id, &iv) != 0) {
		return 0;
	}
	len = onrp_sec_seal(stack_seal_keys(), &iv, out, n, cap);
	return len > 0 ? (uint16_t)len : 0U;
}

uint16_t stack_frame_payload(const struct stack_frame *f, struct onrp_mac *mac,
			     struct onrp_phy_plcf *h, uint32_t handle, uint8_t *out, uint16_t cap)
{
	const struct onrp_sec_rx_ctr *rx = NULL;
	uint16_t n = f->len < cap ? f->len : cap;
	uint32_t peer = 0;
	uint16_t peer_short = 0;

	if (f->make != STACK_AS_IS && peer_of(mac, handle, f->peer, &peer, &peer_short, &rx)) {
		h->short_network_id = (uint8_t)onrp_phy_network_id(mac->env->phy);
		h->transmitter_id = peer_short;
		if (h->type == ONRP_PHY_PLCF_TYPE_2 && h->receiver_id != ONRP_PHY_SHORT_ID_BROADCAST) {
			h->receiver_id = onrp_phy_short_id(mac->env->phy);
		}
		if (f->make >= STACK_SEALED) {
			uint16_t len = sealed(f, mac, peer, rx, out, cap);

			if (len != 0) {
				return len;
			}
		}
	}
	memcpy(out, f->data, n);
	return n;
}
