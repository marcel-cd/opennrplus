// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/*
 * A member's join record as octets (member.h; plan 2.9): the OSCORE
 * context of its join and what the member holds, field by field in a
 * fixed order, integers little-endian — never the compiler's layout, so
 * the record means the same on every join server. Format 1.
 */

#include <errno.h>
#include <string.h>

#include <onrp/join/member.h>

/* Where each field lies (member.h). */
enum {
	AT_FORMAT = 0,
	AT_SENDER_KEY = 1,
	AT_RECIPIENT_KEY = AT_SENDER_KEY + ONRP_JOIN_AEAD_KEY,
	AT_COMMON_IV = AT_RECIPIENT_KEY + ONRP_JOIN_AEAD_KEY,
	AT_SENDER_ID = AT_COMMON_IV + ONRP_JOIN_AEAD_NONCE, /* length, then the ID */
	AT_RECIPIENT_ID = AT_SENDER_ID + 1 + ONRP_OSCORE_ID_MAX,
	AT_SSN = AT_RECIPIENT_ID + 1 + ONRP_OSCORE_ID_MAX,
	AT_RX_HIGH = AT_SSN + 8,
	AT_RX_WINDOW = AT_RX_HIGH + 8,
	AT_RX_ANY = AT_RX_WINDOW + 4,
	AT_HOLD = AT_RX_ANY + 1,
	AT_SEAL = AT_HOLD + 1,
	AT_CFG_VERSION = AT_SEAL + 1,
	AT_END = AT_CFG_VERSION + 4,
};

_Static_assert(AT_END == ONRP_MEMBER_RECORD_LEN, "format 1 is 89 octets");
_Static_assert(ONRP_MEMBER_RECORD_LEN <= ONRP_MEMBER_RECORD_MAX, "the record fits its carriers");

/* The Partial IV has 5 octets (RFC 8613 7.2.1): no number beyond. */
#define SSN_END (1ULL << (8U * ONRP_OSCORE_PIV_MAX))

static void put_le(uint8_t *p, uint64_t v, size_t n)
{
	for (size_t i = 0; i < n; i++) {
		p[i] = (uint8_t)(v >> (8U * i));
	}
}

static uint64_t get_le(const uint8_t *p, size_t n)
{
	uint64_t v = 0;

	for (size_t i = 0; i < n; i++) {
		v |= (uint64_t)p[i] << (8U * i);
	}
	return v;
}

int onrp_member_record_export(const struct onrp_oscore *o, const struct onrp_member_state *st,
			      uint8_t *out, size_t cap)
{
	if (cap < ONRP_MEMBER_RECORD_LEN) {
		return -ENOBUFS;
	}
	if (o->sender_id_len > ONRP_OSCORE_ID_MAX || o->recipient_id_len > ONRP_OSCORE_ID_MAX) {
		return -EINVAL;
	}
	memset(out, 0, ONRP_MEMBER_RECORD_LEN);
	out[AT_FORMAT] = ONRP_MEMBER_RECORD_FORMAT;
	memcpy(&out[AT_SENDER_KEY], o->sender_key, ONRP_JOIN_AEAD_KEY);
	memcpy(&out[AT_RECIPIENT_KEY], o->recipient_key, ONRP_JOIN_AEAD_KEY);
	memcpy(&out[AT_COMMON_IV], o->common_iv, ONRP_JOIN_AEAD_NONCE);
	out[AT_SENDER_ID] = o->sender_id_len;
	memcpy(&out[AT_SENDER_ID + 1], o->sender_id, o->sender_id_len);
	out[AT_RECIPIENT_ID] = o->recipient_id_len;
	memcpy(&out[AT_RECIPIENT_ID + 1], o->recipient_id, o->recipient_id_len);
	put_le(&out[AT_SSN], o->ssn, 8);
	put_le(&out[AT_RX_HIGH], o->rx_high, 8);
	put_le(&out[AT_RX_WINDOW], o->rx_window, 4);
	out[AT_RX_ANY] = o->rx_any ? 1U : 0U;
	out[AT_HOLD] = st->hold;
	out[AT_SEAL] = st->seal;
	put_le(&out[AT_CFG_VERSION], st->cfg_version, 4);
	return (int)ONRP_MEMBER_RECORD_LEN;
}

int onrp_member_record_import(const uint8_t *in, size_t len, struct onrp_oscore *o,
			      struct onrp_member_state *st)
{
	memset(o, 0, sizeof(*o));
	memset(st, 0, sizeof(*st));
	if (len == 0U || in[AT_FORMAT] != ONRP_MEMBER_RECORD_FORMAT) {
		return len == 0U ? -EBADMSG : -ENOTSUP;
	}
	if (len != ONRP_MEMBER_RECORD_LEN || in[AT_SENDER_ID] > ONRP_OSCORE_ID_MAX ||
	    in[AT_RECIPIENT_ID] > ONRP_OSCORE_ID_MAX || in[AT_RX_ANY] > 1U ||
	    get_le(&in[AT_SSN], 8) > SSN_END || get_le(&in[AT_RX_HIGH], 8) >= SSN_END) {
		return -EBADMSG;
	}
	memcpy(o->sender_key, &in[AT_SENDER_KEY], ONRP_JOIN_AEAD_KEY);
	memcpy(o->recipient_key, &in[AT_RECIPIENT_KEY], ONRP_JOIN_AEAD_KEY);
	memcpy(o->common_iv, &in[AT_COMMON_IV], ONRP_JOIN_AEAD_NONCE);
	o->sender_id_len = in[AT_SENDER_ID];
	memcpy(o->sender_id, &in[AT_SENDER_ID + 1], o->sender_id_len);
	o->recipient_id_len = in[AT_RECIPIENT_ID];
	memcpy(o->recipient_id, &in[AT_RECIPIENT_ID + 1], o->recipient_id_len);
	o->ssn = get_le(&in[AT_SSN], 8);
	o->rx_high = get_le(&in[AT_RX_HIGH], 8);
	o->rx_window = (uint32_t)get_le(&in[AT_RX_WINDOW], 4);
	o->rx_any = in[AT_RX_ANY] != 0U;
	st->hold = in[AT_HOLD];
	st->seal = in[AT_SEAL];
	st->cfg_version = (uint32_t)get_le(&in[AT_CFG_VERSION], 4);
	return 0;
}
