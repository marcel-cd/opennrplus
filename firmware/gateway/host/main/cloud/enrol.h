// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   enrol.h
 * @brief  The two ends of getting a certificate from a cloud: the
 *         HTTP(S) request that carries the protobuf messages of
 *         cloud-enrol_001.proto (enrol_http.c), and what the cloud
 *         answered into the gateway's identity (enrol_store.c), if the
 *         gateway's pin allows it (enrol_pin.c). The conversation itself:
 *         hello.c.
 */
#ifndef CLOUD_ENROL_H
#define CLOUD_ENROL_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#include "cloud-enrol_001.pb.h"
#include "esp_err.h"

#ifdef __cplusplus
extern "C" {
#endif

/**
 * POST a protobuf body (Content-Type application/x-protobuf) and
 * collect the answer's body. "http://…" is plain HTTP, "https://…" TLS
 * against the certificate bundle (the caller waits for the wall clock
 * first). Blocks for up to the HTTP timeout.
 *
 * @return ESP_OK: the server answered — *status is its HTTP status,
 *         rx[0..*rx_len) the body. ESP_ERR_INVALID_SIZE: the body is
 *         longer than rx_cap. Else: no answer (DNS, TCP, TLS).
 */
esp_err_t enrol_http_post(const char *url, const uint8_t *body, size_t body_len,
                          uint8_t *rx, size_t rx_cap, size_t *rx_len, int *status);

/* What became of a cloud's "added" answer. */
typedef enum {
	ENROL_STORED,    /* its code and certificate are stored */
	ENROL_UNCHANGED, /* the certificate the gateway has: nothing written */
	ENROL_NOT_OURS,  /* the gateway belongs to another cloud: nothing written */
	ENROL_FAILED,    /* the answer misses a part, or the storage failed (logged) */
} enrol_result_t;

/**
 * The cloud added this gateway: its code and the certificate bundle of
 * the answer into NVS (identity.h) — the certificates from DER to PEM,
 * which the mbedtls / esp-mqtt consumers take, and the certificate's
 * SHA-256 fingerprint. identity_is_enrolled() is true afterwards.
 *
 * The first answer's CA chain becomes the gateway's pin (identity.h).
 * While one is stored, a certificate is taken only if the pin allows it
 * (enrol_pin_allows()), and the stored chain stays.
 *
 * ENROL_FAILED when the storage fails: a gateway that had no
 * certificate has none afterwards (never half of one) and asks again;
 * one that had one keeps what is on file, and its next check stores
 * the answer again.
 */
enrol_result_t enrol_store(const char *gateway_code, const onrp_cloud_EnrolResponse *resp);

/**
 * Whether the certificate of an answer is one of the cloud this gateway
 * belongs to (enrol_pin.c): signed below the pinned CA chain, and for
 * the gateway's own key. Its validity dates are not looked at — the
 * gateway may have no clock yet, and a cloud does not become another
 * one by time.
 */
bool enrol_pin_allows(const onrp_cloud_EnrolResponse *resp);

#ifdef __cplusplus
}
#endif

#endif /* CLOUD_ENROL_H */
