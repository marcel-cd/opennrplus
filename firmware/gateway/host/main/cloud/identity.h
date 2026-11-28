// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   identity.h
 * @brief  Gateway identity bundle accessors.
 *
 * Thin wrapper around the config registry. Centralises the
 * "what counts as enrolled" question so handlers/proto/MQTT all
 * agree, and makes the SE swap a single-call boundary.
 *
 * Pre-enrolment: identity_get_serial() returns the operator-supplied
 * "GW-…" string from CFG_FACTORY_SERIAL (or "" if unconfigured).
 *
 * Post-enrolment: identity_get_cert_pem() / identity_get_cert_fingerprint()
 * carry the cloud-issued bundle. identity_is_enrolled() flips true.
 */
#ifndef CLOUD_IDENTITY_H
#define CLOUD_IDENTITY_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/* ---- Reads -------------------------------------------------------- */
esp_err_t identity_get_serial      (char *out, size_t out_size);
esp_err_t identity_get_claim_token (char *out, size_t out_size);
esp_err_t identity_get_cert_pem    (void *out, size_t out_size, size_t *written);
esp_err_t identity_get_chain_pem   (void *out, size_t out_size, size_t *written);
esp_err_t identity_get_cert_fingerprint(char *out, size_t out_size);
esp_err_t identity_get_broker_host (char *out, size_t out_size);
esp_err_t identity_get_broker_port (uint16_t *out);

/* True iff a cert PEM is on file (regardless of validity). */
bool identity_is_enrolled(void);

/* ---- Writes ------------------------------------------------------- */

/**
 * Stash the operator-supplied serial + claim token. Validates lengths
 * but doesn't sanity-check format (regex enforcement lives in the BLE
 * handler so the wire-level error message is precise).
 */
esp_err_t identity_set_factory(const char *serial, const char *claim_token);

/**
 * Persist the cloud's enrolment response. After a successful call,
 * identity_is_enrolled() returns true. Caller is expected to invoke
 * identity_clear_claim_token() afterwards.
 */
esp_err_t identity_persist_cloud_bundle(
	const char *cert_pem,    size_t cert_len,
	const char *chain_pem,   size_t chain_len,
	const char *broker_host, uint16_t broker_port,
	const char *valid_until,
	const char *fingerprint);

/* Wipe the one-shot claim token (single-use semantics, contract §2). */
esp_err_t identity_clear_claim_token(void);

#ifdef __cplusplus
}
#endif

#endif /* CLOUD_IDENTITY_H */
