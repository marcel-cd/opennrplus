// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* See hello_world.h: the certificates of fuzz_hello.c, read once from
 * pki/ where the target runs (test/build/fuzz/pki, made by make_pki.sh
 * before it: none is kept in the tree, so no input holds one — an input
 * says which of them an answer carries). */

#include <stdio.h>
#include <string.h>

#include <mbedtls/pk.h>
#include <mbedtls/psa_util.h>
#include <psa/crypto.h>

#include "fuzz_common.h"
#include "hello_world.h"
#include "keystore/keystore_priv.h"

struct der {
	uint8_t d[1024];
	size_t len;
};

static struct der s_leaf[H_LEAVES], s_chain[2][2];
static char s_fp[H_LEAVES][65];
uint8_t h_key[512];
size_t h_key_len;

static size_t file(const char *name, uint8_t *out, size_t cap)
{
	char path[64];
	FILE *f;
	size_t n;

	snprintf(path, sizeof(path), "pki/%s", name);
	f = fopen(path, "rb");
	if (f == NULL) {
		fprintf(stderr, "no %s: the certificates are made by host/test/make_pki.sh\n", path);
	}
	FUZZ_CHECK(f != NULL);
	n = fread(out, 1, cap, f);
	fclose(f);
	FUZZ_CHECK(n > 0U && n < cap);
	return n;
}

void h_pki_load(void)
{
	static const char *const leaf[H_LEAVES] = {"leaf.der", "leaf2.der", "leaf_other.der",
						   "fleaf.der"};
	static const char *const chain[2][2] = {{"issuing.der", "root.der"},
						{"fissuing.der", "froot.der"}};
	static const char hex[] = "0123456789abcdef";

	FUZZ_CHECK(psa_crypto_init() == PSA_SUCCESS);
	h_key_len = file("gw.key", h_key, sizeof(h_key) - 1U) + 1U; /* with its NUL */
	for (int i = 0; i < H_LEAVES; i++) {
		uint8_t hash[32];
		size_t n = 0;

		s_leaf[i].len = file(leaf[i], s_leaf[i].d, 768);
		FUZZ_CHECK(psa_hash_compute(PSA_ALG_SHA_256, s_leaf[i].d, s_leaf[i].len, hash,
					    sizeof(hash), &n) == PSA_SUCCESS);
		for (int k = 0; k < 32; k++) {
			s_fp[i][2 * k] = hex[hash[k] >> 4];
			s_fp[i][2 * k + 1] = hex[hash[k] & 0x0fU];
		}
	}
	for (int i = 0; i < 4; i++) {
		s_chain[i / 2][i % 2].len = file(chain[i / 2][i % 2], s_chain[i / 2][i % 2].d, 1024);
	}
}

const char *h_fp(int leaf)
{
	return s_fp[leaf];
}

void h_enrol(onrp_cloud_EnrolResponse *resp, int leaf, int chain)
{
	memcpy(resp->cert_der.bytes, s_leaf[leaf].d, s_leaf[leaf].len);
	resp->cert_der.size = (pb_size_t)s_leaf[leaf].len;
	resp->chain_certs_der_count = chain < 2 ? 2 : 0;
	for (int i = 0; chain < 2 && i < 2; i++) {
		memcpy(resp->chain_certs_der[i].bytes, s_chain[chain][i].d, s_chain[chain][i].len);
		resp->chain_certs_der[i].size = (pb_size_t)s_chain[chain][i].len;
	}
}

int keystore_load_pk(mbedtls_pk_context *pk)
{
#if MBEDTLS_VERSION_MAJOR >= 4
	return mbedtls_pk_parse_key(pk, h_key, h_key_len, NULL, 0);
#else
	return mbedtls_pk_parse_key(pk, h_key, h_key_len, NULL, 0, mbedtls_psa_get_random,
				    MBEDTLS_PSA_RANDOM_STATE);
#endif
}
