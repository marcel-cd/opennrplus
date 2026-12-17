// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0

/* cloud/enrol_pin.c with keystore/keystore_fp.c: which certificates a
 * gateway that belongs to a cloud takes, and which proof makes it believe
 * that a new board took its place. Against the PC's
 * mbedtls (3.6 or later; the firmware's is ESP-IDF's). The certificates
 * are made by test/run.sh into pki/ of the directory this runs in — none
 * is kept in the tree:
 *   root > issuing > leaf, leaf2, leaf_expired, leaf_future (the
 *   gateway's key), leaf_other (another key); root > issuing2 > leaf_ca2;
 *   issuing_old: issuing's name and key, ended in 2021;
 *   froot > fissuing > fleaf: another cloud, for the gateway's key. */

#include <string.h>

#include <mbedtls/build_info.h>
#include <mbedtls/pk.h>
#include <mbedtls/psa_util.h>
#include <psa/crypto.h>

#include "check.h"
#include "enrol.h"
#include "identity.h"
#include "keystore/keystore.h"
#include "keystore/keystore_priv.h"

static const char *s_pin_file; /* the chain on file; NULL: none */
static const char *s_key_file; /* the gateway's key */

static size_t file(const char *path, void *out, size_t cap)
{
	FILE *f = fopen(path, "rb");
	size_t n = f != NULL ? fread(out, 1, cap, f) : 0;

	if (f == NULL) {
		printf("  %s is missing\n", path);
	} else {
		fclose(f);
	}
	return n;
}

/* The identity's chain: the PEM with its NUL, as enrol_store.c stores it. */
esp_err_t identity_get_chain_pem(void *out, size_t out_size, size_t *written)
{
	if (s_pin_file == NULL) {
		return ESP_ERR_NOT_FOUND;
	}
	size_t n = file(s_pin_file, out, out_size - 1);

	((char *)out)[n] = '\0';
	*written = n + 1;
	return ESP_OK;
}

static int key_file_load(mbedtls_pk_context *pk, const char *path)
{
#if MBEDTLS_VERSION_MAJOR >= 4
	return mbedtls_pk_parse_keyfile(pk, path, NULL);
#else
	return mbedtls_pk_parse_keyfile(pk, path, NULL, mbedtls_psa_get_random,
	                                MBEDTLS_PSA_RANDOM_STATE);
#endif
}

/* The keystore's key pair: from NVS on the gateway, from a file here. */
int keystore_load_pk(mbedtls_pk_context *pk)
{
	return key_file_load(pk, s_key_file);
}

/* The cloud's answer: a certificate and the chain it sends with it (two
 * files at most, NULL none). */
static bool taken(const char *leaf, const char *c0, const char *c1)
{
	static onrp_cloud_EnrolResponse resp;
	const char *chain[] = {c0, c1};

	memset(&resp, 0, sizeof(resp));
	resp.cert_der.size = (pb_size_t)file(leaf, resp.cert_der.bytes, sizeof(resp.cert_der.bytes));
	for (int i = 0; i < 2 && chain[i] != NULL; i++) {
		resp.chain_certs_der[i].size = (pb_size_t)file(chain[i], resp.chain_certs_der[i].bytes,
		                                               sizeof(resp.chain_certs_der[i].bytes));
		resp.chain_certs_der_count++;
	}
	return enrol_pin_allows(&resp);
}

#define OWN_CHAIN     "pki/issuing.der", "pki/root.der"
#define NEW_CA_CHAIN  "pki/issuing2.der", "pki/root.der"
#define FOREIGN_CHAIN "pki/fissuing.der", "pki/froot.der"
#define NO_CHAIN      NULL, NULL

static void pinned(void)
{
	s_pin_file = "pki/pin.pem"; /* issuing + root, what the first answer brought */

	CASE("its cloud's certificate for its key: taken");
	CHECK(taken("pki/leaf.der", OWN_CHAIN));
	CASE("a renewed one — another certificate, the same key: taken");
	CHECK(taken("pki/leaf2.der", OWN_CHAIN));
	CASE("the same without a chain in the answer: taken");
	CHECK(taken("pki/leaf.der", NO_CHAIN));
	CASE("one that ended in 2021: taken, the dates do not count");
	CHECK(taken("pki/leaf_expired.der", OWN_CHAIN));
	CASE("one valid from 2090 on, as every one looks to a gateway without a clock: taken");
	CHECK(taken("pki/leaf_future.der", OWN_CHAIN));
	CASE("a new issuing CA below the same root, its chain in the answer: taken");
	CHECK(taken("pki/leaf_ca2.der", NEW_CA_CHAIN));
	CASE("the same without the chain that leads to the root: not taken");
	CHECK(!taken("pki/leaf_ca2.der", NO_CHAIN));

	CASE("its cloud's certificate for another key: not taken");
	CHECK(!taken("pki/leaf_other.der", OWN_CHAIN));
	CASE("another cloud's certificate for its key, with that cloud's chain: not taken");
	CHECK(!taken("pki/fleaf.der", FOREIGN_CHAIN));
	CASE("another cloud's certificate, this cloud's chain claimed with it: not taken");
	CHECK(!taken("pki/fleaf.der", OWN_CHAIN));
	CASE("another cloud's certificate, no chain: not taken");
	CHECK(!taken("pki/fleaf.der", NO_CHAIN));
	CASE("a CA's certificate offered as the gateway's: not taken");
	CHECK(!taken("pki/issuing.der", OWN_CHAIN));
	CASE("what is no certificate: not taken");
	CHECK(!taken("pki/gw.key", OWN_CHAIN));
}

static void other_pins_and_keys(void)
{
	s_pin_file = "pki/pin_old.pem";
	CASE("the pinned issuing CA ended in 2021: its cloud's certificate still taken");
	CHECK(taken("pki/leaf.der", OWN_CHAIN));
	CASE("the pinned issuing CA ended in 2021: another cloud's still not taken");
	CHECK(!taken("pki/fleaf.der", FOREIGN_CHAIN));

	s_pin_file = NULL;
	CASE("no chain on file where one was expected: nothing is taken");
	CHECK(!taken("pki/leaf.der", OWN_CHAIN));
	s_pin_file = "pki/gw.key";
	CASE("the chain on file is no certificate: nothing is taken");
	CHECK(!taken("pki/leaf.der", OWN_CHAIN));

	s_pin_file = "pki/pin.pem";
	s_key_file = "pki/other.key"; /* the board was replaced: another key */
	CASE("a replaced board: the old board's certificate is not taken");
	CHECK(!taken("pki/leaf.der", OWN_CHAIN));
	CASE("a replaced board: the certificate for its own key is taken");
	CHECK(taken("pki/leaf_other.der", OWN_CHAIN));
}

/* ---- the proof of a replaced board -------------------------------- */

#define NET    0x5C3A91E7u /* the network of the proof run.sh made */
#define TAG    "onrp-replaced"
#define TAG_N  13U
#define PROOF  ENROL_REPLACED_PROOF_LEN
#define NONCE  ENROL_REPLACED_NONCE_LEN
#define ECDSA  PSA_ALG_ECDSA(PSA_ALG_SHA_256)

static uint8_t s_nonce[NONCE]; /* the hello's, run.sh's openssl proof is over it */

/* The cloud's proof, signed with key_path, for the key in for_key, the
 * Network ID nid and s_nonce: "onrp-replaced" || its hash || nid (big
 * endian) || nonce, r || s. */
static bool proof(const char *key_path, const char *for_key, uint32_t nid, uint8_t sig[PROOF])
{
	uint8_t msg[TAG_N + KEYSTORE_KEY_HASH_LEN + 4U + NONCE] = TAG;
	const char *own = s_key_file;
	psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
	mbedtls_svc_key_id_t id = MBEDTLS_SVC_KEY_ID_INIT;
	mbedtls_pk_context pk;
	size_t n = 0;

	s_key_file = for_key;
	bool ok = keystore_key_hash(msg + TAG_N);

	s_key_file = own;
	for (int i = 0; i < 4; i++) {
		msg[TAG_N + KEYSTORE_KEY_HASH_LEN + i] = (uint8_t)(nid >> (24 - 8 * i));
	}
	memcpy(msg + TAG_N + KEYSTORE_KEY_HASH_LEN + 4U, s_nonce, NONCE);
	mbedtls_pk_init(&pk);
	ok = ok && key_file_load(&pk, key_path) == 0 &&
	     mbedtls_pk_get_psa_attributes(&pk, PSA_KEY_USAGE_SIGN_MESSAGE, &attr) == 0;
	psa_set_key_algorithm(&attr, ECDSA);
	ok = ok && mbedtls_pk_import_into_psa(&pk, &attr, &id) == 0 &&
	     psa_sign_message(id, ECDSA, msg, sizeof(msg), sig, PROOF, &n) == PSA_SUCCESS &&
	     n == PROOF;
	(void)psa_destroy_key(id);
	psa_reset_key_attributes(&attr);
	mbedtls_pk_free(&pk);
	return ok;
}

static void replaced(void)
{
	static const char hex[] = "0123456789ABCDEF";
	uint8_t hash[KEYSTORE_KEY_HASH_LEN], theirs[KEYSTORE_KEY_HASH_LEN + 1];
	uint8_t der[80], sig[PROOF], other[NONCE];
	char fp[KEYSTORE_FP_LEN], *p = fp;
	size_t n = 0;

	s_pin_file = "pki/pin.pem";
	s_key_file = "pki/gw.key";
	CASE("the hash of its key is openssl's SHA-256 of its SubjectPublicKeyInfo");
	CHECK(keystore_key_hash(hash));
	CHECK(file("pki/gw.fp", theirs, sizeof(theirs)) == sizeof(hash));
	CHECK(memcmp(hash, theirs, sizeof(hash)) == 0);
	CASE("... and begins with the fingerprint the operator compares");
	for (int i = 0; i < 8; i++) {
		if (i > 0 && i % 2 == 0) {
			*p++ = '-';
		}
		*p++ = hex[hash[i] >> 4];
		*p++ = hex[hash[i] & 15U];
	}
	*p = '\0';
	CHECK(strcmp(keystore_fingerprint(), fp) == 0);

	CASE("openssl's proof by its cloud's issuing CA, for its key, network and nonce: verified");
	CHECK(file("pki/replaced.nonce", s_nonce, sizeof(s_nonce)) == NONCE);
	n = file("pki/replaced.sig", der, sizeof(der));
	CHECK(mbedtls_ecdsa_der_to_raw(256, der, n, sig, sizeof(sig), &n) == 0 && n == PROOF);
	CHECK(enrol_pin_replaced(sig, PROOF, NET, s_nonce, NONCE));
	CASE("the same for another network: not verified");
	CHECK(!enrol_pin_replaced(sig, PROOF, NET + 1, s_nonce, NONCE));
	CASE("the same over another nonce (a proof saved from an earlier hello): not verified");
	memcpy(other, s_nonce, NONCE);
	other[NONCE - 1] ^= 0x01;
	CHECK(!enrol_pin_replaced(sig, PROOF, NET, other, NONCE));
	CASE("the same with no nonce, or one cut short: not verified");
	CHECK(!enrol_pin_replaced(sig, PROOF, NET, NULL, 0));
	CHECK(!enrol_pin_replaced(sig, PROOF, NET, s_nonce, NONCE - 1));
	CASE("the same with one bit changed, cut short, or for Network ID 0: not verified");
	CHECK(!enrol_pin_replaced(sig, PROOF - 1, NET, s_nonce, NONCE));
	CHECK(!enrol_pin_replaced(sig, PROOF, 0, s_nonce, NONCE));
	sig[17] ^= 0x01;
	CHECK(!enrol_pin_replaced(sig, PROOF, NET, s_nonce, NONCE));

	CASE("a proof by the pinned root's key: verified, it is of the pinned chain");
	CHECK(proof("pki/root.key", "pki/gw.key", 0x01020304, sig));
	CHECK(enrol_pin_replaced(sig, PROOF, 0x01020304, s_nonce, NONCE));
	CASE("a proof by another cloud's CA: not verified");
	CHECK(proof("pki/fissuing.key", "pki/gw.key", NET, sig));
	CHECK(!enrol_pin_replaced(sig, PROOF, NET, s_nonce, NONCE));
	CASE("a proof by the gateway's own key: not verified");
	CHECK(proof("pki/gw.key", "pki/gw.key", NET, sig));
	CHECK(!enrol_pin_replaced(sig, PROOF, NET, s_nonce, NONCE));
	CASE("its cloud's proof for another board's key: not verified");
	CHECK(proof("pki/issuing.key", "pki/other.key", NET, sig));
	CHECK(!enrol_pin_replaced(sig, PROOF, NET, s_nonce, NONCE));

	CHECK(proof("pki/issuing.key", "pki/gw.key", NET, sig));
	CASE("its cloud's proof, the pinned issuing CA ended in 2021: verified, dates do not count");
	s_pin_file = "pki/pin_old.pem";
	CHECK(enrol_pin_replaced(sig, PROOF, NET, s_nonce, NONCE));
	CASE("its cloud's proof, but no pin on file: not verified");
	s_pin_file = NULL;
	CHECK(!enrol_pin_replaced(sig, PROOF, NET, s_nonce, NONCE));
	CASE("its cloud's proof, the board replaced since (another key): not verified");
	s_pin_file = "pki/pin.pem";
	s_key_file = "pki/other.key";
	CHECK(!enrol_pin_replaced(sig, PROOF, NET, s_nonce, NONCE));
}

int main(void)
{
	s_key_file = "pki/gw.key";
	CASE("the PC's crypto starts, the gateway's key loads");
	CHECK(psa_crypto_init() == PSA_SUCCESS);
	CHECK(keystore_fp_compute() == ESP_OK && strlen(keystore_fingerprint()) == 19);

	pinned();
	other_pins_and_keys();
	replaced();
	return t_result("t_pin");
}
