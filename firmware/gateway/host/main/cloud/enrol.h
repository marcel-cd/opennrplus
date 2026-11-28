// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   enrol.h
 * @brief  Phase-1 cloud enrolment — POST /gateways/enrol.
 *
 * One synchronous entry point: gateway_enrol(serial, claim_token).
 * Builds a CSR (DER) via keystore, encodes a cloud-enrol_001
 * EnrolRequest, POSTs it to CONFIG_ONRP_ENROL_URL with
 * Content-Type: application/x-protobuf, decodes the EnrolResponse,
 * persists the cloud-issued bundle (cert + chain + broker host:port +
 * validity + cert fingerprint) via identity, and publishes
 * CLOUD_EVENT_ENROLLED on the tybus.
 *
 * Caller is responsible for picking a task with adequate stack and
 * for not blocking critical paths — typical use is a short-lived
 * worker spawned by the BLE EnrolRequest handler.
 *
 * See cloud/docs/gateway-firmware-contract.md §2.
 */
#ifndef CLOUD_ENROL_H
#define CLOUD_ENROL_H

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
	GATEWAY_ENROL_OK              =  0,
	GATEWAY_ENROL_BAD_INPUT       = -1,  /* malformed serial/token */
	GATEWAY_ENROL_NO_NETWORK      = -2,  /* DNS/TCP/TLS failure */
	/* Halt-worthy 4xx failures (operator action required). Per contract
	 * §7: red LED + halt; the sticker is wrong, the manufacturer killed
	 * the serial, or the token doesn't match the registry hash. */
	GATEWAY_ENROL_TOKEN_REJECTED  = -3,  /* HTTP 403 invalid-token / disabled */
	GATEWAY_ENROL_NOT_REGISTERED  = -4,  /* HTTP 404 + body says "not registered" */
	GATEWAY_ENROL_PROTOCOL        = -5,  /* unexpected response shape */
	GATEWAY_ENROL_INTERNAL        = -6,  /* keystore / NVS / OOM */
	/* Retryable: 404 + body says "not yet claimed by any tenant".
	 * gateway_enrol() handles this internally via a 60 s retry loop
	 * (contract §2 step 4 — fresh-out-of-box state, may last hours).
	 * Surfaces as a return value only if the caller injected a max-
	 * retries cap or the device shut down mid-loop. */
	GATEWAY_ENROL_NOT_CLAIMED     = -7,
} gateway_enrol_result_t;

/**
 * Run the full enrolment dance synchronously. Blocks for up to ~30 s
 * (HTTP timeout). On success, publishes CLOUD_EVENT_ENROLLED and
 * returns GATEWAY_ENROL_OK. Otherwise returns a negative result code
 * and publishes CLOUD_EVENT_ENROL_FAILED.
 */
int gateway_enrol(const char *serial, const char *claim_token);

/**
 * Map a gateway_enrol_result_t to a short human string for log lines
 * and ConfigSetResponse.error_message. Never returns NULL.
 */
const char *gateway_enrol_strerror(int rc);

#ifdef __cplusplus
}
#endif

#endif /* CLOUD_ENROL_H */
