// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   hello_ask.c
 * @brief  One hello: the HelloRequest, its POST, the HelloResponse —
 *         and, when the cloud added the gateway, its answer stored
 *         (enrol_store(): unless it is the certificate the gateway has,
 *         or one its pin does not allow).
 */
#include "hello_priv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cloud_url.h"
#include "enrol.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "keystore/keystore.h"
#include "pb_decode.h"
#include "pb_encode.h"
#include "sdkconfig.h"
#include "time_sync/time_sync.h"

static const char *TAG = "cloud.hello";

/* TLS checks the server's certificate against the wall clock. */
#define CLOCK_WAIT_MS 15000

_Static_assert(sizeof(((onrp_cloud_HelloRequest *)0)->pairing_code) == HELLO_CODE_MAX,
               "HELLO_CODE_MAX is the request's pairing_code");

struct hello_ask {
	onrp_cloud_HelloRequest  req; /* its certificate request is made once */
	onrp_cloud_HelloResponse resp;
	uint8_t tx[onrp_cloud_HelloRequest_size];
	uint8_t rx[onrp_cloud_HelloResponse_size];
	int     trouble; /* the kind last logged, 0 none */
};

hello_ask_t *hello_ask_new(void)
{
	return calloc(1, sizeof(hello_ask_t));
}

void hello_ask_free(hello_ask_t *a)
{
	free(a);
}

/* One line per kind of trouble, not one per hello. */
static void trouble(hello_ask_t *a, int kind, const char *what)
{
	if (a->trouble != kind) {
		a->trouble = kind;
		ESP_LOGW(TAG, "no answer to the hello: %s", what);
	}
}

/* What every hello repeats: the certificate request (its subject is not
 * used, the cloud names the gateway), the hardware model, the firmware. */
static bool make_request(hello_ask_t *a)
{
	size_t n = 0;

	if (a->req.csr_der.size != 0) {
		return true;
	}
	if ((keystore_fingerprint()[0] == '\0' && keystore_init() != ESP_OK) ||
	    keystore_build_csr_der("gateway", a->req.csr_der.bytes, sizeof(a->req.csr_der.bytes),
	                           &n) != ESP_OK) {
		return false;
	}
	a->req.csr_der.size = (pb_size_t)n;
	a->req.hw_model = CONFIG_ONRP_GW_HW_MODEL;
	strlcpy(a->req.firmware, esp_app_get_description()->version, sizeof(a->req.firmware));
	return true;
}

hello_answer_t hello_ask(hello_ask_t *a, const char *url, const char *code)
{
	char to[CLOUD_URL_MAX + sizeof("/gateways/hello")];
	char what[24];
	pb_ostream_t out = pb_ostream_from_buffer(a->tx, sizeof(a->tx));
	size_t rx_len = 0;
	int status = 0;

	if (!make_request(a)) {
		trouble(a, -2, "no certificate request (the key)");
		return HELLO_ANSWER_NONE;
	}
	strlcpy(a->req.pairing_code, code, sizeof(a->req.pairing_code));
	bool ok = pb_encode(&out, onrp_cloud_HelloRequest_fields, &a->req);

	memset(a->req.pairing_code, 0, sizeof(a->req.pairing_code));
	if (!ok) {
		trouble(a, -3, "the request does not encode");
		return HELLO_ANSWER_NONE;
	}
	if (cloud_url_is_https(url) && !time_sync_is_synced() &&
	    time_sync_wait(CLOCK_WAIT_MS) != ESP_OK) {
		trouble(a, -4, "no time yet (SNTP), TLS needs it");
		return HELLO_ANSWER_NONE;
	}
	snprintf(to, sizeof(to), "%s/gateways/hello", url);
	esp_err_t err = enrol_http_post(to, a->tx, out.bytes_written, a->rx, sizeof(a->rx), &rx_len,
	                                &status);

	memset(a->tx, 0, sizeof(a->tx)); /* it carried the pairing code */
	if (err != ESP_OK) {
		trouble(a, err, esp_err_to_name(err));
		return HELLO_ANSWER_NONE;
	}
	if (status / 100 != 2) {
		snprintf(what, sizeof(what), "HTTP status %d", status);
		trouble(a, status, what);
		return HELLO_ANSWER_NONE;
	}
	pb_istream_t in = pb_istream_from_buffer(a->rx, rx_len);

	if (!pb_decode(&in, onrp_cloud_HelloResponse_fields, &a->resp)) {
		trouble(a, -5, "the answer is no HelloResponse");
		return HELLO_ANSWER_NONE;
	}
	if (a->resp.state == onrp_cloud_HelloResponse_State_ADDED && !a->resp.has_enrol) {
		trouble(a, -6, "added, but without a certificate");
		return HELLO_ANSWER_NONE;
	}
	a->trouble = 0;
	if (a->resp.state == onrp_cloud_HelloResponse_State_REFUSED) {
		return HELLO_ANSWER_REFUSED;
	}
	if (a->resp.state != onrp_cloud_HelloResponse_State_ADDED) {
		return HELLO_ANSWER_PENDING;
	}
	switch (enrol_store(a->resp.gateway_code, &a->resp.enrol)) {
	case ENROL_STORED:
		return HELLO_ANSWER_ADDED;
	case ENROL_UNCHANGED:
		return HELLO_ANSWER_SAME;
	case ENROL_NOT_OURS:
		return HELLO_ANSWER_NOT_OURS;
	default:
		return HELLO_ANSWER_NONE; /* logged; the cloud answers the same again */
	}
}
