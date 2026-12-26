// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   identity.h
 * @brief  What a cloud gave this gateway: its code and its certificate.
 *
 * Thin wrapper around the config registry. Centralises the "is this
 * gateway added to a cloud" question so MQTT, the modules and the shell
 * all agree.
 *
 * The gateway's own key pair (keystore/) is its identity before any
 * cloud knows it. A cloud that adds it (cloud/hello.c) names it — its
 * code, the root of its MQTT topics tb/<code>/… and its certificate's
 * CN — and signs its certificate; both are stored here.
 *
 * The pin: the CA chain that came with the first certificate. While it
 * is stored the gateway belongs to that cloud — it takes a certificate
 * only from there (enrol_pin.c) — also when the cloud no longer lists it
 * and its certificate is wiped. Only a person lets it go (Disconnect on
 * the setup page, `cloud forget`, a pairing code typed at the gateway).
 * Without a pin a gateway that has nodes takes one only with a person's
 * word, too (enrol_store.c).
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
/* The gateway's code in its cloud; "" while no cloud has added it. */
esp_err_t identity_get_code        (char *out, size_t out_size);
esp_err_t identity_get_cert_pem    (void *out, size_t out_size, size_t *written);
esp_err_t identity_get_chain_pem   (void *out, size_t out_size, size_t *written);
esp_err_t identity_get_cert_fingerprint(char *out, size_t out_size);
esp_err_t identity_get_broker_host (char *out, size_t out_size);
esp_err_t identity_get_broker_port (uint16_t *out);
/* The address its cloud last answered "added" at; "" none stored. */
esp_err_t identity_get_cloud_url   (char *out, size_t out_size);
/* True: a person gave that address, with a pairing code. */
bool      identity_cloud_url_given (void);

/* True iff a certificate and a code are on file (regardless of the
 * certificate's validity): a cloud has added this gateway. */
bool identity_is_enrolled(void);

/* True iff a CA chain is on file: the gateway belongs to a cloud (the
 * pin), added there or not. */
bool identity_has_pin(void);

/* ---- Writes ------------------------------------------------------- */

/* The code the cloud gave this gateway (HelloResponse.gateway_code). */
esp_err_t identity_set_code(const char *code);

/* Where the cloud answered "added" (a base URL, cloud_url.h); given: a
 * person gave that address, with a pairing code. */
esp_err_t identity_set_cloud_url(const char *url, bool given);

/* The broker's address alone: the cloud has it elsewhere now, the
 * certificate stays. */
esp_err_t identity_set_broker(const char *host, uint16_t port);

/**
 * Persist the certificate bundle of the cloud's answer: the chain first,
 * then the certificate — a power cut in between leaves a gateway that
 * belongs to its cloud and asks it again, never one with a certificate
 * and no pin. With the code stored before it, identity_is_enrolled()
 * returns true afterwards.
 * Without a chain (NULL or length 0) the stored one stays: the pin.
 */
esp_err_t identity_persist_cloud_bundle(
	const char *cert_pem,    size_t cert_len,
	const char *chain_pem,   size_t chain_len,
	const char *broker_host, uint16_t broker_port,
	const char *valid_until,
	const char *fingerprint);

/* Wipe what the cloud gave: the certificate with its fingerprint and
 * validity, the broker, the code. With keep_pin the CA chain and the
 * cloud's address stay — the gateway still belongs to that cloud;
 * without, they go too. The key pair always stays: it is the gateway's
 * own, and a cloud knows the gateway by it. */
void identity_forget_cloud(bool keep_pin);

#ifdef __cplusplus
}
#endif

#endif /* CLOUD_IDENTITY_H */
