// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   enrol.h
 * @brief  The two ends of getting a certificate from a cloud: the
 *         HTTP(S) request that carries the protobuf messages of
 *         cloud-enrol_001.proto (enrol_http.c), and what the cloud
 *         answered into the gateway's identity (enrol_store.c), if the
 *         gateway's pin allows it (enrol_pin.c) and, for a gateway
 *         without one, a person's word or no nodes to lose. The
 *         conversation itself: hello.c.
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
	ENROL_STORED,    /* stored: its code and certificate, or for the certificate
	                  * the gateway has another broker or code */
	ENROL_UNCHANGED, /* what the gateway has: nothing written */
	ENROL_NOT_OURS,  /* the gateway belongs to another cloud: nothing written */
	ENROL_OFFER,     /* the gateway belongs to no cloud, and this one may not
	                  * be its first without a person's word: nothing written */
	ENROL_FAILED,    /* the answer misses a part, or the storage failed (logged) */
} enrol_result_t;

/**
 * The cloud added this gateway: its code and the certificate bundle of
 * the answer into NVS (identity.h) — the certificates from DER to PEM,
 * which the mbedtls / esp-mqtt consumers take, and the certificate's
 * SHA-256 fingerprint. identity_is_enrolled() is true afterwards.
 *
 * The first answer's CA chain becomes the gateway's pin (identity.h),
 * if may_pin says so: whoever adds the gateway gets its network's keys,
 * so one that runs a network with nodes takes its first cloud from a
 * person, not from the LAN (hello_ask.c decides). While a pin is stored,
 * a certificate is taken only if the pin allows it (enrol_pin_allows()),
 * and the stored chain stays.
 *
 * The certificate names the gateway's code and is signed; the broker's
 * address is not. So an answer whose code is not its certificate's name
 * is refused, and one with the certificate on file still brings the
 * broker's address: a wrong one lasts until the cloud's next answer, and
 * a cloud with a new address is followed. A wrong broker gets nothing:
 * the MQTT client talks only to one with a certificate below the pin.
 *
 * ENROL_FAILED when the answer misses a part or the storage fails: a
 * gateway that had no certificate has none afterwards (never half of
 * one) and asks again; one that had one keeps what is on file, and its
 * next check stores the answer again.
 */
enrol_result_t enrol_store(const char *gateway_code, const onrp_cloud_EnrolResponse *resp,
                           bool may_pin);

/* Whether the MQTT client can be built with this broker's address
 * (enrol_broker.c): a host name, an IPv4 address or an IPv6 address in
 * brackets, and a port of 1 .. 65535. */
bool enrol_broker_ok(const char *host, uint32_t port);

/**
 * Whether the certificate of an answer is one of the cloud this gateway
 * belongs to (enrol_pin.c): signed below the pinned CA chain, and for
 * the gateway's own key. Its validity dates are not looked at — the
 * gateway may have no clock yet, and a cloud does not become another
 * one by time.
 */
bool enrol_pin_allows(const onrp_cloud_EnrolResponse *resp);

/**
 * Whether the answer's certificate is made out to this code (its
 * subject's common name): the code comes beside the certificate,
 * unsigned. Says nothing about who signed the certificate.
 */
bool enrol_pin_names(const onrp_cloud_EnrolResponse *resp, const char *code);

/* The proof of a replaced board: r || s of an ECDSA P-256 signature, over
 * the hello's nonce of this many random octets (HelloRequest.nonce). */
#define ENROL_REPLACED_PROOF_LEN 64
#define ENROL_REPLACED_NONCE_LEN 16

/**
 * Whether the cloud this gateway belongs to says that a new board took
 * its place, with the network it runs (rule G1; HelloResponse REPLACED,
 * enrol_pin.c): the proof is an ECDSA P-256 / SHA-256 signature, raw
 * r || s, by a key of the pinned CA chain over the ASCII text
 * "onrp-replaced" (13 octets) || keystore_key_hash() (32 octets) ||
 * network_id (4 octets, big endian) || nonce (16 octets: the one of the
 * hello just sent). false without a pin, for a proof or a nonce of
 * another length, for Network ID 0, and for every proof that does not
 * verify: the gateway then keeps its network. Any task.
 */
bool enrol_pin_replaced(const uint8_t *proof, size_t len, uint32_t network_id,
                        const uint8_t *nonce, size_t nonce_len);

#ifdef __cplusplus
}
#endif

#endif /* CLOUD_ENROL_H */
