// SPDX-FileCopyrightText: Copyright 2026 Marcel Graber <marcel@clever.design>
// SPDX-License-Identifier: Apache-2.0
/**
 * @file   enrol.c
 *
 * POST /api/gateways/enrol — protobuf wire (cloud-enrol_001.proto).
 *
 * Request:  onrp.cloud.EnrolRequest  { serial, claim_token, csr_der }
 * Response: onrp.cloud.EnrolResponse { cert_der, chain_certs_der[],
 *                                       broker_host, broker_port,
 *                                       valid_until_unix, fleet }
 *
 * Why protobuf instead of JSON like the rest of the REST endpoints
 * we used to speak: enrol is the *only* HTTPS payload the gateway
 * still emits — everything else lives on MQTT + protobuf. Carrying
 * enrol on the same nanopb runtime gets the cJSON parser out of the
 * link map. See cloud-enrol_001.proto §"Why Protobuf" for the cloud-
 * side rationale.
 *
 * DER → PEM conversion happens here: the identity layer keeps storing
 * certificates as PEM so the existing mbedtls / esp-mqtt consumers
 * (which take PEM blobs) stay untouched. The cloud sends DER on the
 * wire because that halves the payload size; we re-armour locally.
 */
#include "enrol.h"

#include <string.h>

#include "bus/events.h"
#include "bus/tybus.h"
#include "esp_crt_bundle.h"
#include "esp_http_client.h"
#include "esp_log.h"
#include "fleet.h"
#include "identity.h"
#include "keystore/keystore.h"
#include "mbedtls/error.h"
#include "mbedtls/md.h"
#include "mbedtls/pem.h"
#include "pb_decode.h"
#include "pb_encode.h"
#include "cloud-enrol_001.pb.h"
#include "sdkconfig.h"
#include "time_sync/time_sync.h"
#include <time.h>
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "cloud.enrol";

/* EnrolRequest worst case: serial(17) + claim_token(17) + csr_der(256)
 * + per-field tag/length overhead (~12 B). 384 B is comfortable. */
#define TX_BUF_MAX   384

/* EnrolResponse worst case (per cloud-enrol_001.options):
 *   cert_der            512
 *   chain_certs_der  4 × 512  = 2048
 *   broker_host         64
 *   fleet (id+pan+k1+k2)  ~50
 *   per-field overhead  ~64
 * Round up to 4096 — matches the previous JSON budget exactly so the
 * heap allocator doesn't see a new fragmentation class. */
#define RX_BUF_MAX   4096

#define HTTP_TIMEOUT_MS  30000

/* Single-cert PEM = ~28 B header + ceil(DER * 4 / 3) base64 + line
 * breaks (~1.5%) + 26 B footer. For a 512-byte DER body that's
 * ~745 B. Chain (up to 4 certs) ≈ 4 × 745 = ~3 KB. Round to 1 KB per
 * cert and 4 KB for the chain. */
#define CERT_PEM_MAX     1024
#define CHAIN_PEM_MAX    4096

/* ------------------------------------------------------------------ */
/* Helpers                                                              */
/* ------------------------------------------------------------------ */

static void sha256_to_hex(const uint8_t *data, size_t len, char out_hex[65])
{
	uint8_t hash[32] = {0};
	const mbedtls_md_info_t *info = mbedtls_md_info_from_type(MBEDTLS_MD_SHA256);
	if (info && mbedtls_md(info, data, len, hash) != 0) {
		ESP_LOGE(TAG, "sha256 failed");
	}
	static const char hex[] = "0123456789abcdef";
	for (int i = 0; i < 32; i++) {
		out_hex[i * 2]     = hex[hash[i] >> 4];
		out_hex[i * 2 + 1] = hex[hash[i] & 0x0f];
	}
	out_hex[64] = '\0';
}

/* DER → PEM ("-----BEGIN CERTIFICATE-----…\n"). Appends a trailing NUL
 * but returns the byte count WITHOUT it so the caller can stack PEMs
 * back-to-back when building a chain blob. */
static int der_to_pem_cert(const uint8_t *der, size_t der_len,
                           char *out, size_t out_size, size_t *out_len)
{
	static const char *HDR = "-----BEGIN CERTIFICATE-----\n";
	static const char *FTR = "-----END CERTIFICATE-----\n";
	size_t olen = 0;
	int rc = mbedtls_pem_write_buffer(HDR, FTR, der, der_len,
	                                  (unsigned char *)out, out_size,
	                                  &olen);
	if (rc != 0) {
		char err[80];
		mbedtls_strerror(rc, err, sizeof(err));
		ESP_LOGE(TAG, "pem_write_buffer: -0x%04x %s",
		         (unsigned)-rc, err);
		return -1;
	}
	/* mbedtls_pem_write_buffer returns the byte count INCLUDING the
	 * trailing NUL — strip it so concatenation lands cleanly. */
	*out_len = (olen > 0) ? olen - 1 : 0;
	return 0;
}

/* Apply the cloud's per-tenant mesh fleet allocation. The mesh refuses
 * to come up on the EFR side unless both keys are delivered — the
 * gateway must be enrolled into a tenant fleet before any 6TiSCH
 * traffic flows. */
static esp_err_t
enrol_apply_fleet_allocation(uint32_t id, uint16_t pan, uint16_t short_addr,
                             const uint8_t *k1, const uint8_t *k2)
{
	return fleet_set(id, pan, short_addr, k1, FLEET_K1_KEY_LEN, k2);
}

typedef struct {
	uint8_t *buf;
	size_t   off;
	size_t   cap;
} rx_state_t;

static esp_err_t http_event_handler(esp_http_client_event_t *evt)
{
	if (evt->event_id != HTTP_EVENT_ON_DATA) return ESP_OK;
	rx_state_t *s = (rx_state_t *)evt->user_data;
	if (!s || !s->buf || s->off + evt->data_len > s->cap) {
		return ESP_OK;
	}
	memcpy(s->buf + s->off, evt->data, evt->data_len);
	s->off += evt->data_len;
	return ESP_OK;
}

/* ------------------------------------------------------------------ */
/* Public                                                               */
/* ------------------------------------------------------------------ */

const char *gateway_enrol_strerror(int rc)
{
	switch ((gateway_enrol_result_t)rc) {
	case GATEWAY_ENROL_OK:             return "ok";
	case GATEWAY_ENROL_BAD_INPUT:      return "invalid serial or claim token";
	case GATEWAY_ENROL_NO_NETWORK:     return "cloud unreachable";
	case GATEWAY_ENROL_TOKEN_REJECTED: return "claim token rejected (403)";
	case GATEWAY_ENROL_NOT_REGISTERED: return "serial not in factory registry (404)";
	case GATEWAY_ENROL_NOT_CLAIMED:    return "serial not yet claimed by any tenant (404)";
	case GATEWAY_ENROL_PROTOCOL:       return "unexpected response shape";
	case GATEWAY_ENROL_INTERNAL:       return "internal error";
	}
	return "unknown error";
}

static int post_enrol_request(const uint8_t *body, size_t body_len,
                              uint8_t *rx_buf, size_t rx_cap,
                              size_t *rx_len, int *http_status)
{
	rx_state_t rx = { .buf = rx_buf, .off = 0, .cap = rx_cap };
	esp_http_client_config_t cfg = {
		.url               = CONFIG_ONRP_ENROL_URL,
		.method            = HTTP_METHOD_POST,
		.timeout_ms        = HTTP_TIMEOUT_MS,
		.event_handler     = http_event_handler,
		.user_data         = &rx,
		.crt_bundle_attach = esp_crt_bundle_attach,
	};
	esp_http_client_handle_t c = esp_http_client_init(&cfg);
	if (!c) return GATEWAY_ENROL_INTERNAL;

	esp_err_t err = esp_http_client_set_header(c, "Content-Type",
	                                           "application/x-protobuf");
	if (err == ESP_OK) {
		err = esp_http_client_set_post_field(c, (const char *)body,
		                                     (int)body_len);
	}
	if (err == ESP_OK) {
		err = esp_http_client_perform(c);
	}
	*http_status = esp_http_client_get_status_code(c);
	esp_http_client_cleanup(c);

	if (err != ESP_OK) {
		ESP_LOGE(TAG, "http_perform: %s", esp_err_to_name(err));
		return GATEWAY_ENROL_NO_NETWORK;
	}
	*rx_len = rx.off;
	return GATEWAY_ENROL_OK;
}

int gateway_enrol(const char *serial, const char *claim_token)
{
	int rc;

	/* ---- 1. Validate inputs --------------------------------- */
	if (!serial || !*serial || strlen(serial) > 12 ||
	    !claim_token || !*claim_token || strlen(claim_token) > 16) {
		rc = GATEWAY_ENROL_BAD_INPUT;
		goto fail;
	}
	ESP_LOGI(TAG, "enrolment requested: serial=\"%s\"", serial);

	/* ---- 1b. Wall clock — TLS server cert validation needs it. */
	if (!time_sync_is_synced()) {
		ESP_LOGI(TAG, "waiting up to 15 s for SNTP sync");
		if (time_sync_wait(15000) != ESP_OK) {
			ESP_LOGE(TAG, "time still not synced — TLS will fail");
			rc = GATEWAY_ENROL_NO_NETWORK;
			goto fail;
		}
	}

	/* ---- 2. Persist factory bundle -------------------------- */
	if (identity_set_factory(serial, claim_token) != ESP_OK) {
		rc = GATEWAY_ENROL_INTERNAL;
		goto fail;
	}

	/* ---- 3. Generate keypair if needed --------------------- */
	if (keystore_init() != ESP_OK) {
		rc = GATEWAY_ENROL_INTERNAL;
		goto fail;
	}

	/* ---- 4. Build CSR (DER) -------------------------------- */
	onrp_cloud_EnrolRequest req = onrp_cloud_EnrolRequest_init_zero;
	strncpy(req.serial, serial, sizeof(req.serial) - 1);
	strncpy(req.claim_token, claim_token, sizeof(req.claim_token) - 1);

	size_t csr_len = 0;
	if (keystore_build_csr_der(serial, req.csr_der.bytes,
	                           sizeof(req.csr_der.bytes), &csr_len) != ESP_OK) {
		rc = GATEWAY_ENROL_INTERNAL;
		goto fail;
	}
	req.csr_der.size = (pb_size_t)csr_len;

	/* ---- 5. Encode EnrolRequest ---------------------------- */
	uint8_t tx_buf[TX_BUF_MAX];
	pb_ostream_t tx = pb_ostream_from_buffer(tx_buf, sizeof(tx_buf));
	if (!pb_encode(&tx, onrp_cloud_EnrolRequest_fields, &req)) {
		ESP_LOGE(TAG, "encode EnrolRequest: %s", PB_GET_ERROR(&tx));
		rc = GATEWAY_ENROL_INTERNAL;
		goto fail;
	}

	/* ---- 6. POST (with retry-on-not-claimed loop) -------- */
	/* Static rather than malloc'd: enrolment runs at most once per
	 * boot, and the 4 KB lives in BSS regardless of how often the
	 * outer worker retries on transient network failures. Same
	 * rationale as resp / cert_pem / chain_pem below. */
	static uint8_t rx_buf[RX_BUF_MAX];
	size_t rx_len = 0;
	int http_status = 0;
	while (true) {
		rx_len = 0;
		rc = post_enrol_request(tx_buf, tx.bytes_written,
		                        rx_buf, sizeof(rx_buf),
		                        &rx_len, &http_status);
		if (rc != GATEWAY_ENROL_OK) {
			goto fail;
		}
		if (http_status / 100 == 2) {
			break;  /* on to decode */
		}
		if (http_status == 403) {
			rc = GATEWAY_ENROL_TOKEN_REJECTED;
			goto fail;
		}
		if (http_status == 404) {
			/* Protobuf wire has no error envelope (cloud-enrol_001
			 * defines only EnrolRequest / EnrolResponse). The
			 * not-registered / not-yet-claimed distinction the JSON
			 * path used to draw from `message` substrings is gone.
			 * Default to the safer NOT_CLAIMED retry behaviour
			 * (contract §2 step 4): operator misprovisioning shows
			 * up as a never-ending retry log, while a fresh-out-of-
			 * box gateway still self-recovers once the tenant clicks
			 * "+ New gateway". Re-introduce the split when the cloud
			 * adds a typed EnrolError to the schema. */
			ESP_LOGI(TAG,
			         "POST /gateways/enrol -> 404 — tenant has not "
			         "claimed serial=%s yet; retrying in 60 s "
			         "(contract §2 step 4)", serial);
			vTaskDelay(pdMS_TO_TICKS(60 * 1000));
			continue;
		}
		ESP_LOGE(TAG, "POST /gateways/enrol -> %d", http_status);
		rc = GATEWAY_ENROL_PROTOCOL;
		goto fail;
	}

	/* ---- 7. Decode EnrolResponse --------------------------- */
	/* The struct is ~2.5 KB (cert_der + 4 × chain_der + scratch);
	 * keep it off the task stack. */
	static onrp_cloud_EnrolResponse resp;
	memset(&resp, 0, sizeof(resp));
	pb_istream_t in = pb_istream_from_buffer(rx_buf, rx_len);
	bool ok = pb_decode(&in, onrp_cloud_EnrolResponse_fields, &resp);
	if (!ok) {
		ESP_LOGE(TAG, "decode EnrolResponse: %s", PB_GET_ERROR(&in));
		rc = GATEWAY_ENROL_PROTOCOL;
		goto fail;
	}

	if (resp.cert_der.size == 0 || resp.broker_host[0] == '\0' ||
	    resp.broker_port == 0 || resp.broker_port > UINT16_MAX) {
		ESP_LOGE(TAG, "EnrolResponse missing required fields "
		              "(cert_der=%u broker_host=%s port=%u)",
		         (unsigned)resp.cert_der.size,
		         resp.broker_host[0] ? "set" : "absent",
		         (unsigned)resp.broker_port);
		rc = GATEWAY_ENROL_PROTOCOL;
		goto fail;
	}

	/* ---- 8. Compute fingerprint over the DER cert body ---- */
	char fp_hex[65];
	sha256_to_hex(resp.cert_der.bytes, resp.cert_der.size, fp_hex);

	/* ---- 9. DER → PEM armour for storage ------------------ */
	static char cert_pem[CERT_PEM_MAX];
	static char chain_pem[CHAIN_PEM_MAX];
	size_t cert_pem_len = 0, chain_pem_len = 0;
	if (der_to_pem_cert(resp.cert_der.bytes, resp.cert_der.size,
	                    cert_pem, sizeof(cert_pem),
	                    &cert_pem_len) != 0) {
		rc = GATEWAY_ENROL_PROTOCOL;
		goto fail;
	}
	for (pb_size_t i = 0; i < resp.chain_certs_der_count; i++) {
		size_t segment_len = 0;
		if (der_to_pem_cert(resp.chain_certs_der[i].bytes,
		                    resp.chain_certs_der[i].size,
		                    chain_pem + chain_pem_len,
		                    sizeof(chain_pem) - chain_pem_len,
		                    &segment_len) != 0) {
			ESP_LOGE(TAG, "chain[%u] DER→PEM failed", (unsigned)i);
			rc = GATEWAY_ENROL_PROTOCOL;
			goto fail;
		}
		chain_pem_len += segment_len;
	}

	/* ---- 10. valid_until — int64 epoch → ISO-8601 string -- */
	/* identity_persist_cloud_bundle takes the validity as a string
	 * (it's just round-tripped to NVS for display / debug; nothing
	 * in the gateway parses it back). Render in UTC ISO-8601 so the
	 * shell `show identity` output stays human-readable. */
	char valid_until[32] = {0};
	if (resp.valid_until_unix > 0) {
		time_t t = (time_t)resp.valid_until_unix;
		struct tm tm;
		gmtime_r(&t, &tm);
		strftime(valid_until, sizeof(valid_until),
		         "%Y-%m-%dT%H:%M:%SZ", &tm);
	}

	/* ---- 11. Persist + cleanup ---------------------------- */
	esp_err_t err = identity_persist_cloud_bundle(
		cert_pem,    cert_pem_len + 1,
		chain_pem,   chain_pem_len > 0 ? chain_pem_len + 1 : 0,
		resp.broker_host, (uint16_t)resp.broker_port,
		valid_until,
		fp_hex);

	if (err == ESP_OK && resp.has_fleet) {
		const onrp_cloud_EnrolResponse_Fleet *f = &resp.fleet;
		/* Cloud emits the fleet block atomically — both AES-128 keys
		 * are present (fixed_length:true) when has_fleet is set. PAN
		 * must be in 1..0xfffd (excluding 0xCAFE reserved); enforced
		 * cloud-side, but a sanity-check here keeps a bug on the
		 * cloud from poisoning the EFR. */
		if (f->fleet_pan == 0 || f->fleet_pan > 0xfffd ||
		    f->fleet_pan == 0xCAFE) {
			ESP_LOGE(TAG, "rejecting fleet allocation: bad PAN 0x%04x",
			         (unsigned)f->fleet_pan);
		} else if (f->gateway_short_addr > FLEET_SHORT_ADDR_MAX) {
			ESP_LOGE(TAG, "rejecting fleet allocation: bad short "
			              "address 0x%x",
			         (unsigned)f->gateway_short_addr);
		} else {
			if (f->gateway_short_addr == 0) {
				/* Stored as-is: the EFR keeps the mesh down
				 * until a re-enrol delivers one. */
				ESP_LOGW(TAG, "fleet allocation has no short "
				              "address — mesh stays down");
			}
			err = enrol_apply_fleet_allocation(
				f->fleet_id, (uint16_t)f->fleet_pan,
				(uint16_t)f->gateway_short_addr,
				f->fleet_k1_key, f->fleet_k2_key);
		}
	}
	if (err != ESP_OK) {
		rc = GATEWAY_ENROL_INTERNAL;
		goto fail;
	}

	/* ---- 12. Claim token persists across re-claims -------- */
	/* Contract §2 step 5 (2026-04-26): the claim token lives on the
	 * QR sticker forever and is re-used when a tenant releases the
	 * gateway and another tenant claims it (§7.1 auto-recovery). Do
	 * NOT wipe it from NVS on success. */

	ESP_LOGI(TAG, "enrolment succeeded (fp=%.16s…)", fp_hex);
	tyBusPublish(CLOUD_EVENT_ENROLLED, NULL, 0);
	return GATEWAY_ENROL_OK;

fail:
	ESP_LOGE(TAG, "enrolment failed: %s", gateway_enrol_strerror(rc));
	tyBusPublish(CLOUD_EVENT_ENROL_FAILED, NULL, 0);
	return rc;
}
