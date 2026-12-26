// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   enrol_pin.c
 * @brief  The pin: whether a certificate, or the word that a new board
 *         took the gateway's place, comes from the cloud this gateway
 *         belongs to (identity.h).
 *
 * The CA chain stored with the gateway's first certificate is what it
 * trusts. A later certificate must lead back to it — directly, or over
 * the intermediate certificates of its own answer (a cloud that changed
 * its issuing CA below the same root) — and must be for the gateway's
 * own key. A cloud that merely answers "added" is not believed: another
 * cloud in the same network cannot take the gateway over.
 *
 * "Replaced" (rule G1) makes the gateway drop its network, so it counts
 * only with the proof signed by a key of the pinned chain over the
 * gateway's own key, the network it runs and the nonce of the hello it
 * just sent: another cloud, a proof for another board or network, or one
 * saved from an earlier answer makes it drop nothing.
 *
 * The gateway's code is believed as the certificate has it: a forged one
 * would send the gateway's messages to topics nobody reads, over a broker
 * session that looks well.
 */
#include "enrol.h"

#include <stdlib.h>
#include <string.h>

#include "esp_log.h"
#include "identity.h"
#include "keystore/keystore.h"
#include "mbedtls/pk.h"
#include "mbedtls/x509_crt.h"
#include "psa/crypto.h"

static const char *TAG = "cloud.enrol";

/* What the identity stores at most (config_table.c). */
#define CHAIN_PEM_MAX 4096

/* The pinned chain from NVS as the trusted certificates. 4 KB from the
 * heap for the moment of reading it. */
static bool load_pin(mbedtls_x509_crt *pin)
{
	size_t len = 0;
	char *pem = malloc(CHAIN_PEM_MAX + 1);
	bool ok = false;

	if (pem == NULL) {
		return false;
	}
	if (identity_get_chain_pem(pem, CHAIN_PEM_MAX, &len) == ESP_OK && len > 0U) {
		pem[len] = '\0'; /* the PEM parser asks for a NUL at the end */
		ok = mbedtls_x509_crt_parse(pin, (const unsigned char *)pem, len + 1U) == 0;
	}
	free(pem);
	return ok;
}

bool enrol_pin_allows(const onrp_cloud_EnrolResponse *resp)
{
	mbedtls_x509_crt pin;
	mbedtls_x509_crt crt;
	uint32_t flags = 0;
	bool ok = false;

	mbedtls_x509_crt_init(&pin);
	mbedtls_x509_crt_init(&crt);
	/* The signatures are checked through PSA; started already, this
	 * does nothing. */
	if (psa_crypto_init() != PSA_SUCCESS || !load_pin(&pin)) {
		/* Closed, not open: without its pin the gateway takes nothing. */
		ESP_LOGE(TAG, "the CA chain of this gateway's cloud does not load");
	} else if (mbedtls_x509_crt_parse_der(&crt, resp->cert_der.bytes, resp->cert_der.size) !=
	           0) {
		ESP_LOGW(TAG, "the answer's certificate does not parse");
	} else {
		/* The answer's own chain is the way up to the pin, never
		 * trusted by itself; a part that does not parse is no way. */
		for (pb_size_t i = 0; i < resp->chain_certs_der_count; i++) {
			(void)mbedtls_x509_crt_parse_der(&crt, resp->chain_certs_der[i].bytes,
			                                 resp->chain_certs_der[i].size);
		}

		int rc = mbedtls_x509_crt_verify(&crt, &pin, NULL, NULL, &flags, NULL, NULL);

		/* The dates do not count (enrol.h). */
		flags &= ~(uint32_t)(MBEDTLS_X509_BADCERT_EXPIRED | MBEDTLS_X509_BADCERT_FUTURE);
		if ((rc != 0 && rc != MBEDTLS_ERR_X509_CERT_VERIFY_FAILED) || flags != 0U) {
			ESP_LOGW(TAG, "the certificate is not signed by this gateway's cloud "
			              "(verify -0x%04x, flags 0x%lx)",
			         (unsigned)-rc, (unsigned long)flags);
		} else if (!keystore_is_own_key(&crt.pk)) {
			ESP_LOGW(TAG, "the certificate is for another key than this gateway's");
		} else {
			ok = true;
		}
	}
	mbedtls_x509_crt_free(&crt);
	mbedtls_x509_crt_free(&pin);
	return ok;
}

/* The attribute type commonName (X.520, 2.5.4.3), DER. */
static const uint8_t OID_CN[] = {0x55, 0x04, 0x03};

bool enrol_pin_names(const onrp_cloud_EnrolResponse *resp, const char *code)
{
	mbedtls_x509_crt crt;
	bool ok = false;

	mbedtls_x509_crt_init(&crt);
	if (psa_crypto_init() == PSA_SUCCESS &&
	    mbedtls_x509_crt_parse_der(&crt, resp->cert_der.bytes, resp->cert_der.size) == 0) {
		const mbedtls_x509_name *n = &crt.subject;

		while (n != NULL && (n->oid.len != sizeof(OID_CN) ||
		                     memcmp(n->oid.p, OID_CN, sizeof(OID_CN)) != 0)) {
			n = n->next;
		}
		ok = n != NULL && n->val.len == strlen(code) &&
		     memcmp(n->val.p, code, n->val.len) == 0;
	}
	mbedtls_x509_crt_free(&crt);
	return ok;
}

/* The text the proof begins with (the cloud's adding.replaced.ts): never
 * the start of the DER structures the same CA key signs (certificates,
 * revocation lists), so no signature of one is a proof. */
#define REPLACED_TAG     "onrp-replaced"
#define REPLACED_TAG_LEN (sizeof(REPLACED_TAG) - 1U)
#define REPLACED_ALG     PSA_ALG_ECDSA(PSA_ALG_SHA_256)

/* Whether the key of one certificate of the pin signed msg: a P-256 key,
 * imported into PSA for this one check; any other kind of key signed no
 * proof. */
static bool signed_by(const mbedtls_x509_crt *c, const uint8_t *msg, size_t len,
                      const uint8_t *sig)
{
	psa_key_attributes_t attr = PSA_KEY_ATTRIBUTES_INIT;
	mbedtls_svc_key_id_t key = MBEDTLS_SVC_KEY_ID_INIT;
	bool ok = false;

	if (mbedtls_pk_get_psa_attributes(&c->pk, PSA_KEY_USAGE_VERIFY_MESSAGE, &attr) == 0 &&
	    psa_get_key_type(&attr) == PSA_KEY_TYPE_ECC_PUBLIC_KEY(PSA_ECC_FAMILY_SECP_R1) &&
	    psa_get_key_bits(&attr) == 256U) {
		psa_set_key_algorithm(&attr, REPLACED_ALG);
		if (mbedtls_pk_import_into_psa(&c->pk, &attr, &key) == 0) {
			ok = psa_verify_message(key, REPLACED_ALG, msg, len, sig,
			                        ENROL_REPLACED_PROOF_LEN) == PSA_SUCCESS;
			(void)psa_destroy_key(key);
		}
	}
	psa_reset_key_attributes(&attr);
	return ok;
}

bool enrol_pin_replaced(const uint8_t *proof, size_t len, uint32_t network_id,
                        const uint8_t *nonce, size_t nonce_len)
{
	uint8_t msg[REPLACED_TAG_LEN + KEYSTORE_KEY_HASH_LEN + 4U + ENROL_REPLACED_NONCE_LEN];
	uint8_t *nid = msg + REPLACED_TAG_LEN + KEYSTORE_KEY_HASH_LEN;
	mbedtls_x509_crt pin;
	bool ok = false;

	if (proof == NULL || len != ENROL_REPLACED_PROOF_LEN || network_id == 0U ||
	    nonce == NULL || nonce_len != ENROL_REPLACED_NONCE_LEN) {
		return false;
	}
	memcpy(msg, REPLACED_TAG, REPLACED_TAG_LEN);
	if (!keystore_key_hash(msg + REPLACED_TAG_LEN)) {
		return false;
	}
	nid[0] = (uint8_t)(network_id >> 24);
	nid[1] = (uint8_t)(network_id >> 16);
	nid[2] = (uint8_t)(network_id >> 8);
	nid[3] = (uint8_t)network_id;
	memcpy(nid + 4, nonce, ENROL_REPLACED_NONCE_LEN);
	mbedtls_x509_crt_init(&pin);
	if (psa_crypto_init() == PSA_SUCCESS && load_pin(&pin)) {
		for (const mbedtls_x509_crt *c = &pin; c != NULL && !ok; c = c->next) {
			ok = c->raw.len > 0U && signed_by(c, msg, sizeof(msg), proof);
		}
	}
	mbedtls_x509_crt_free(&pin);
	return ok;
}
