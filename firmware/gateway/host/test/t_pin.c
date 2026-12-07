// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0

/* cloud/enrol_pin.c with keystore/keystore_fp.c: which certificates a
 * gateway that belongs to a cloud takes. Against the PC's mbedtls (3 or
 * later; the firmware's is ESP-IDF's). The certificates are made by
 * test/run.sh into pki/ of the directory this runs in — none is kept in
 * the tree:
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

/* The keystore's key pair: from NVS on the gateway, from a file here. */
int keystore_load_pk(mbedtls_pk_context *pk)
{
#if MBEDTLS_VERSION_MAJOR >= 4
	return mbedtls_pk_parse_keyfile(pk, s_key_file, NULL);
#else
	return mbedtls_pk_parse_keyfile(pk, s_key_file, NULL, mbedtls_psa_get_random,
	                                MBEDTLS_PSA_RANDOM_STATE);
#endif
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

int main(void)
{
	s_key_file = "pki/gw.key";
	CASE("the PC's crypto starts, the gateway's key loads");
	CHECK(psa_crypto_init() == PSA_SUCCESS);
	CHECK(keystore_fp_compute() == ESP_OK && strlen(keystore_fingerprint()) == 19);

	pinned();
	other_pins_and_keys();
	return t_result("t_pin");
}
