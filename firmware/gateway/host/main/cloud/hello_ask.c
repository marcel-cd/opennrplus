// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel.graber@gmail.com>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   hello_ask.c
 * @brief  One hello: the HelloRequest, its POST, the HelloResponse —
 *         and, when the cloud added the gateway, its answer stored
 *         (enrol_store(): unless it is what the gateway has, one its pin
 *         does not allow, or a first cloud nobody chose for a gateway
 *         that runs a network with nodes). The request names the network
 *         the gateway runs (doc/architecture.org J3): its Network ID and
 *         how many nodes it admitted, so the cloud knows whether it owns
 *         one or can follow another's — and whether a new board took this
 *         one's place with that network (REPLACED, believed only with the
 *         proof of its cloud's CA over this hello's own random nonce:
 *         enrol_pin_replaced()).
 */
#include "hello_priv.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "cloud_url.h"
#include "enrol.h"
#include "esp_app_desc.h"
#include "esp_log.h"
#include "esp_random.h"
#include "identity.h"
#include "keystore/keystore.h"
#include "modules/join_server/join_registry.h"
#include "modules/net_config/net_config.h"
#include "pb_decode.h"
#include "pb_encode.h"
#include "sdkconfig.h"
#include "time_sync/time_sync.h"

static const char *TAG = "cloud.hello";

/* TLS checks the server's certificate against the wall clock. */
#define CLOCK_WAIT_MS 15000

_Static_assert(sizeof(((onrp_cloud_HelloRequest *)0)->pairing_code) == HELLO_CODE_MAX,
               "HELLO_CODE_MAX is the request's pairing_code");
_Static_assert(sizeof(((onrp_cloud_HelloRequest *)0)->nonce.bytes) == ENROL_REPLACED_NONCE_LEN,
               "the request's nonce is the proof's");

struct hello_ask {
	onrp_cloud_HelloRequest  req; /* its certificate request is made once */
	onrp_cloud_HelloResponse resp;
	uint8_t tx[onrp_cloud_HelloRequest_size];
	uint8_t rx[onrp_cloud_HelloResponse_size];
	int     trouble;  /* the kind last logged, 0 none */
	bool    unproven; /* a REPLACED without a proof that verifies was logged */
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

/* A new board took this gateway's place, with the network the hello
 * named (rule G1): believed only with its cloud's proof over this hello's
 * nonce. Without one that verifies nothing goes, and the answer counts as
 * pending; said once until another answer comes. */
static hello_answer_t replaced(hello_ask_t *a)
{
	if (enrol_pin_replaced(a->resp.replaced_proof.bytes, a->resp.replaced_proof.size,
	                       a->req.network_id, a->req.nonce.bytes, a->req.nonce.size)) {
		a->unproven = false;
		return HELLO_ANSWER_REPLACED;
	}
	if (!a->unproven) {
		a->unproven = true;
		ESP_LOGW(TAG, "the cloud says a new board took this gateway's place, but %s: "
		              "the network stays", identity_has_pin()
		              ? "its proof does not verify with the CA chain of this gateway's cloud"
		              : "this gateway keeps no CA chain of a cloud to check its proof with");
	}
	return HELLO_ANSWER_PENDING;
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

static hello_answer_t ask(hello_ask_t *a, const char *url, const char *code, bool chosen)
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
	net_config_net_t net;

	a->req.network_id = net_config_net_get(&net) ? net.network_id : 0u;
	a->req.network_nodes = join_registry_count();
	memset(&net, 0, sizeof(net)); /* it held the MAC keys */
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
	if (a->resp.state == onrp_cloud_HelloResponse_State_REPLACED) {
		return replaced(a);
	}
	a->unproven = false;
	if (a->resp.state == onrp_cloud_HelloResponse_State_REFUSED) {
		return HELLO_ANSWER_REFUSED;
	}
	if (a->resp.state != onrp_cloud_HelloResponse_State_ADDED) {
		return HELLO_ANSWER_PENDING;
	}
	/* Asked now, after the answer: a node may have joined meanwhile. */
	switch (enrol_store(a->resp.gateway_code, &a->resp.enrol,
	                    chosen || join_registry_is_empty())) {
	case ENROL_STORED:
		return HELLO_ANSWER_ADDED;
	case ENROL_UNCHANGED:
		return HELLO_ANSWER_SAME;
	case ENROL_NOT_OURS:
		return HELLO_ANSWER_NOT_OURS;
	case ENROL_OFFER:
		return HELLO_ANSWER_OFFER;
	default:
		return HELLO_ANSWER_NONE; /* logged; the cloud answers the same again */
	}
}

hello_answer_t hello_ask(hello_ask_t *a, const char *url, const char *code, bool chosen)
{
	/* New random octets for this hello only: a REPLACED answer's proof
	 * counts only over them, so a proof saved from another answer is
	 * none. Gone once the answer is read. */
	esp_fill_random(a->req.nonce.bytes, sizeof(a->req.nonce.bytes));
	a->req.nonce.size = sizeof(a->req.nonce.bytes);

	hello_answer_t r = ask(a, url, code, chosen);

	memset(&a->req.nonce, 0, sizeof(a->req.nonce));
	return r;
}
