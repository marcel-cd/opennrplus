// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/*
 * OSCORE messages (RFC 8613 4, 5, 8): the plain CoAP message's code,
 * class E options and payload become the ciphertext; the outer message
 * keeps header, token, class U options and the OSCORE option.
 */

#include <errno.h>
#include <string.h>

#include "oscore_priv.h"

static bool class_u(uint16_t num)
{
	return num == ONRP_COAP_OPT_URI_HOST || num == ONRP_COAP_OPT_URI_PORT ||
	       num == ONRP_COAP_OPT_PROXY_URI || num == ONRP_COAP_OPT_PROXY_SCHEME;
}

/* Insert an option keeping the number order. */
static int insert(struct onrp_coap *m, const struct onrp_coap_opt *o)
{
	uint8_t i = m->n_opt;

	if (m->n_opt >= ONRP_COAP_OPT_MAX) {
		return -ENOBUFS;
	}
	while (i > 0U && m->opt[i - 1U].num > o->num) {
		m->opt[i] = m->opt[i - 1U];
		i--;
	}
	m->opt[i] = *o;
	m->n_opt++;
	return 0;
}

/* Encrypt plain into a datagram with the given outer code and option. */
static int seal(const uint8_t key[ONRP_JOIN_AEAD_KEY], const uint8_t nonce[ONRP_JOIN_AEAD_NONCE],
		const uint8_t *aad, size_t aad_len, const struct onrp_coap *plain,
		uint8_t outer_code, const uint8_t *opt, size_t opt_len, uint8_t *out, size_t cap,
		size_t *len)
{
	uint8_t pt[ONRP_OSCORE_PT_MAX], ct[ONRP_OSCORE_PT_MAX + ONRP_JOIN_AEAD_TAG];
	struct onrp_coap inner = {0}, outer = {0};
	const struct onrp_coap_opt oscore = {ONRP_COAP_OPT_OSCORE, (uint16_t)opt_len, opt};
	int err = 0;

	inner.payload = plain->payload;
	inner.payload_len = plain->payload_len;
	outer.type = plain->type;
	outer.code = outer_code;
	outer.mid = plain->mid;
	outer.tkl = plain->tkl;
	memcpy(outer.token, plain->token, plain->tkl);
	for (uint8_t i = 0; err == 0 && i < plain->n_opt; i++) {
		err = class_u(plain->opt[i].num) ? insert(&outer, &plain->opt[i])
						 : insert(&inner, &plain->opt[i]);
	}
	if (err == 0) {
		err = insert(&outer, &oscore);
	}

	int n = err ? err : onrp_coap_encode_body(&inner, &pt[1], sizeof(pt) - 1U);

	if (n < 0) {
		return n;
	}
	pt[0] = plain->code;
	err = onrp_join_aead_encrypt(key, nonce, aad, aad_len, pt, 1U + (size_t)n, ct);
	if (err) {
		return err;
	}
	outer.payload = ct;
	outer.payload_len = 1U + (size_t)n + ONRP_JOIN_AEAD_TAG;
	n = onrp_coap_encode(&outer, out, cap);
	if (n < 0) {
		return n;
	}
	*len = (size_t)n;
	return 0;
}

/* Decrypt outer's payload into work; the plain message from it. */
static int unseal(const uint8_t key[ONRP_JOIN_AEAD_KEY], const uint8_t nonce[ONRP_JOIN_AEAD_NONCE],
		  const uint8_t *aad, size_t aad_len, const struct onrp_coap *outer, uint8_t *work,
		  size_t work_cap, struct onrp_coap *plain)
{
	if (outer->payload_len <= ONRP_JOIN_AEAD_TAG ||
	    outer->payload_len - ONRP_JOIN_AEAD_TAG > work_cap) {
		return -EBADMSG;
	}

	size_t pt_len = outer->payload_len - ONRP_JOIN_AEAD_TAG;
	int err = onrp_join_aead_decrypt(key, nonce, aad, aad_len, outer->payload,
					 outer->payload_len, work);

	if (err) {
		return err == -EBADMSG ? -EPERM : err;
	}
	*plain = (struct onrp_coap){.type = outer->type, .code = work[0], .mid = outer->mid,
				    .tkl = outer->tkl};
	memcpy(plain->token, outer->token, outer->tkl);
	if (onrp_coap_decode_body(plain, &work[1], pt_len - 1U) != 0) {
		return -EBADMSG;
	}
	for (uint8_t i = 0; i < outer->n_opt; i++) {
		if (class_u(outer->opt[i].num) && insert(plain, &outer->opt[i]) != 0) {
			return -EBADMSG;
		}
	}
	return 0;
}

int onrp_oscore_protect_request(struct onrp_oscore *o, const struct onrp_coap *plain,
				uint8_t *out, size_t cap, size_t *len,
				struct onrp_oscore_bind *bind)
{
	uint8_t opt[1 + ONRP_OSCORE_PIV_MAX + ONRP_OSCORE_ID_MAX], nonce[ONRP_JOIN_AEAD_NONCE],
		aad[AAD_MAX];
	uint64_t ssn = o->ssn;

	if (ssn >= (1ULL << 40)) {
		return -EPERM; /* Partial IV exhausted: a new context */
	}
	bind->piv_len = 0;
	do { /* the Partial IV: the SSN in as few octets as possible */
		bind->piv_len++;
	} while (bind->piv_len < ONRP_OSCORE_PIV_MAX && (ssn >> (8U * bind->piv_len)) != 0U);
	for (uint8_t i = 0; i < bind->piv_len; i++) {
		bind->piv[i] = (uint8_t)(ssn >> (8U * (bind->piv_len - 1U - i)));
	}
	memcpy(bind->kid, o->sender_id, o->sender_id_len);
	bind->kid_len = o->sender_id_len;

	opt[0] = (uint8_t)(0x08U | bind->piv_len); /* k = 1, n = PIV length */
	memcpy(&opt[1], bind->piv, bind->piv_len);
	memcpy(&opt[1 + bind->piv_len], bind->kid, bind->kid_len);
	oscore_nonce(o, bind->kid, bind->kid_len, bind->piv, bind->piv_len, nonce);

	int n = oscore_aad(bind->kid, bind->kid_len, bind->piv, bind->piv_len, aad, sizeof(aad));
	int err = n < 0 ? n
			: seal(o->sender_key, nonce, aad, (size_t)n, plain, ONRP_COAP_POST, opt,
			       1U + bind->piv_len + bind->kid_len, out, cap, len);

	if (err == 0) {
		o->ssn++;
	}
	return err;
}

int onrp_oscore_request_kid(const uint8_t *in, size_t len, const uint8_t **kid, size_t *kid_len)
{
	struct onrp_coap m;
	const struct onrp_coap_opt *opt;
	const uint8_t *piv;
	size_t piv_len;
	bool has_kid;

	if (onrp_coap_decode(&m, in, len) != 0 ||
	    (opt = onrp_coap_find(&m, ONRP_COAP_OPT_OSCORE)) == NULL ||
	    oscore_opt_parse(opt->val, opt->len, &piv, &piv_len, kid, kid_len, &has_kid) != 0 ||
	    !has_kid) {
		return -EBADMSG;
	}
	return 0;
}

int onrp_oscore_open_request(struct onrp_oscore *o, const uint8_t *in, size_t len, uint8_t *work,
			     size_t work_cap, struct onrp_coap *plain,
			     struct onrp_oscore_bind *bind)
{
	struct onrp_coap outer;
	const struct onrp_coap_opt *opt;
	const uint8_t *piv, *kid;
	size_t piv_len, kid_len;
	bool has_kid;
	uint8_t nonce[ONRP_JOIN_AEAD_NONCE], aad[AAD_MAX];
	uint64_t ssn = 0;

	if (onrp_coap_decode(&outer, in, len) != 0 ||
	    (opt = onrp_coap_find(&outer, ONRP_COAP_OPT_OSCORE)) == NULL) {
		return -EBADMSG;
	}

	int err = oscore_opt_parse(opt->val, opt->len, &piv, &piv_len, &kid, &kid_len, &has_kid);

	if (err) {
		return err;
	}
	if (!has_kid || piv_len == 0U || kid_len != o->recipient_id_len ||
	    memcmp(kid, o->recipient_id, kid_len) != 0) {
		return -EPERM;
	}
	for (size_t i = 0; i < piv_len; i++) {
		ssn = (ssn << 8) | piv[i];
	}
	if (!oscore_replay_ok(o, ssn)) {
		return -EPERM;
	}
	oscore_nonce(o, kid, kid_len, piv, piv_len, nonce);

	int n = oscore_aad(kid, kid_len, piv, piv_len, aad, sizeof(aad));

	err = n < 0 ? n
		    : unseal(o->recipient_key, nonce, aad, (size_t)n, &outer, work, work_cap,
			     plain);
	if (err) {
		return err;
	}
	oscore_replay_take(o, ssn);
	memcpy(bind->kid, kid, kid_len);
	bind->kid_len = (uint8_t)kid_len;
	memcpy(bind->piv, piv, piv_len);
	bind->piv_len = (uint8_t)piv_len;
	return 0;
}

int onrp_oscore_protect_response(struct onrp_oscore *o, const struct onrp_oscore_bind *bind,
				 const struct onrp_coap *plain, uint8_t *out, size_t cap,
				 size_t *len)
{
	uint8_t nonce[ONRP_JOIN_AEAD_NONCE], aad[AAD_MAX];
	int n = oscore_aad(bind->kid, bind->kid_len, bind->piv, bind->piv_len, aad, sizeof(aad));

	if (n < 0) {
		return n;
	}
	/* No Partial IV: the request's nonce (RFC 8613 5.2), an empty option. */
	oscore_nonce(o, bind->kid, bind->kid_len, bind->piv, bind->piv_len, nonce);
	return seal(o->sender_key, nonce, aad, (size_t)n, plain, ONRP_COAP_CHANGED, NULL, 0, out,
		    cap, len);
}

int onrp_oscore_open_response(struct onrp_oscore *o, const struct onrp_oscore_bind *bind,
			      const uint8_t *in, size_t len, uint8_t *work, size_t work_cap,
			      struct onrp_coap *plain)
{
	struct onrp_coap outer;
	const struct onrp_coap_opt *opt;
	const uint8_t *piv, *kid;
	size_t piv_len, kid_len;
	bool has_kid;
	uint8_t nonce[ONRP_JOIN_AEAD_NONCE], aad[AAD_MAX];

	if (onrp_coap_decode(&outer, in, len) != 0 ||
	    (opt = onrp_coap_find(&outer, ONRP_COAP_OPT_OSCORE)) == NULL ||
	    oscore_opt_parse(opt->val, opt->len, &piv, &piv_len, &kid, &kid_len, &has_kid) != 0) {
		return -EBADMSG;
	}
	if (piv_len > 0U) { /* the server's own Partial IV */
		oscore_nonce(o, o->recipient_id, o->recipient_id_len, piv, piv_len, nonce);
	} else {
		oscore_nonce(o, bind->kid, bind->kid_len, bind->piv, bind->piv_len, nonce);
	}

	int n = oscore_aad(bind->kid, bind->kid_len, bind->piv, bind->piv_len, aad, sizeof(aad));

	return n < 0 ? n
		     : unseal(o->recipient_key, nonce, aad, (size_t)n, &outer, work, work_cap,
			      plain);
}
