// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   enrol_pin.c
 * @brief  The pin: whether a certificate comes from the cloud this
 *         gateway belongs to (identity.h).
 *
 * The CA chain stored with the gateway's first certificate is what it
 * trusts. A later certificate must lead back to it — directly, or over
 * the intermediate certificates of its own answer (a cloud that changed
 * its issuing CA below the same root) — and must be for the gateway's
 * own key. A cloud that merely answers "added" is not believed: another
 * cloud in the same network cannot take the gateway over.
 */
#include "enrol.h"

#include <stdlib.h>

#include "esp_log.h"
#include "identity.h"
#include "keystore/keystore.h"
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
