// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The CBOR (RFC 8949) EDHOC and OSCORE need: unsigned and negative
 * integers, byte and text strings, array and map headers, definite
 * lengths only, shortest form (deterministic encoding, RFC 8949 4.2.1).
 * No floats, no tags, no indefinite lengths. Plain C.
 *
 * Writer: every call appends; the first overflow sets `err` and later
 * calls do nothing, so a whole message is checked once at the end.
 * Reader: every call consumes one item or returns -EBADMSG and leaves
 * the position where it was.
 */

#ifndef ONRP_JOIN_CBOR_H_
#define ONRP_JOIN_CBOR_H_

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum onrp_cbor_major {
	ONRP_CBOR_UINT = 0,
	ONRP_CBOR_NINT = 1,
	ONRP_CBOR_BSTR = 2,
	ONRP_CBOR_TSTR = 3,
	ONRP_CBOR_ARRAY = 4,
	ONRP_CBOR_MAP = 5,
};

struct onrp_cbor_w {
	uint8_t *buf;
	size_t cap;
	size_t len;
	bool err;
};

void onrp_cbor_w_init(struct onrp_cbor_w *w, uint8_t *buf, size_t cap);
void onrp_cbor_uint(struct onrp_cbor_w *w, uint64_t v);
void onrp_cbor_int(struct onrp_cbor_w *w, int64_t v);
void onrp_cbor_bstr(struct onrp_cbor_w *w, const uint8_t *p, size_t n);
/* Only the header of a byte string of n octets (its content follows). */
void onrp_cbor_bstr_head(struct onrp_cbor_w *w, size_t n);
void onrp_cbor_tstr(struct onrp_cbor_w *w, const char *s, size_t n);
void onrp_cbor_array(struct onrp_cbor_w *w, size_t n);
void onrp_cbor_map(struct onrp_cbor_w *w, size_t n);
/* Octets that already are CBOR (an item or a sequence). */
void onrp_cbor_raw(struct onrp_cbor_w *w, const uint8_t *p, size_t n);
/* The length written, or -ENOBUFS when anything did not fit. */
int onrp_cbor_w_done(const struct onrp_cbor_w *w);

/* Octets of the header of a byte string of n octets (1, 2, 3, 5 or 9). */
size_t onrp_cbor_head_len(uint64_t n);

struct onrp_cbor_r {
	const uint8_t *p;
	size_t len;
	size_t pos;
};

void onrp_cbor_r_init(struct onrp_cbor_r *r, const uint8_t *p, size_t len);
bool onrp_cbor_r_end(const struct onrp_cbor_r *r);
/* The major type of the next item, or -EBADMSG at the end. */
int onrp_cbor_peek(const struct onrp_cbor_r *r);
int onrp_cbor_get_uint(struct onrp_cbor_r *r, uint64_t *v);
/* An unsigned or negative integer within int64_t. */
int onrp_cbor_get_int(struct onrp_cbor_r *r, int64_t *v);
int onrp_cbor_get_bstr(struct onrp_cbor_r *r, const uint8_t **p, size_t *n);
int onrp_cbor_get_tstr(struct onrp_cbor_r *r, const char **s, size_t *n);
int onrp_cbor_get_array(struct onrp_cbor_r *r, size_t *n);
int onrp_cbor_get_map(struct onrp_cbor_r *r, size_t *n);
/* The next item whole (nested up to 4 levels): its octets, consumed. */
int onrp_cbor_get_item(struct onrp_cbor_r *r, const uint8_t **p, size_t *n);

#endif /* ONRP_JOIN_CBOR_H_ */
