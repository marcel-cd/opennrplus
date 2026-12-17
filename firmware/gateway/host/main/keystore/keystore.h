// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   keystore.h
 * @brief  Client-auth keypair custody (mbedtls / PSA Crypto).
 *
 * Per gateway-firmware-contract §1, §10: client-auth EC P-256 key,
 * generated on-device, the gateway's own: a cloud knows the gateway by
 * it (its fingerprint), signs its certificate from the request built
 * here, and the mTLS broker handshake uses it. CRA default-class
 * self-assessment (EN 18031-1) is satisfied by the production hardening
 * described in keystore.c — same code path in dev and release; the
 * protection comes from the platform (flash encryption + Secure Boot V2
 * + NVS encryption + JTAG-disable).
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
 *   - keystore_fingerprint()   — the public key's fingerprint.
 *   - keystore_is_own_key()    — whether a public key is the gateway's.
 *   - keystore_build_csr_der() — a certificate request for the cloud.
 *
 * The mTLS sign path runs through esp-mqtt → mbedtls, which reads
 * CFG_CLOUD_PRIV_KEY_PEM from NVS directly — no dedicated
 * keystore_sign() is needed in this implementation.
 */
#ifndef KEYSTORE_KEYSTORE_H
#define KEYSTORE_KEYSTORE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Ensure a keypair exists. Generates a fresh EC P-256 pair on first
 * call (one-time, persisted in NVS); idempotent thereafter. Computes
 * the fingerprint.
 */
esp_err_t keystore_init(void);

/* "3F9A-2C71-88B0-E4D2" and its NUL. */
#define KEYSTORE_FP_LEN 20

/**
 * The gateway's fingerprint: SHA-256 over its public key (the DER of
 * its SubjectPublicKeyInfo), the first 16 hex digits, upper case, in
 * four groups. The cloud computes the same from the certificate request
 * and shows it to the operator, who compares the two. "" before
 * keystore_init() succeeded; never NULL.
 */
const char *keystore_fingerprint(void);

/* The SHA-256 of keystore_fingerprint() in full. */
#define KEYSTORE_KEY_HASH_LEN 32

/**
 * The SHA-256 over the gateway's public key, the DER of its
 * SubjectPublicKeyInfo (91 octets for its P-256 key: the uncompressed
 * point, the named curve): the 32 octets the cloud computes from the
 * certificate request (pki.service.ts keyFingerprint, in hex there).
 * The cloud's proof that a new board took this gateway's place is over
 * them (enrol_pin_replaced()). false: no key yet. Any task.
 */
bool keystore_key_hash(uint8_t out[KEYSTORE_KEY_HASH_LEN]);

/**
 * Whether a public key (mbedtls, e.g. a certificate's) is the gateway's
 * own: a certificate for another key is not this gateway's. Any task.
 */
struct mbedtls_pk_context;
bool keystore_is_own_key(const struct mbedtls_pk_context *pub);

/**
 * Build a certificate request (PKCS#10) in PEM form.
 *   - Subject: CN=<cn>
 *   - Signature: ECDSA-SHA256 by the keypair from NVS.
 *
 * @param[in]  cn       the subject's CN
 * @param[out] out      PEM destination, NUL-terminated
 * @param[in]  out_size buffer capacity
 * @param[out] written  bytes written excluding NUL (may be NULL)
 *
 * @return ESP_OK or an esp_err_t-shaped failure code. The mbedtls
 *         error (negative) is logged at ERROR level.
 */
esp_err_t keystore_build_csr_pem(const char *cn,
                                 char *out, size_t out_size,
                                 size_t *written);

/**
 * Build a certificate request in DER form. Same subject + signature
 * shape as keystore_build_csr_pem(); the only difference is the
 * encoding, which avoids the base64 + PEM-armour round-trip when the
 * caller is going to ship the CSR over a binary wire (today: the
 * cloud-enrol_001 HelloRequest). The cloud ignores the subject: it
 * names the gateway.
 *
 * @param[in]  cn       the subject's CN
 * @param[out] out      DER destination
 * @param[in]  out_size buffer capacity (≥ ~256 B is comfortable for
 *                      an EC P-256 CSR with a single CN extension)
 * @param[out] written  bytes written (must be non-NULL; caller needs
 *                      the length to bound the wire-encode step)
 *
 * @return ESP_OK or an esp_err_t-shaped failure code.
 */
esp_err_t keystore_build_csr_der(const char *cn,
                                 uint8_t *out, size_t out_size,
                                 size_t *written);

#ifdef __cplusplus
}
#endif

#endif /* KEYSTORE_KEYSTORE_H */
