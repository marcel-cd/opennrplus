// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   keystore.h
 * @brief  Client-auth keypair custody (mbedtls / PSA Crypto).
 *
 * Per gateway-firmware-contract §1, §10: client-auth EC P-256 key,
 * generated on-device, used for the cloud enrolment CSR and the
 * subsequent mTLS broker handshake. CRA default-class self-assessment
 * (EN 18031-1) is satisfied by the production hardening described in
 * keystore.c — same code path in dev and release; the protection
 * comes from the platform (flash encryption + Secure Boot V2 + NVS
 * encryption + JTAG-disable).
 *
 * Implementations:
 *   - keystore.c     — soft mbedtls EC, PEM in NVS (this build).
 *   - keystore_ds.c  — future ESP32-S3 Digital Signature peripheral
 *                      with EXPORT cleared. Required only for higher
 *                      CRA classes (Annex III/IV) or a stricter
 *                      threat model. Not on the current roadmap.
 *
 * Public API:
 *   - keystore_init()          — provisions / loads the keypair.
 *   - keystore_build_csr_pem() — generates a Phase-1 enrolment CSR.
 *
 * The mTLS sign path runs through esp-mqtt → mbedtls, which reads
 * CFG_CLOUD_PRIV_KEY_PEM from NVS directly — no dedicated
 * keystore_sign() is needed in this implementation.
 */
#ifndef KEYSTORE_KEYSTORE_H
#define KEYSTORE_KEYSTORE_H

#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Ensure a keypair exists. Generates a fresh EC P-256 pair on first
 * call (one-time, persisted in NVS); idempotent thereafter.
 */
esp_err_t keystore_init(void);

/**
 * Build a Phase-1 enrolment CSR in PEM form.
 *   - Subject: CN=<serial>
 *   - SAN URI: TODO (cloud Phase-1 PkiService is a placeholder that
 *              just SHA-256s the CSR PEM, so SAN isn't validated yet).
 *   - Signature: ECDSA-SHA256 by the keypair from NVS.
 *
 * @param[in]  serial   the GW-… identifier; CN value
 * @param[out] out      PEM destination, NUL-terminated
 * @param[in]  out_size buffer capacity
 * @param[out] written  bytes written excluding NUL (may be NULL)
 *
 * @return ESP_OK or an esp_err_t-shaped failure code. The mbedtls
 *         error (negative) is logged at ERROR level.
 */
esp_err_t keystore_build_csr_pem(const char *serial,
                                 char *out, size_t out_size,
                                 size_t *written);

/**
 * Build a Phase-1 enrolment CSR in DER form. Same subject + signature
 * shape as keystore_build_csr_pem(); the only difference is the
 * encoding, which avoids the base64 + PEM-armour round-trip when the
 * caller is going to ship the CSR over a binary wire (today: the
 * cloud-enrol_001 protobuf envelope).
 *
 * @param[in]  serial   the GW-… identifier; CN value
 * @param[out] out      DER destination
 * @param[in]  out_size buffer capacity (≥ ~256 B is comfortable for
 *                      an EC P-256 CSR with a single CN extension)
 * @param[out] written  bytes written (must be non-NULL; caller needs
 *                      the length to bound the wire-encode step)
 *
 * @return ESP_OK or an esp_err_t-shaped failure code.
 */
esp_err_t keystore_build_csr_der(const char *serial,
                                 uint8_t *out, size_t out_size,
                                 size_t *written);

#ifdef __cplusplus
}
#endif

#endif /* KEYSTORE_KEYSTORE_H */
