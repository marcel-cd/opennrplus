// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * Internal to the MAC PDU codec: MSB-first octet writer / reader and
 * the shared field checks. Not an API.
 *
 * TS 103 636-4 cl. 4.6, 6.1: octets go first octet first, bit 0 of an
 * octet is its MSB, multi-bit fields are MSB first. In the coders, "bit
 * 3" of an octet (spec numbering) is the mask 0x10.
 */

#ifndef ONRP_MAC_PDU_BITS_H_
#define ONRP_MAC_PDU_BITS_H_

#include <errno.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include <onrp/mac/hdr.h>

/* Writer: counts every octet, stores only what fits. p == NULL: count only. */
struct mac_wr {
	uint8_t *p;
	size_t cap;
	size_t n;
};

static inline void w8(struct mac_wr *w, uint32_t v)
{
	if (w->p != NULL && w->n < w->cap) {
		w->p[w->n] = (uint8_t)v;
	}
	w->n++;
}

static inline void w16(struct mac_wr *w, uint32_t v)
{
	w8(w, v >> 8);
	w8(w, v);
}

static inline void w32(struct mac_wr *w, uint32_t v)
{
	w16(w, v >> 16);
	w16(w, v);
}

/* Octets written, or -ENOBUFS if they did not fit. */
static inline int wr_end(const struct mac_wr *w)
{
	if (w->p != NULL && w->n > w->cap) {
		return -ENOBUFS;
	}
	return (int)w->n;
}

/* Reader: past the end it returns 0 and keeps counting; rd_short()
 * tells whether any value read is meaningless. */
struct mac_rd {
	const uint8_t *p;
	size_t len;
	size_t n;
};

static inline uint8_t r8(struct mac_rd *r)
{
	uint8_t v = 0;

	if (r->n < r->len) {
		v = r->p[r->n];
	}
	r->n++;
	return v;
}

static inline uint16_t r16(struct mac_rd *r)
{
	uint16_t hi = r8(r);

	return (uint16_t)((hi << 8) | r8(r));
}

static inline uint32_t r32(struct mac_rd *r)
{
	uint32_t hi = r16(r);

	return (hi << 16) | r16(r);
}

static inline bool rd_short(const struct mac_rd *r)
{
	return r->n > r->len;
}

/* TX: field out of range or reserved code value. */
#define TX_CHECK(c) do { if (!(c)) { return -EINVAL; } } while (0)
/* RX: reserved code value, the IE is incorrect (cl. 6.4.1). */
#define RX_CHECK(c) do { if (!(c)) { return -EBADMSG; } } while (0)

/* 13-bit absolute carrier number (TS 103 636-2) behind 3 reserved bits. */
static inline void w_channel(struct mac_wr *w, uint16_t ch)
{
	w16(w, ch & ONRP_MAC_CHANNEL_MAX);
}

static inline uint16_t r_channel(struct mac_rd *r)
{
	return r16(r) & ONRP_MAC_CHANNEL_MAX;
}

/* Long RD ID 0x00000000 is reserved / undefined (cl. 4.2.3.2). */
static inline bool long_id_valid(uint32_t id)
{
	return id != ONRP_MAC_LONG_ID_NONE;
}

/* A transmitter is a single RD: not reserved, not broadcast. */
static inline bool tx_id_valid(uint32_t id)
{
	return id != ONRP_MAC_LONG_ID_NONE && id != ONRP_MAC_LONG_ID_BROADCAST;
}

/* cl. 4.2.3.3: Short RD ID 0x0000 reserved, 0xFFFF broadcast. */
static inline bool short_id_valid(uint16_t id)
{
	return id != ONRP_MAC_SHORT_ID_NONE && id != ONRP_MAC_SHORT_ID_BROADCAST;
}

#endif /* ONRP_MAC_PDU_BITS_H_ */
