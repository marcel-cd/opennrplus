// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * The CoAP side of the join (cojp.h): the EDHOC resource (RFC 9528 A.2),
 * the join resource (RFC 9031 8.1) and the EDHOC + OSCORE request
 * (RFC 9668 3).
 */

#include <errno.h>
#include <string.h>

#include <onrp/join/cbor.h>
#include <onrp/join/cojp.h>

static const uint8_t WELL_KNOWN[] = ".well-known";
static const uint8_t EDHOC[] = "edhoc";
static const uint8_t JOIN[] = "j";

int onrp_cojp_edhoc_path(struct onrp_coap *m)
{
	int err = onrp_coap_add(m, ONRP_COAP_OPT_URI_PATH, WELL_KNOWN, sizeof(WELL_KNOWN) - 1U);

	return err ? err : onrp_coap_add(m, ONRP_COAP_OPT_URI_PATH, EDHOC, sizeof(EDHOC) - 1U);
}

int onrp_cojp_join_path(struct onrp_coap *m)
{
	return onrp_coap_add(m, ONRP_COAP_OPT_URI_PATH, JOIN, sizeof(JOIN) - 1U);
}

/* The Uri-Path segments of m are exactly segs. */
static bool path_is(const struct onrp_coap *m, const uint8_t *const *segs, const size_t *lens,
		    size_t n)
{
	size_t k = 0;

	for (uint8_t i = 0; i < m->n_opt; i++) {
		const struct onrp_coap_opt *o = &m->opt[i];

		if (o->num != ONRP_COAP_OPT_URI_PATH) {
			continue;
		}
		if (k == n || o->len != lens[k] || memcmp(o->val, segs[k], lens[k]) != 0) {
			return false;
		}
		k++;
	}
	return k == n;
}

bool onrp_cojp_is_edhoc_path(const struct onrp_coap *m)
{
	static const uint8_t *const segs[] = {WELL_KNOWN, EDHOC};
	static const size_t lens[] = {sizeof(WELL_KNOWN) - 1U, sizeof(EDHOC) - 1U};

	return path_is(m, segs, lens, 2);
}

bool onrp_cojp_is_join_path(const struct onrp_coap *m)
{
	static const uint8_t *const segs[] = {JOIN};
	static const size_t lens[] = {sizeof(JOIN) - 1U};

	return path_is(m, segs, lens, 1);
}

/* Insert an option keeping the number order. */
static int insert(struct onrp_coap *m, uint16_t num)
{
	uint8_t i = m->n_opt;

	if (m->n_opt >= ONRP_COAP_OPT_MAX) {
		return -ENOBUFS;
	}
	while (i > 0U && m->opt[i - 1U].num > num) {
		m->opt[i] = m->opt[i - 1U];
		i--;
	}
	m->opt[i] = (struct onrp_coap_opt){.num = num, .len = 0, .val = NULL};
	m->n_opt++;
	return 0;
}

int onrp_cojp_comb_build(const uint8_t *osc, size_t osc_len, const uint8_t *msg3,
			 size_t msg3_len, uint8_t *out, size_t cap)
{
	uint8_t pl[ONRP_COJP_MSG_MAX];
	struct onrp_coap m;
	int err = onrp_coap_decode(&m, osc, osc_len);

	if (err) {
		return err;
	}
	if (onrp_coap_find(&m, ONRP_COAP_OPT_OSCORE) == NULL || m.payload_len == 0U) {
		return -EINVAL;
	}
	if (msg3_len + m.payload_len > sizeof(pl)) {
		return -ENOBUFS;
	}
	/* RFC 9668 3.2.1: COMB_PAYLOAD = EDHOC_MSG_3 / OSCORE_PAYLOAD */
	memcpy(pl, msg3, msg3_len);
	memcpy(&pl[msg3_len], m.payload, m.payload_len);
	m.payload = pl;
	m.payload_len += msg3_len;
	err = insert(&m, ONRP_COAP_OPT_EDHOC);
	return err ? err : onrp_coap_encode(&m, out, cap);
}

int onrp_cojp_comb_split(const uint8_t *in, size_t len, const uint8_t **msg3,
			 size_t *msg3_len, uint8_t *out, size_t cap, size_t *osc_len)
{
	struct onrp_coap m;
	struct onrp_cbor_r r;
	int err = onrp_coap_decode(&m, in, len);
	uint8_t k = 0;

	if (err) {
		return -EBADMSG;
	}
	if (onrp_coap_find(&m, ONRP_COAP_OPT_EDHOC) == NULL) {
		return -ENOENT;
	}
	/* message_3 is one CBOR byte string (RFC 9528 5.4.1) */
	onrp_cbor_r_init(&r, m.payload, m.payload_len);
	if (onrp_cbor_peek(&r) != ONRP_CBOR_BSTR || onrp_cbor_get_item(&r, msg3, msg3_len) != 0 ||
	    onrp_cbor_r_end(&r)) {
		return -EBADMSG;
	}
	m.payload += *msg3_len;
	m.payload_len -= *msg3_len;
	for (uint8_t i = 0; i < m.n_opt; i++) { /* the EDHOC option goes */
		if (m.opt[i].num != ONRP_COAP_OPT_EDHOC) {
			m.opt[k++] = m.opt[i];
		}
	}
	m.n_opt = k;
	err = onrp_coap_encode(&m, out, cap);
	if (err < 0) {
		return err;
	}
	*osc_len = (size_t)err;
	return 0;
}
