// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* fuzz_common.h. The sealed messages use the library's own key schedule
 * (edhoc_priv.h, oscore_priv.h) and its CoAP and CBOR writers. */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <onrp/join/cbor.h>
#include <onrp/join/coap.h>

#include "edhoc/edhoc_priv.h"
#include "oscore/oscore_priv.h"

#include "fuzz_common.h"

void fuzz_fail(const char *file, int line, const char *what)
{
	fprintf(stderr, "%s:%d: does not hold: %s\n", file, line, what);
	abort();
}

FUZZ_NOT_FOLLOWED bool fuzz_all_zero(const void *p, size_t n)
{
	const uint8_t *q = p;

	for (size_t i = 0; i < n; i++) {
		if (q[i] != 0U) {
			return false;
		}
	}
	return true;
}

bool fuzz_inside(const uint8_t *p, size_t n, const uint8_t *buf, size_t len)
{
	return p >= buf && n <= len && (size_t)(p - buf) <= len - n;
}

void fuzz_seeds(void (*make)(void))
{
	if (getenv("FUZZ_SEEDS") != NULL) {
		make();
		exit(0);
	}
}

void fuzz_seed(const char *name, const uint8_t *p, size_t n)
{
	char path[512];
	FILE *f;

	snprintf(path, sizeof(path), "%s/%s", getenv("FUZZ_SEEDS"), name);
	f = fopen(path, "wb");
	FUZZ_CHECK(f != NULL && fwrite(p, 1, n, f) == n && fclose(f) == 0);
}

uint8_t fuzz_u8(struct fuzz_in *in)
{
	return in->pos < in->len ? in->p[in->pos++] : 0U;
}

uint8_t *fuzz_block(const uint8_t *p, size_t n)
{
	uint8_t *b = malloc(n); /* none: a block of which no octet may be read */

	FUZZ_CHECK(b != NULL);
	if (n > 0U) {
		memcpy(b, p, n);
	}
	return b;
}

uint8_t *fuzz_take(struct fuzz_in *in, size_t n, size_t *got)
{
	*got = n < in->len - in->pos ? n : in->len - in->pos;
	in->pos += *got;
	return fuzz_block(&in->p[in->pos - *got], *got);
}

/* The outer message of OSCORE: the option, and the ciphertext of pt. */
static size_t outer(uint8_t code, const uint8_t token[2], const uint8_t *opt, size_t opt_len,
		    const uint8_t key[ONRP_JOIN_AEAD_KEY], const uint8_t nonce[ONRP_JOIN_AEAD_NONCE],
		    const uint8_t *aad, int aad_len, const uint8_t *pt, size_t pt_len, uint8_t *out,
		    size_t cap)
{
	uint8_t ct[ONRP_OSCORE_PT_MAX + ONRP_JOIN_AEAD_TAG];
	struct onrp_coap m = {.type = ONRP_COAP_NON, .code = code, .mid = 0x1234, .tkl = 2};
	int n;

	if (aad_len < 0 || pt_len > ONRP_OSCORE_PT_MAX ||
	    onrp_join_aead_encrypt(key, nonce, aad, (size_t)aad_len, pt, pt_len, ct) != 0) {
		return 0;
	}
	memcpy(m.token, token, 2);
	(void)onrp_coap_add(&m, ONRP_COAP_OPT_OSCORE, opt, (uint16_t)opt_len);
	m.payload = ct;
	m.payload_len = pt_len + ONRP_JOIN_AEAD_TAG;
	n = onrp_coap_encode(&m, out, cap);
	return n > 0 ? (size_t)n : 0U;
}

size_t fuzz_seal_request(const struct onrp_oscore *o, uint64_t ssn, const uint8_t token[2],
			 const uint8_t *pt, size_t pt_len, uint8_t *out, size_t cap)
{
	uint8_t opt[1 + ONRP_OSCORE_PIV_MAX + ONRP_OSCORE_ID_MAX], nonce[ONRP_JOIN_AEAD_NONCE],
		aad[AAD_MAX];
	uint8_t *piv = &opt[1];
	size_t piv_len = 1;

	while (piv_len < ONRP_OSCORE_PIV_MAX && (ssn >> (8U * piv_len)) != 0U) {
		piv_len++;
	}
	for (size_t i = 0; i < piv_len; i++) {
		piv[i] = (uint8_t)(ssn >> (8U * (piv_len - 1U - i)));
	}
	opt[0] = (uint8_t)(0x08U | piv_len);
	memcpy(&piv[piv_len], o->sender_id, o->sender_id_len);
	oscore_nonce(o, o->sender_id, o->sender_id_len, piv, piv_len, nonce);
	return outer(ONRP_COAP_POST, token, opt, 1U + piv_len + o->sender_id_len, o->sender_key,
		     nonce, aad,
		     oscore_aad(o->sender_id, o->sender_id_len, piv, piv_len, aad, sizeof(aad)), pt,
		     pt_len, out, cap);
}

size_t fuzz_seal_response(const struct onrp_oscore *o, const struct onrp_oscore_bind *bind,
			  const uint8_t token[2], const uint8_t *pt, size_t pt_len, uint8_t *out,
			  size_t cap)
{
	uint8_t nonce[ONRP_JOIN_AEAD_NONCE], aad[AAD_MAX];

	oscore_nonce(o, bind->kid, bind->kid_len, bind->piv, bind->piv_len, nonce);
	return outer(ONRP_COAP_CHANGED, token, NULL, 0, o->sender_key, nonce, aad,
		     oscore_aad(bind->kid, bind->kid_len, bind->piv, bind->piv_len, aad, sizeof(aad)),
		     pt, pt_len, out, cap);
}

size_t fuzz_seal_msg3(const struct onrp_edhoc_cfg *cfg, const struct onrp_edhoc_half *half,
		      const uint8_t *pt, size_t pt_len, uint8_t *out, size_t cap)
{
	uint8_t key[ONRP_JOIN_AEAD_KEY], iv[ONRP_JOIN_AEAD_NONCE], a3[45];
	size_t head = onrp_cbor_head_len(pt_len + ONRP_JOIN_AEAD_TAG);
	struct onrp_edhoc e;
	struct onrp_cbor_w w;

	if (head + pt_len + ONRP_JOIN_AEAD_TAG > cap || onrp_edhoc_load(&e, cfg, half) != 0 ||
	    edhoc_k3(&e, key, iv, a3) != 0) {
		return 0;
	}
	onrp_cbor_w_init(&w, out, cap);
	onrp_cbor_bstr_head(&w, pt_len + ONRP_JOIN_AEAD_TAG);
	(void)onrp_join_aead_encrypt(key, iv, a3, sizeof(a3), pt, pt_len, &out[head]);
	return head + pt_len + ONRP_JOIN_AEAD_TAG;
}

size_t fuzz_seal_msg2(const uint8_t *msg1, size_t msg1_len,
		      const uint8_t eph_sk[ONRP_JOIN_P256_LEN], const uint8_t *pt, size_t pt_len,
		      uint8_t *out, size_t cap)
{
	static const uint8_t bstr32[2] = {0x58, 0x20};
	uint8_t g_y[ONRP_JOIN_P256_LEN], y[ONRP_JOIN_P256_LEN], h1[ONRP_JOIN_HASH_LEN],
		th2[ONRP_JOIN_HASH_LEN], g_xy[ONRP_JOIN_P256_LEN], prk_2e[ONRP_JOIN_HASH_LEN];
	const struct onrp_join_part m1 = {msg1, msg1_len};
	const struct onrp_join_part th[] = {{bstr32, 2}, {g_y, sizeof(g_y)}, {bstr32, 2},
					    {h1, sizeof(h1)}};
	size_t body = ONRP_JOIN_P256_LEN + pt_len, head = onrp_cbor_head_len(body), n;
	struct onrp_cbor_r r;
	struct onrp_cbor_w w;
	const uint8_t *g_x, *skip;
	uint64_t method;

	/* message_1 = (METHOD, SUITES_I, G_X, ...), RFC 9528 5.2.1 */
	onrp_cbor_r_init(&r, msg1, msg1_len);
	if (head + body > cap || onrp_cbor_get_uint(&r, &method) != 0 ||
	    onrp_cbor_get_item(&r, &skip, &n) != 0 || onrp_cbor_get_bstr(&r, &g_x, &n) != 0 ||
	    n != ONRP_JOIN_P256_LEN || onrp_join_p256_public(eph_sk, g_y, y) != 0 ||
	    onrp_join_sha256(&m1, 1, h1) != 0 || onrp_join_sha256(th, 4, th2) != 0 ||
	    onrp_join_p256_ecdh(eph_sk, g_x, NULL, g_xy) != 0 ||
	    edhoc_extract(th2, g_xy, prk_2e) != 0) {
		return 0;
	}
	onrp_cbor_w_init(&w, out, cap);
	onrp_cbor_bstr_head(&w, body);
	memcpy(&out[head], g_y, sizeof(g_y));
	/* KEYSTREAM_2, as long as the plaintext (RFC 9528 5.3.2) */
	if (edhoc_kdf(prk_2e, 0, th2, sizeof(th2), &out[head + sizeof(g_y)], pt_len) != 0) {
		return 0;
	}
	for (size_t i = 0; i < pt_len; i++) {
		out[head + sizeof(g_y) + i] ^= pt[i];
	}
	return head + body;
}
